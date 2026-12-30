// Mantis - screen "Updates": the update over the air from smartilab.it, for both boards.
//
// One page, little text:
//   Internet connection - Wi-Fi or the cable on the C5. With Wi-Fi, the chosen network and whether it
//                         connected; Change opens a scan of the networks the S3 can join, the password goes
//                         in on the keyboard, and the network is tried at once and saved only if it works.
//   Current version     - and, after Check for updates, the answer in one line: "New version online:
//                         0.1.1", "Up to date", "No version online yet" or "Check failed" with the reason.
//   Install             - when there is a new version, after a confirmation that asks for the charger.
// The work runs in the update tool (tools/fwupdate) on its own task; this screen only shows it. While it
// installs, the screen cannot be left: another tool would take the radio the download runs on.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "mantis_version.h"
#include "tools/fwupdate/fwupdate.h"
#include "tools/netscan/netscan.h"
#include "ui/draw.h"
#include "ui/keyboard.h"
#include "ui/list.h"
#include "ui/screen.h"
#include "ui/theme.h"

namespace mantis::ui {

namespace {

using fwupdate::Board;
using fwupdate::Cable;
using fwupdate::Net;
using fwupdate::Phase;
using fwupdate::WifiState;

// "0.1.0+f2305b2-dirty" -> "0.1.0"
void shortVersion(const char* v, char* out, size_t n) {
    size_t k = 0;
    while (v[k] && v[k] != '+' && k + 1 < n) {
        out[k] = v[k];
        ++k;
    }
    out[k] = '\0';
}

class UpdateScreen : public Screen {
public:
    const char* title() const override { return "Updates"; }
    const char* subtitle() const override {
        const fwupdate::Status s = fwupdate::status();
        if (s.availableAtStart) {
            snprintf(sub_, sizeof(sub_), "New version online: %s", newest(s));
            return sub_;
        }
        return "New versions from smartilab.it";
    }
    const char* icon() const override { return "system"; }
    const char* section() const override { return "Updates"; }  // a single-tool function: opens directly
    uint16_t order() const override { return 20; }

    void enter() override {
        view_ = View::Main;
        lastDraw_ = 0;
    }
    // The focus ring starts on the network in use (Wi-Fi is the first control, Cable the second).
    uint8_t initialFocus() const override { return fwupdate::net() == Net::Lan ? 1 : 0; }

    bool update() override {
        const uint32_t now = millis();
        const fwupdate::Status s = fwupdate::status();
        const bool busy = fwupdate::busy();
        // The progress is not in it: redrawn at each 4 KB, the page took the S3's app over the link at half the
        // speed (19 redraws a second held up the link's receive interrupt, and pieces were lost).
        const uint32_t sig = static_cast<uint32_t>(s.phase) * 7919u + static_cast<uint32_t>(s.wifi) * 131u +
                             static_cast<uint32_t>(s.cable) * 17u + (busy ? 1u : 0u);
        // While a job runs: four times a second (the spinner, the progress); otherwise when something changes.
        if (sig != lastSig_ || (busy && now - lastDraw_ >= 250)) {
            lastSig_ = sig;
            lastDraw_ = now;
            return true;
        }
        return false;
    }

    // No leaving while it installs: another screen could take the radio the download runs on.
    bool back() override {
        if (installing()) return true;
        if (view_ == View::Pass) {
            view_ = View::Pick;
            return true;
        }
        if (view_ != View::Main) {
            if (view_ == View::Joined && fwupdate::status().wifi == WifiState::Failed) {
                fwupdate::forgetWifiTry();
                view_ = View::Pick;
            } else {
                view_ = View::Main;
            }
            return true;
        }
        return false;
    }
    bool subView() const override { return view_ != View::Main || installing(); }

    bool buttons(uint8_t fired) override {
        if (view_ != View::Pass) return false;
        const Keyboard::Result r = kb_.buttons(fired);  // the keyboard drives itself with the joystick
        if (r == Keyboard::Result::Done || r == Keyboard::Result::Cancel) finishKeyboard(r);
        return true;
    }

    void draw(Gfx& g, const Rect& a) override {
        const fwupdate::Status s = fwupdate::status();
        switch (view_) {
            case View::Pass: kb_.draw(g, a); return;
            case View::Pick: drawPick(g, a, s); return;
            case View::Joined: drawJoined(g, a, s); return;
            case View::Confirm: drawConfirm(g, a, s); return;
            case View::Notes: drawNotes(g, a, s); return;
            default: drawMain(g, a, s); return;
        }
    }

    bool tap(int16_t x, int16_t y, const Rect& a) override {
        const fwupdate::Status s = fwupdate::status();
        switch (view_) {
            case View::Pass: {
                const Keyboard::Result r = kb_.tap(x, y, a);
                if (r == Keyboard::Result::None) return false;
                if (r != Keyboard::Result::Changed) finishKeyboard(r);
                return true;
            }
            case View::Pick: return tapPick(x, y, a);
            case View::Joined: return tapJoined(x, y, a, s);
            case View::Confirm:
                if (bigBtn(a, 0).contains(x, y)) {
                    fwupdate::startInstall();
                    view_ = View::Main;
                    return true;
                }
                if (bigBtn(a, 1).contains(x, y)) {
                    view_ = View::Main;
                    return true;
                }
                return false;
            case View::Notes: return tapNotes(x, y, a);
            default: break;
        }
        if (fwupdate::busy()) return false;
        if (wifiBtn(a).contains(x, y)) {
            fwupdate::setNet(Net::Wifi);
            return true;
        }
        if (lanBtn(a).contains(x, y)) {
            fwupdate::setNet(Net::Lan);
            return true;
        }
        if (fwupdate::net() == Net::Wifi && changeBtn(a).contains(x, y)) {
            openPick();
            return true;
        }
        if (checkBtn(a).contains(x, y)) {
            if (fwupdate::net() == Net::Wifi && !netscan::hasCreds()) openPick();  // a network first
            else fwupdate::startCheck(fwupdate::net());
            return true;
        }
        if (installable(s) && installBtn(a).contains(x, y)) {
            view_ = View::Confirm;
            return true;
        }
        if (installable(s) && hasNotes(s) && notesBtn(a).contains(x, y)) {
            view_ = View::Notes;
            notesPage_ = 0;
            return true;
        }
        if (autoBtn(a).contains(x, y)) {
            fwupdate::setCheckAtStart(!fwupdate::checkAtStart());
            return true;
        }
        return false;
    }

private:
    enum class View : uint8_t { Main, Pick, Pass, Joined, Confirm, Notes };

    static bool installing() {
        const fwupdate::Status s = fwupdate::status();
        return fwupdate::busy() && (s.phase == Phase::Installing || s.phase == Phase::Restarting);
    }
    static bool installable(const fwupdate::Status& s) {
        return s.phase == Phase::Checked && s.installable;
    }
    static bool hasNotes(const fwupdate::Status& s) { return s.s3.notes[0] != '\0' || s.c5.notes[0] != '\0'; }
    static const char* newest(const fwupdate::Status& s) {
        return s.s3.state == Board::Available || s.s3.state == Board::NeedsPc ? s.s3.latest : s.c5.latest;
    }

    // ---- the page ----

    void drawMain(Gfx& g, const Rect& a, const fwupdate::Status& s) {
        const int16_t x = 8;
        const int16_t w = static_cast<int16_t>(a.w - 16);
        const bool busy = fwupdate::busy();
        const Net net = fwupdate::net();
        g.setTextDatum(lgfx::textdatum_t::top_left);

        // Internet connection.
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        g.drawString("Internet connection", x, static_cast<int16_t>(a.y + 1));
        segment(g, wifiBtn(a), "Wi-Fi", net == Net::Wifi, !busy);
        segment(g, lanBtn(a), "Cable", net == Net::Lan, !busy);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        char name[48], state[64];
        uint16_t stateColor = theme::kTextDim;
        int markState = 0;  // 1 a green tick, -1 a red cross, 0 none
        if (net == Net::Wifi) {
            snprintf(name, sizeof(name), "%s", netscan::hasCreds() ? netscan::savedSsid() : "No network");
            switch (s.wifi) {
                case WifiState::Online:
                    snprintf(state, sizeof(state), "Internet OK");
                    stateColor = theme::kAccent;
                    markState = 1;
                    break;
                case WifiState::Joined: snprintf(state, sizeof(state), "Connected"); stateColor = theme::kAccent; break;
                case WifiState::Joining: snprintf(state, sizeof(state), "%s", s.wifiMsg); stateColor = theme::kText; break;
                case WifiState::NoInternet:
                case WifiState::Failed:
                    snprintf(state, sizeof(state), "%s", s.wifiMsg);
                    stateColor = theme::kError;
                    markState = -1;
                    break;
                default: snprintf(state, sizeof(state), "%s", netscan::hasCreds() ? "Saved" : "Tap Change"); break;
            }
            draw::button(g, changeBtn(a), "Change", !busy);
            g.setTextDatum(lgfx::textdatum_t::top_left);
        } else {
            snprintf(name, sizeof(name), "C5 Ethernet");
            switch (s.cable) {
                case Cable::Up:
                    snprintf(state, sizeof(state), "Connected");
                    stateColor = theme::kAccent;
                    markState = 1;
                    break;
                case Cable::NoCable: snprintf(state, sizeof(state), "No cable plugged in"); stateColor = theme::kError; break;
                case Cable::NoAddress: snprintf(state, sizeof(state), "No address from the network"); stateColor = theme::kError; break;
                case Cable::NoC5: snprintf(state, sizeof(state), "The C5 does not answer"); stateColor = theme::kError; break;
                default: snprintf(state, sizeof(state), "Plug the cable in, nothing to set"); break;
            }
        }
        const int16_t mx = markState != 0 ? 22 : 0;  // room for the mark
        const int16_t nameW = static_cast<int16_t>((net == Net::Wifi ? w - 76 : w) - mx);
        if (markState != 0) mark(g, static_cast<int16_t>(x + 9), static_cast<int16_t>(a.y + 75), 9, markState > 0);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontText);  // the regular font: a name's "_" shows as it is
        g.setTextColor(theme::kText);
        draw::fitted(g, name, static_cast<int16_t>(x + mx), static_cast<int16_t>(a.y + 58), nameW);
        g.setFont(theme::kFontSmall);
        g.setTextColor(stateColor);
        draw::fitted(g, state, static_cast<int16_t>(x + mx), static_cast<int16_t>(a.y + 78), nameW);

        g.drawFastHLine(x, static_cast<int16_t>(a.y + 98), w, theme::kSeparator);

        // The version (the two boards run the same one: an update installs both). If the C5 alone turns out
        // to be behind, its own: "New version online" next to the version already on the S3 says nothing.
        char cur[24];
        const bool c5Behind = installable(s) && s.s3.state != Board::Available;
        shortVersion(c5Behind ? s.c5.current : MANTIS_VERSION_FULL, cur, sizeof(cur));
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kTextDim);
        g.drawString("Current version", x, static_cast<int16_t>(a.y + 106));
        g.setTextColor(theme::kText);
        g.setTextDatum(lgfx::textdatum_t::top_right);
        g.drawString(cur, static_cast<int16_t>(x + w), static_cast<int16_t>(a.y + 106));
        g.setTextDatum(lgfx::textdatum_t::top_left);

        if (!busy) draw::button(g, checkBtn(a), "Check for updates");
        drawAnswer(g, a, s, busy);

        if (!busy) {
            if (installable(s)) {
                char inst[32];
                snprintf(inst, sizeof(inst), "Install %s", newest(s));
                draw::button(g, installBtn(a), inst);
                if (hasNotes(s)) draw::button(g, notesBtn(a), "News");
            }
            char autoLabel[32];
            snprintf(autoLabel, sizeof(autoLabel), "Check at start: %s", fwupdate::checkAtStart() ? "On" : "Off");
            draw::button(g, autoBtn(a), autoLabel);
        }
    }

    // The answer of the check, or what the job is doing.
    void drawAnswer(Gfx& g, const Rect& a, const fwupdate::Status& s, bool busy) {
        const int16_t x = 8;
        const int16_t w = static_cast<int16_t>(a.w - 16);
        int16_t y = static_cast<int16_t>(busy ? a.y + 146 : a.y + 184);
        char head[48] = "";
        char line[96] = "";
        uint16_t color = theme::kText;
        const bool installingNow = s.phase == Phase::Installing || s.phase == Phase::Restarting;
        if (busy) {
            if (installingNow) snprintf(head, sizeof(head), "Installing %s", newest(s));
            else snprintf(head, sizeof(head), "Checking...");
            color = installingNow ? theme::kWarning : theme::kText;
            snprintf(line, sizeof(line), "%s", s.step);
        } else if (s.phase == Phase::Failed) {
            snprintf(head, sizeof(head), "Check failed");
            color = theme::kError;
            snprintf(line, sizeof(line), "%s", s.message);
        } else if (s.phase == Phase::Checked) {
            if (s.s3.state == Board::NeedsPc || s.c5.state == Board::NeedsPc) {
                snprintf(head, sizeof(head), "New version online: %s", newest(s));
                color = theme::kWarning;
                snprintf(line, sizeof(line), "Install it from the PC: smartilab.it/firmware");
            } else if (s.installable) {
                snprintf(head, sizeof(head), "New version online: %s", newest(s));
                color = theme::kAccent;
            } else if (s.s3.state == Board::Error || s.c5.state == Board::Error) {
                snprintf(head, sizeof(head), "Check failed");
                color = theme::kError;
                snprintf(line, sizeof(line), "%s", s.s3.state == Board::Error ? s.s3.reason : s.c5.reason);
            } else if (s.s3.state == Board::NotReleased || s.c5.state == Board::NotReleased) {
                snprintf(head, sizeof(head), "No version online yet");
                color = theme::kTextDim;
            } else {
                snprintf(head, sizeof(head), "Up to date");
                color = theme::kAccent;
            }
        }
        if (head[0] == '\0') return;  // not checked yet
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(color);
        draw::fitted(g, head, x, y, busy ? static_cast<int16_t>(w - 22) : w);
        if (busy) draw::spinner(g, static_cast<int16_t>(x + w - 9), static_cast<int16_t>(y + 8), 7, theme::kAccent);
        y = static_cast<int16_t>(y + 22);
        if (line[0]) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kText);
            y = draw::wrapped(g, line, x, y, w, 15);
        }
        if (busy && s.total > 0) {  // the progress of the step
            y = static_cast<int16_t>(y + 4);
            g.drawRect(x, y, w, 12, theme::kTextFaint);
            const int32_t fill = static_cast<int32_t>((static_cast<uint64_t>(s.done) * (w - 2)) / s.total);
            g.fillRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), static_cast<int16_t>(fill), 10,
                       theme::kAccent);
            y = static_cast<int16_t>(y + 18);
        }
        if (busy && installingNow) {
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kWarning);
            draw::wrapped(g, "Keep the charger in and do not switch off.", x, y, w, 15);
        }
    }

    // ---- choosing the Wi-Fi network ----

    void openPick() {
        view_ = View::Pick;
        list_.reset();
        fwupdate::startScan();
    }

    int pickRows() const { return fwupdate::scanCount() + 1; }  // the networks, then "Hidden network"

    void drawPick(Gfx& g, const Rect& a, const fwupdate::Status& s) {
        list_.place(a);
        const bool scanning = s.wifi == WifiState::Scanning;
        const int rows = scanning ? 0 : pickRows();
        list_.clamp(rows);
        const Rect& h = list_.header();
        g.setFont(theme::kFontSmall);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setTextColor(theme::kText);
        g.drawString("Choose the Wi-Fi network", h.x + 8, h.y + h.h / 2);
        if (scanning) {
            draw::busySpinner(g, h);
            g.setTextDatum(lgfx::textdatum_t::top_left);
            g.setTextColor(theme::kTextDim);
            g.drawString("Looking for networks...", list_.row(0).x + 8, list_.row(0).y + 10);
        }
        for (int v = 0; v < list_.rows() && list_.first() + v < rows; ++v) drawNetRow(g, list_.row(v), list_.first() + v);
        list_.drawFrame(g, rows);
        draw::arrowButton(g, list_.button(0, 3), true, list_.canPage(-1, rows));
        draw::arrowButton(g, list_.button(1, 3), false, list_.canPage(+1, rows));
        draw::button(g, list_.button(2, 3), "Rescan", !scanning && !fwupdate::busy());
    }

    void drawNetRow(Gfx& g, const Rect& r, int row) {
        draw::addControl(r);
        g.setTextDatum(lgfx::textdatum_t::middle_left);
        g.setFont(theme::kFontText);
        fwupdate::WifiNet n;
        if (!fwupdate::scanAt(row, n)) {
            g.setTextColor(theme::kTextDim);
            g.drawString("Hidden network...", r.x + 8, r.y + r.h / 2);
        } else {
            const bool saved = netscan::hasCreds() && strcmp(n.ssid, netscan::savedSsid()) == 0;
            g.setTextColor(saved ? theme::kAccent : theme::kText);
            draw::fitted(g, n.ssid, r.x + 8, r.y + r.h / 2, static_cast<int16_t>(r.w - 80));
            if (n.open || n.band5) {
                g.setFont(theme::kFontSmall);
                g.setTextColor(theme::kTextDim);
                g.setTextDatum(lgfx::textdatum_t::middle_right);
                const char* tag = n.band5 ? (n.open ? "5G open" : "5 GHz") : "open";
                g.drawString(tag, static_cast<int16_t>(r.x + r.w - 36), r.y + r.h / 2);
            }
            draw::signalBars(g, static_cast<int16_t>(r.x + r.w - 28), static_cast<int16_t>(r.y + r.h - 9), n.rssi, false);
        }
        g.drawFastHLine(r.x + 6, r.y + r.h - 1, r.w - 12, theme::kSeparator);
    }

    bool tapPick(int16_t x, int16_t y, const Rect& a) {
        list_.place(a);
        if (fwupdate::status().wifi == WifiState::Scanning) return false;
        const int rows = pickRows();
        if (list_.button(0, 3).contains(x, y)) return list_.page(-1, rows);
        if (list_.button(1, 3).contains(x, y)) return list_.page(+1, rows);
        if (list_.button(2, 3).contains(x, y)) {
            if (!fwupdate::busy()) fwupdate::startScan();
            return true;
        }
        const int row = list_.hit(x, y, rows);
        if (row < 0) return false;
        fwupdate::WifiNet n;
        if (!fwupdate::scanAt(row, n)) {  // a hidden network: its name first
            askingName_ = true;
            view_ = View::Pass;
            kb_.open("Name of the hidden network", "", 32);
            return true;
        }
        snprintf(ssid_, sizeof(ssid_), "%s", n.ssid);
        if (n.open) {
            fwupdate::startJoin(ssid_, "");
            view_ = View::Joined;
        } else {
            askPassword();
        }
        return true;
    }

    void askPassword() {
        char prompt[64];
        snprintf(prompt, sizeof(prompt), "Password of %s", ssid_);
        askingName_ = false;
        view_ = View::Pass;
        kb_.open(prompt, "", 63, true);
    }

    void finishKeyboard(Keyboard::Result r) {
        if (r != Keyboard::Result::Done) {
            view_ = View::Pick;
            return;
        }
        if (askingName_) {  // the hidden network's name: now its password
            snprintf(ssid_, sizeof(ssid_), "%s", kb_.text());
            if (ssid_[0] == '\0') view_ = View::Pick;
            else askPassword();
            return;
        }
        fwupdate::startJoin(ssid_, kb_.text());
        view_ = View::Joined;
    }

    // The try: connecting, then connected (and saved) or why not.
    void drawJoined(Gfx& g, const Rect& a, const fwupdate::Status& s) {
        const int16_t x = 12;
        const int16_t w = static_cast<int16_t>(a.w - 24);
        int16_t y = static_cast<int16_t>(a.y + 30);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        if (s.wifi == WifiState::Joining || fwupdate::busy()) {
            draw::spinner(g, static_cast<int16_t>(a.w / 2), static_cast<int16_t>(y + 20), 14, theme::kAccent);
            g.setFont(theme::kFontText);
            g.setTextColor(theme::kText);
            draw::wrapped(g, s.wifiMsg[0] ? s.wifiMsg : "Connecting...", x, static_cast<int16_t>(y + 52), w, 20);
            return;
        }
        // The Wi-Fi took the password (Online, NoInternet), and the internet answered (Online).
        const bool wifiOk = s.wifi == WifiState::Online || s.wifi == WifiState::NoInternet || s.wifi == WifiState::Joined;
        const bool ok = s.wifi == WifiState::Online;
        mark(g, static_cast<int16_t>(a.w / 2), static_cast<int16_t>(a.y + 40), 26, ok);
        y = static_cast<int16_t>(a.y + 76);
        g.setTextDatum(lgfx::textdatum_t::top_center);
        g.setFont(theme::kFontBold);
        g.setTextColor(ok ? theme::kAccent : theme::kError);
        g.drawString(ok ? "Connected" : "Not connected", static_cast<int16_t>(a.w / 2), y);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kText);
        g.drawString(ssid_, static_cast<int16_t>(a.w / 2), static_cast<int16_t>(y + 24));
        g.setTextDatum(lgfx::textdatum_t::top_left);
        y = static_cast<int16_t>(y + 56);
        mark(g, static_cast<int16_t>(x + 8), static_cast<int16_t>(y + 8), 8, wifiOk);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kText);
        draw::wrapped(g, wifiOk ? "Wi-Fi password accepted" : s.wifiMsg, static_cast<int16_t>(x + 22), y,
                      static_cast<int16_t>(w - 22), 15);
        if (wifiOk) {
            y = static_cast<int16_t>(y + 24);
            mark(g, static_cast<int16_t>(x + 8), static_cast<int16_t>(y + 8), 8, ok);
            draw::wrapped(g, ok ? "Internet reachable" : s.wifiMsg, static_cast<int16_t>(x + 22), y,
                          static_cast<int16_t>(w - 22), 15);
        }
        if (ok || wifiOk) {
            draw::button(g, bigBtn(a, 1), "OK");
        } else {
            draw::button(g, bigBtn(a, 0), "Try again");
            draw::button(g, bigBtn(a, 1), "Other network");
        }
    }

    bool tapJoined(int16_t x, int16_t y, const Rect& a, const fwupdate::Status& s) {
        if (s.wifi == WifiState::Joining || fwupdate::busy()) return false;
        if (s.wifi == WifiState::Online || s.wifi == WifiState::NoInternet || s.wifi == WifiState::Joined) {
            if (!bigBtn(a, 1).contains(x, y)) return false;  // the network is saved: back to the page
            view_ = View::Main;
            return true;
        }
        if (bigBtn(a, 0).contains(x, y)) {
            fwupdate::forgetWifiTry();
            askPassword();
            return true;
        }
        if (bigBtn(a, 1).contains(x, y)) {
            fwupdate::forgetWifiTry();
            view_ = View::Pick;
            return true;
        }
        return false;
    }

    // ---- confirm, news ----

    void drawConfirm(Gfx& g, const Rect& a, const fwupdate::Status& s) {
        const int16_t x = 12;
        const int16_t w = static_cast<int16_t>(a.w - 24);
        int16_t y = static_cast<int16_t>(a.y + 14);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kText);
        char head[48];
        snprintf(head, sizeof(head), "Install %s?", newest(s));
        g.drawString(head, x, y);
        g.setFont(theme::kFontText);
        g.setTextColor(theme::kWarning);
        y = draw::wrapped(g, "Connect the charger to the LiPo module first.", x, static_cast<int16_t>(y + 34), w, 20);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::wrapped(g, "About five minutes; the device restarts at the end.", x, static_cast<int16_t>(y + 10), w, 16);
        draw::button(g, bigBtn(a, 0), "Install");
        draw::button(g, bigBtn(a, 1), "Cancel");
    }

    // The news, one paragraph each with a dash in front, a page of whole lines at a time: all of it is drawn,
    // moved up by the pages already read, in a window that ends above the buttons.
    void drawNotes(Gfx& g, const Rect& a, const fwupdate::Status& s) {
        constexpr int16_t kPitch = 15;
        const int16_t x = 12;
        const int16_t w = static_cast<int16_t>(a.w - 24);
        const int16_t top = static_cast<int16_t>(a.y + 34);
        const int16_t pageH = static_cast<int16_t>((bigBtn(a, 1).y - 6 - top) / kPitch * kPitch);
        const fwupdate::BoardStatus& b = s.s3.notes[0] ? s.s3 : s.c5;
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kText);
        g.setClipRect(x, top + 1, w, pageH);  // the font is 16 px high on a 15 px pitch, its first row empty
        const int16_t y0 = static_cast<int16_t>(top - notesPage_ * pageH);
        int16_t y = y0;
        const char* p = b.notes;
        while (*p) {
            const char* e = strchr(p, '\n');
            const size_t n = e ? static_cast<size_t>(e - p) : strlen(p);
            char item[sizeof(b.notes) + 2];
            snprintf(item, sizeof(item), "- %.*s", static_cast<int>(n), p);
            y = draw::wrapped(g, item, x, y, w, kPitch);
            p = e ? e + 1 : p + n;
        }
        g.clearClipRect();
        notesPages_ = (y - y0 + pageH - 1) / pageH;

        g.setFont(theme::kFontBold);
        g.setTextColor(theme::kAccent);
        char head[40];
        snprintf(head, sizeof(head), "What is new in %s", b.latest);
        g.drawString(head, x, static_cast<int16_t>(a.y + 10));
        if (notesPages_ > 1) {
            char page[24];
            snprintf(page, sizeof(page), "%d/%d", notesPage_ + 1, notesPages_);
            g.setFont(theme::kFontSmall);
            g.setTextColor(theme::kTextDim);
            g.setTextDatum(lgfx::textdatum_t::top_right);
            g.drawString(page, static_cast<int16_t>(x + w), static_cast<int16_t>(a.y + 11));
            draw::button(g, halfBtn(a, 0), "Back");
            draw::button(g, halfBtn(a, 1), "More");
        } else {
            draw::button(g, bigBtn(a, 1), "Back");
        }
    }

    // More goes round: after the last page, the first.
    bool tapNotes(int16_t x, int16_t y, const Rect& a) {
        if (notesPages_ > 1 && halfBtn(a, 1).contains(x, y)) {
            notesPage_ = (notesPage_ + 1) % notesPages_;
            return true;
        }
        if (!bigBtn(a, 1).contains(x, y)) return false;
        view_ = View::Main;
        return true;
    }

    // A filled circle with a tick (ok) or a cross.
    static void mark(Gfx& g, int16_t cx, int16_t cy, int16_t r, bool ok) {
        g.fillCircle(cx, cy, r, ok ? theme::kAccent : theme::kError);
        const float t = r >= 16 ? 4.0f : 1.6f;
        const uint16_t ink = theme::kBackground;
        if (ok) {
            g.drawWideLine(cx - r * 0.45f, cy + r * 0.02f, cx - r * 0.1f, cy + r * 0.38f, t, ink);
            g.drawWideLine(cx - r * 0.1f, cy + r * 0.38f, cx + r * 0.5f, cy - r * 0.35f, t, ink);
        } else {
            g.drawWideLine(cx - r * 0.38f, cy - r * 0.38f, cx + r * 0.38f, cy + r * 0.38f, t, ink);
            g.drawWideLine(cx - r * 0.38f, cy + r * 0.38f, cx + r * 0.38f, cy - r * 0.38f, t, ink);
        }
    }

    // A two-way switch half: filled when chosen.
    void segment(Gfx& g, const Rect& r, const char* text, bool on, bool enabled) {
        if (on) {
            g.fillRoundRect(r.x, r.y, r.w, r.h, 6, enabled ? theme::kAccent : theme::kOnAccentDim);
            g.setFont(theme::kFontBold);
            g.setTextColor(theme::kOnAccent);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            g.drawString(text, static_cast<int16_t>(r.x + r.w / 2), static_cast<int16_t>(r.y + r.h / 2));
            g.setTextDatum(lgfx::textdatum_t::top_left);
            // Like draw::button, a focus stop only when it can be used: while a job runs the page has no
            // stop at all, so the joystick ring stays where it was (on Check) instead of jumping back.
            if (enabled) draw::addControl(r);
        } else {
            draw::button(g, r, text, enabled);
        }
    }

    Rect half(const Rect& a, int i, int16_t y, int16_t h) const {
        const int16_t w = static_cast<int16_t>((a.w - 16 - 6) / 2);
        return {static_cast<int16_t>(8 + i * (w + 6)), static_cast<int16_t>(a.y + y), w, h};
    }
    Rect wifiBtn(const Rect& a) const { return half(a, 0, 22, 28); }
    Rect lanBtn(const Rect& a) const { return half(a, 1, 22, 28); }
    Rect changeBtn(const Rect& a) const {
        return {static_cast<int16_t>(a.w - 8 - 70), static_cast<int16_t>(a.y + 58), 70, 34};
    }
    Rect checkBtn(const Rect& a) const {
        return {8, static_cast<int16_t>(a.y + 142), static_cast<int16_t>(a.w - 16), 34};
    }
    Rect installBtn(const Rect& a) const {
        return {8, static_cast<int16_t>(a.y + 210), static_cast<int16_t>(a.w - 16 - 76), 32};
    }
    Rect notesBtn(const Rect& a) const {
        return {static_cast<int16_t>(a.w - 8 - 70), static_cast<int16_t>(a.y + 210), 70, 32};
    }
    Rect autoBtn(const Rect& a) const {
        return {8, static_cast<int16_t>(a.y + 248), static_cast<int16_t>(a.w - 16), 26};
    }
    // The two big buttons at the bottom of a sub-view: 0 above, 1 below.
    Rect bigBtn(const Rect& a, int i) const {
        return {12, static_cast<int16_t>(a.y + a.h - (i == 0 ? 96 : 48)), static_cast<int16_t>(a.w - 24), 40};
    }

    // The lower big button split in two: 0 left, 1 right.
    Rect halfBtn(const Rect& a, int i) const {
        const Rect b = bigBtn(a, 1);
        const int16_t w = static_cast<int16_t>((b.w - 8) / 2);
        return {static_cast<int16_t>(b.x + i * (w + 8)), b.y, w, b.h};
    }

    View view_ = View::Main;
    int notesPage_ = 0;   // the page of the news shown
    int notesPages_ = 1;  // how many there are, as last drawn
    ListLayout list_;
    Keyboard kb_;
    char ssid_[33] = "";
    bool askingName_ = false;
    uint32_t lastSig_ = 0;
    uint32_t lastDraw_ = 0;
    mutable char sub_[48] = "";
};

}  // namespace

}  // namespace mantis::ui

using mantis::ui::UpdateScreen;
MANTIS_SCREEN(UpdateScreen)

#endif  // MANTIS_HAS_DISPLAY
