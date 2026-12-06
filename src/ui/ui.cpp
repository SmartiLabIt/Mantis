// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/ui.h"

#include <Arduino.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/clock.h"
#include "core/log.h"
#include "drivers/battery.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_version.h"
#include "ui/assets/font_heading.h"
#include "ui/assets/logo.h"
#include "ui/assets/wordmarks.h"
#include "ui/display.h"
#include "ui/draw.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

enum class Mode : uint8_t { Off, Splash, Menu, Screen };

constexpr uint32_t kSplashMs = 2500;
constexpr uint32_t kStatusRefreshMs = 1000;
constexpr uint32_t kUpdateMs = 100;
constexpr uint32_t kTouchPollMs = 15;
constexpr uint32_t kReleaseMs = 100;    // a resistive screen pressed lightly drops out for a moment:
                                        // the stylus is up only after this long without contact
constexpr int16_t kTapSlop = 24;        // a finger moving less than this is a tap
constexpr int16_t kBackZoneWidth = 120; // left part of the status bar: back
constexpr int kMaxItems = 16;
constexpr uint32_t kBar24 = 0x141414;   // theme::kBar in 24 bits

Mode g_mode = Mode::Off;
uint32_t g_splashUntil = 0;
Screen* g_items[kMaxItems];
int g_itemCount = 0;
int g_selected = 0;
int g_menuPage = 0;
Screen* g_screen = nullptr;
bool g_dirty = true;
uint32_t g_lastStatus = 0;
uint32_t g_lastUpdate = 0;
uint32_t g_lastTouchPoll = 0;
bool g_touchDown = false;
uint32_t g_lastContact = 0;
int16_t g_downX = 0, g_downY = 0, g_lastX = 0, g_lastY = 0;

Rect contentArea() {
    return {0, theme::kStatusBarHeight, display::width(),
            static_cast<int16_t>(display::height() - theme::kStatusBarHeight)};
}

Rect itemRect(int index) {
    return {4, static_cast<int16_t>(theme::kStatusBarHeight + 25 + index * theme::kMenuItemHeight),
            static_cast<int16_t>(display::width() - 8), static_cast<int16_t>(theme::kMenuItemHeight - 4)};
}

int itemsPerPage() {
    const int16_t room = display::height() - theme::kStatusBarHeight - 25 - theme::kFooterHeight;
    const int fit = room / theme::kMenuItemHeight;
    return fit > 0 ? fit : 1;
}

int menuPages() { return g_itemCount == 0 ? 1 : (g_itemCount + itemsPerPage() - 1) / itemsPerPage(); }

int pageFirst() { return g_menuPage * itemsPerPage(); }

// Items on the current page of the menu.
int visibleItems() {
    const int left = g_itemCount - pageFirst();
    return left < itemsPerPage() ? left : itemsPerPage();
}

void buildMenu() {
    g_itemCount = 0;
    for (int i = 0; i < screens::count() && g_itemCount < kMaxItems; ++i) {
        Screen* s = screens::at(i);
        if (hal::has(s->requiredCaps())) g_items[g_itemCount++] = s;
    }
    for (int i = 1; i < g_itemCount; ++i) {  // by order(), stable
        Screen* s = g_items[i];
        int j = i - 1;
        while (j >= 0 && g_items[j]->order() > s->order()) {
            g_items[j + 1] = g_items[j];
            --j;
        }
        g_items[j + 1] = s;
    }
}

// ---- drawing ----------------------------------------------------------------------------------

void drawSplash(Gfx& g) {
    const int16_t cx = g.width() / 2;
    g.fillScreen(theme::kBackground);
    draw::alphaMapCentered(g, cx, 34, assets::kWordMantisWidth, assets::kWordMantisHeight,
                           assets::kWordMantis, theme::kAccent24, theme::kBackground24);
    draw::alphaMapCentered(g, cx, 84, assets::kLogoLargeWidth, assets::kLogoLargeHeight,
                           assets::kLogoLarge, theme::kAccent24, theme::kBackground24);
    draw::alphaMapCentered(g, cx, 218, assets::kWordBySmartiLabWidth, assets::kWordBySmartiLabHeight,
                           assets::kWordBySmartiLab, 0xC8C8C8, theme::kBackground24);
    char version[24];
    snprintf(version, sizeof(version), "v%s", MANTIS_VERSION);
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextFaint);
    g.setTextDatum(lgfx::textdatum_t::bottom_center);
    g.drawString(version, cx, g.height() - 8);
}

void drawStatusBar(Gfx& g) {
    const int16_t w = g.width();
    const int16_t barH = theme::kStatusBarHeight - 1;
    g.fillRect(0, 0, w, barH, theme::kBar);
    g.drawFastHLine(0, barH, w, theme::kAccent);

    // Right side, from the edge: battery icon and level, SD card, clock.
    const int16_t bx = w - 28;
    const battery::Reading bat = battery::read();
    uint16_t batColour = theme::kAccent;
    if (bat.present && bat.percent < 30) batColour = theme::kWarning;
    if (bat.present && bat.percent < 15) batColour = theme::kError;
    g.drawRect(bx, 5, 22, 12, theme::kText);
    g.fillRect(bx + 22, 8, 2, 6, theme::kText);
    if (bat.present) {
        const int16_t fill = static_cast<int16_t>((18 * bat.percent + 50) / 100);
        if (fill > 0) g.fillRect(bx + 2, 7, fill, 8, batColour);
    }
    char text[8];
    if (bat.present) {
        snprintf(text, sizeof(text), "%d%%", bat.percent);
    } else {
        snprintf(text, sizeof(text), "--");
    }
    g.setFont(theme::kFontSmall);
    g.setTextDatum(lgfx::textdatum_t::middle_right);
    g.setTextColor(bat.present ? theme::kText : theme::kTextDim);
    g.drawString(text, bx - 4, 11);
    int16_t leftOfIcons = static_cast<int16_t>(bx - 8 - g.textWidth(text));
    if (sdcard::mounted()) {
        const int16_t sx = leftOfIcons - 20;
        g.drawRoundRect(sx, 5, 19, 12, 2, theme::kText);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.setTextColor(theme::kText);
        g.drawString("SD", sx + 10, 11);
        leftOfIcons = sx - 6;
    }
    struct tm now;
    if (clock::local(now)) {
        snprintf(text, sizeof(text), "%02d:%02d", now.tm_hour, now.tm_min);
        g.setTextDatum(lgfx::textdatum_t::middle_right);
        g.setTextColor(theme::kText);
        g.drawString(text, leftOfIcons, 11);
        leftOfIcons = static_cast<int16_t>(leftOfIcons - g.textWidth(text) - 6);
    }

    // Left side: logo and name in the menu, back arrow and title in a screen.
    if (g_mode == Mode::Screen && g_screen != nullptr) {
        g.fillTriangle(5, 11, 12, 4, 12, 18, theme::kAccent);
        g.setFont(&assets::kHeadingFont);
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        draw::fitted(g, g_screen->shortTitle(), 19, 11, static_cast<int16_t>(leftOfIcons - 22));
    } else {
        draw::alphaMap(g, 4, 3, assets::kLogoSmallWidth, assets::kLogoSmallHeight, assets::kLogoSmall,
                       theme::kAccent24, kBar24);
        draw::alphaMap(g, 25, 6, assets::kWordMantisSmallWidth, assets::kWordMantisSmallHeight,
                       assets::kWordMantisSmall, 0xFFFFFF, kBar24);
    }
}

void drawMenu(Gfx& g) {
    const int16_t w = g.width();
    g.setFont(&assets::kHeadingFont);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.drawString("TOOLS", 10, theme::kStatusBarHeight + 6);

    const int n = visibleItems();
    for (int i = 0; i < n; ++i) {
        const int index = pageFirst() + i;
        const Rect r = itemRect(i);
        const bool selected = (index == g_selected);
        const Screen* s = g_items[index];
        if (selected) g.fillRect(r.x, r.y, r.w, r.h, theme::kAccent);
        const uint16_t fg = selected ? theme::kOnAccent : theme::kText;
        const bool hasSub = s->subtitle()[0] != '\0';
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(fg);
        g.drawString(s->title(), r.x + 10, r.y + (hasSub ? 4 : 12));
        if (hasSub) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(selected ? theme::kOnAccentDim : theme::kTextDim);
            g.drawString(s->subtitle(), r.x + 10, r.y + 22);
        }
        const int16_t cx = r.x + r.w - 16;
        const int16_t cy = r.y + r.h / 2;
        g.fillTriangle(cx, cy - 5, cx + 6, cy, cx, cy + 5, fg);
        if (!selected && index + 1 != g_selected) {
            g.drawFastHLine(r.x + 6, r.y + r.h + 2, r.w - 12, theme::kSeparator);
        }
    }
    if (g_itemCount == 0) {
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("No tools for this board yet", 10, theme::kStatusBarHeight + 30);
    }

    const int16_t fy = g.height() - theme::kFooterHeight;
    const int16_t cy = fy + theme::kFooterHeight / 2 + 1;
    g.drawFastHLine(0, fy, w, theme::kSeparator);
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    if (menuPages() > 1) {
        // Pages: tap the left half of the footer for the previous one, the right half for the next.
        const uint16_t prev = g_menuPage > 0 ? theme::kAccent : theme::kSeparator;
        const uint16_t next = g_menuPage + 1 < menuPages() ? theme::kAccent : theme::kSeparator;
        g.fillTriangle(14, cy, 24, cy - 6, 24, cy + 6, prev);
        g.fillTriangle(w - 14, cy, w - 24, cy - 6, w - 24, cy + 6, next);
        char text[40];
        snprintf(text, sizeof(text), "Page %d of %d", g_menuPage + 1, menuPages());
        g.drawString(text, w / 2, cy);
    } else {
        g.drawString(hal::has(hal::CapButtons) ? "UP / DOWN move    OK open" : "Tap an item to open", w / 2, cy);
    }
}

// A tap in the footer of the menu: previous or next page. False if the menu has one page.
bool menuFooterTap(int16_t x, int16_t y) {
    if (menuPages() <= 1 || y < display::height() - theme::kFooterHeight - 6) return false;
    if (x < display::width() / 2) {
        if (g_menuPage > 0) --g_menuPage;
    } else if (g_menuPage + 1 < menuPages()) {
        ++g_menuPage;
    }
    g_dirty = true;
    return true;
}

void render() {
    Gfx& g = display::canvas();
    switch (g_mode) {
        case Mode::Off:
            return;
        case Mode::Splash:
            drawSplash(g);
            break;
        case Mode::Menu:
            g.fillScreen(theme::kBackground);
            drawStatusBar(g);
            drawMenu(g);
            break;
        case Mode::Screen:
            g.fillScreen(theme::kBackground);
            drawStatusBar(g);
            g_screen->draw(g, contentArea());
            break;
    }
    display::present();
}

// ---- navigation -------------------------------------------------------------------------------

void showMenu() {
    if (g_mode == Mode::Screen && g_screen != nullptr) g_screen->leave();
    g_mode = Mode::Menu;
    g_screen = nullptr;
    g_dirty = true;
}

void open(int index) {
    if (index < 0 || index >= g_itemCount) return;
    g_selected = index;
    g_screen = g_items[index];
    g_mode = Mode::Screen;
    MLOGD("ui", "open %s", g_screen->title());
    g_screen->enter();
    if (g_screen->finished()) {
        showMenu();
        return;
    }
    g_lastUpdate = millis();
    g_dirty = true;
}

// Index in g_items of the menu item under x, y, or -1.
int itemAt(int16_t x, int16_t y) {
    for (int i = 0; i < visibleItems(); ++i) {
        if (itemRect(i).contains(x, y)) return pageFirst() + i;
    }
    return -1;
}

void onPress(int16_t x, int16_t y) {
    if (g_mode != Mode::Menu) return;
    const int i = itemAt(x, y);
    if (i >= 0 && i != g_selected) {
        g_selected = i;
        g_dirty = true;
    }
}

void onTap(int16_t x, int16_t y) {
    MLOGD("ui", "tap %d,%d", x, y);
    switch (g_mode) {
        case Mode::Off:
            break;
        case Mode::Splash:
            showMenu();
            break;
        case Mode::Menu:
            if (!menuFooterTap(x, y)) open(itemAt(x, y));
            break;
        case Mode::Screen: {
            if (y < theme::kStatusBarHeight && x < kBackZoneWidth) {
                showMenu();
                break;
            }
            const Rect area = contentArea();
            if (area.contains(x, y) && g_screen->tap(x, y, area)) g_dirty = true;
            break;
        }
    }
}

void pollTouch(uint32_t now) {
    int16_t x, y;
    const bool down = display::touched(x, y);
    if (down) {
        g_lastContact = now;
        if (!g_touchDown) {
            g_touchDown = true;
            g_downX = x;
            g_downY = y;
            onPress(x, y);
        }
        g_lastX = x;
        g_lastY = y;
    } else if (g_touchDown && now - g_lastContact >= kReleaseMs) {
        g_touchDown = false;
        if (abs(g_lastX - g_downX) <= kTapSlop && abs(g_lastY - g_downY) <= kTapSlop) onTap(g_downX, g_downY);
    }
}

// ---- console commands -------------------------------------------------------------------------

void cmdScreenshot(int, const char* const[], Output& out, void*) {
    render();  // what is on the screen right now
    display::screenshot(out);
}

void cmdTap(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 3) {
        out.println("usage: tap <x> <y>   (0,0 = top left)");
        return;
    }
    onTap(static_cast<int16_t>(atoi(argv[1])), static_cast<int16_t>(atoi(argv[2])));
    loop();
    out.printf("tapped %s,%s\r\n", argv[1], argv[2]);
}

void cmdSplash(int, const char* const[], Output& out, void*) {
    g_mode = Mode::Splash;
    g_splashUntil = millis() + 2 * kSplashMs;
    g_dirty = true;
    out.println("splash screen for 5 seconds (tap to skip)");
}

void cmdBright(int argc, const char* const argv[], Output& out, void*) {
    if (argc > 1) display::setBrightness(static_cast<uint8_t>(atoi(argv[1])));
    out.printf("brightness %u%%\r\n", display::brightness());
}

void cmdTouchcal(int, const char* const[], Output& out, void*) {
    if (!hal::has(hal::CapTouch)) {
        out.println("this board has no touch screen");
        return;
    }
    out.println("touch the tip of each arrow on the screen...");
    display::calibrateTouch();
    g_dirty = true;
    out.println("calibrated and saved");
}

void printLcdStatus(Output& out) {
    const hal::BoardDef& b = hal::board();
    const hal::DisplayDef& d = b.display;
    out.printf("  Panel      %s %d x %d, SPI %.1f MHz (profile %.1f MHz)\r\n",
               d.panel == hal::Panel::Ili9341 ? "ILI9341" : "?", d.width, d.height,
               display::clock() / 1e6, d.writeHz / 1e6);
    out.printf("  Pins       SCK %d, MOSI %d, MISO %d, CS %d, DC %d, RESET %d, backlight %d\r\n",
               d.bus.sck, d.bus.mosi, d.bus.miso, d.cs, d.dc, d.rst, d.backlight);
    out.printf("  Backlight  %u%%\r\n", display::brightness());
    if (hal::has(hal::CapTouch)) {
        int16_t x, y;
        display::lastTouch(x, y);
        out.printf("  Touch      XPT2046, CS %d, IRQ %d, %s, %u touches since start", b.touch.cs, b.touch.irq,
                   display::touchCalibrated() ? "calibrated" : "not calibrated",
                   static_cast<unsigned>(display::touchCount()));
        if (display::touchCount() > 0) out.printf(", last at %d,%d", x, y);
        out.println("");
    }
}

void cmdLcd(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printLcdStatus(out);
        return;
    }
    if (equalsIgnoreCase(argv[1], "test")) {
        out.println("colours on the panel: RED, GREEN, BLUE, WHITE, BLACK, then three labelled bars");
        out.println("each word must be on its own colour; touch the screen to close (or wait 15 s)");
        display::testPattern();
        g_dirty = true;
        out.println("done");
        return;
    }
    if (equalsIgnoreCase(argv[1], "id")) {
        uint32_t s = 0;
        if (!display::readPanelStatus(s)) {
            out.println("no display");
            return;
        }
        out.printf("  Status     %08lX\r\n", static_cast<unsigned long>(s));
        if (s == 0 || s == 0xFFFFFFFF) {
            out.println("  No answer: SDO (MISO) of the panel not wired, or the panel does not get the commands.");
            return;
        }
        const uint32_t format = (s >> 20) & 7;
        out.printf("  Booster    %s\r\n", (s & (1UL << 31)) ? "on" : "off");
        out.printf("  Sleep      %s\r\n", (s & (1UL << 17)) ? "out (awake)" : "in");
        out.printf("  Display    %s\r\n", (s & (1UL << 10)) ? "on" : "off");
        out.printf("  Colours    %s\r\n", format == 5 ? "16-bit" : format == 6 ? "18-bit" : "other");
        return;
    }
    if (equalsIgnoreCase(argv[1], "probe")) {
        out.println("trying every order of CS, DC, RESET (and SCK/MOSI swapped), about 5 seconds...");
        g_mode = Mode::Off;  // the display is stopped until the next start
        display::probeWiring(out);
        return;
    }
    if (equalsIgnoreCase(argv[1], "clock") && argc >= 3) {
        const double mhz = atof(argv[2]);
        const uint32_t hz = display::setClock(mhz > 0 ? static_cast<uint32_t>(mhz * 1e6) : 0);
        out.printf("SPI clock of the panel saved: %.1f MHz. Restart (reboot) to use it.\r\n", hz / 1e6);
        return;
    }
    out.println("usage: lcd [test | id | probe | clock <MHz>]   (clock 0: back to the board profile)");
}

}  // namespace

bool begin() {
    if (!display::begin()) return false;
    buildMenu();
    g_mode = Mode::Splash;
    g_splashUntil = millis() + kSplashMs;
    render();
    return true;
}

void addCommands(CommandTable& commands) {
    if (g_mode == Mode::Off) return;
    commands.add({"screenshot", "", "Send the screen to the PC (tools/screenshot.py)", cmdScreenshot, nullptr});
    commands.add({"tap", "<x> <y>", "Simulate a tap on the screen", cmdTap, nullptr});
    commands.add({"splash", "", "Show the splash screen again", cmdSplash, nullptr});
    commands.add({"bright", "[0-100]", "Show or set the display brightness, in %", cmdBright, nullptr});
    commands.add({"touchcal", "", "Calibrate the touch screen", cmdTouchcal, nullptr});
    commands.add({"lcd", "[test | id | probe | clock <MHz>]", "Display check: settings, colours, panel ID, wiring, SPI clock",
                  cmdLcd, nullptr});
}

void loop() {
    if (g_mode == Mode::Off) return;
    const uint32_t now = millis();
    if (now - g_lastTouchPoll >= kTouchPollMs) {
        g_lastTouchPoll = now;
        pollTouch(now);
    }
    if (g_mode == Mode::Splash && static_cast<int32_t>(now - g_splashUntil) >= 0) showMenu();
    if (g_mode == Mode::Screen && g_screen != nullptr) {
        if (g_screen->finished()) {
            showMenu();
        } else if (now - g_lastUpdate >= kUpdateMs) {
            g_lastUpdate = now;
            if (g_screen->update()) g_dirty = true;
        }
    }
    if (g_mode != Mode::Splash && now - g_lastStatus >= kStatusRefreshMs) {
        g_lastStatus = now;
        g_dirty = true;  // status bar: SD card, battery
    }
    if (g_dirty) {
        g_dirty = false;
        render();
    }
}

}  // namespace mantis::ui

#endif  // MANTIS_HAS_DISPLAY
