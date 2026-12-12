// Mantis - an on-screen touch keyboard, shared by the screens that need text typed on the device
// itself (the field unit has no console: NFC NDEF, a Wi-Fi password, a point-of-interest name...).
//
// A screen owns a Keyboard, opens it with a prompt and an initial value, draws it in its content
// area and feeds it taps. tap() returns Done when the user confirms, Cancel when they back out; the
// screen then reads text(). It draws a QWERTY grid with a letter/symbol toggle, a shift, a space,
// a backspace and Done, plus a Cancel at the top. Big keys (tall rows) so a resistive panel can hit
// them. No console, no blocking - it is pure UI state.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ui/gfx.h"

namespace mantis::ui {

class Keyboard {
public:
    enum class Result { None, Changed, Done, Cancel };

    // Start typing: a prompt shown above the field, an initial value (may be nullptr/empty), the most
    // characters to accept, whether to show the text as dots (a password), and whether to show a
    // hex-only keypad (0-9 A-F) instead of the QWERTY layout - for byte values and keys. Resets it.
    void open(const char* prompt, const char* initial, size_t maxLen, bool mask = false, bool hex = false);

    void draw(Gfx& g, const Rect& area);
    Result tap(int16_t x, int16_t y, const Rect& area);

    // Joystick navigation: move the key cursor (Up/Down walk the keys left-to-right, top-to-bottom,
    // wrapping) and press the selected key. The screen maps its navigation buttons to these. The
    // selection cursor is only drawn when ui::navByButtons() is true, so a touch-only board is
    // unaffected. activate() returns Done/Cancel like tap() when the selected key is OK/—.
    void moveSelection(int delta);
    Result activate();

    const char* text() const { return buf_; }
    size_t length() const { return len_; }

private:
    static constexpr size_t kMax = 128;

    enum class Mode : uint8_t { Lower, Upper, Symbols };
    enum KeyType : uint8_t { Char, Shift, Back, ModeSwap, Space, Done };
    struct Key {
        KeyType type;
        char ch;        // the character to insert (Char keys); already cased
        uint8_t weight; // relative width within its row
    };

    int buildRow(int row, Key out[12]) const;  // fills the keys of a row for the current mode; count
    int keyCount() const;                       // total keys across the four rows, for the cursor
    bool locate(int flat, int& row, int& col, Key& k) const;  // the flat-th key in reading order
    Rect fieldRect(const Rect& a) const;
    Rect cancelRect(const Rect& a) const;
    Rect rowRect(const Rect& a, int row) const;
    static Rect keyRect(const Rect& rowR, const Key keys[], int n, int i);
    void insert(char c);
    Result apply(const Key& k);  // the effect of a key, shared by tap() and activate()

    char buf_[kMax] = "";
    size_t len_ = 0;
    size_t max_ = kMax - 1;
    char prompt_[40] = "";
    Mode mode_ = Mode::Lower;
    bool mask_ = false;
    bool hex_ = false;  // a hex keypad (0-9 A-F) instead of QWERTY
    int sel_ = 0;  // selected key (flat index in reading order), for joystick navigation
};

}  // namespace mantis::ui
