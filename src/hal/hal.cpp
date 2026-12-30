// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "hal.h"

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_mac.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <esp_timer.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>

// The console on the chip's own USB (USB Serial/JTAG, the S3): see usbLeave below.
#include <soc/soc_caps.h>
#if defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE == 1 && defined(ARDUINO_USB_CDC_ON_BOOT) && \
    ARDUINO_USB_CDC_ON_BOOT == 1 && SOC_USB_SERIAL_JTAG_SUPPORTED
#include <esp_rom_sys.h>
#include <soc/usb_serial_jtag_struct.h>
#define MANTIS_USB_CONSOLE 1
#endif

#include "drivers/i2c.h"
#include "drivers/rtc.h"

// ---- the board of this build, chosen by the PlatformIO environment ----------------------------
#if defined(MANTIS_BOARD_ESP32S3_NANO)
#include "boards/esp32s3_nano.h"
static constexpr const mantis::hal::BoardDef& kBoard = mantis::hal::boards::kEsp32s3Nano;
#elif defined(MANTIS_BOARD_ESP32C5)
#include "boards/esp32c5.h"
static constexpr const mantis::hal::BoardDef& kBoard = mantis::hal::boards::kEsp32c5;
#else
#error "No board selected: build one of the environments in boards/*.ini (pio run -e <board>)"
#endif

#if CONFIG_IDF_TARGET_ESP32S3
static constexpr mantis::hal::Chip kTargetChip = mantis::hal::Chip::Esp32S3;
#elif CONFIG_IDF_TARGET_ESP32C5
static constexpr mantis::hal::Chip kTargetChip = mantis::hal::Chip::Esp32C5;
#else
#error "This chip is not supported by Mantis"
#endif

static_assert(kBoard.chip == kTargetChip,
              "The board profile is for a different chip than the PlatformIO environment");

namespace mantis::hal {

namespace {

uint32_t g_caps = 0;

const char* resetReasonText(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON:   return "power on";
        case ESP_RST_EXT:       return "external pin";
        case ESP_RST_SW:        return "software restart";
        case ESP_RST_PANIC:     return "crash (panic)";
        case ESP_RST_INT_WDT:   return "interrupt watchdog";
        case ESP_RST_TASK_WDT:  return "task watchdog";
        case ESP_RST_WDT:       return "other watchdog";
        case ESP_RST_DEEPSLEEP: return "wake from deep sleep";
        case ESP_RST_BROWNOUT:  return "brownout (low supply voltage)";
        case ESP_RST_SDIO:      return "SDIO";
        case ESP_RST_USB:       return "USB";
        case ESP_RST_JTAG:      return "JTAG";
        default:                return "unknown";
    }
}

}  // namespace

#if defined(MANTIS_USB_CONSOLE)
namespace {
// Before a software restart the console's USB leaves the bus for a moment (D+ without its pull-up), as it
// does at the reset button: the PC sees the board go and come back, and opens a new session once the new
// start connects it again (the Arduino core's HWCDC::begin turns the pull-up back on). Without it the PC
// kept its session across the restart while the board started its USB afresh, and the port sometimes
// stopped answering until the reset button was pressed: seen when the update restarted the S3 with the
// port open. A shutdown handler: it runs on every esp_restart (the update and its rollback, Restart, the
// console's restart), not on a crash.
void usbLeave() {
    USB_SERIAL_JTAG.conf0.pad_pull_override = 1;
    USB_SERIAL_JTAG.conf0.dp_pullup = 0;
    esp_rom_delay_us(100000);  // long enough for the PC's hub to see the board gone
}
}  // namespace
#endif

void begin() {
#if defined(MANTIS_USB_CONSOLE)
    esp_register_shutdown_handler(usbLeave);
#endif
    g_caps = kBoard.caps;
    if (psramFound()) g_caps |= CapPsram;

    if (kBoard.led.pin != kNoPin) {
        pinMode(kBoard.led.pin, OUTPUT);
        setLed(false);
        g_caps |= CapStatusLed;
    }
#if defined(MANTIS_BOARD_ESP32C5)
    // Battery device: turn the onboard WS2812 RGB LED (GPIO 27 on the Waveshare C5-WiFi6-KIT) off at
    // boot so it does not sit lit and drain the pack. The power/charge LEDs are hardware (not here).
    rgbLedWrite(27, 0, 0, 0);
#endif
    const ButtonPins& b = kBoard.buttons;
    if (b.up != kNoPin && b.down != kNoPin && b.ok != kNoPin) {
        const uint8_t mode = b.activeLow ? INPUT_PULLUP : INPUT_PULLDOWN;
        pinMode(b.up, mode);
        pinMode(b.down, mode);
        pinMode(b.ok, mode);
        if (b.back != kNoPin) pinMode(b.back, mode);
        if (b.right != kNoPin) pinMode(b.right, mode);
        g_caps |= CapButtons;
    }
    if (kBoard.battery.adc != kNoPin) {
        analogReadMilliVolts(kBoard.battery.adc);  // makes it an analog input first
        analogSetPinAttenuation(kBoard.battery.adc, ADC_11db);  // range up to about 3.1 V
        g_caps |= CapBattery;
    }
#if MANTIS_HAS_DISPLAY
    // The display code is built only for the environments that have a display.
    if (kBoard.display.panel != Panel::None) g_caps |= CapDisplay;
    if (kBoard.display.panel != Panel::None && kBoard.touch.controller != TouchController::None) {
        g_caps |= CapTouch;
    }
#endif
    if (kBoard.sd.cs != kNoPin) g_caps |= CapSdCard;
    if (kBoard.ethernet.phy != EthPhy::None && kBoard.ethernet.cs != kNoPin) g_caps |= CapEthernet;
    if (kBoard.gps.rx != kNoPin) g_caps |= CapGps;
    if (kBoard.ir.rx != kNoPin) g_caps |= CapInfrared;  // no probe for IR: on when the profile has it
    if (kBoard.nrf24.csn != kNoPin) g_caps |= CapNrf24;
    if (kBoard.cc1101.csn != kNoPin) g_caps |= CapSubghz;  // no probe here: the tool re-probes on the bus
    if (kBoard.lora.nss != kNoPin) g_caps |= CapLora;      // no probe here: the tool re-probes on the bus
    if (kBoard.link.tx != kNoPin) g_caps |= CapLink;
    if (i2c::begin()) {
        g_caps |= CapI2c;
        if (rtc::begin()) g_caps |= CapRtc;  // found at run time, like the PSRAM
        // Hard-reset the PN532 (if its RSTPDN is wired) before probing: emulation can leave the chip
        // stuck in target mode, and it has no reset of its own over I2C, so without this a stuck reader
        // would not answer and CapNfc would stay off until a power-cycle.
        if (kBoard.nfc.rst != kNoPin) {
            pinMode(kBoard.nfc.rst, OUTPUT);
            digitalWrite(kBoard.nfc.rst, LOW);
            delay(20);
            digitalWrite(kBoard.nfc.rst, HIGH);
            delay(20);
        }
        if (i2c::present(0x24)) g_caps |= CapNfc;  // PN532 NFC reader on the shared I2C bus
    }
}

const BoardDef& board() { return kBoard; }

void busPads(const SpiBus& bus, int8_t cs) {
    const uint8_t drive = kBoard.busPads.drive;
    if (drive == 0) return;
    const gpio_drive_cap_t cap = static_cast<gpio_drive_cap_t>(drive - 1);
    for (const int8_t pin : {bus.sck, bus.mosi, cs}) {
        if (pin >= 0) gpio_set_drive_capability(static_cast<gpio_num_t>(pin), cap);
    }
}

uint32_t caps() { return g_caps; }

uint8_t readButtons() {
    if ((g_caps & CapButtons) == 0) return 0;
    const ButtonPins& b = kBoard.buttons;
    const int level = b.activeLow ? LOW : HIGH;  // the pin reads this while the button is held
    uint8_t mask = 0;
    if (b.up != kNoPin && digitalRead(b.up) == level) mask |= BtnUp;
    if (b.down != kNoPin && digitalRead(b.down) == level) mask |= BtnDown;
    if (b.ok != kNoPin && digitalRead(b.ok) == level) mask |= BtnOk;
    if (b.back != kNoPin && digitalRead(b.back) == level) mask |= BtnBack;
    if (b.right != kNoPin && digitalRead(b.right) == level) mask |= BtnRight;
    return mask;
}

bool isReserved(int pin) {
    for (uint8_t i = 0; i < kBoard.reservedCount; ++i) {
        if (kBoard.reserved[i] == pin) return true;
    }
    return false;
}

const char* chipName(Chip chip) {
    switch (chip) {
        case Chip::Esp32S3: return "ESP32-S3";
        case Chip::Esp32C5: return "ESP32-C5";
    }
    return "?";
}

void capsToText(uint32_t mask, char* buf, unsigned size) {
    static const struct {
        uint32_t bit;
        const char* name;
    } kNames[] = {
        {CapWifi24, "Wi-Fi 2.4 GHz"}, {CapWifi5, "Wi-Fi 5 GHz"},   {CapBle, "Bluetooth LE"},
        {CapPsram, "PSRAM"},          {CapUsbNative, "native USB"}, {CapExtAntenna, "antenna connector"},
        {CapDisplay, "display"},      {CapTouch, "touch"},          {CapSdCard, "SD card"},
        {CapButtons, "buttons"},      {CapBattery, "battery"},      {CapRtc, "RTC"},
        {CapNrf24, "nRF24L01+"},      {CapStatusLed, "status LED"}, {CapI2c, "I2C bus"},
        {CapEthernet, "Ethernet"},    {CapGps, "GPS"},            {CapLink, "board link"},
        {CapNfc, "NFC"},             {CapInfrared, "infrared"},   {CapSubghz, "sub-GHz"},
        {CapLora, "LoRa"},
    };
    if (size == 0) return;
    buf[0] = '\0';
    unsigned used = 0;
    for (const auto& n : kNames) {
        if ((mask & n.bit) == 0) continue;
        const int w = snprintf(buf + used, size - used, "%s%s", used ? ", " : "", n.name);
        if (w < 0 || used + static_cast<unsigned>(w) >= size) break;
        used += static_cast<unsigned>(w);
    }
    if (used == 0) snprintf(buf, size, "none");
}

SystemInfo systemInfo() {
    SystemInfo s {};
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    s.model = ESP.getChipModel();
    s.revision = chip.revision;
    s.cores = chip.cores;
    s.cpuMhz = getCpuFrequencyMhz();
    s.flashBytes = ESP.getFlashChipSize();
    s.psramBytes = ESP.getPsramSize();
    s.psramFreeBytes = ESP.getFreePsram();
    s.heapFreeBytes = ESP.getFreeHeap();
    s.heapMinFreeBytes = ESP.getMinFreeHeap();
    esp_read_mac(s.mac, ESP_MAC_WIFI_STA);
    s.resetReason = resetReasonText(esp_reset_reason());
    s.idfVersion = esp_get_idf_version();
    s.uptimeMs = static_cast<uint64_t>(esp_timer_get_time() / 1000);
    return s;
}

void setLed(bool on) {
    if (kBoard.led.pin == kNoPin) return;
    digitalWrite(kBoard.led.pin, (on != kBoard.led.activeLow) ? HIGH : LOW);
}

// The console's output goes out before the restart: a restart in the middle of a transfer to the PC (the
// update restarted the S3 that way, with the PC asking for its state) left the S3's USB port unanswering on
// the PC until the reset button was pressed. Then usbLeave (above) takes the USB off the bus for a moment.
void restart() {
    Serial.flush();
    delay(100);
    esp_restart();
    for (;;) {}
}

}  // namespace mantis::hal
