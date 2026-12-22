// Mantis - on-screen touch keyboard. See keyboard.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/keyboard.h"

#include <cstdio>
#include <cstring>

#include "ui/draw.h"
#include "ui/theme.h"
#include "ui/ui.h"  // navByButtons()

namespace mantis::ui {

namespace {

// The character rows (letters are lower-case; shift upper-cases them). The function row (mode/space/
// Done) and the edge keys (shift, backspace) are added around these in buildRow().
constexpr const char* kLettersRow0 = "qwertyuiop";
constexpr const char* kLettersRow1 = "asdfghjkl";
constexpr const char* kLettersRow2 = "zxcvbnm";
constexpr const char* kSymbolsRow0 = "1234567890";
constexpr const char* kSymbolsRow1 = "@#$_&-+()/";
constexpr const char* kSymbolsRow2 = ".,:;!?=%";

constexpr int16_t kGap = 3;
constexpr int16_t kFieldTop = 4;   // the prompt line
constexpr int16_t kFieldY = 24;    // the text field, below the prompt and clear of the cancel X (ends at 21)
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
    sel_ = 0;
}

int Keyboard::buildRow(int row, Key out[12]) const {
    int n = 0;
    if (hex_) {  // a compact hex keypad: 0-7, 8-F, then backspace and OK
        if (row == 0) {
            for (char c = '0'; c <= '7'; ++c) out[n++] = {Char, c, 1};
        } else if (row == 1) {
            for (const char* s = "89ABCDEF"; *s != '\0'; ++s) out[n++] = {Char, *s, 1};
        } else if (row == 2) {
            out[n++] = {Back, 0, 1};
            out[n++] = {Done, 0, 1};
        }
        return n;  // row 3 stays empty
    }
    auto addChars = [&](const char* s, bool letters) {
        for (const char* p = s; *p != '\0'; ++p) {
            char c = *p;
            if (letters && mode_ == Mode::Upper) c = toUpperAscii(c);
            out[n++] = {Char, c, 1};
        }
    };
    const bool letters = (mode_ != Mode::Symbols);
    if (row == 0) {
        addChars(letters ? kLettersRow0 : kSymbolsRow0, letters);
    } else if (row == 1) {
        addChars(letters ? kLettersRow1 : kSymbolsRow1, letters);
    } else if (row == 2) {
        if (letters) out[n++] = {Shift, 0, 2};
        addChars(letters ? kLettersRow2 : kSymbolsRow2, letters);
        out[n++] = {Back, 0, 2};
    } else {  // function row, same shape in every mode
        out[n++] = {ModeSwap, 0, 2};
        out[n++] = {Char, '/', 1};
        out[n++] = {Space, ' ', 5};
        out[n++] = {Char, '.', 1};
        out[n++] = {Done, 0, 2};
    }
    return n;
}

int Keyboard::keyCount() const {
    int total = 0;
    Key keys[12];
    for (int r = 0; r < 4; ++r) total += buildRow(r, keys);
    return total;
}

// The key at flat index `flat` in reading order (row 0 left-to-right, then row 1, ...). Fills its
// row, column and the key itself.
bool Keyboard::locate(int flat, int& row, int& col, Key& k) const {
    Key keys[12];
    int seen = 0;
    for (int r = 0; r < 4; ++r) {
        const int n = buildRow(r, keys);
        if (flat < seen + n) {
            row = r;
            col = flat - seen;
            k = keys[col];
            return true;
        }
        seen += n;
    }
    return false;
}

Rect Keyboard::fieldRect(const Rect& a) const {
    return {static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + kFieldY),
            static_cast<int16_t>(a.w - 16), kFieldH};
}

Rect Keyboard::cancelRect(const Rect& a) const {
    return {static_cast<int16_t>(a.x + a.w - 36), static_cast<int16_t>(a.y + 1), 34, 20};
}

// The four key rows sit below the field. Row heights are equal, but capped so the keys do not stretch
// into tall thin bars when the area is large - a tall key is as hard to aim at as a narrow one.
Rect Keyboard::rowRect(const Rect& a, int row) const {
    const int16_t top = static_cast<int16_t>(a.y + kFieldY + kFieldH + 6);
    const int16_t bottom = static_cast<int16_t>(a.y + a.h - 4);
    int16_t h = static_cast<int16_t>((bottom - top - 3 * kGap) / 4);
    constexpr int16_t kMaxRowH = 46;  // keys stay a sensible height; extra space is left below
    if (h > kMaxRowH) h = kMaxRowH;
    return {a.x, static_cast<int16_t>(top + row * (h + kGap)), a.w, h};
}

// The i-th key in a row, widths proportional to the keys' weights.
Rect Keyboard::keyRect(const Rect& rowR, const Key keys[], int n, int i) {
    int total = 0;
    for (int k = 0; k < n; ++k) total += keys[k].weight;
    const int16_t avail = static_cast<int16_t>(rowR.w - 2 * kGap - (n - 1) * kGap);
    int16_t x = static_cast<int16_t>(rowR.x + kGap);
    for (int k = 0; k < i; ++k) {
        x = static_cast<int16_t>(x + avail * keys[k].weight / total + kGap);
    }
    const int16_t w = static_cast<int16_t>(avail * keys[i].weight / total);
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
        case Shift:
            mode_ = (mode_ == Mode::Upper) ? Mode::Lower : Mode::Upper;
            return Result::Changed;
        case ModeSwap:
            mode_ = (mode_ == Mode::Symbols) ? Mode::Lower : Mode::Symbols;
            return Result::Changed;
        case Done: return Result::Done;
    }
    return Result::None;
}

void Keyboard::moveSelection(int delta) {
    const int n = keyCount();
    if (n <= 0) return;
    sel_ = ((sel_ + delta) % n + n) % n;
}

Keyboard::Result Keyboard::activate() {
    int row, col;
    Key k;
    if (!locate(sel_, row, col, k)) return Result::None;
    const Result r = apply(k);
    // A mode/shift change reshapes the layout; keep the cursor in range.
    const int n = keyCount();
    if (n > 0 && sel_ >= n) sel_ = n - 1;
    return r;
}

void Keyboard::draw(Gfx& g, const Rect& a) {
    // Prompt and cancel.
    g.setFont(theme::kFontSmall);
    g.setTextColor(theme::kTextDim);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    draw::fitted(g, prompt_, static_cast<int16_t>(a.x + 8), static_cast<int16_t>(a.y + kFieldTop),
                 static_cast<int16_t>(a.w - 44));
    const Rect cr = cancelRect(a);
    g.fillRoundRect(cr.x, cr.y, cr.w, cr.h, 4, theme::kError);  // a solid red button - clearly "cancel"
    g.setFont(theme::kFontBold);
    g.setTextColor(theme::kBackground);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString("X", static_cast<int16_t>(cr.x + cr.w / 2), static_cast<int16_t>(cr.y + cr.h / 2 + 1));

    // Text field: show the tail so the caret at the end is always visible. A dotted mask for passwords.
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
    while (*start != '\0' && g.textWidth(start) > fieldInner - 6) ++start;  // scroll to the tail
    g.setTextColor(theme::kText);
    g.drawString(start, static_cast<int16_t>(f.x + 8), static_cast<int16_t>(f.y + f.h / 2));
    const int16_t caretX = static_cast<int16_t>(f.x + 8 + g.textWidth(start));
    g.drawFastVLine(caretX < f.x + f.w - 4 ? caretX : static_cast<int16_t>(f.x + f.w - 4),
                    static_cast<int16_t>(f.y + 6), static_cast<int16_t>(f.h - 12), theme::kAccent);

    // Keys.
    const bool showCursor = navByButtons();
    int flat = 0;
    for (int r = 0; r < 4; ++r) {
        Key keys[12];
        const int n = buildRow(r, keys);
        const Rect rowR = rowRect(a, r);
        for (int i = 0; i < n; ++i, ++flat) {
            const Rect k = keyRect(rowR, keys, n, i);
            const bool active = keys[i].type == Shift && mode_ == Mode::Upper;
            const bool selected = showCursor && flat == sel_;
            uint16_t border = theme::kTextDim;
            uint16_t textc = theme::kText;
            if (keys[i].type == Done) { border = theme::kAccent; textc = theme::kAccent; }
            if (active) { border = theme::kAccent; textc = theme::kAccent; }
            g.fillRoundRect(k.x, k.y, k.w, k.h, 5, selected ? theme::kPanelSel : theme::kPanel);
            g.drawRoundRect(k.x, k.y, k.w, k.h, 5, selected ? theme::kAccent : border);
            if (selected) g.drawRoundRect(k.x + 1, k.y + 1, k.w - 2, k.h - 2, 4, theme::kAccent);
            char label[6];
            switch (keys[i].type) {
                case Shift: snprintf(label, sizeof(label), "%s", "Sh"); break;
                case Back: snprintf(label, sizeof(label), "%s", "<-"); break;
                case ModeSwap: snprintf(label, sizeof(label), "%s", mode_ == Mode::Symbols ? "abc" : "123"); break;
                case Space: snprintf(label, sizeof(label), "%s", "space"); break;
                case Done: snprintf(label, sizeof(label), "%s", "OK"); break;
                default: snprintf(label, sizeof(label), "%c", keys[i].ch); break;
            }
            g.setFont(keys[i].type == Char ? theme::kFontText : theme::kFontBold);
            g.setTextColor(textc);
            g.setTextDatum(lgfx::textdatum_t::middle_center);
            g.drawString(label, static_cast<int16_t>(k.x + k.w / 2), static_cast<int16_t>(k.y + k.h / 2 + 1));
        }
    }
}

Keyboard::Result Keyboard::tap(int16_t x, int16_t y, const Rect& a) {
    if (cancelRect(a).contains(x, y)) return Result::Cancel;
    int flat = 0;
    for (int r = 0; r < 4; ++r) {
        Key keys[12];
        const int n = buildRow(r, keys);
        const Rect rowR = rowRect(a, r);
        // Gap-free hit testing: accept a tap in the inter-row gap (grab the nearer row) and, within a
        // row, grab the key whose cell - extended into the gaps on both sides - holds x. The 3 px gaps
        // between keys are no longer dead bands, which is what made the keys feel unclickable.
        if (y >= rowR.y - kGap && y < rowR.y + rowR.h + kGap) {
            for (int i = 0; i < n; ++i) {
                const Rect k = keyRect(rowR, keys, n, i);
                const int16_t left = (i == 0) ? rowR.x : static_cast<int16_t>(k.x - kGap);
                const int16_t right = (i == n - 1) ? static_cast<int16_t>(rowR.x + rowR.w)
                                                   : static_cast<int16_t>(k.x + k.w + kGap);
                if (x >= left && x < right) {
                    sel_ = flat + i;  // keep the joystick cursor on the key just tapped
                    return apply(keys[i]);
                }
            }
        }
        flat += n;
    }
    return Result::None;
}

}  // namespace mantis::ui

#endif  // MANTIS_HAS_DISPLAY
