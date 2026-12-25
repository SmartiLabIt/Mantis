// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/display.h"

#include <Arduino.h>
#include <Preferences.h>

#include "core/log.h"
#include "hal/hal.h"
#include "ui/theme.h"

namespace mantis::ui::display {

namespace {

constexpr const char* kPrefs = "mantis";
constexpr uint8_t kDefaultBrightness = 80;
constexpr uint8_t kMinBrightness = 10;  // the lowest the saved brightness may boot at (never dark)
constexpr uint32_t kMinClock = 1000000;
constexpr uint32_t kMaxClock = 80000000;

class Device : public lgfx::LGFX_Device {
public:
    lgfx::Panel_ILI9341 panel;
    lgfx::Bus_SPI bus;
    lgfx::Light_PWM light;
    lgfx::Touch_XPT2046 touch;
};

Device* g_dev = nullptr;
lgfx::LGFX_Sprite* g_frame = nullptr;
uint8_t g_brightness = kDefaultBrightness;
bool g_calibrated = false;
uint32_t g_clock = 0;  // SPI clock of the panel in use
uint32_t g_touches = 0;
bool g_touchWasDown = false;
int16_t g_touchX = -1, g_touchY = -1;

spi_host_device_t hostOf(hal::SpiHost host) {
#if SOC_SPI_PERIPH_NUM > 2
    return host == hal::SpiHost::Secondary ? SPI3_HOST : SPI2_HOST;
#else
    (void)host;
    return SPI2_HOST;
#endif
}

// 0 % turns the light off; any other value stays visible.
uint8_t pwmLevel(uint8_t percent) {
    return percent == 0 ? 0 : static_cast<uint8_t>(12 + percent * 243 / 100);
}

void configure(Device& d, const hal::BoardDef& b) {
    const hal::DisplayDef& disp = b.display;
    {
        auto c = d.bus.config();
        c.spi_host = hostOf(disp.bus.host);
        c.spi_mode = 0;
        c.freq_write = clock();
        c.freq_read = 16000000;
        c.spi_3wire = false;
        c.use_lock = true;
        c.dma_channel = SPI_DMA_CH_AUTO;
        c.pin_sclk = disp.bus.sck;
        c.pin_mosi = disp.bus.mosi;
        c.pin_miso = disp.bus.miso;
        c.pin_dc = disp.dc;
        d.bus.config(c);
        d.panel.setBus(&d.bus);
    }
    {
        auto c = d.panel.config();
        c.pin_cs = disp.cs;
        c.pin_rst = disp.rst;
        c.pin_busy = -1;
        c.memory_width = disp.width;
        c.memory_height = disp.height;
        c.panel_width = disp.width;
        c.panel_height = disp.height;
        c.offset_x = 0;
        c.offset_y = 0;
        c.offset_rotation = 0;
        c.dummy_read_pixel = 8;
        c.dummy_read_bits = 1;
        c.readable = false;     // SDO of the panel is not wired
        c.invert = false;
        c.rgb_order = false;
        c.dlen_16bit = false;
        c.bus_shared = true;    // the touch controller is on the same bus
        d.panel.config(c);
    }
    if (disp.backlight != hal::kNoPin) {
        auto c = d.light.config();
        c.pin_bl = disp.backlight;
        c.invert = false;
        c.freq = 44100;
        c.pwm_channel = 7;
        d.light.config(c);
        d.panel.setLight(&d.light);
    }
    if (b.touch.controller == hal::TouchController::Xpt2046) {
        auto c = d.touch.config();
        // Typical raw range of the XPT2046, used until the touch is calibrated.
        c.x_min = 300;
        c.x_max = 3900;
        c.y_min = 200;
        c.y_max = 3700;
        // Do NOT gate touch reads on the IRQ pin: poll the controller over SPI instead. The IRQ pin
        // (GPIO16) can be left latched in the RTC power domain by a prior deep-sleep ext1 wake, which
        // makes an IRQ-gated read see "never touched" and kills the touch until a full power cycle -
        // the pin's state survives a reset and even a reflash. Polling is immune to it. On the S3 Nano
        // T_IRQ is not wired any more: GPIO 16 is the joystick's RIGHT.
        c.pin_int = -1;
        c.bus_shared = true;
        c.offset_rotation = 0;
        c.spi_host = hostOf(disp.bus.host);
        c.freq = b.touch.spiHz;
        c.pin_sclk = disp.bus.sck;
        c.pin_mosi = disp.bus.mosi;
        c.pin_miso = disp.bus.miso;
        c.pin_cs = b.touch.cs;
        d.touch.config(c);
        d.panel.setTouch(&d.touch);
    }
    d.setPanel(&d.panel);
}

// The clock saved with setClock(), or the one of the profile.
uint32_t savedClock() {
    Preferences p;
    p.begin(kPrefs, false);  // read-write: also creates the namespace on a new board, no error
    const uint32_t hz = p.getUInt("lcdhz", 0);
    p.end();
    return (hz >= kMinClock && hz <= kMaxClock) ? hz : hal::board().display.writeHz;
}

void loadSettings() {
    Preferences p;
    p.begin(kPrefs, false);
    g_brightness = p.getUChar("bright", kDefaultBrightness);
    if (g_brightness < kMinBrightness) g_brightness = kDefaultBrightness;  // never boot invisibly dark
    uint16_t cal[8];
    if (p.isKey("tcal") && p.getBytesLength("tcal") == sizeof(cal) &&
        p.getBytes("tcal", cal, sizeof(cal)) == sizeof(cal)) {
        g_dev->setTouchCalibrate(cal);
        g_calibrated = true;
    }
    p.end();
}

// Standard base64 of `len` bytes into `out` (4/3 the size, plus the terminator).
void base64(const uint8_t* in, size_t len, char* out) {
    static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        const uint32_t n = (in[i] << 16) | ((i + 1 < len ? in[i + 1] : 0) << 8) | (i + 2 < len ? in[i + 2] : 0);
        out[o++] = kAlphabet[(n >> 18) & 63];
        out[o++] = kAlphabet[(n >> 12) & 63];
        out[o++] = i + 1 < len ? kAlphabet[(n >> 6) & 63] : '=';
        out[o++] = i + 2 < len ? kAlphabet[n & 63] : '=';
    }
    out[o] = '\0';
}

}  // namespace

bool begin() {
    if (!hal::has(hal::CapDisplay)) return false;
    g_clock = savedClock();
    g_dev = new Device();
    configure(*g_dev, hal::board());
    if (!g_dev->init()) {
        MLOGE("display", "the panel did not start");
        delete g_dev;
        g_dev = nullptr;
        return false;
    }
    g_dev->setRotation(0);
    g_dev->fillScreen(theme::kBackground);
    loadSettings();
    g_dev->setBrightness(pwmLevel(g_brightness));

    g_frame = new lgfx::LGFX_Sprite(g_dev);
    g_frame->setColorDepth(16);
    g_frame->setPsram(hal::has(hal::CapPsram));
    if (g_frame->createSprite(g_dev->width(), g_dev->height()) == nullptr) {
        MLOGW("display", "no memory for a frame buffer: drawing directly on the panel");
        delete g_frame;
        g_frame = nullptr;
    }
    MLOGI("display", "%dx%d, SPI %.1f MHz, touch %s, brightness %u%%", static_cast<int>(g_dev->width()),
          static_cast<int>(g_dev->height()), clock() / 1e6,
          hal::has(hal::CapTouch) ? (g_calibrated ? "calibrated" : "not calibrated") : "none",
          g_brightness);
    return true;
}

bool ready() { return g_dev != nullptr; }
int16_t width() { return g_dev ? g_dev->width() : 0; }
int16_t height() { return g_dev ? g_dev->height() : 0; }

Gfx& canvas() { return g_frame ? static_cast<Gfx&>(*g_frame) : static_cast<Gfx&>(*g_dev); }
Gfx& panel() { return *g_dev; }
bool hasFrameBuffer() { return g_frame != nullptr; }

void present() {
    if (g_frame) g_frame->pushSprite(0, 0);
}

bool touched(int16_t& x, int16_t& y) {
    if (g_dev == nullptr || !hal::has(hal::CapTouch)) return false;
    const bool down = g_dev->getTouch(&x, &y) > 0;
    if (down) {
        if (!g_touchWasDown) ++g_touches;
        g_touchX = x;
        g_touchY = y;
    }
    g_touchWasDown = down;
    return down;
}

uint32_t touchCount() { return g_touches; }

bool touchResponds(uint16_t* raw) {
    if (raw) *raw = 0;
    if (g_dev == nullptr || !hal::has(hal::CapTouch)) return false;
    const auto& c = g_dev->touch.config();
    // TEMP0 single-ended (control 0x84) twice - the first conversion settles the input - then 0x80
    // to power the converter down again, as the touch read does.
    uint8_t d[9] = {0x84, 0, 0, 0x84, 0, 0, 0x80, 0, 0};
    lgfx::spi::beginTransaction(c.spi_host, c.freq, 0);
    lgfx::gpio_lo(c.pin_cs);
    lgfx::spi::readBytes(c.spi_host, d, sizeof(d));
    lgfx::gpio_hi(c.pin_cs);
    lgfx::spi::endTransaction(c.spi_host);
    const uint16_t v = static_cast<uint16_t>(((d[4] << 8) | d[5]) >> 3);
    if (raw) *raw = v;
    return v > 64 && v < 4032;
}

void lastTouch(int16_t& x, int16_t& y) {
    x = g_touchX;
    y = g_touchY;
}

bool touchCalibrated() { return g_calibrated; }

void calibrateTouch() {
    if (g_dev == nullptr || !hal::has(hal::CapTouch)) return;
    Device& d = *g_dev;
    d.fillScreen(theme::kBackground);
    d.setTextColor(theme::kText);
    d.setTextDatum(lgfx::textdatum_t::middle_center);
    d.setFont(theme::kFontBold);
    d.drawString("Touch calibration", d.width() / 2, d.height() / 2 - 24);
    d.setFont(theme::kFontSmall);
    d.setTextColor(theme::kTextDim);
    d.drawString("Touch the tip of each arrow", d.width() / 2, d.height() / 2 + 4);
    d.drawString("with the stylus", d.width() / 2, d.height() / 2 + 22);

    uint16_t cal[8];
    d.calibrateTouch(cal, theme::kAccent, theme::kBackground, 16);
    d.setTouchCalibrate(cal);
    g_calibrated = true;

    Preferences p;
    p.begin(kPrefs, false);
    p.putBytes("tcal", cal, sizeof(cal));
    p.end();
    MLOGI("display", "touch calibrated and saved");
}

void setBrightness(uint8_t percent) {
    if (percent > 100) percent = 100;
    g_brightness = percent;
    if (g_dev) g_dev->setBrightness(pwmLevel(percent));
    Preferences p;
    p.begin(kPrefs, false);
    p.putUChar("bright", percent);
    p.end();
}

uint8_t brightness() { return g_brightness; }

void setBacklight(bool on) {
    // Turn the backlight on or off without saving: for deep sleep, so the saved brightness is kept and
    // the screen comes back as it was on wake.
    if (g_dev) g_dev->setBrightness(on ? pwmLevel(g_brightness) : 0);
}

uint32_t clock() { return g_clock != 0 ? g_clock : savedClock(); }

uint32_t setClock(uint32_t hz) {
    const uint32_t profile = hal::board().display.writeHz;
    if (hz != 0 && hz < kMinClock) hz = kMinClock;
    if (hz > kMaxClock) hz = kMaxClock;
    Preferences p;
    p.begin(kPrefs, false);
    if (hz == 0 || hz == profile) {
        p.remove("lcdhz");
        hz = profile;
    } else {
        p.putUInt("lcdhz", hz);
    }
    p.end();
    return hz;
}

bool readPanelStatus(uint32_t& status) {
    if (g_dev == nullptr) return false;
    // 32 bits after one dummy clock (dummy_read_bits); the first byte comes in the low bits.
    const uint32_t raw = g_dev->panel.readCommand(0x09, 0, 4);
    status = ((raw & 0xFF) << 24) | ((raw & 0xFF00) << 8) | ((raw >> 8) & 0xFF00) | (raw >> 24);
    return true;
}

namespace {

struct ProbePins {
    int sck, mosi, miso, cs, dc, rst;
};

void probeOut(const ProbePins& p, uint8_t b) {
    for (int i = 7; i >= 0; --i) {
        digitalWrite(p.mosi, (b >> i) & 1);
        delayMicroseconds(2);
        digitalWrite(p.sck, HIGH);
        delayMicroseconds(2);
        digitalWrite(p.sck, LOW);
    }
}

void probeCommand(const ProbePins& p, uint8_t cmd) {
    digitalWrite(p.dc, LOW);
    digitalWrite(p.cs, LOW);
    probeOut(p, cmd);
    digitalWrite(p.cs, HIGH);
    digitalWrite(p.dc, HIGH);
}

// Sends a read command and clocks in 16 bits: the answer, with or without a dummy bit first.
uint16_t probeRead(const ProbePins& p, uint8_t cmd) {
    digitalWrite(p.dc, LOW);
    digitalWrite(p.cs, LOW);
    probeOut(p, cmd);
    digitalWrite(p.dc, HIGH);
    uint16_t w = 0;
    for (int i = 0; i < 16; ++i) {
        digitalWrite(p.sck, HIGH);
        delayMicroseconds(2);
        w = static_cast<uint16_t>((w << 1) | (digitalRead(p.miso) ? 1 : 0));
        digitalWrite(p.sck, LOW);
        delayMicroseconds(2);
    }
    digitalWrite(p.cs, HIGH);
    return w;
}

}  // namespace

void probeWiring(Output& out) {
    if (g_dev == nullptr) {
        out.println("no display");
        return;
    }
    const hal::BoardDef& b = hal::board();
    const hal::DisplayDef& d = b.display;
    g_dev->releaseBus();
    if (b.touch.cs != hal::kNoPin) {
        pinMode(b.touch.cs, OUTPUT);
        digitalWrite(b.touch.cs, HIGH);  // keep the touch controller off the MISO line
    }
    const int ctl[3] = {d.cs, d.dc, d.rst};
    static const int kOrders[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    int hits = 0;
    for (int swap = 0; swap < 2; ++swap) {
        for (const auto& o : kOrders) {
            ProbePins p{swap ? d.bus.mosi : d.bus.sck, swap ? d.bus.sck : d.bus.mosi, d.bus.miso,
                        ctl[o[0]], ctl[o[1]], ctl[o[2]]};
            for (int pin : {p.sck, p.mosi, p.cs, p.dc, p.rst}) pinMode(pin, OUTPUT);
            pinMode(p.miso, INPUT_PULLUP);
            digitalWrite(p.sck, LOW);
            digitalWrite(p.cs, HIGH);
            digitalWrite(p.dc, HIGH);
            digitalWrite(p.rst, HIGH);
            delay(5);
            digitalWrite(p.rst, LOW);
            delay(20);
            digitalWrite(p.rst, HIGH);
            delay(150);
            const uint16_t afterReset = probeRead(p, 0x0A);
            probeCommand(p, 0x11);  // sleep out
            delay(150);
            probeCommand(p, 0x29);  // display on
            delay(20);
            const uint16_t afterInit = probeRead(p, 0x0A);
            // Power mode after "sleep out" and "display on": 9Ch. Accept it with or without the dummy bit.
            const bool ok = (afterInit >> 8) == 0x9C || ((afterInit >> 7) & 0xFF) == 0x9C;
            if (ok) ++hits;
            out.printf("  SCK %2d MOSI %2d  CS %2d DC %2d RESET %2d   0Ah %04X -> %04X%s\r\n", p.sck, p.mosi, p.cs,
                       p.dc, p.rst, afterReset, afterInit, ok ? "   <-- the panel answers" : "");
        }
    }
    out.println(hits ? "The marked line is how the panel is wired." :
                       "No order works: a wire does not conduct, or the panel is faulty.");
    out.println("Restart (reboot) to use the display again.");
}

void testPattern() {
    if (g_dev == nullptr) return;
    Device& d = *g_dev;
    struct Swatch {
        uint32_t rgb;
        const char* name;
    };
    static const Swatch kSwatches[] = {
        {0xFF0000, "RED"}, {0x00FF00, "GREEN"}, {0x0000FF, "BLUE"}, {0xFFFFFF, "WHITE"}, {0x000000, "BLACK"},
    };
    d.setFont(theme::kFontBold);
    d.setTextDatum(lgfx::textdatum_t::middle_center);
    for (const Swatch& s : kSwatches) {
        d.fillScreen(lgfx::color888(s.rgb >> 16, (s.rgb >> 8) & 0xFF, s.rgb & 0xFF));
        d.setTextColor(s.rgb == 0xFFFFFF || s.rgb == 0x00FF00 ? TFT_BLACK : TFT_WHITE);
        d.drawString(s.name, d.width() / 2, d.height() / 2);
        delay(500);
    }
    // Three labelled bars: each word must be on its own colour.
    const int16_t barH = d.height() / 4;
    for (int i = 0; i < 3; ++i) {
        const Swatch& s = kSwatches[i];
        d.fillRect(0, i * barH, d.width(), barH, lgfx::color888(s.rgb >> 16, (s.rgb >> 8) & 0xFF, s.rgb & 0xFF));
        d.setTextColor(i == 1 ? TFT_BLACK : TFT_WHITE);
        d.drawString(s.name, d.width() / 2, i * barH + barH / 2);
    }
    d.fillRect(0, 3 * barH, d.width(), d.height() - 3 * barH, TFT_BLACK);
    char label[24];
    snprintf(label, sizeof(label), "SPI %.1f MHz", clock() / 1e6);
    d.setTextColor(TFT_WHITE);
    d.drawString(label, d.width() / 2, 3 * barH + barH / 2 - 10);
    d.setFont(theme::kFontSmall);
    d.setTextColor(theme::kTextDim);
    d.drawString("Touch to close", d.width() / 2, 3 * barH + barH / 2 + 14);
    // Kept until a touch, or for 15 seconds.
    const uint32_t start = millis();
    int16_t x, y;
    while (millis() - start < 15000) {
        if (hal::has(hal::CapTouch) && d.getTouch(&x, &y) > 0) {
            while (d.getTouch(&x, &y) > 0) delay(10);
            break;
        }
        delay(20);
    }
}

void screenshot(Output& out) {
    if (g_frame == nullptr) {
        out.println("error: no frame buffer on this board, no screenshot");
        return;
    }
    const int16_t w = g_frame->width();
    const int16_t h = g_frame->height();
    out.printf("MANTIS-SCREENSHOT %d %d RGB565\r\n", w, h);
    static uint8_t row[2 * 480];
    static char line[(2 * 480 + 2) / 3 * 4 + 1];
    for (int16_t y = 0; y < h; ++y) {
        for (int16_t x = 0; x < w; ++x) {
            const uint16_t c = g_frame->readPixel(x, y);
            row[2 * x] = static_cast<uint8_t>(c >> 8);
            row[2 * x + 1] = static_cast<uint8_t>(c & 0xFF);
        }
        base64(row, static_cast<size_t>(2 * w), line);
        out.write(line);
        out.write("\r\n");
    }
    out.println("MANTIS-SCREENSHOT-END");
}

}  // namespace mantis::ui::display

#endif  // MANTIS_HAS_DISPLAY
