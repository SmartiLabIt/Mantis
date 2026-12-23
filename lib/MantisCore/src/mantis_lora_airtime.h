// Mantis - LoRa time on air and the transmit duty cycle, for the LoRa tools that transmit.
//
// Pure C++, no hardware. airtimeUs() is the Semtech time-on-air formula (SX126x datasheet, 6.1.4) for an
// explicit- or implicit-header LoRa packet. DutyCycle keeps the airtime spent over a rolling window (an
// hour) in one-minute buckets and says whether a packet still fits the budget, or how long to wait.
// dutyPermilleFor() / maxPowerDbmFor() give the ETSI limits (ERC 70-03) of the sub-band a frequency is
// in. Host tests: test/test_lora_airtime.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::lora {

// Time on air in microseconds. sf 5-12, bwHz (e.g. 125000), cr 1-4 (= 4/5..4/8), preamble symbols,
// payload bytes, explicit header, CRC on, low-data-rate optimisation.
uint32_t airtimeUs(uint8_t sf, uint32_t bwHz, uint8_t cr, uint16_t preamble, uint8_t payloadLen,
                   bool explicitHeader, bool crcOn, bool ldro);

// Whether the low-data-rate optimisation is required (symbol time >= 16.38 ms: SF11/12 at 125 kHz).
bool ldroRequired(uint8_t sf, uint32_t bwHz);

// The duty-cycle limit of the ETSI sub-band `hz` is in, in permille of the time (10 = 1 %). Outside the
// bands below: 10 (1 %), the conservative default.
uint16_t dutyPermilleFor(uint32_t hz);

// The radiated power limit of that sub-band, in dBm (ERP); 14 (25 mW) outside the bands below.
int8_t maxPowerDbmFor(uint32_t hz);

// The shortest spacing for a sender that transmits airMs every period and must stay within `permille`
// of the time: airMs * 1000 / permille, plus 15 % of margin (so it never meets the limit), at least minMs.
uint32_t periodForDutyMs(uint32_t airMs, uint16_t permille, uint32_t minMs);

// Airtime spent in a rolling window, in one-minute buckets (so the window is accurate to a minute and
// errs on the safe side: a packet stays counted until its whole minute has left the window).
class DutyCycle {
public:
    static constexpr int kBuckets = 60;

    explicit DutyCycle(uint32_t windowMs = 3600000u, uint16_t permille = 10);

    void setPermille(uint16_t permille) { permille_ = permille; }
    uint16_t permille() const { return permille_; }
    uint32_t budgetMs() const;               // the airtime allowed in the window
    uint32_t usedMs(uint32_t nowMs) const;   // the airtime spent in the window up to now

    // True when a packet of airMs still fits; otherwise false, with *waitMs set to how long until it does
    // (0 when it can never fit, a packet longer than the whole budget).
    bool canSend(uint32_t nowMs, uint32_t airMs, uint32_t* waitMs) const;
    void record(uint32_t nowMs, uint32_t airMs);

private:
    uint32_t bucketMs_;
    uint16_t permille_;
    uint32_t window_;
    uint32_t id_[kBuckets];   // which minute (nowMs / bucketMs_) each slot holds
    uint32_t air_[kBuckets];  // the airtime spent in that minute, ms
};

}  // namespace mantis::lora
