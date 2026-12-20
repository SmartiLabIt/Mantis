// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "ui/list.h"

#include "ui/draw.h"
#include "ui/theme.h"

namespace mantis::ui {

void ListLayout::place(const Rect& area) {
    header_ = {area.x, area.y, area.w, kHeaderHeight};
    footer_ = {area.x, static_cast<int16_t>(area.y + area.h - kFooterHeight), area.w, kFooterHeight};
    list_ = {area.x, static_cast<int16_t>(area.y + kHeaderHeight), area.w,
             static_cast<int16_t>(area.h - kHeaderHeight - kFooterHeight)};
    rows_ = list_.h / kRowHeight;
    if (rows_ < 1) rows_ = 1;
}

Rect ListLayout::row(int visible) const {
    return {list_.x, static_cast<int16_t>(list_.y + visible * kRowHeight), static_cast<int16_t>(list_.w - 6),
            kRowHeight};
}

bool ListLayout::canPage(int direction, int total) const {
    if (direction < 0) return first_ > 0;
    return first_ + rows_ < total;
}

bool ListLayout::page(int direction, int total) {
    if (!canPage(direction, total)) return false;
    first_ += direction * rows_;
    clamp(total);
    return true;
}

void ListLayout::clamp(int total) {
    if (first_ > total - 1) first_ = (total - 1) / rows_ * rows_;
    if (first_ < 0) first_ = 0;
}

int ListLayout::hit(int16_t x, int16_t y, int total) const {
    if (!list_.contains(x, y)) return -1;
    const int index = first_ + (y - list_.y) / kRowHeight;
    return index < total && index < first_ + rows_ ? index : -1;
}

Rect ListLayout::button(int i, int n) const {
    const int16_t gap = 4;
    const int16_t w = static_cast<int16_t>((footer_.w - gap * (n + 1)) / n);
    return {static_cast<int16_t>(footer_.x + gap + i * (w + gap)), static_cast<int16_t>(footer_.y + 5), w,
            static_cast<int16_t>(footer_.h - 9)};
}

void ListLayout::drawFrame(Gfx& g, int total) const {
    // Make the visible rows focusable by the joystick (OK taps the focused row's centre -> the screen's
    // tap()/hit() opens it). Paging to off-screen rows is via the footer's page-up/down buttons.
    for (int v = 0; v < rows_ && first_ + v < total; ++v) draw::addControl(row(v));
    g.drawFastHLine(header_.x, header_.y + header_.h - 1, header_.w, theme::kSeparator);
    g.drawFastHLine(footer_.x, footer_.y, footer_.w, theme::kSeparator);
    if (total <= rows_) return;
    // Scroll indicator: where the visible rows are in the whole list.
    const int16_t x = static_cast<int16_t>(list_.x + list_.w - 3);
    const int16_t top = list_.y + 2;
    const int16_t height = static_cast<int16_t>(list_.h - 4);
    const int16_t thumb = static_cast<int16_t>(height * rows_ / total < 8 ? 8 : height * rows_ / total);
    const int16_t pos = static_cast<int16_t>(top + (height - thumb) * first_ / (total - rows_ > 0 ? total - rows_ : 1));
    g.fillRect(x, top, 2, height, theme::kSeparator);
    g.fillRect(x, pos < top + height - thumb ? pos : top + height - thumb, 2, thumb, theme::kTextDim);
}

}  // namespace mantis::ui

#endif  // MANTIS_HAS_DISPLAY
