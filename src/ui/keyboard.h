// Mantis - an on-screen keyboard, shared by the screens that need text typed on the device itself (the
// field unit has no console: a Wi-Fi password, NFC NDEF, a point-of-interest name...).
//
// A screen owns a Keyboard, opens it with a prompt and an initial value, draws it in its content area and
// feeds it taps and joystick presses. tap() and buttons() return Done when the user confirms, Cancel when
// they back out; the screen then reads text().
//
// The layout is QWERTY, as on a phone, with the keys as big as a 240-pixel-wide resistive screen allows:
// edge to edge, no side margins, tall rows. Shift (the arrow) and Del around "zxcvbnm"; a page of digits
// and common symbols and a second page for the rarer ones; "123", "_", space, "-" and OK in the bottom
// row; a red X at the top to cancel. A hex keypad (0-9 A-F) is there for byte values.
//
// Joystick: Up and Down move to the key above or below, Left and Right move along the row (round from one
// end to the other), OK types the key. The X is above the top row: Up from there selects it. RIGHT comes
// with OK set too (the UI makes RIGHT open like OK everywhere else), so RIGHT is checked first.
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
    // characters to accept, whether to show the text as stars (a password), and whether to show the hex
    // keypad (0-9 A-F) instead of the letters - for byte values and keys. Resets it.
    void open(const char* prompt, const char* initial, size_t maxLen, bool mask = false, bool hex = false);

    void draw(Gfx& g, const Rect& area);
    Result tap(int16_t x, int16_t y, const Rect& area);

    // The joystick (hal::Button bits): Up/Down to the key above/below, Left/Right along the row, OK types.
    // Every screen with a keyboard passes its keys here, so they all behave the same.
    Result buttons(uint8_t fired);
    // The same moves one by one: up (-1) or down (+1) a row; left or right along the row; press the
    // selected key. The cursor is drawn only when ui::navByButtons() is true, so a touch-only board is
    // unaffected.
    void moveSelection(int delta);
    void moveLeft();
    void moveRight();
    Result activate();

    const char* text() const { return buf_; }
    size_t length() const { return len_; }

private:
    static constexpr size_t kMax = 128;
    static constexpr int kRows = 4;  // three of characters, then the function row
    static constexpr int kCols = 10;

    enum class Mode : uint8_t { Lower, Upper, Symbols, Symbols2 };
    enum KeyType : uint8_t { Char, Shift, Back, ModeSwap, Space, Done };
    struct Key {
        KeyType type;
        char ch;         // the character to insert (Char keys); already cased
        uint8_t weight;  // width in half columns
    };

    int buildRow(int row, Key out[12]) const;  // the keys of a row for the current mode; their count
    Rect fieldRect(const Rect& a) const;
    Rect cancelRect(const Rect& a) const;
    Rect rowRect(const Rect& a, int row) const;
    static Rect keyRect(const Rect& rowR, const Key keys[], int n, int i);
    void insert(char c);
    Result apply(const Key& k);  // the effect of a key, shared by tap() and activate()
    void clampSelection();

    char buf_[kMax] = "";
    size_t len_ = 0;
    size_t max_ = kMax - 1;
    char prompt_[48] = "";
    Mode mode_ = Mode::Lower;
    bool mask_ = false;
    bool hex_ = false;
    // The joystick cursor: a row (-1 = the X) and a key in it.
    int selRow_ = 0;
    int selCol_ = 0;
};

}  // namespace mantis::ui
