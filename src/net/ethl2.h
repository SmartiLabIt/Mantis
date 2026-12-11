// Mantis - raw layer-2 access to the wired W5500 link: a transparent tap on the receive path, and
// raw Ethernet-frame transmit.
//
// The W5500 is an ESP-IDF esp_eth driver whose frames normally go straight to the lwIP stack. This
// installs our own input hook in front of the stack: every frame is shown to a tap callback, which
// says whether the stack should still get it (Pass) or we have taken it (Consume). The default is
// Pass, so normal networking (DHCP, sockets) keeps working - the tap is transparent until a tool
// asks to look. send() puts a raw frame on the wire. The wired tools use this for ARP: host
// discovery reads the replies, the targeted man-in-the-middle sends the poison and relays frames.
//
// The tap callback runs on the Ethernet driver's task: it must be quick and must not block.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::ethl2 {

enum class Action { Pass, Consume };  // Pass: the stack still gets the frame. Consume: we took it.

// Called for every received frame. Returns Pass or Consume. Runs on the Ethernet driver task. The
// frame buffer is writable: a tool that forwards may rewrite it in place before send() and Consume.
using TapFn = Action (*)(uint8_t* frame, uint32_t len, void* ctx);

// Install the input hook (once; idempotent). The link must be up. Returns false if the driver is not
// ready. After this, frames flow normally (pass-through) until a tap is set.
bool begin();

// Forget the installed hook and the tap, so the next begin() re-installs. Call when the Ethernet
// driver is torn down (ETH.end): the next bring-up makes a NEW esp_eth handle the old hook is not on,
// so without this the L2 tools (host sweep, LLDP, ARP watch/MITM) silently stop receiving frames.
void reset();

// Set or clear (nullptr) the tap callback. Clearing returns the path to transparent pass-through.
void setTap(TapFn cb, void* ctx);

// Put a raw Ethernet frame on the wire. Returns false if the driver is not ready or transmit failed.
bool send(const uint8_t* frame, size_t len);

// Receive all frames, not only our own and broadcast (for multicast capture - LLDP, CDP). Turn it off
// again when done. Returns false if the driver is not ready.
bool setPromiscuous(bool on);

}  // namespace mantis::ethl2
