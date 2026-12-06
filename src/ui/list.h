// Mantis - layout of the list screens (scanners): a header line, rows that scroll by pages, and a
// footer of buttons. The screen draws the rows; ListLayout places them and handles the scroll.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include "ui/gfx.h"

namespace mantis::ui {

class ListLayout {
public:
    static constexpr int16_t kHeaderHeight = 22;
    static constexpr int16_t kFooterHeight = 42;
    static constexpr int16_t kRowHeight = 36;

    // Places the parts in the content area of the screen.
    void place(const Rect& area);

    const Rect& header() const { return header_; }
    const Rect& footer() const { return footer_; }
    int rows() const { return rows_; }           // rows that fit
    Rect row(int visible) const;                 // visible: 0 .. rows() - 1
    int first() const { return first_; }         // index of the entry in the first row

    // Moves one page up (-1) or down (+1); false if it cannot.
    bool page(int direction, int total);
    bool canPage(int direction, int total) const;
    void clamp(int total);
    void reset() { first_ = 0; }

    // Index of the entry under x, y, or -1.
    int hit(int16_t x, int16_t y, int total) const;
    // The i-th of n equal buttons in the footer.
    Rect button(int i, int n) const;

    // Draws the separators and a scroll indicator on the right edge.
    void drawFrame(Gfx& g, int total) const;

private:
    Rect header_ {0, 0, 0, 0};
    Rect list_ {0, 0, 0, 0};
    Rect footer_ {0, 0, 0, 0};
    int rows_ = 0;
    int first_ = 0;
};

}  // namespace mantis::ui
