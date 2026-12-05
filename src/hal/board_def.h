// Mantis - description of a board profile.
//
// A board profile is a constant BoardDef in src/hal/boards/<id>.h: what the chip can do, and
// which pins the external parts (display, buttons, SD card...) are wired to. The firmware never
// uses a pin number directly: it asks the HAL. To support a new board, write a new profile; the
// tools do not change. See docs/hal.md.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stdint.h>

namespace mantis::hal {

enum class Chip : uint8_t { Esp32S3, Esp32C5 };

// Capabilities. The radio ones come with the chip; the others are present when the profile
// assigns the pins of that part. CapPsram is confirmed at run time.
enum Cap : uint32_t {
    CapWifi24     = 1u << 0,   // Wi-Fi 2.4 GHz
    CapWifi5      = 1u << 1,   // Wi-Fi 5 GHz
    CapBle        = 1u << 2,   // Bluetooth Low Energy
    CapPsram      = 1u << 3,   // external RAM, found at boot
    CapUsbNative  = 1u << 4,   // console on the USB of the chip
    CapExtAntenna = 1u << 5,   // connector for an external antenna (u.FL / IPEX)

    CapDisplay    = 1u << 8,
    CapTouch      = 1u << 9,
    CapSdCard     = 1u << 10,
    CapButtons    = 1u << 11,
    CapBattery    = 1u << 12,
    CapRtc        = 1u << 13,
    CapNrf24      = 1u << 14,
    CapStatusLed  = 1u << 15,
};

constexpr int8_t kNoPin = -1;

struct LedPins {
    int8_t pin;
    bool activeLow;
};

struct I2cPins {
    int8_t sda;
    int8_t scl;
};

struct ButtonPins {
    int8_t up;
    int8_t down;
    int8_t ok;
    bool activeLow;  // true: the button connects the pin to GND (internal pull-up)
};

struct BatteryPins {
    int8_t adc;       // analog input through a resistor divider
    float divider;    // battery voltage / voltage at the pin, e.g. 2.0 for two equal resistors
};

struct BoardDef {
    const char* id;            // short name, as in the PlatformIO environment: "esp32s3_nano"
    const char* name;          // shown to the user: "ESP32-S3 Nano (N16R8)"
    Chip chip;
    uint32_t caps;             // Cap bits
    LedPins led;
    I2cPins i2c;
    ButtonPins buttons;
    BatteryPins battery;
    const int8_t* reserved;    // pins that must not be wired: flash, PSRAM, USB
    uint8_t reservedCount;
};

}  // namespace mantis::hal
