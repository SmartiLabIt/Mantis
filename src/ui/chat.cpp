// Mantis - the chat look shared by every messaging tool. See chat.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/chat.h"

#include <Arduino.h>

#include <cctype>
#include <cstdio>
#include <cstring>

#include "ui/draw.h"
#include "ui/theme.h"

namespace mantis::ui::chat {

namespace {

constexpr int16_t kPad = 6;
constexpr int16_t kAvatarR = 11;
constexpr int16_t kSide = kPad + 2 * kAvatarR + kPad;  // the avatar's column
constexpr int16_t kLineH = 16;
constexpr int16_t kHeadH = 22;                         // name and time
constexpr int16_t kMetaH = 16;                         // signal or state
constexpr int16_t kGap = 5;                            // between cards
constexpr int kMaxLines = 8;

const uint16_t kPalette[] = {
    theme::rgb(0xBB, 0xFA, 0x15), theme::rgb(0x22, 0xD3, 0xEE), theme::rgb(0x50, 0x96, 0xFF),
    theme::rgb(0xFF, 0xAA, 0x00), theme::rgb(0xC0, 0x84, 0xFC), theme::rgb(0xF4, 0x72, 0xB6),
    theme::rgb(0xFA, 0xCC, 0x15), theme::rgb(0x34, 0xD3, 0x99),
};

// Word-wrap `text` to `maxW` pixels with the current font: the start and length of each line.
int wrapLines(Gfx& g, const char* text, int16_t maxW, const char* starts[], int lens[], int maxLines) {
    int n = 0;
    const char* p = text;
    char buf[210];
    while (*p != '\0' && n < maxLines) {
        while (*p == ' ') ++p;
        if (*p == '\0') break;
        int len = 0, lastSpace = -1;
        for (;;) {
            if (p[len] == '\0') break;
            const int next = len + 1;
            if (next >= static_cast<int>(sizeof(buf))) break;
            memcpy(buf, p, next);
            buf[next] = '\0';
            if (g.textWidth(buf) > maxW) break;
            if (p[len] == ' ') lastSpace = len;
            len = next;
        }
        if (len == 0) len = 1;
        else if (p[len] != '\0' && p[len] != ' ' && lastSpace > 0) len = lastSpace;
        starts[n] = p;
        lens[n] = len;
        ++n;
        p += len;
    }
    return n;
}

// Five rising bars for a LoRa signal (LoRa is heard far below Wi-Fi levels).
void loraBars(Gfx& g, int16_t x, int16_t yBottom, int rssi, int snr) {
    int level = rssi >= -80 ? 5 : rssi >= -92 ? 4 : rssi >= -102 ? 3 : rssi >= -110 ? 2 : 1;
    if (snr < -10 && level > 1) --level;
    for (int i = 0; i < 5; ++i) {
        const int16_t h = static_cast<int16_t>(3 + i * 2);
        g.fillRect(static_cast<int16_t>(x + i * 3), static_cast<int16_t>(yBottom - h), 2, h,
                   i < level ? theme::kAccent : theme::kSeparator);
    }
}

void textWidth(const Card& c, int16_t w, int16_t& x0, int16_t& tw) {
    x0 = c.mine ? kPad + 2 : kSide;
    tw = static_cast<int16_t>(w - kSide - (c.mine ? kPad + 2 : kPad));
}

}  // namespace

uint16_t colorFor(const char* name) {
    uint32_t h = 2166136261u;
    for (const char* p = name ? name : ""; *p; ++p) {
        h ^= static_cast<uint8_t>(*p);
        h *= 16777619u;
    }
    return kPalette[h % (sizeof(kPalette) / sizeof(kPalette[0]))];
}

void initialsOf(const char* name, char out[3]) {
    out[0] = out[1] = out[2] = '\0';
    int n = 0;
    bool wordStart = true;
    for (const char* p = name ? name : ""; *p && n < 2; ++p) {
        const unsigned char ch = static_cast<unsigned char>(*p);
        if (!isalnum(ch)) {
            wordStart = true;
            continue;
        }
        if (wordStart) {
            out[n++] = static_cast<char>(toupper(ch));
            wordStart = false;
        }
    }
    if (n == 1) {  // one word: its first two letters
        for (const char* p = name; *p; ++p) {
            const unsigned char ch = static_cast<unsigned char>(*p);
            if (isalnum(ch) && static_cast<char>(toupper(ch)) == out[0]) {
                for (const char* q = p + 1; *q; ++q)
                    if (isalnum(static_cast<unsigned char>(*q))) {
                        out[1] = static_cast<char>(tolower(static_cast<unsigned char>(*q)));
                        break;
                    }
                break;
            }
        }
    }
    if (out[0] == '\0') out[0] = '?';
}

void avatar(Gfx& g, int16_t cx, int16_t cy, int16_t r, const char* name, uint16_t colour) {
    g.fillCircle(cx, cy, r, colour);
    char ini[3];
    if (name && name[0] == '#' && name[1] == '\0') {
        ini[0] = '#';
        ini[1] = '\0';
    } else {
        initialsOf(name, ini);
    }
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kBackground);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString(ini, cx, static_cast<int16_t>(cy + 1));
}

int16_t cardHeight(Gfx& g, const Card& c, int16_t w) {
    int16_t x0, tw;
    textWidth(c, w, x0, tw);
    g.setFont(theme::kFontSmall);
    const char* starts[kMaxLines];
    int lens[kMaxLines];
    int lines = wrapLines(g, c.text ? c.text : "", tw, starts, lens, kMaxLines);
    if (lines == 0) lines = 1;
    const bool meta = c.mine ? (c.status && c.status[0]) : c.showSignal;
    return static_cast<int16_t>(kHeadH + lines * kLineH + (meta ? kMetaH : 0) + kPad);
}

void drawCard(Gfx& g, const Card& c, int16_t x, int16_t y, int16_t w) {
    const int16_t h = cardHeight(g, c, w);
    const uint16_t colour = colorFor(c.name);
    g.fillRoundRect(x, y, w, h, 8, c.mine ? theme::kPanelSel : theme::kPanel);
    const int16_t acx = static_cast<int16_t>(c.mine ? x + w - kPad - kAvatarR : x + kPad + kAvatarR);
    avatar(g, acx, static_cast<int16_t>(y + kPad + kAvatarR), kAvatarR, c.name, colour);

    int16_t x0, tw;
    textWidth(c, w, x0, tw);
    x0 = static_cast<int16_t>(x + x0);
    const int16_t right = static_cast<int16_t>(x0 + tw);
    // first line: the name, and the time (with the tag) on the right
    char when[40];
    if (c.tag && c.tag[0] && c.time && c.time[0]) snprintf(when, sizeof(when), "%s  %s", c.tag, c.time);
    else snprintf(when, sizeof(when), "%s", (c.tag && c.tag[0]) ? c.tag : (c.time ? c.time : ""));
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::top_right);
    g.drawString(when, right, static_cast<int16_t>(y + 5));
    const int16_t ww = static_cast<int16_t>(g.textWidth(when) + 8);
    g.setFont(theme::kFontBold);
    g.setTextColor(colour);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    draw::fitted(g, c.name, x0, static_cast<int16_t>(y + 4), static_cast<int16_t>(tw - ww));
    // the text
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kText);
    const char* starts[kMaxLines];
    int lens[kMaxLines];
    const int lines = wrapLines(g, c.text ? c.text : "", tw, starts, lens, kMaxLines);
    char line[210];
    for (int k = 0; k < lines; ++k) {
        const int m = lens[k] < static_cast<int>(sizeof(line)) - 1 ? lens[k] : static_cast<int>(sizeof(line)) - 1;
        memcpy(line, starts[k], m);
        line[m] = '\0';
        g.drawString(line, x0, static_cast<int16_t>(y + kHeadH + k * kLineH));
    }
    // the last line: signal, or what became of ours
    const int16_t my = static_cast<int16_t>(y + kHeadH + (lines ? lines : 1) * kLineH + 1);
    if (c.mine && c.status && c.status[0]) {
        g.setTextColor(c.statusColor ? c.statusColor : theme::kTextDim);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        draw::fitted(g, c.status, x0, my, tw);
    } else if (!c.mine && c.showSignal) {
        loraBars(g, x0, static_cast<int16_t>(my + 12), c.rssi, c.snr);
        char sig[16];
        snprintf(sig, sizeof(sig), "%d dBm", c.rssi);
        g.setTextColor(theme::kAccent);
        g.setTextDatum(lgfx::textdatum_t::top_left);
        g.drawString(sig, static_cast<int16_t>(x0 + 19), my);
    }
}

bool drawThread(Gfx& g, const Rect& area, int count, int scroll, CardGetter get, void* ctx) {
    int16_t bottom = static_cast<int16_t>(area.y + area.h);
    const int16_t x = static_cast<int16_t>(area.x + 4);
    const int16_t w = static_cast<int16_t>(area.w - 8);
    for (int i = count - 1 - scroll; i >= 0; --i) {
        Card c;
        get(i, c, ctx);
        const int16_t h = cardHeight(g, c, w);
        if (bottom - h < area.y) return true;
        bottom = static_cast<int16_t>(bottom - h);
        drawCard(g, c, x, bottom, w);
        bottom = static_cast<int16_t>(bottom - kGap);
    }
    return false;
}

void drawHeader(Gfx& g, int16_t x, int16_t y, int16_t w, const char* title, const char* subtitle, uint16_t colour) {
    g.setTextDatum(lgfx::textdatum_t::top_left);
    g.setFont(theme::kFontBold);
    g.setTextColor(colour);
    draw::fitted(g, title, x, y, w);
    if (subtitle && subtitle[0]) {
        g.setFont(theme::kFontSmall);
        g.setTextColor(theme::kTextDim);
        draw::fitted(g, subtitle, x, static_cast<int16_t>(y + 17), w);
    }
}

void drawComposer(Gfx& g, const Rect& r, const char* hint, bool enabled) {
    if (enabled) draw::addControl(r);
    const int16_t rad = static_cast<int16_t>(r.h / 2);
    g.fillRoundRect(r.x, r.y, r.w, r.h, rad, theme::kPanelSel);
    g.setFont(theme::kFontSmall);
    g.setTextColor(enabled ? theme::kTextDim : theme::kTextFaint);
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    const int16_t br = static_cast<int16_t>(rad - 4);
    draw::fitted(g, hint, static_cast<int16_t>(r.x + 14), static_cast<int16_t>(r.y + r.h / 2 + 1),
                 static_cast<int16_t>(r.w - 28 - 2 * br));
    // the send button: a disc with a paper plane
    const int16_t cx = static_cast<int16_t>(r.x + r.w - rad), cy = static_cast<int16_t>(r.y + rad);
    g.fillCircle(cx, cy, br, enabled ? theme::kOnAccentDim : theme::kSeparator);
    const uint16_t pc = enabled ? theme::kAccent : theme::kTextFaint;
    g.fillTriangle(static_cast<int16_t>(cx - 6), static_cast<int16_t>(cy - 6), static_cast<int16_t>(cx + 7), cy,
                   static_cast<int16_t>(cx - 6), static_cast<int16_t>(cy + 6), pc);
    g.fillTriangle(static_cast<int16_t>(cx - 6), static_cast<int16_t>(cy - 6), static_cast<int16_t>(cx - 2), cy,
                   static_cast<int16_t>(cx - 6), static_cast<int16_t>(cy + 6), enabled ? theme::kOnAccentDim : theme::kSeparator);
}

void drawConversationRow(Gfx& g, const Rect& r, const char* name, const char* preview, const char* time, int unread,
                         uint16_t colour, bool hashAvatar) {
    draw::addControl(r);
    g.fillRoundRect(r.x, r.y, r.w, static_cast<int16_t>(r.h - 3), 8, theme::kPanel);
    const int16_t ar = 13;
    avatar(g, static_cast<int16_t>(r.x + 6 + ar), static_cast<int16_t>(r.y + (r.h - 3) / 2), ar,
           hashAvatar ? "#" : name, colour);
    const int16_t x0 = static_cast<int16_t>(r.x + 6 + 2 * ar + 8);
    const int16_t right = static_cast<int16_t>(r.x + r.w - 6);
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::top_right);
    g.drawString(time ? time : "", right, static_cast<int16_t>(r.y + 4));
    const int16_t tw = static_cast<int16_t>(g.textWidth(time ? time : "") + 8);
    g.setFont(theme::kFontBold);
    g.setTextColor(colour);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    draw::fitted(g, name, x0, static_cast<int16_t>(r.y + 3), static_cast<int16_t>(right - x0 - tw));
    int16_t pw = static_cast<int16_t>(right - x0);
    if (unread > 0) {  // a badge with the count of new messages
        char n[6];
        snprintf(n, sizeof(n), "%d", unread > 99 ? 99 : unread);
        g.setFont(theme::kFontSmall);
        const int16_t bw = static_cast<int16_t>(g.textWidth(n) + 10);
        g.fillRoundRect(static_cast<int16_t>(right - bw), static_cast<int16_t>(r.y + 20), bw, 15, 7, theme::kAccent);
        g.setTextColor(theme::kOnAccent);
        g.setTextDatum(lgfx::textdatum_t::middle_center);
        g.drawString(n, static_cast<int16_t>(right - bw / 2), static_cast<int16_t>(r.y + 28));
        pw = static_cast<int16_t>(pw - bw - 6);
    }
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    draw::fitted(g, preview ? preview : "", x0, static_cast<int16_t>(r.y + 20), pw);
}

}  // namespace mantis::ui::chat

#endif  // MANTIS_HAS_DISPLAY
