// Mantis - on-screen keyboard. See keyboard.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/keyboard.h"

#include <cstdio>
#include <cstring>

#include "hal/hal.h"
#include "ui/draw.h"
#include "ui/theme.h"
#include "ui/ui.h"  // navByButtons()

namespace mantis::ui {

namespace {

// The character rows of each page (letters lower-case; shift upper-cases them). Row 2 has shift (or the
// symbol-page key) and Del around it, row 3 is the function row; both are added in buildRow(). With "-"
// and "_" in the function row, every printable ASCII character is on one of the pages.
constexpr const char* kLetters[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
constexpr const char* kSymbols[3] = {"1234567890", "@#$%&*()'\"", "!?:;/,."};
constexpr const char* kSymbols2[3] = {"[]{}<>\\|~^", "`+=", ""};

constexpr int16_t kGap = 2;
constexpr int16_t kFieldTop = 4;  // the prompt line
constexpr int16_t kFieldY = 22;   // the text field, below the prompt and clear of the cancel X
constexpr int16_t kFieldH = 30;

char toUpperAscii(char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 32) : c; }

}  // namespace

void Keyboard::open(const char* prompt, const char* initial, size_t maxLen, bool mask, bool hex) {
    snprintf(prompt_, sizeof(prompt_), "%s", prompt ? prompt : "");
    max_ = (maxLen > 0 && maxLen < kMax) ? maxLen : kMax - 1;
    len_ = 0;
    buf_[0] = '\0';
    if (initial != nullptr) {
        for (const char* p = initial; *p != '\0' && len_ < max_; ++p) buf_[len_++] = *p;
        buf_[len_] = '\0';
    }
    mode_ = Mode::Lower;
    mask_ = mask;
    hex_ = hex;
    selRow_ = 0;
    selCol_ = 0;
}

int Keyboard::buildRow(int row, Key out[12]) const {
    int n = 0;
    if (hex_) {  // the hex keypad: 0-7, 8-F, then backspace and OK
        if (row == 0) {
            for (char c = '0'; c <= '7'; ++c) out[n++] = {Char, c, 2};
        } else if (row == 1) {
            for (const char* s = "89ABCDEF"; *s != '\0'; ++s) out[n++] = {Char, *s, 2};
        } else if (row == 2) {
            out[n++] = {Back, 0, 8};
            out[n++] = {Done, 0, 8};
        }
        return n;  // row 3 stays empty
    }
    if (row == 3) {  // the function row: letters/digits, "_", space, "-", OK
        out[n++] = {ModeSwap, 0, 3};
        out[n++] = {Char, '_', 2};
        out[n++] = {Space, ' ', 8};
        out[n++] = {Char, '-', 2};
        out[n++] = {Done, 0, 5};
        return n;
    }
    const char* chars = mode_ == Mode::Symbols ? kSymbols[row] : mode_ == Mode::Symbols2 ? kSymbols2[row] : kLetters[row];
    if (row == 2) out[n++] = {Shift, 0, 3};  // shift on the letters, the other symbol page on the symbols
    for (const char* p = chars; *p != '\0'; ++p) out[n++] = {Char, mode_ == Mode::Upper ? toUpperAscii(*p) : *p, 2};
    if (row == 2) out[n++] = {Back, 0, 3};
    return n;
}

Rect Keyboard::fieldRect(const Rect& a) const {
    return {static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + kFieldY), static_cast<int16_t>(a.w - 12),
            kFieldH};
}

Rect Keyboard::cancelRect(const Rect& a) const {
    return {static_cast<int16_t>(a.x + a.w - 38), static_cast<int16_t>(a.y + 1), 36, 19};
}

// The four rows below the field share the height left, each at most 52 pixels: tall keys are easier to hit.
Rect Keyboard::rowRect(const Rect& a, int row) const {
    const int16_t top = static_cast<int16_t>(a.y + kFieldY + kFieldH + 5);
    const int16_t bottom = static_cast<int16_t>(a.y + a.h - 3);
    int16_t h = static_cast<int16_t>((bottom - top - (kRows - 1) * kGap) / kRows);
    if (h > 52) h = 52;
    return {a.x, static_cast<int16_t>(top + row * (h + kGap)), a.w, h};
}

// The i-th key of a row: widths in half columns of a ten-column grid, edge to edge (no side margins: every
// pixel of the width goes to the keys). A shorter row is centred, as on a phone (the "asdf" row sits half a
// key in); a wider one shares the width.
Rect Keyboard::keyRect(const Rect& rowR, const Key keys[], int n, int i) {
    int total = 0, before = 0;
    for (int k = 0; k < n; ++k) {
        if (k < i) before += keys[k].weight;
        total += keys[k].weight;
    }
    const int grid = total < 2 * kCols ? 2 * kCols : total;
    const int lead = (grid - total) / 2;  // half columns left empty on each side of a short row
    const int span = rowR.w + kGap;       // each key gives one gap back on its right
    const int16_t x = static_cast<int16_t>(rowR.x + (lead + before) * span / grid);
    const int16_t w = static_cast<int16_t>(keys[i].weight * span / grid - kGap);
    return {x, rowR.y, w, rowR.h};
}

void Keyboard::insert(char c) {
    if (len_ < max_) {
        buf_[len_++] = c;
        buf_[len_] = '\0';
    }
}

// The effect of pressing a key, from either touch or the joystick.
Keyboard::Result Keyboard::apply(const Key& k) {
    switch (k.type) {
        case Char: insert(k.ch); return Result::Changed;
        case Space: insert(' '); return Result::Changed;
        case Back:
            if (len_ > 0) buf_[--len_] = '\0';
            return Result::Changed;
        case Shift:  // letters: upper/lower case; symbols: the other page
            if (mode_ == Mode::Lower) mode_ = Mode::Upper;
            else if (mode_ == Mode::Upper) mode_ = Mode::Lower;
            else mode_ = mode_ == Mode::Symbols ? Mode::Symbols2 : Mode::Symbols;
            clampSelection();
            return Result::Changed;
        case ModeSwap:
            mode_ = (mode_ == Mode::Lower || mode_ == Mode::Upper) ? Mode::Symbols : Mode::Lower;
            clampSelection();
            return Result::Changed;
        case Done: return Result::Done;
    }
    return Result::None;
}

// After a page change: keep the cursor on a key that exists.
void Keyboard::clampSelection() {
    if (selRow_ < 0) return;
    Key keys[12];
    int n = buildRow(selRow_, keys);
    while (n == 0 && selRow_ > 0) n = buildRow(--selRow_, keys);
    if (selCol_ >= n) selCol_ = n > 0 ? n - 1 : 0;
}

// Up/down to the key whose middle is nearest the current one's, skipping empty rows; above the top row is
// the X. Positions in half columns, a short (centred) row's lead included.
void Keyboard::moveSelection(int delta) {
    if (delta == 0) return;
    Key keys[12];
    auto leadOf = [&](int n) {
        int total = 0;
        for (int k = 0; k < n; ++k) total += keys[k].weight;
        return total < 2 * kCols ? (2 * kCols - total) / 2 : 0;
    };
    int mid = 2 * kCols - 1;  // the X is at the right
    if (selRow_ >= 0) {
        const int n = buildRow(selRow_, keys);
        int at = leadOf(n);
        for (int k = 0; k < selCol_ && k < n; ++k) at += keys[k].weight;
        mid = at + (selCol_ < n ? keys[selCol_].weight : 2) / 2;
    }
    int row = selRow_;
    for (int step = 0; step < kRows + 1; ++step) {
        row += delta > 0 ? 1 : -1;
        if (row >= kRows) row = -1;  // wrap through the X
        if (row < -1) row = kRows - 1;
        if (row == -1) {
            selRow_ = -1;
            selCol_ = 0;
            return;
        }
        const int n = buildRow(row, keys);
        if (n == 0) continue;
        int best = 0, bestDist = 1000, at = leadOf(n);
        for (int k = 0; k < n; ++k) {
            const int center = at + keys[k].weight / 2;
            const int d = center > mid ? center - mid : mid - center;
            if (d < bestDist) {
                bestDist = d;
                best = k;
            }
            at += keys[k].weight;
        }
        selRow_ = row;
        selCol_ = best;
        return;
    }
}

void Keyboard::moveLeft() {
    if (selRow_ < 0) return;
    Key keys[12];
    const int n = buildRow(selRow_, keys);
    if (n == 0) return;
    selCol_ = selCol_ > 0 ? selCol_ - 1 : n - 1;  // from the first key to the last
}

void Keyboard::moveRight() {
    if (selRow_ < 0) return;
    Key keys[12];
    const int n = buildRow(selRow_, keys);
    if (n == 0) return;
    selCol_ = selCol_ + 1 < n ? selCol_ + 1 : 0;  // from the last key to the first
}

Keyboard::Result Keyboard::activate() {
    if (selRow_ < 0) return Result::Cancel;  // the X
    Key keys[12];
    const int n = buildRow(selRow_, keys);
    if (selCol_ >= n) return Result::None;
    return apply(keys[selCol_]);
}

Keyboard::Result Keyboard::buttons(uint8_t fired) {
    if (fired & hal::BtnUp) moveSelection(-1);
    if (fired & hal::BtnDown) moveSelection(+1);
    if (fired & hal::BtnBack) moveLeft();
    if (fired & hal::BtnRight) {  // it comes with BtnOk set (RIGHT opens like OK elsewhere): here it only moves
        moveRight();
        return Result::Changed;
    }
    if (fired & hal::BtnOk) return activate();
    return Result::Changed;  // the cursor moved: draw again
}

void Keyboard::draw(Gfx& g, const Rect& a) {
    const bool showCursor = navByButtons();
    // Not the screen's legend: here Left moves, it is not Back.
    draw::setFooterHint(MANTIS_KEY_UP MANTIS_KEY_DOWN MANTIS_KEY_LEFT MANTIS_KEY_RIGHT " move   OK type");

    // Prompt and cancel.
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    draw::fitted(g, prompt_, static_cast<int16_t>(a.x + 6), static_cast<int16_t>(a.y + kFieldTop),
                 static_cast<int16_t>(a.w - 48));
    const Rect cr = cancelRect(a);
    g.fillRoundRect(cr.x, cr.y, cr.w, cr.h, 4, theme::kError);  // a solid red button - clearly "cancel"
    if (showCursor && selRow_ < 0) g.drawRoundRect(cr.x - 2, cr.y - 1, cr.w + 4, cr.h + 2, 5, theme::kAccent);
    g.setFont(theme::kFontBold);
    g.setTextColor(theme::kBackground);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString("X", static_cast<int16_t>(cr.x + cr.w / 2), static_cast<int16_t>(cr.y + cr.h / 2 + 1));

    // Text field: the tail, so the caret at the end is always in sight. Stars for a password.
    const Rect f = fieldRect(a);
    g.drawRoundRect(f.x, f.y, f.w, f.h, 5, theme::kSeparator);
    char shown[kMax];
    if (mask_) {
        size_t i = 0;
        for (; i < len_ && i < kMax - 1; ++i) shown[i] = '*';
        shown[i] = '\0';
    } else {
        snprintf(shown, sizeof(shown), "%s", buf_);
    }
    g.setFont(theme::kFontText);
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    const int16_t fieldInner = static_cast<int16_t>(f.w - 16);
    const char* start = shown;
    while (*start != '\0' && g.textWidth(start) > fieldInner - 6) ++start;
    g.setTextColor(theme::kText);
    g.drawString(start, static_cast<int16_t>(f.x + 8), static_cast<int16_t>(f.y + f.h / 2));
    const int16_t caretX = static_cast<int16_t>(f.x + 8 + g.textWidth(start));
    g.drawFastVLine(caretX < f.x + f.w - 4 ? caretX : static_cast<int16_t>(f.x + f.w - 4),
                    static_cast<int16_t>(f.y + 6), static_cast<int16_t>(f.h - 12), theme::kAccent);

    // Keys.
    for (int r = 0; r < kRows; ++r) {
        Key keys[12];
        const int n = buildRow(r, keys);
        const Rect rowR = rowRect(a, r);
        for (int i = 0; i < n; ++i) {
            const Rect k = keyRect(rowR, keys, n, i);
            const bool on = keys[i].type == Shift && mode_ == Mode::Upper;  // capitals on
            const bool letters = mode_ == Mode::Lower || mode_ == Mode::Upper;
            const bool selected = showCursor && r == selRow_ && i == selCol_;
            uint16_t border = theme::kTextFaint;
            uint16_t textc = theme::kText;
            if (keys[i].type == Done || on) {
                border = theme::kAccent;
                textc = theme::kAccent;
            }
            g.fillRoundRect(k.x, k.y, k.w, k.h, 5, selected ? theme::kPanelSel : theme::kPanel);
            g.drawRoundRect(k.x, k.y, k.w, k.h, 5, selected ? theme::kAccent : border);
            if (selected) g.drawRoundRect(k.x + 1, k.y + 1, k.w - 2, k.h - 2, 4, theme::kAccent);
            if (keys[i].type == Shift && letters) {  // the shift arrow, filled while the capitals are on
                const int16_t cx = static_cast<int16_t>(k.x + k.w / 2), cy = static_cast<int16_t>(k.y + k.h / 2);
                if (on) {
                    g.fillTriangle(cx, cy - 9, cx - 9, cy + 1, cx + 9, cy + 1, textc);
                    g.fillRect(cx - 4, cy + 1, 9, 8, textc);
                } else {
                    g.drawTriangle(cx, cy - 9, cx - 9, cy + 1, cx + 9, cy + 1, textc);
                    g.drawRect(cx - 4, cy + 1, 9, 8, textc);
                    g.drawFastHLine(cx - 3, cy + 1, 7, theme::kPanel);
                }
                continue;
            }
            char label[8];
            switch (keys[i].type) {
                case Shift: snprintf(label, sizeof(label), "%s", mode_ == Mode::Symbols ? "#+=" : "123"); break;
                case Back: snprintf(label, sizeof(label), "%s", "Del"); break;
                case ModeSwap: snprintf(label, sizeof(label), "%s", letters ? "123" : "abc"); break;
                case Space: snprintf(label, sizeof(label), "%s", "space"); break;
                case Done: snprintf(label, sizeof(label), "%s", "OK"); break;
                default: snprintf(label, sizeof(label), "%c", keys[i].ch); break;
            }
            g.setFont(theme::kFontBold);
            g.setTextColor(textc);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            g.drawString(label, static_cast<int16_t>(k.x + k.w / 2), static_cast<int16_t>(k.y + k.h / 2 + 1));
        }
    }
}

Keyboard::Result Keyboard::tap(int16_t x, int16_t y, const Rect& a) {
    if (cancelRect(a).contains(x, y)) return Result::Cancel;
    for (int r = 0; r < kRows; ++r) {
        Key keys[12];
        const int n = buildRow(r, keys);
        const Rect rowR = rowRect(a, r);
        // No dead bands: a tap in the gap between rows or keys goes to the nearer key.
        if (y >= rowR.y - kGap && y < rowR.y + rowR.h + kGap) {
            for (int i = 0; i < n; ++i) {
                const Rect k = keyRect(rowR, keys, n, i);
                const int16_t left = (i == 0) ? rowR.x : static_cast<int16_t>(k.x - kGap);
                const int16_t right = (i == n - 1) ? static_cast<int16_t>(rowR.x + rowR.w)
                                                   : static_cast<int16_t>(k.x + k.w + kGap);
                if (x >= left && x < right) {
                    selRow_ = r;  // keep the joystick cursor on the key just tapped
                    selCol_ = i;
                    return apply(keys[i]);
                }
            }
        }
    }
    return Result::None;
}

}  // namespace mantis::ui

#endif  // MANTIS_HAS_DISPLAY
