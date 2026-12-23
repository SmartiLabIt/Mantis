// Mantis - the chat look shared by every messaging tool (Messaging, Meshtastic, MeshCore): a
// conversation is a header, the messages as cards newest at the bottom, and a compose bar.
//
// A card has a round avatar with the sender's initials in a colour of its own (the same name, the same
// colour), the sender's name in that colour and the time on the first line, the text, and a last line:
// the signal of a received message (bars and dBm), or the state of one of ours (sending, delivered...).
// Ours sit on the other side, avatar on the right, on a lighter card. The compose bar is a rounded field
// that says what a tap does, with a send button; the screens open the keyboard on it. A conversation
// list has one row per conversation: avatar, name, the last message, its time and how many are new.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include <stdint.h>

#include "ui/gfx.h"

namespace mantis::ui::chat {

struct Card {
    const char* name = "";     // the sender ("You" or our own name for ours)
    const char* text = "";
    const char* time = "";     // "HH:MM", or ""
    const char* tag = "";      // shown after the time, dim (a channel, "direct")
    int rssi = 0;              // a received message: its signal (0 = not known)
    int snr = 0;
    bool showSignal = false;
    bool mine = false;
    const char* status = "";   // ours: what became of it
    uint16_t statusColor = 0;  // its colour (0 = dim)
};

uint16_t colorFor(const char* name);              // a stable colour for a name
void initialsOf(const char* name, char out[3]);   // up to two letters ("Desert Tower" -> "DT")
void avatar(Gfx& g, int16_t cx, int16_t cy, int16_t r, const char* name, uint16_t colour);

int16_t cardHeight(Gfx& g, const Card& c, int16_t w);
void drawCard(Gfx& g, const Card& c, int16_t x, int16_t y, int16_t w);

// The messages of a conversation in `area`, newest at the bottom, `scroll` of them hidden below.
// get(i, card, ctx) fills message i (0 = the oldest). Returns true when older ones did not fit.
using CardGetter = void (*)(int i, Card& c, void* ctx);
bool drawThread(Gfx& g, const Rect& area, int count, int scroll, CardGetter get, void* ctx);

// A conversation's header: title and a dim subtitle, cut to `w` (the screen draws its buttons beside).
void drawHeader(Gfx& g, int16_t x, int16_t y, int16_t w, const char* title, const char* subtitle, uint16_t colour);
// The compose bar: a rounded field with `hint` and a send button; registered for the joystick.
void drawComposer(Gfx& g, const Rect& r, const char* hint, bool enabled);
// A row of a conversation list: avatar, name, the last message, its time, and the count of new ones.
void drawConversationRow(Gfx& g, const Rect& r, const char* name, const char* preview, const char* time, int unread,
                         uint16_t colour, bool hashAvatar);

}  // namespace mantis::ui::chat

#endif  // MANTIS_HAS_DISPLAY
