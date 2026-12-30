// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/ui.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_sleep.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/clock.h"
#include "core/keepawake.h"
#include "core/log.h"
#include "core/worker.h"
#include "drivers/battery.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "mantis_buttons.h"
#include "mantis_version.h"
#include "tools/arpguard/arpguard.h"
#include "tools/arpmitm/arpmitm.h"
#include "tools/ethernet/ethernet.h"
#include "tools/gps/gps.h"
#include "tools/link/link.h"
#include "tools/neighbor/neighbor.h"
#include "tools/nrf24/nrf24.h"
#include "tools/webshare/webshare.h"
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
constexpr int16_t kBackZoneWidth = 120; // left part of the status bar: back (at least)
int16_t g_backRight = 0;                // right edge of the back button, as last drawn
Rect g_backRect = {0, 0, 0, 0};         // the back button, as last drawn (for the joystick focus ring)
// The tap zone of the back button: its whole width when it is wider than the usual zone.
int16_t backZone() { return g_backRight > kBackZoneWidth ? g_backRight : kBackZoneWidth; }
constexpr int kMaxItems = 72;  // headroom for every registered screen (and the planned modules)
constexpr uint32_t kBar24 = 0x141414;   // theme::kBar in 24 bits

Mode g_mode = Mode::Off;
uint32_t g_splashUntil = 0;
Screen* g_items[kMaxItems];        // every available screen, sorted by category then order()
int g_itemCount = 0;
int g_selected = 0;                // highlighted entry on the current menu level (within-level index)
int g_menuPage = 0;

// The menu has up to three levels: interface, function (section), tool. An interface with one
// function shows its tools directly (two levels).
struct Section {
    const char* name;
    int first;   // index in g_items of its first tool
    int count;
};
struct Interface {
    const char* name;
    int count;   // tools in all its sections
    Section sections[16];
    int sectionCount;
};
Interface g_ifaces[8];
int g_ifaceCount = 0;
int g_level = 0;             // 0 interfaces, 1 sections, 2 tools
int g_iface = 0;
int g_section = 0;
bool g_hadSections = false;  // the open interface showed a section level

// A question over the screen (ask()).
struct Ask {
    bool active = false;
    char title[32] = "";
    char lines[3][40] = {"", "", ""};
    char yes[16] = "";
    char no[16] = "";
    void (*onYes)() = nullptr;
    uint8_t sel = 0;  // the button the joystick is on: 0 the first, 1 the second
};
Ask g_ask;
Screen* g_screen = nullptr;
uint8_t g_focus = 0;  // joystick focus ring index over the current screen's controls (controlCount/Rect)
bool g_dirty = true;
uint32_t g_lastStatus = 0;
uint32_t g_lastUpdate = 0;
uint32_t g_lastTouchPoll = 0;
bool g_touchDown = false;
uint32_t g_lastContact = 0;  // last touch sample seen down - debounces the tap release (pollTouch only)
uint32_t g_activeAt = 0;     // last activity - drives the auto-sleep timeout (must stay separate)
uint32_t g_wokeAt = 0;       // when standby() last returned: the wake-touch is swallowed, not a tap
uint32_t g_reenterAt = 0;    // when to re-enter the screen after a stand-by wake, so its tool restarts
int16_t g_downX = 0, g_downY = 0, g_lastX = 0, g_lastY = 0;
buttons::Debouncer g_buttons;  // debounce + auto-repeat for the navigation keys (dormant until wired)

// A background job locks taps while it runs. No job legitimately runs longer than this; if one
// somehow sticks, the lock lifts anyway, so the interface can never be frozen until a reboot.
constexpr uint32_t kBusyGuardMs = 25000;
uint32_t g_busySince = 0;
bool g_wasBusy = false;

Rect contentArea() {
    // The bottom strip (kFooterHeight) carries the joystick legend drawn by render(); screens lay out
    // above it, so their own content never collides with the legend.
    return {0, theme::kStatusBarHeight, display::width(),
            static_cast<int16_t>(display::height() - theme::kStatusBarHeight - theme::kFooterHeight)};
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

Section& currentSection() { return g_ifaces[g_iface].sections[g_section]; }

// Entries on the current menu level.
int levelCount() {
    if (g_level == 0) return g_ifaceCount;
    if (g_level == 1) return g_ifaces[g_iface].sectionCount;
    return currentSection().count;
}

int menuPages() {
    const int n = levelCount();
    return n == 0 ? 1 : (n + itemsPerPage() - 1) / itemsPerPage();
}

int pageFirst() { return g_menuPage * itemsPerPage(); }

// Entries on the current page.
int visibleItems() {
    const int left = levelCount() - pageFirst();
    if (left < 0) return 0;
    return left < itemsPerPage() ? left : itemsPerPage();
}

int rankIn(const char* const* order, int n, const char* name) {
    for (int i = 0; i < n; ++i) {
        if (strcmp(order[i], name) == 0) return i;
    }
    return 100;
}
int interfaceRank(const char* n) {
    static const char* const kOrder[] = {"Wi-Fi",     "Bluetooth", "Ethernet", "Modules",
                                         "Utilities", "System",    "Power"};
    return rankIn(kOrder, 7, n);
}
int sectionRank(const char* n) {
    static const char* const kOrder[] = {"Scan", "Attack", "Defense", "System info", "I2C bus",
                                          "Diagnostics"};
    if (n[0] == '\0') return 50;  // tools with no function go between the named ones and the unknown
    return rankIn(kOrder, 6, n);
}

void buildMenu() {
    g_itemCount = 0;
    int over = 0;
    for (int i = 0; i < screens::count(); ++i) {
        Screen* s = screens::at(i);
        if (!hal::has(s->requiredCaps()) || !s->listed()) continue;
        if (g_itemCount < kMaxItems) g_items[g_itemCount++] = s;
        else ++over;
    }
    // Either limit hides a tool without a word: say so in the log.
    if (screens::dropped() > 0)
        MLOGE("ui", "%d screen(s) did not register (kMaxScreens is full): raise it", screens::dropped());
    if (over > 0) MLOGE("ui", "%d screen(s) left out of the menu (kMaxItems = %d): raise it", over, kMaxItems);
    // Sort by interface, then by function, then by order() (insertion sort, stable).
    for (int i = 1; i < g_itemCount; ++i) {
        Screen* s = g_items[i];
        auto key = [](Screen* x, int& ir, int& sr, uint16_t& o) {
            ir = interfaceRank(x->group());
            sr = sectionRank(x->section());
            o = x->order();
        };
        int sir, ssr;
        uint16_t so;
        key(s, sir, ssr, so);
        int j = i - 1;
        while (j >= 0) {
            int jir, jsr;
            uint16_t jo;
            key(g_items[j], jir, jsr, jo);
            if (jir < sir || (jir == sir && (jsr < ssr || (jsr == ssr && jo <= so)))) break;
            g_items[j + 1] = g_items[j];
            --j;
        }
        g_items[j + 1] = s;
    }
    // Build the interfaces and their sections from the sorted list.
    g_ifaceCount = 0;
    for (int i = 0; i < g_itemCount; ++i) {
        const char* in = g_items[i]->group();
        if (g_ifaceCount == 0 || strcmp(g_ifaces[g_ifaceCount - 1].name, in) != 0) {
            if (g_ifaceCount >= static_cast<int>(sizeof(g_ifaces) / sizeof(g_ifaces[0]))) break;  // no room
            g_ifaces[g_ifaceCount] = {in, 0, {}, 0};
            ++g_ifaceCount;
        }
        Interface& iface = g_ifaces[g_ifaceCount - 1];
        ++iface.count;
        const char* sec = g_items[i]->section();
        const int maxSections = static_cast<int>(sizeof(iface.sections) / sizeof(iface.sections[0]));
        if (iface.sectionCount > 0 && strcmp(iface.sections[iface.sectionCount - 1].name, sec) == 0) {
            ++iface.sections[iface.sectionCount - 1].count;
        } else if (iface.sectionCount < maxSections) {
            iface.sections[iface.sectionCount++] = {sec, i, 1};
        } else {
            ++iface.sections[iface.sectionCount - 1].count;  // no room: fold into the last section
        }
    }
    g_level = 0;
    g_iface = 0;
    g_section = 0;
    g_hadSections = false;
}

// Icon and colour of an interface or a function name.
void styleFor(const char* name, const char*& iconName, uint16_t& colour) {
    if (strcmp(name, "Wi-Fi") == 0) { iconName = "wifi"; colour = theme::kAccent; }
    else if (strcmp(name, "Bluetooth") == 0) { iconName = "bluetooth"; colour = theme::kBlue; }
    else if (strcmp(name, "Ethernet") == 0) { iconName = "ap"; colour = theme::kWarning; }
    else if (strcmp(name, "Scan") == 0) { iconName = "search"; colour = theme::kAccent; }
    else if (strcmp(name, "Attack") == 0) { iconName = "attack"; colour = theme::kError; }
    else if (strcmp(name, "Defense") == 0) { iconName = "shield"; colour = theme::kCyan; }
    else if (strcmp(name, "Display") == 0) { iconName = "system"; colour = theme::kBlue; }
    else if (strcmp(name, "Clock") == 0) { iconName = "clock"; colour = theme::kCyan; }
    else if (strcmp(name, "System info") == 0) { iconName = "info"; colour = theme::kCyan; }
    else if (strcmp(name, "Battery") == 0) { iconName = "battery"; colour = theme::kCyan; }
    else if (strcmp(name, "I2C bus") == 0) { iconName = "device"; colour = theme::kCyan; }
    else if (strcmp(name, "Storage") == 0) { iconName = "sd"; colour = theme::kWarning; }
    else if (strcmp(name, "Utilities") == 0) { iconName = "device"; colour = theme::kAccent; }
    else if (strcmp(name, "Modules") == 0) { iconName = "locate"; colour = theme::kCyan; }
    else if (strcmp(name, "Sub-GHz") == 0) { iconName = "ap"; colour = theme::kWarning; }
    else if (strcmp(name, "GPS") == 0) { iconName = "locate"; colour = theme::kCyan; }
    else if (strcmp(name, "nRF24") == 0) { iconName = "monitor"; colour = theme::kCyan; }
    else if (strcmp(name, "2.4 GHz") == 0) { iconName = "monitor"; colour = theme::kCyan; }
    else if (strcmp(name, "Mousejack") == 0) { iconName = "device"; colour = theme::kCyan; }
    else if (strcmp(name, "Power") == 0) { iconName = "battery"; colour = theme::kError; }
    else { iconName = "system"; colour = theme::kTextDim; }  // System and the rest
}

// A tool's colour follows its function (attacks red, defence cyan), else its interface.
uint16_t toolColour(const Screen* s) {
    const char* unused;
    uint16_t c;
    if (s->section()[0] != '\0' && strcmp(s->section(), "Scan") != 0) styleFor(s->section(), unused, c);
    else styleFor(s->group(), unused, c);
    return c;
}

// ---- drawing ----------------------------------------------------------------------------------

void drawSplash(Gfx& g) {
    const int16_t cx = g.width() / 2;
    g.fillScreen(theme::kBackground);
    draw::alphaMapCentered(g, cx, 34, assets::kWordMantisWidth, assets::kWordMantisHeight,
                           assets::kWordMantis, theme::kAccent24, theme::kBackground24);
    // The logo in three parts: a light body, the two radio signals in the two radio colours (the
    // two-board design). The parts are full-size maps, drawn at the same place so they overlay.
    constexpr uint32_t kLogoBody24 = 0xE6EDF5, kCyan24 = 0x22D3EE;
    draw::alphaMapCentered(g, cx, 84, assets::kLogoLargeBodyWidth, assets::kLogoLargeBodyHeight,
                           assets::kLogoLargeBody, kLogoBody24, theme::kBackground24);
    draw::alphaMapCentered(g, cx, 84, assets::kLogoLargeSignalLWidth, assets::kLogoLargeSignalLHeight,
                           assets::kLogoLargeSignalL, theme::kAccent24, theme::kBackground24);
    draw::alphaMapCentered(g, cx, 84, assets::kLogoLargeSignalRWidth, assets::kLogoLargeSignalRHeight,
                           assets::kLogoLargeSignalR, kCyan24, theme::kBackground24);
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

    // Right side, from the edge, moving left: battery, link, GPS, SD, clock.
    int16_t rx = static_cast<int16_t>(w - 4);
    char text[8];

    // Battery: the fill shows the level; no percentage number, to save space.
    const battery::Reading bat = battery::read();
    uint16_t batColour = theme::kAccent;
    if (bat.present && bat.percent < 30) batColour = theme::kWarning;
    if (bat.present && bat.percent < 15) batColour = theme::kError;
    const uint16_t batEdge = bat.present ? theme::kText : theme::kTextDim;
    const int16_t bx = static_cast<int16_t>(rx - 24);  // 22 body + 2 nub
    g.drawRect(bx, 5, 22, 12, batEdge);
    g.fillRect(bx + 22, 8, 2, 6, batEdge);
    if (bat.present) {
        const int16_t fill = static_cast<int16_t>((18 * bat.percent + 50) / 100);
        if (fill > 0) g.fillRect(bx + 2, 7, fill, 8, batColour);
    }
    rx = static_cast<int16_t>(bx - 5);

    // Link S3<->C5: a double arrow, green when the C5 answers, red when it has gone silent.
    if (c5::available()) {
        const uint16_t col = c5::linkUp() ? theme::kAccent : theme::kError;
        const int16_t lx = static_cast<int16_t>(rx - 12);
        g.drawFastHLine(lx, 8, 8, col);
        g.fillTriangle(lx + 8, 5, lx + 8, 11, lx + 12, 8, col);   // top arrow, pointing right
        g.drawFastHLine(lx + 4, 14, 8, col);
        g.fillTriangle(lx + 4, 11, lx + 4, 17, lx, 14, col);      // bottom arrow, pointing left
        rx = static_cast<int16_t>(lx - 5);
    }

    // GPS: a locator ring coloured by state (grey = no data, orange = searching, green = fix) and the
    // number of satellites used when fixed - the GPS state at a glance.
    if (gps::begun()) {
        const nmea::Fix& f = gps::fix();
        uint16_t col = theme::kTextDim;
        if (gps::receiving()) col = f.valid ? theme::kAccent : theme::kWarning;
        const int16_t gcx = static_cast<int16_t>(rx - 5);
        g.drawCircle(gcx, 11, 5, col);
        g.fillCircle(gcx, 11, 2, col);
        rx = static_cast<int16_t>(rx - 11);
        if (gps::receiving() && f.valid) {
            snprintf(text, sizeof(text), "%u", static_cast<unsigned>(f.satellites));
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.setTextColor(col);
            g.drawString(text, rx, 11);
            rx = static_cast<int16_t>(rx - g.textWidth(text) - 2);
        }
        rx = static_cast<int16_t>(rx - 4);
    }

    // SD card: the shared blue SD-card icon (same as in the menus), shown only when mounted.
    if (sdcard::mounted()) {
        draw::icon(g, "sd", static_cast<int16_t>(rx - 5), 11, 7, theme::kBlue);
        rx = static_cast<int16_t>(rx - 14);
    }

    // Clock.
    struct tm now;
    if (clock::local(now)) {
        snprintf(text, sizeof(text), "%02d:%02d", now.tm_hour, now.tm_min);
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_right);
        g.setTextColor(theme::kText);
        g.drawString(text, rx, 11);
        rx = static_cast<int16_t>(rx - g.textWidth(text) - 4);
    }
    // Active tool: an icon for what is running right now, visible from any screen. nRF24 scan (streamed
    // from the C5), else the Wi-Fi or Sub-GHz tool while its screen is open.
    const char* toolIcon = nullptr;
    uint16_t toolCol = theme::kCyan;
    if (nrf24::running()) {
        toolIcon = "monitor";
        toolCol = theme::kCyan;
    } else if (g_mode == Mode::Screen && g_screen != nullptr) {
        if (strcmp(g_screen->group(), "Wi-Fi") == 0) {
            toolIcon = "wifi";
            toolCol = theme::kAccent;
        } else if (strcmp(g_screen->section(), "Sub-GHz") == 0) {
            toolIcon = "monitor";
            toolCol = theme::kWarning;
        }
    }
    if (toolIcon != nullptr) {
        draw::icon(g, toolIcon, static_cast<int16_t>(rx - 7), 11, 7, toolCol);
        rx = static_cast<int16_t>(rx - 15);
    }

    // Web Browser (SD-over-Wi-Fi SoftAP): an access-point icon while the AP + server are up.
    if (webshare::active()) {
        draw::icon(g, "ap", static_cast<int16_t>(rx - 7), 11, 7, theme::kAccent);
        rx = static_cast<int16_t>(rx - 15);
    }

    // Wired LAN: an RJ45 icon while the W5500 link is up. On the dual-board build the W5500 is on the
    // C5, so trust the status the C5 reports (kept fresh by the Ethernet tool's poll); else the local one.
    bool lanUp;
    if (c5::available())
        lanUp = c5::ethStatusMs() != 0 && millis() - c5::ethStatusMs() < 6000 && c5::ethStatus().linkUp != 0;
    else
        lanUp = ethernet::started() && ethernet::link().linkUp;
    if (lanUp) {
        draw::icon(g, "ethernet", static_cast<int16_t>(rx - 7), 11, 7, theme::kWarning);
        rx = static_cast<int16_t>(rx - 15);
    }

    int16_t leftOfIcons = rx;

    // Left side: a back arrow and a title in a screen or below the top menu level; the logo at the top.
    const bool inScreen = g_mode == Mode::Screen && g_screen != nullptr;
    const bool inMenuBack = g_mode == Mode::Menu && g_level > 0;
    if (inScreen || inMenuBack) {
        // The way back is a button: the arrow and the title inside one outline, in the buttons' colour.
        // Every title in the small font, the same on every page, so as few as possible are cut: the
        // icons on the right come and go (GPS fix and satellites, LAN, the AP, the running tool), and
        // only a title too long for the room left ends in "...".
        const char* title = inScreen                      ? g_screen->shortTitle()
                            : (g_level == 2 && g_hadSections) ? currentSection().name
                                                            : g_ifaces[g_iface].name;
        constexpr int16_t kBtnX = 1, kBtnY = 1, kBtnH = 20, kTextX = 13, kPadR = 4;
        const int16_t room = static_cast<int16_t>(leftOfIcons - 2 - kTextX - kPadR);
        g.setFont(theme::kFontSmall);
        const int16_t tw = static_cast<int16_t>(g.textWidth(title) < room ? g.textWidth(title) : room);
        const int16_t bw = static_cast<int16_t>(kTextX + tw + kPadR - kBtnX);
        g.drawRoundRect(kBtnX, kBtnY, bw, kBtnH, 5, theme::kAccent);
        g.fillTriangle(4, 11, 9, 6, 9, 16, theme::kAccent);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        draw::fitted(g, title, kTextX, 11, room);
        g_backRect = {kBtnX, kBtnY, bw, kBtnH};
        g_backRight = static_cast<int16_t>(kBtnX + bw);
    } else {
        draw::alphaMap(g, 4, 3, assets::kLogoSmallWidth, assets::kLogoSmallHeight, assets::kLogoSmall,
                       theme::kAccent24, kBar24);
        draw::alphaMap(g, 25, 6, assets::kWordMantisSmallWidth, assets::kWordMantisSmallHeight,
                       assets::kWordMantisSmall, 0xFFFFFF, kBar24);
    }
}

// The joystick legend of a footer, centred on (cx, cy) in the small font, which has an arrow for each
// key (MANTIS_KEY_*). The arrows are control codes in UTF-8, so the decoder is off while it is drawn.
void drawLegend(Gfx& g, const char* text, int16_t cx, int16_t cy) {
    g.setFont(theme::kFontTiny);  // the full legend needs the smaller font to fit 240 px
    const uint8_t utf8 = g.getAttribute(lgfx::attribute_t::utf8_switch);
    g.setAttribute(lgfx::attribute_t::utf8_switch, 0);
    g.drawString(text, cx, cy);
    g.setAttribute(lgfx::attribute_t::utf8_switch, utf8);
}

// One menu row: a coloured icon badge, a title and subtitle, a chevron.
void drawMenuRow(Gfx& g, const Rect& r, bool selected, const char* iconName, uint16_t iconColour,
                 const char* title, const char* sub) {
    if (selected) {
        g.fillRoundRect(r.x, r.y, r.w, r.h, 7, theme::kPanelSel);
        g.fillRect(r.x, static_cast<int16_t>(r.y + 5), 3, static_cast<int16_t>(r.h - 10), iconColour);
    }
    const int16_t bs = 28;
    const int16_t bx = static_cast<int16_t>(r.x + 8);
    const int16_t by = static_cast<int16_t>(r.y + (r.h - bs) / 2);
    g.fillRoundRect(bx, by, bs, bs, 6, theme::kPanel);
    draw::icon(g, iconName, static_cast<int16_t>(bx + bs / 2), static_cast<int16_t>(by + bs / 2), 8, iconColour);

    const int16_t tx = static_cast<int16_t>(bx + bs + 10);
    const bool hasSub = sub != nullptr && sub[0] != '\0';
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setFont(theme::kFontBold);
    g.setTextColor(theme::kText);
    draw::fitted(g, title, tx, static_cast<int16_t>(r.y + (hasSub ? 3 : 10)), static_cast<int16_t>(r.w - (tx - r.x) - 18));
    if (hasSub) {
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, sub, tx, static_cast<int16_t>(r.y + 20), static_cast<int16_t>(r.w - (tx - r.x) - 18));
    }
    const int16_t cx = static_cast<int16_t>(r.x + r.w - 14);
    const int16_t cy = static_cast<int16_t>(r.y + r.h / 2);
    g.fillTriangle(cx, static_cast<int16_t>(cy - 5), static_cast<int16_t>(cx + 5), cy, cx, static_cast<int16_t>(cy + 5),
                   iconColour);
}

void drawMenu(Gfx& g) {
    const int16_t w = g.width();
    const char* heading = g_level == 0                        ? "MANTIS"
                          : g_level == 1                      ? g_ifaces[g_iface].name
                          : (g_hadSections ? currentSection().name : g_ifaces[g_iface].name);
    g.setFont(&assets::kHeadingFont);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.drawString(heading, 10, theme::kStatusBarHeight + 5);

    const int n = visibleItems();
    for (int i = 0; i < n; ++i) {
        const int index = pageFirst() + i;
        const Rect r = itemRect(i);
        const bool selected = (index == g_selected);
        const char* iconName;
        uint16_t colour;
        char sub[20];
        if (g_level == 0) {
            const Interface& iface = g_ifaces[index];
            styleFor(iface.name, iconName, colour);
            snprintf(sub, sizeof(sub), "%d tool%s", iface.count, iface.count == 1 ? "" : "s");
            drawMenuRow(g, r, selected, iconName, colour, iface.name, sub);
        } else if (g_level == 1) {
            const Section& sec = g_ifaces[g_iface].sections[index];
            if (sec.count == 1) {  // a single-tool function: show the tool itself (it opens directly)
                const Screen* s = g_items[sec.first];
                drawMenuRow(g, r, selected, s->icon(), toolColour(s), s->title(), s->subtitle());
            } else {
                const char* label = sec.name[0] ? sec.name : g_ifaces[g_iface].name;
                styleFor(label, iconName, colour);
                snprintf(sub, sizeof(sub), "%d tool%s", sec.count, sec.count == 1 ? "" : "s");
                drawMenuRow(g, r, selected, iconName, colour, label, sub);
            }
        } else {
            const Screen* s = g_items[currentSection().first + index];
            drawMenuRow(g, r, selected, s->icon(), toolColour(s), s->title(), s->subtitle());
        }
    }
    if (g_itemCount == 0) {
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("No tools for this board yet", 10, theme::kStatusBarHeight + 34);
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
        // What the joystick does here (the tap is obvious); Back only applies below the top level.
        const char* hint = g_level == 0
                               ? MANTIS_KEY_UP MANTIS_KEY_DOWN " move   " MANTIS_KEY_RIGHT " or OK open"
                               : MANTIS_KEY_UP MANTIS_KEY_DOWN " move   " MANTIS_KEY_LEFT " back   " MANTIS_KEY_RIGHT
                                 " or OK open";
        drawLegend(g, hint, w / 2, cy);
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

// The joystick legend along the bottom strip (kFooterHeight), reserved by contentArea(). Shown on
// every tool screen so the field user sees what the rocker does here, no manual needed.
void drawFooterHint(Gfx& g, const char* text) {
    const int16_t w = g.width();
    const int16_t fy = static_cast<int16_t>(g.height() - theme::kFooterHeight);
    g.drawFastHLine(0, fy, w, theme::kSeparator);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    drawLegend(g, text, static_cast<int16_t>(w / 2), static_cast<int16_t>(fy + theme::kFooterHeight / 2 + 1));
}

// The box of a question, in the middle of the screen, and its two buttons.
Rect askBox() { return {12, 70, static_cast<int16_t>(display::width() - 24), 180}; }
Rect askButton(int i) {
    const Rect b = askBox();
    const int16_t w = static_cast<int16_t>((b.w - 30) / 2);
    return {static_cast<int16_t>(b.x + 10 + i * (w + 10)), static_cast<int16_t>(b.y + b.h - 50), w, 40};
}

void drawAsk(Gfx& g) {
    const Rect b = askBox();
    g.fillRoundRect(b.x - 2, b.y - 2, b.w + 4, b.h + 4, 12, theme::kBackground);  // a clear edge around it
    g.fillRoundRect(b.x, b.y, b.w, b.h, 10, theme::kPanel);
    g.drawRoundRect(b.x, b.y, b.w, b.h, 10, theme::kAccent);
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.setFont(theme::kFontBold);
    g.setTextColor(theme::kAccent);
    const int16_t cx = static_cast<int16_t>(b.x + b.w / 2);
    g.drawString(g_ask.title, cx, static_cast<int16_t>(b.y + 12));
    g.setFont(theme::kFontText);
    for (int i = 0; i < 3; ++i) {
        g.setTextColor(i == 2 ? theme::kAccent : theme::kText);
        if (g_ask.lines[i][0]) g.drawString(g_ask.lines[i], cx, static_cast<int16_t>(b.y + 42 + i * 24));
    }
    for (int i = 0; i < 2; ++i) {
        const Rect r = askButton(i);
        const bool on = navByButtons() && g_ask.sel == i;
        if (i == 0) {
            g.fillRoundRect(r.x, r.y, r.w, r.h, 8, theme::kAccent);
            g.setTextColor(theme::kOnAccent);
        } else {
            g.drawRoundRect(r.x, r.y, r.w, r.h, 8, theme::kAccent);
            g.setTextColor(theme::kAccent);
        }
        if (on)
            for (int8_t t = 0; t < 3; ++t)
                g.drawRoundRect(static_cast<int16_t>(r.x - 2 - t), static_cast<int16_t>(r.y - 2 - t),
                                static_cast<int16_t>(r.w + 4 + 2 * t), static_cast<int16_t>(r.h + 4 + 2 * t),
                                static_cast<int16_t>(9 + t), theme::kText);
        g.setFont(theme::kFontBold);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(i == 0 ? g_ask.yes : g_ask.no, static_cast<int16_t>(r.x + r.w / 2),
                     static_cast<int16_t>(r.y + r.h / 2));
    }
    g.setTextDatum(lgfx::textdatum_t::top_left);
}

void closeAsk(bool yes) {
    g_ask.active = false;
    g_dirty = true;
    if (yes && g_ask.onYes) g_ask.onYes();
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
        case Mode::Screen: {
            g.fillScreen(theme::kBackground);
            drawStatusBar(g);
            draw::beginControls();  // the screen's draw() auto-registers its buttons for the focus ring
            g_screen->draw(g, contentArea());
            const uint8_t n = draw::controlCount();
            if (n > 0) {  // draw the joystick focus ring over the focused control, bright and thick so it
                if (g_focus > n) g_focus = 0;  // stands out from the control's own accent outline
                if (g_focus == n) {  // after the page's controls comes the back button, in the status bar
                    const Rect& r = g_backRect;
                    for (int8_t t = 1; t <= 2; ++t)  // thinner: the bar leaves no room for the full ring
                        g.drawRoundRect(static_cast<int16_t>(r.x - t), static_cast<int16_t>(r.y - t),
                                        static_cast<int16_t>(r.w + 2 * t), static_cast<int16_t>(r.h + 2 * t),
                                        static_cast<int16_t>(5 + t), theme::kText);
                } else {
                    const Rect r = draw::controlAt(g_focus);
                    for (int8_t t = 0; t < 3; ++t) {
                        g.drawRoundRect(static_cast<int16_t>(r.x - 2 - t), static_cast<int16_t>(r.y - 2 - t),
                                        static_cast<int16_t>(r.w + 4 + 2 * t),
                                        static_cast<int16_t>(r.h + 4 + 2 * t), static_cast<int16_t>(7 + t),
                                        theme::kText);
                    }
                }
            }
            drawFooterHint(g, draw::footerHint() != nullptr ? draw::footerHint()
                              : n > 0 ? MANTIS_KEY_UP MANTIS_KEY_DOWN " move   " MANTIS_KEY_LEFT " back   " MANTIS_KEY_RIGHT
                                        " or OK use"
                              : g_screen->subView() ? MANTIS_KEY_LEFT " back"
                                                    : MANTIS_KEY_LEFT " back to the menu");
            break;
        }
    }
    if (g_ask.active && g_mode != Mode::Splash) drawAsk(g);
    display::present();
}

// ---- navigation -------------------------------------------------------------------------------

// The wired tools bring the Ethernet up when they need it. Leaving one takes it down again, which puts
// the W5500 back in reset (its clock disturbs the GPS), unless a wired job keeps running behind the menu
// (the ARP guard, the neighbour watch, the ARP MITM). With the W5500 on the C5 the C5 brings it up by itself for a job, so the
// S3's mirror of its state may not show it yet: there it is always taken down.
void releaseWired() {
    if (!hal::has(hal::CapEthernet)) return;
    if (!c5::available() && !ethernet::started()) return;
    if (arpguard::running() || neighbor::running() || arpmitm::running()) return;
    ethernet::down();
}

void showMenu() {
    if (g_mode == Mode::Screen && g_screen != nullptr) {
        g_screen->leave();
        if (strcmp(g_screen->group(), "Ethernet") == 0) releaseWired();
    }
    g_mode = Mode::Menu;
    g_screen = nullptr;
    g_dirty = true;
}

void openScreen(Screen* s) {
    // From one screen straight to another (a screen opening the tool for what it found, or the console's
    // `screen`): the one left stops what it runs, as on the way back to the menu.
    if (g_mode == Mode::Screen && g_screen != nullptr && g_screen != s) g_screen->leave();
    g_screen = s;
    g_focus = s->initialFocus();  // start the focus ring where the screen says (the first control by default)
    g_mode = Mode::Screen;
    MLOGD("ui", "open %s", s->title());
    s->enter();
    if (s->finished()) {
        showMenu();
        return;
    }
    g_lastUpdate = millis();
    g_dirty = true;
}

// A tap on the entry at the within-level index: go deeper, or open a tool.
void openEntry(int index) {
    if (index < 0 || index >= levelCount()) return;
    g_menuPage = 0;
    g_selected = 0;
    if (g_level == 0) {  // an interface: open its one tool, else show its functions/tools
        g_iface = index;
        if (g_ifaces[index].count == 1) {
            // Exactly one tool (e.g. Power): open its screen straight from the main menu so the
            // back arrow returns here in a single tap. Keeping g_level at 0 means showMenu() lands
            // back on the main menu - no redundant one-row list in between to get stuck on.
            g_section = 0;
            g_hadSections = false;
            openScreen(g_items[g_ifaces[index].sections[0].first]);
            return;
        }
        if (g_ifaces[index].sectionCount <= 1) {
            g_section = 0;
            g_hadSections = false;
            g_level = 2;
        } else {
            g_hadSections = true;
            g_level = 1;
        }
        g_dirty = true;
    } else if (g_level == 1) {  // a function: show its tools, or open a single-tool function directly
        g_section = index;
        if (currentSection().count == 1) {
            openScreen(g_items[currentSection().first]);  // keep g_level = 1 so back returns to this list
        } else {
            g_level = 2;
            g_dirty = true;
        }
    } else {  // a tool: open its screen
        openScreen(g_items[currentSection().first + index]);
    }
}

// Back one menu level (the back arrow in the status bar).
void menuBack() {
    g_menuPage = 0;
    g_selected = 0;
    if (g_level == 2) g_level = g_hadSections ? 1 : 0;
    else if (g_level == 1) g_level = 0;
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
    // While a background job runs, the screen shows a "working" animation: ignore taps, so a second
    // job cannot start and the user cannot navigate away in the middle of one. The guard lifts after
    // kBusyGuardMs, so a stuck job can never lock the interface until a reboot (the freeze we hit).
    if (worker::busy() && millis() - g_busySince < kBusyGuardMs) return;
    if (g_wokeAt != 0 && millis() - g_wokeAt < 400) return;  // the touch that woke us from stand-by
    MLOGD("ui", "tap %d,%d", x, y);
    if (g_ask.active) {  // a question is open: only its buttons count
        if (askButton(0).contains(x, y)) closeAsk(true);
        else if (askButton(1).contains(x, y)) closeAsk(false);
        return;
    }
    switch (g_mode) {
        case Mode::Off:
            break;
        case Mode::Splash:
            showMenu();
            break;
        case Mode::Menu:
            if (g_level > 0 && y < theme::kStatusBarHeight && x < backZone()) {
                menuBack();
            } else if (!menuFooterTap(x, y)) {
                openEntry(itemAt(x, y));
            }
            break;
        case Mode::Screen: {
            // Back arrow: let the screen step back within itself first (close a keyboard, a submenu);
            // only leave to the menu when it has nothing of its own to unwind.
            if (y < theme::kStatusBarHeight && x < backZone()) {
                if (!(g_screen != nullptr && g_screen->back())) showMenu();
                else g_dirty = true;
                break;
            }
            const Rect area = contentArea();
            if (area.contains(x, y)) {
                // Focus follows the finger: a tap on one of the controls the screen registered while
                // drawing moves the joystick focus ring onto it, so the ring is never left on a button
                // other than the one just tapped.
                const uint8_t nc = draw::controlCount();
                for (uint8_t i = 0; i < nc; ++i)
                    if (draw::controlAt(i).contains(x, y)) { g_focus = i; break; }
                if (g_screen->tap(x, y, area)) {
                    g_dirty = true;
                    break;
                }
            }
            // The back arrow is a small physical target. A near-miss just below the status bar, on
            // the left, where the screen handled nothing, still goes back. This never steals a tap
            // the screen wanted: we only get here when the screen's own tap() returned false.
            if (y < theme::kStatusBarHeight + 22 && x < backZone()) {
                if (!(g_screen != nullptr && g_screen->back())) showMenu();
                else g_dirty = true;
            }
            break;
        }
    }
}

void pollTouch(uint32_t now) {
    int16_t x, y;
    const bool down = display::touched(x, y);
    if (down) {
        g_lastContact = now;
        g_activeAt = now;  // any touch resets the auto-sleep timer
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

// Move the menu highlight by delta, wrapping at the ends, and bring its page into view.
void moveSelection(int delta) {
    const int n = levelCount();
    if (n <= 0) return;
    g_selected += delta;
    if (g_selected < 0) g_selected = n - 1;
    else if (g_selected >= n) g_selected = 0;
    g_menuPage = g_selected / itemsPerPage();  // keep the highlighted row on the shown page
    g_dirty = true;
}

// The 5-way rocker as a menu driver: Up/Down move the highlight, OK opens it, Back steps out. In a
// tool screen only Back works - the screens are driven by touch. Mirrors onTap's busy guard.
void onButtons(uint8_t fired) {
    if (worker::busy() && millis() - g_busySince < kBusyGuardMs) return;
    g_activeAt = millis();
    // RIGHT opens and confirms like OK everywhere (as when the two keys shared a pin), so it goes on
    // with BtnOk set too; the on-screen keyboard checks BtnRight first and only moves right.
    if (fired & hal::BtnRight) fired = static_cast<uint8_t>(fired | hal::BtnOk);
    if (g_ask.active) {  // a question is open: Up/Down pick a button, OK chooses, Back is the second
        if (fired & (hal::BtnUp | hal::BtnDown)) g_ask.sel = static_cast<uint8_t>(g_ask.sel ^ 1);
        if (fired & hal::BtnOk) closeAsk(g_ask.sel == 0);
        else if (fired & hal::BtnBack) closeAsk(false);
        g_dirty = true;
        return;
    }
    switch (g_mode) {
        case Mode::Off:
            break;
        case Mode::Splash:
            showMenu();
            break;
        case Mode::Menu:
            if (fired & hal::BtnUp) moveSelection(-1);
            if (fired & hal::BtnDown) moveSelection(+1);
            if ((fired & hal::BtnBack) && g_level > 0) menuBack();
            if (fired & hal::BtnOk) openEntry(g_selected);
            break;
        case Mode::Screen: {
            // The screen gets first refusal: a keyboard or a selectable list drives itself.
            if (g_screen != nullptr && g_screen->buttons(fired)) {
                g_dirty = true;
                break;
            }
            // Otherwise move the focus ring over the controls the screen auto-registered while drawing
            // (Up/Down), and OK activates the focused one by tapping its centre (reuses the screen's tap()).
            // The back button of the status bar comes after the last control (index n), like a tab
            // order: Down past the last control lands on it, Down again starts over at the first.
            const uint8_t n = draw::controlCount();
            if (n > 0 && (fired & (hal::BtnUp | hal::BtnDown | hal::BtnOk))) {
                if (g_focus > n) g_focus = 0;
                const uint8_t stops = static_cast<uint8_t>(n + 1);
                if (fired & hal::BtnUp) g_focus = static_cast<uint8_t>((g_focus + stops - 1) % stops);
                if (fired & hal::BtnDown) g_focus = static_cast<uint8_t>((g_focus + 1) % stops);
                if (fired & hal::BtnOk) {
                    if (g_focus == n) {  // the back button: the same as tapping it
                        if (!g_screen->back()) {
                            showMenu();
                            break;
                        }
                        g_focus = 0;  // the screen stepped back within itself: start on its first control
                    } else {
                        const Rect r = draw::controlAt(g_focus);
                        g_screen->tap(static_cast<int16_t>(r.x + r.w / 2), static_cast<int16_t>(r.y + r.h / 2),
                                      contentArea());
                    }
                }
                g_dirty = true;
            } else if (fired & hal::BtnBack) {  // one step back, like the back button: a sub-view first
                if (g_screen == nullptr || !g_screen->back()) showMenu();
                else g_dirty = true;
            }
            break;
        }
    }
}

bool g_simButtons = false;  // a `btn` console command was used: show the selection cursor for testing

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

// Simulate a joystick press, to drive and test the button navigation without the keys wired yet.
void cmdBtn(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        out.println("usage: btn <up|down|ok|back|right>   (simulate a navigation key)");
        return;
    }
    uint8_t mask = 0;
    for (int i = 1; i < argc; ++i) {
        if (equalsIgnoreCase(argv[i], "up")) mask |= hal::BtnUp;
        else if (equalsIgnoreCase(argv[i], "down")) mask |= hal::BtnDown;
        else if (equalsIgnoreCase(argv[i], "ok")) mask |= hal::BtnOk;
        else if (equalsIgnoreCase(argv[i], "back")) mask |= hal::BtnBack;
        else if (equalsIgnoreCase(argv[i], "right")) mask |= hal::BtnRight;
    }
    if (mask == 0) {
        out.println("keys: up, down, ok, back, right");
        return;
    }
    g_simButtons = true;  // from now on, show the selection cursor (as if the joystick were wired)
    onButtons(mask);
    loop();
    out.println("ok");
}

void cmdSplash(int, const char* const[], Output& out, void*) {
    g_mode = Mode::Splash;
    g_splashUntil = millis() + 2 * kSplashMs;
    g_dirty = true;
    out.println("splash screen for 5 seconds (tap to skip)");
}

// Open a tool's screen straight from the console, by a case-insensitive prefix of its title
// ("screen deauth", "screen system"); "screen menu" goes back to the menu; "screen" lists them.
// Handy to drive tools/screenshot.py without tapping through the menu.
void cmdScreen(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        out.println("usage: screen <name> | menu   (open a tool's screen by name)");
        for (int i = 0; i < g_itemCount; ++i) out.printf("  %s\r\n", g_items[i]->title());
        return;
    }
    if (equalsIgnoreCase(argv[1], "menu")) {
        showMenu();
        loop();
        out.println("menu");
        return;
    }
    for (int i = 0; i < g_itemCount; ++i) {
        const char* t = g_items[i]->title();
        const char* p = argv[1];
        bool match = true;
        for (; *p != '\0'; ++p, ++t) {
            if (*t == '\0' || (*t | 0x20) != (*p | 0x20)) {
                match = false;
                break;
            }
        }
        if (match) {
            openScreen(g_items[i]);
            loop();
            out.printf("screen %s\r\n", g_items[i]->title());
            return;
        }
    }
    out.printf("no screen matching \"%s\"\r\n", argv[1]);
}

void cmdBright(int argc, const char* const argv[], Output& out, void*) {
    if (argc > 1) display::setBrightness(static_cast<uint8_t>(atoi(argv[1])));
    out.printf("brightness %u%%\r\n", display::brightness());
}

// Print the raw joystick keys, from the board profile's pins, so the wiring can be checked: which key
// reads pressed for each direction, and whether one press also closes a second key (crosstalk).
// "on" = pressed. Reads for 15 s.
void cmdJoy(int, const char* const[], Output& out, void*) {
    if (!hal::has(hal::CapButtons)) {
        out.println("this board has no joystick");
        return;
    }
    const hal::ButtonPins& b = hal::board().buttons;
    out.printf("pins: up %d, down %d, left %d, ok %d, right %d\r\n", b.up, b.down, b.back, b.ok, b.right);
    out.println("press one direction at a time - reading for 15 s:");
    uint8_t last = 0xFF;
    const uint32_t end = millis() + 15000;
    while (static_cast<int32_t>(millis() - end) < 0) {
        const uint8_t s = hal::readButtons();
        if (s != last) {
            last = s;
            out.printf("  up:%s  down:%s  left:%s  ok:%s  right:%s\r\n", (s & hal::BtnUp) ? "on " : "-  ",
                       (s & hal::BtnDown) ? "on " : "-  ", (s & hal::BtnBack) ? "on " : "-  ",
                       (s & hal::BtnOk) ? "on " : "-  ", (s & hal::BtnRight) ? "on" : "-");
        }
        delay(15);
    }
    out.println("joy done");
}


// DEBUG (temporary): halt everything the firmware does (tools, render, joystick read) - only the backlight
// stays, driven by the LEDC hardware. If the flicker stops, a running firmware activity caused it; if it
// keeps flickering with the loop frozen, the cause is not the firmware. Reset the board to recover.
void cmdFreeze(int, const char* const[], Output& out, void*) {
    out.println("FROZEN: loop halted, only the backlight stays. Reset the board to recover.");
    for (;;) {
        delay(200);  // yields to the idle task (watchdog), does nothing else
    }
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
        out.printf("  Touch      XPT2046, CS %d, ", b.touch.cs);
        if (b.touch.irq != hal::kNoPin) out.printf("IRQ %d, ", b.touch.irq);
        out.printf("%s, %u touches since start", display::touchCalibrated() ? "calibrated" : "not calibrated",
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

// ---- power save: auto deep sleep after inactivity -----------------------------------------------

struct SleepPreset {
    const char* label;
    uint32_t seconds;
};
constexpr SleepPreset kSleepPresets[] = {
    {"Never", 0}, {"5 min", 300}, {"10 min", 600}, {"30 min", 1800}, {"60 min", 3600},
};
constexpr int kSleepPresetCount = static_cast<int>(sizeof(kSleepPresets) / sizeof(kSleepPresets[0]));
constexpr const char* kPowerPrefs = "power";
int g_sleepPreset = 0;  // "Never" until loaded
// Light-sleep stand-by: the S3 light-sleeps (CPU suspended -> big power drop), the GPS goes to backup
// and the C5 is told to deep-sleep over the link; it wakes on a touch or a joystick press. It does NOT
// cut the power rails - that needs the hardware battery switch (still to add). On this board the
// backlight is hardwired to 3.3 V (GPIO 48 is damaged), so the screen stays lit in stand-by: the saving
// is real but not visible here; a healthy GPIO 48 blanks the backlight too. (The old LEDC-flicker reason
// for keeping this off no longer applies - the backlight is no longer on the LEDC.)
// See mantis-power-sleep-brightness.
constexpr bool kStandbyEnabled = true;

void loadSleep() {
    Preferences p;
    if (p.begin(kPowerPrefs, true)) {
        g_sleepPreset = p.getInt("sleep", 0);
        p.end();
    }
    if (g_sleepPreset < 0 || g_sleepPreset >= kSleepPresetCount) g_sleepPreset = 0;
}

void saveSleep() {
    Preferences p;
    if (p.begin(kPowerPrefs, false)) {
        p.putInt("sleep", g_sleepPreset);
        p.end();
    }
}

}  // namespace

void standby() {
    // Stand-by - not a real power-off (that will be a physical switch cutting the battery). The S3
    // light-sleeps and resumes in place, so the UI comes straight back; meanwhile the display, its
    // backlight, the C5 and the GPS are turned off to save power. It wakes on a touch (and, when they
    // are wired, the joystick buttons), polled over SPI in short light-sleep bursts - the touch IRQ
    // line is unreliable here, so it is not used as a wake source and no RESET is needed. Both the
    // Stand By button and the auto-off timeout call this. Future modules power down here too.
    if (!kStandbyEnabled) return;  // prototype: no light sleep (it gates the backlight PWM)
    MLOGI("ui", "stand by: light sleep until a touch");
    if (hal::has(hal::CapGps)) gps::sleep();
    if (c5::available()) {
        c5::sleep();   // the C5 deep-sleeps too
        delay(50);     // let it receive the command before our UART falls quiet
    }
    display::setBacklight(false);  // without saving the brightness, so it is kept on wake
    int16_t tx, ty;
    do {
        esp_sleep_enable_timer_wakeup(120000);  // 120 ms, then wake to poll
        esp_light_sleep_start();
    } while (!display::touched(tx, ty) &&
             !(hal::has(hal::CapButtons) && hal::readButtons() != 0));
    display::setBacklight(true);       // back on at the saved brightness
    if (c5::available()) c5::wake();   // pulse the C5's EN -> it reboots (a couple of seconds)
    if (hal::has(hal::CapGps)) gps::wake();
    g_activeAt = millis();
    g_wokeAt = millis();   // the wake-touch must not also count as a tap
    if (g_mode == Mode::Screen && g_screen != nullptr)
        g_reenterAt = millis() + 2500;  // once the C5 has rebooted, re-enter so the screen's tool restarts
    g_dirty = true;
}

bool navByButtons() { return hal::has(hal::CapButtons) || g_simButtons; }

bool onMenu() { return g_mode == Mode::Menu; }

void ask(const char* title, const char* line1, const char* line2, const char* line3, const char* yes,
         const char* no, void (*onYes)()) {
    snprintf(g_ask.title, sizeof(g_ask.title), "%s", title ? title : "");
    const char* lines[3] = {line1, line2, line3};
    for (int i = 0; i < 3; ++i) snprintf(g_ask.lines[i], sizeof(g_ask.lines[i]), "%s", lines[i] ? lines[i] : "");
    snprintf(g_ask.yes, sizeof(g_ask.yes), "%s", yes ? yes : "Yes");
    snprintf(g_ask.no, sizeof(g_ask.no), "%s", no ? no : "No");
    g_ask.onYes = onYes;
    g_ask.sel = 0;
    g_ask.active = true;
    g_activeAt = millis();  // a question just shown is not idle time
    g_dirty = true;
}

bool openScreenTitled(const char* title, const char* section) {
    for (int i = 0; i < screens::count(); ++i) {
        Screen* s = screens::at(i);
        if (strcmp(s->title(), title) == 0 && (section == nullptr || strcmp(s->section(), section) == 0)) {
            openScreen(s);
            return true;
        }
    }
    return false;
}

int sleepPresetCount() { return kSleepPresetCount; }
int sleepPreset() { return g_sleepPreset; }
const char* sleepPresetLabel(int i) {
    return (i >= 0 && i < kSleepPresetCount) ? kSleepPresets[i].label : "";
}
void cycleSleepPreset() {
    g_sleepPreset = (g_sleepPreset + 1) % kSleepPresetCount;
    saveSleep();
    g_activeAt = millis();  // start the sleep timer fresh
}

bool begin() {
    if (!display::begin()) return false;
    // First boot, or after an NVS reset: no touch calibration is stored, so taps land nowhere and the
    // device looks dead. Force the calibration before the UI comes up, so the screen is usable at once.
    if (hal::has(hal::CapTouch) && !display::touchCalibrated()) display::calibrateTouch();
    loadSleep();
    buildMenu();
    g_activeAt = millis();
    g_mode = Mode::Splash;
    g_splashUntil = millis() + kSplashMs;
    render();
    return true;
}

void addCommands(CommandTable& commands) {
    if (g_mode == Mode::Off) return;
    commands.add({"screenshot", "", "Send the screen to the PC (tools/screenshot.py)", cmdScreenshot, nullptr});
    commands.add({"tap", "<x> <y>", "Simulate a tap on the screen", cmdTap, nullptr});
    commands.add({"btn", "<up|down|ok|back|right>", "Simulate a joystick press (navigation)", cmdBtn, nullptr});
    commands.add({"joy", "", "Show the joystick keys as pressed, for 15 s (wiring check)", cmdJoy, nullptr});
    commands.add({"splash", "", "Show the splash screen again", cmdSplash, nullptr});
    commands.add({"screen", "<name> | menu", "Open a tool's screen by name (for screenshots)", cmdScreen, nullptr});
    commands.add({"bright", "[0-100]", "Show or set the display brightness, in %", cmdBright, nullptr});
    commands.add({"freeze", "", "Debug: halt the loop, keep only the backlight (reset to recover)", cmdFreeze, nullptr});
    commands.add({"touchcal", "", "Calibrate the touch screen", cmdTouchcal, nullptr});
    commands.add({"lcd", "[test | id | probe | clock <MHz>]", "Display check: settings, colours, panel ID, wiring, SPI clock",
                  cmdLcd, nullptr});
}

void loop() {
    if (g_mode == Mode::Off) return;
    const uint32_t now = millis();
    const bool busy = worker::busy();
    if (busy && !g_wasBusy) g_busySince = now;  // mark when a job started, for the tap-guard timeout
    g_wasBusy = busy;
    if (now - g_lastTouchPoll >= kTouchPollMs) {
        g_lastTouchPoll = now;
        pollTouch(now);
        if (hal::has(hal::CapButtons)) {
            const uint8_t fired = g_buttons.update(hal::readButtons(), hal::BtnUp | hal::BtnDown, now);
            if (fired != 0) onButtons(fired);
        }
    }
    // Auto stand-by after inactivity (power save): the auto-off preset on the Power screen. It fires
    // from ANY screen after the set time with no touch - that is the whole point of power saving, so
    // sitting idle on Monitor, Signal or any page sleeps just the same, not only on the menu. standby()
    // light-sleeps and wakes on a touch, safe on the breadboard (unlike a deep-sleep/RESET wake). The
    // idle timer g_activeAt is reset on any touch or button (NOT the touch-release timer g_lastContact -
    // sharing them once froze every tool screen). A background worker job holds it off, so a finite
    // job is never cut mid-run (those finish in seconds, so they never really block the auto-off); so
    // does a keep-awake hold from a tool that must keep running unattended (the LoRa Logger on a walk).
    const bool awake = keepawake::held();
    if (busy || awake) g_activeAt = now;
    const uint32_t sleepSecs = kSleepPresets[g_sleepPreset].seconds;
    // Signed difference: a touch handled earlier in THIS loop iteration (e.g. the Auto-off button,
    // whose cycleSleepPreset writes to NVS) sets g_activeAt to a millis() past the `now` captured at
    // the top, so an unsigned (now - g_activeAt) would underflow to a huge value and stand by at once.
    if (kStandbyEnabled && sleepSecs > 0 && !busy && !awake &&
        static_cast<int32_t>(now - g_activeAt) >= static_cast<int32_t>(sleepSecs * 1000)) {
        standby();
    }
    if (g_mode == Mode::Splash && static_cast<int32_t>(now - g_splashUntil) >= 0) showMenu();
    // After a stand-by wake, the C5 was rebooted, so re-enter the screen once it has had time to come
    // back: the tool restarts (a scan re-scans, Monitor re-starts), as a phone resumes its app.
    if (g_reenterAt != 0 && static_cast<int32_t>(now - g_reenterAt) >= 0) {
        g_reenterAt = 0;
        if (g_mode == Mode::Screen && g_screen != nullptr) {
            g_screen->enter();
            g_dirty = true;
        }
    }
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
