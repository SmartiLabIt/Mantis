// Mantis - how the monitor hands frames to the capture. Internal to src/tools/monitor/.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

#include <esp_wifi_types.h>

namespace mantis::capture {

// Called in the task of the Wi-Fi driver for every frame, `len` without the FCS: copies it into
// the capture buffer, or counts it as dropped. Returns at once.
void feed(const wifi_promiscuous_pkt_t* pkt, uint16_t len, uint8_t channel);

}  // namespace mantis::capture
