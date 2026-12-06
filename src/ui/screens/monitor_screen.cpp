// Mantis - screen "Monitor": Wi-Fi traffic per channel, attack alerts, capture to the SD card.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "drivers/sdcard.h"
#include "hal/hal.h"
#include "tools/monitor/monitor.h"
#include "ui/draw.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

constexpr uint32_t kRecentAlertMs = 15000;   // the header turns red this long after an alert
constexpr int16_t kGraphHeight = 128;

// Short second line of an alert, for the list.
void alertLine(const monitor::Alert& a, char* buf, size_t size) {
    const bool everyone = memcmp(a.mac2, "\xFF\xFF\xFF\xFF\xFF\xFF", 6) == 0;
    switch (a.kind) {
        case monitor::AlertKind::Deauth:
            snprintf(buf, size, "%lu/s from %02X:%02X:%02X:%02X:%02X:%02X%s", static_cast<unsigned long>(a.count),
                     a.mac[0], a.mac[1], a.mac[2], a.mac[3], a.mac[4], a.mac[5], everyone ? " to all" : "");
            break;
        case monitor::AlertKind::EvilTwin:
            snprintf(buf, size, "\"%s\" open and protected", a.ssid);
            break;
        case monitor::AlertKind::Karma:
            snprintf(buf, size, "%02X:%02X:%02X:%02X:%02X:%02X as %lu networks", a.mac[0], a.mac[1], a.mac[2],
                     a.mac[3], a.mac[4], a.mac[5], static_cast<unsigned long>(a.count));
            break;
        case monitor::AlertKind::BeaconFlood:
            snprintf(buf, size, "%lu new access points in 10 s", static_cast<unsigned long>(a.count));
            break;
    }
}

class MonitorScreen : public Screen {
public:
    const char* title() const override { return "Monitor"; }
    const char* subtitle() const override { return "Traffic, attacks, capture"; }
    uint32_t requiredCaps() const override { return hal::CapWifi24; }
    const char* group() const override { return "Wi-Fi"; }
    const char* section() const override { return "Scan"; }
    const char* icon() const override { return "monitor"; }
    uint16_t order() const override { return 300; }

    void enter() override {
        alerts_ = false;
        if (!monitor::running()) {
            monitor::hop();
            monitor::start();
        }
    }
    // A capture keeps running in the background; otherwise the radio is turned off.
    void leave() override {
        if (!capture::running()) monitor::stop();
    }

    bool update() override {
        const uint32_t now = millis();
        if (now - lastDraw_ < 500) return false;
        lastDraw_ = now;
        return true;
    }

    void draw(Gfx& g, const Rect& area) override {
        list_.place(area);
        if (alerts_) {
            drawAlerts(g);
            return;
        }
        drawHeader(g);
        const Rect graph = graphRect(area);
        if (monitor::hopping()) drawBars(g, graph);
        else drawHistory(g, graph);
        drawStats(g, area, graph);
        const Rect& f = list_.footer();
        g.drawFastHLine(f.x, f.y, f.w, theme::kSeparator);
        draw::arrowButton(g, list_.button(0, 4), draw::Arrow::Left, true);
        draw::arrowButton(g, list_.button(1, 4), draw::Arrow::Right, true);
        draw::button(g, list_.button(2, 4), "Hop", !monitor::hopping());
        draw::button(g, list_.button(3, 4), capture::running() ? "Stop" : "Rec", capture::running() || sdcard::mounted());
    }

    bool tap(int16_t x, int16_t y, const Rect& area) override {
        list_.place(area);
        if (alerts_) return tapAlerts(x, y);
        const int n = monitor::channelCount();
        int idx = monitor::channelIndex(monitor::channel());
        if (list_.button(0, 4).contains(x, y)) {  // previous channel, and stay there
            monitor::lock(monitor::channelAt((idx + n - 1) % n));
            return true;
        }
        if (list_.button(1, 4).contains(x, y)) {
            monitor::lock(monitor::channelAt((idx + 1) % n));
            return true;
        }
        if (list_.button(2, 4).contains(x, y)) {
            monitor::hop();
            return true;
        }
        if (list_.button(3, 4).contains(x, y)) {
            if (capture::running()) {
                capture::stop();
            } else if (sdcard::mounted()) {
                char path[64];
                capture::start(path, sizeof(path));
            }
            return true;
        }
        const Rect graph = graphRect(area);
        if (monitor::hopping() && graph.contains(x, y)) {  // tap a bar: stay on that channel
            const int i = (x - graph.x) * n / graph.w;
            if (i >= 0 && i < n) monitor::lock(monitor::channelAt(i));
            return true;
        }
        if (monitor::alertCount() > 0 && (list_.header().contains(x, y) || y > graph.y + graph.h + 40)) {
            alerts_ = true;
            alertList_.reset();
            return true;
        }
        return false;
    }

private:
    Rect graphRect(const Rect& a) const {
        return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + ListLayout::kHeaderHeight + 6),
                static_cast<int16_t>(a.w - 16), kGraphHeight};
    }

    void drawHeader(Gfx& g) {
        const Rect& h = list_.header();
        char text[64];
        const bool recent = monitor::alertCount() > 0 && millis() - monitor::alert(0).at < kRecentAlertMs;
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        if (recent) {
            const monitor::Alert& a = monitor::alert(0);
            g.fillRect(h.x, h.y, h.w, h.h - 1, theme::kError);
            g.setTextColor(TFT_WHITE);
            snprintf(text, sizeof(text), "ALERT: %s, channel %u", monitor::alertName(a.kind), a.channel);
            draw::fitted(g, text, h.x + 8, h.y + h.h / 2, static_cast<int16_t>(h.w - 16));
            return;
        }
        if (monitor::hopping()) {
            snprintf(text, sizeof(text), "All channels, now %u", monitor::channel());
        } else {
            snprintf(text, sizeof(text), "Channel %u", monitor::channel());
        }
        g.setTextColor(theme::kText);
        g.drawString(text, h.x + 8, h.y + h.h / 2);
        if (capture::running()) {
            snprintf(text, sizeof(text), "REC %lu KB", static_cast<unsigned long>(capture::bytes() / 1024));
            g.setTextDatum(lgfx::textdatum_t::middle_right);
            g.setTextColor(theme::kError);
            g.drawString(text, h.x + h.w - 8, h.y + h.h / 2);
        }
        g.drawFastHLine(h.x, h.y + h.h - 1, h.w, theme::kSeparator);
    }

    // Frames per second on each channel, on a logarithmic scale.
    void drawBars(Gfx& g, const Rect& r) {
        const int n = monitor::channelCount();
        uint32_t top = 50;
        for (int i = 0; i < n; ++i) top = monitor::channelRate(i) > top ? monitor::channelRate(i) : top;
        const float scale = std::log10(1.0f + top);
        const int16_t barsH = r.h - 14;
        const int16_t slot = static_cast<int16_t>(r.w / n);
        const int16_t barW = slot > 4 ? slot - 3 : slot;
        const int now = monitor::channelIndex(monitor::channel());
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        for (int i = 0; i < n; ++i) {
            const int16_t x = static_cast<int16_t>(r.x + i * slot);
            const uint32_t rate = monitor::channelRate(i);
            const int16_t h = rate == 0 ? 0 : static_cast<int16_t>(barsH * std::log10(1.0f + rate) / scale);
            g.fillRect(x, r.y + barsH - h, barW, h, i == now ? theme::kText : theme::kAccent);
            if (h == 0) g.drawFastHLine(x, r.y + barsH - 1, barW, theme::kSeparator);
            // Labels of every channel would touch: the odd ones at 2.4 GHz, every fourth with 5 GHz.
            if (n <= 13 ? i % 2 == 0 : i % 4 == 0) {
                char label[4];
                snprintf(label, sizeof(label), "%u", monitor::channelAt(i));
                g.setTextColor(i == now ? theme::kText : theme::kTextDim);
                g.drawString(label, x + barW / 2, r.y + barsH + 1);
            }
        }
        char text[24];
        snprintf(text, sizeof(text), "%lu/s", static_cast<unsigned long>(top));
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.setTextColor(theme::kTextFaint);
        g.drawString(text, r.x + r.w, r.y);
    }

    // Frames per second on the locked channel, the last 60 seconds.
    void drawHistory(Gfx& g, const Rect& r) {
        uint16_t v[monitor::kHistory];
        const int n = monitor::history(v, monitor::kHistory);
        uint32_t top = 10;
        for (int i = 0; i < n; ++i) top = v[i] > top ? v[i] : top;
        const int16_t h = r.h - 14;
        g.drawFastHLine(r.x, r.y + h, r.w, theme::kSeparator);
        const int16_t barW = static_cast<int16_t>(r.w / monitor::kHistory);
        for (int i = 0; i < n; ++i) {
            const int16_t x = static_cast<int16_t>(r.x + r.w - (n - i) * barW);
            const int16_t bh = static_cast<int16_t>(static_cast<uint32_t>(h) * v[i] / top);
            g.fillRect(x, r.y + h - bh, barW > 1 ? barW - 1 : 1, bh, theme::kAccent);
        }
        char text[24];
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextFaint);
        snprintf(text, sizeof(text), "%lu/s", static_cast<unsigned long>(top));
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(text, r.x + r.w, r.y);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(n ? "last 60 s" : "measuring...", r.x, r.y + h + 1);
    }

    void drawStats(Gfx& g, const Rect& a, const Rect& graph) {
        const monitor::Rates r = monitor::rates();
        char text[64];
        int16_t y = graph.y + graph.h + 4;
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setTextColor(theme::kText);
        snprintf(text, sizeof(text), "%lu/s   mgmt %lu  ctrl %lu  data %lu", static_cast<unsigned long>(r.total),
                 static_cast<unsigned long>(r.mgmt), static_cast<unsigned long>(r.ctrl), static_cast<unsigned long>(r.data));
        draw::fitted(g, text, 12, y, static_cast<int16_t>(a.w - 24));
        y += 18;
        g.setTextColor(r.deauths ? theme::kError : theme::kTextDim);
        snprintf(text, sizeof(text), "beacons %lu  probes %lu  deauth %lu", static_cast<unsigned long>(r.beacons),
                 static_cast<unsigned long>(r.probes), static_cast<unsigned long>(r.deauths));
        draw::fitted(g, text, 12, y, static_cast<int16_t>(a.w - 24));
        y += 22;
        if (monitor::alertCount() == 0) {
            g.setTextColor(theme::kTextDim);
            g.drawString("No alerts", 12, y);
        } else {
            g.setTextColor(theme::kWarning);
            snprintf(text, sizeof(text), "%d alert%s - tap to see", monitor::alertCount(),
                     monitor::alertCount() == 1 ? "" : "s");
            g.drawString(text, 12, y);
        }
    }

    void drawAlerts(Gfx& g) {
        const int n = monitor::alertCount();
        alertList_.place({list_.header().x, list_.header().y, list_.header().w,
                          static_cast<int16_t>(list_.footer().y + list_.footer().h - list_.header().y)});
        alertList_.clamp(n);
        const Rect& h = alertList_.header();
        char text[64], ago[16];
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        snprintf(text, sizeof(text), "Alerts, newest first (%d)", n);
        g.drawString(text, h.x + 8, h.y + h.h / 2);
        for (int v = 0; v < alertList_.rows() && alertList_.first() + v < n; ++v) {
            const monitor::Alert& a = monitor::alert(alertList_.first() + v);
            const Rect r = alertList_.row(v);
            agoText(a.at, ago, sizeof(ago));
            snprintf(text, sizeof(text), "%s, ch %u", monitor::alertName(a.kind), a.channel);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kWarning);
            draw::fitted(g, text, r.x + 8, r.y + 3, static_cast<int16_t>(r.w - 76));
            g.setFont(theme::kFontSmall);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.setTextColor(theme::kTextDim);
            g.drawString(ago, r.x + r.w - 4, r.y + 5);
            alertLine(a, text, sizeof(text));
            g.setTextDatum(lgfx::textdatum_t::top_left);
            draw::fitted(g, text, r.x + 8, r.y + 20, static_cast<int16_t>(r.w - 16));
            g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
        }
        alertList_.drawFrame(g, n);
        draw::arrowButton(g, alertList_.button(0, 3), true, alertList_.canPage(-1, n));
        draw::arrowButton(g, alertList_.button(1, 3), false, alertList_.canPage(+1, n));
        draw::button(g, alertList_.button(2, 3), "Back");
    }

    bool tapAlerts(int16_t x, int16_t y) {
        const int n = monitor::alertCount();
        if (alertList_.button(0, 3).contains(x, y)) return alertList_.page(-1, n);
        if (alertList_.button(1, 3).contains(x, y)) return alertList_.page(+1, n);
        if (alertList_.button(2, 3).contains(x, y)) {
            alerts_ = false;
            return true;
        }
        return false;
    }

    ListLayout list_;
    ListLayout alertList_;
    bool alerts_ = false;
    uint32_t lastDraw_ = 0;
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::MonitorScreen;
MANTIS_SCREEN(MonitorScreen)

#endif  // MANTIS_HAS_DISPLAY
