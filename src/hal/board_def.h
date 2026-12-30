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
    CapSdCard     = 1u << 10,  // SD card slot wired (whether a card is inserted is checked at run time)
    CapButtons    = 1u << 11,
    CapBattery    = 1u << 12,
    CapRtc        = 1u << 13,  // real-time clock found on the I2C bus at start
    CapNrf24      = 1u << 14,
    CapStatusLed  = 1u << 15,
    CapI2c        = 1u << 16,  // I2C bus wired (RTC, sensors)
    CapEthernet   = 1u << 17,  // wired Ethernet controller (W5500) on an SPI bus
    CapGps        = 1u << 18,  // GPS module (NEO-6M) on a UART
    CapLink       = 1u << 19,  // inter-board link (S3<->C5) on a UART
    CapNfc        = 1u << 20,  // PN532 NFC reader found on the I2C bus at start
    CapInfrared   = 1u << 21,  // infrared receiver + emitter wired (from the board profile, no probe)
    CapSubghz     = 1u << 22,  // CC1101 sub-GHz transceiver on an SPI bus (from the board profile)
    CapLora       = 1u << 23,  // SX1262 LoRa transceiver on an SPI bus (from the board profile)
};

constexpr int8_t kNoPin = -1;

// The two general-purpose SPI controllers of the ESP32-S3. The ESP32-C5 has only the primary one.
enum class SpiHost : uint8_t { Primary, Secondary };

struct SpiBus {
    SpiHost host;
    int8_t sck;
    int8_t mosi;
    int8_t miso;
};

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
    int8_t back;
    bool activeLow;  // true: the button connects the pin to GND (internal pull-up)
    int8_t right;    // RIGHT on a pin of its own; kNoPin when RIGHT is wired to OK's pin
};

struct BatteryPins {
    int8_t adc;       // analog input through a resistor divider
    float divider;    // battery voltage / voltage at the pin, e.g. 2.0 for two equal resistors
    uint8_t cells;    // Li-ion cells in series: 1 (3.0-4.2 V) or 2 (6.0-8.4 V)
};

enum class Panel : uint8_t { None, Ili9341 };

struct DisplayDef {
    Panel panel;
    uint16_t width;          // native size, portrait
    uint16_t height;
    SpiBus bus;
    int8_t cs;
    int8_t dc;
    int8_t rst;
    int8_t backlight;        // PWM: the brightness can be set
    uint32_t writeHz;        // SPI clock
};

enum class TouchController : uint8_t { None, Xpt2046 };

struct TouchDef {
    TouchController controller;  // on the same SPI bus as the display
    int8_t cs;
    int8_t irq;
    uint32_t spiHz;
};

struct SdDef {
    SpiBus bus;
    int8_t cs;
    uint32_t spiHz;
};

enum class EthPhy : uint8_t { None, W5500 };

// A wired Ethernet controller (W5500) on an SPI bus, usually the same bus as the SD card with its
// own chip-select. INT and RST are optional (kNoPin: poll for frames, reset in software).
struct EthernetDef {
    EthPhy phy;
    SpiBus bus;
    int8_t cs;
    int8_t irq;
    int8_t rst;
    uint32_t spiHz;
};

// A GPS module (u-blox NEO-6M) on a UART. `rx` is the ESP32 pin that receives the module's TX;
// `tx` (optional, kNoPin) sends to the module's RX for configuration. Pins stay kNoPin until the
// module is wired, then CapGps turns on. The data is read-only NMEA at `baud` (NEO-6M default 9600).
struct GpsDef {
    int8_t rx;
    int8_t tx;
    uint32_t baud;
};

// An nRF24L01+ transceiver on an SPI bus: `ce` (chip enable) and `csn` (chip select); `irq` is
// optional (kNoPin: poll instead). Pins stay kNoPin until the module is wired, then CapNrf24 turns
// on. On Mantis this is planned for the ESP32-C5 (the S3's two SPI buses are already taken).
struct Nrf24Def {
    SpiBus bus;
    int8_t ce;
    int8_t csn;
    int8_t irq;
};

// A CC1101 sub-GHz transceiver (300-928 MHz) on an SPI bus, with its own chip-select `csn`. `gdo0` is
// the async serial data line: the CC1101 outputs the demodulated OOK on it in RX, and the MCU drives
// it in async TX, so it is required for capture and replay. `gdo2` is an optional second status line
// (kNoPin: unused; the OOK tools do not need it). Pins stay kNoPin until the module is wired, then
// CapSubghz turns on. On Mantis the CC1101 is on the ESP32-C5, sharing the one FSPI bus with the W5500
// and the nRF24 (one owner at a time), driven from the S3 over the link.
struct Cc1101Def {
    SpiBus bus;
    int8_t csn;
    int8_t gdo0;
    int8_t gdo2;
};

// A Semtech SX1262 LoRa transceiver (300-930 MHz, e.g. the Waveshare Core1262-868M) on an SPI bus, with
// its own chip-select `nss`. `busy` is the module's BUSY output: the MCU waits for it low before each
// command. `dio1` is the main interrupt line (TX done, RX done, timeout...). `rxen` drives the antenna RF
// switch to the receive path and is held low while idle and in TX; the transmit path is driven by the
// SX1262's own DIO2 (bridged to the module's TXEN), so only RXEN is wired to a GPIO. `reset` is the
// module's NRESET; it is kNoPin when NRESET is tied to the board's EN line (the module then resets with
// the host and there is no separate reset GPIO). Pins stay kNoPin until the module is wired, then CapLora
// turns on. On Mantis the SX1262 is on the ESP32-C5, sharing the one FSPI bus with the W5500, the nRF24
// and the CC1101 (one owner at a time), driven from the S3 over the link.
struct LoraDef {
    SpiBus bus;
    int8_t nss;
    int8_t busy;
    int8_t dio1;
    int8_t rxen;
    int8_t reset;  // kNoPin when NRESET is tied to the board EN
};

// A PN532 NFC reader on the I2C bus (13.56 MHz). It is found at run time (i2c address 0x24), so CapNfc
// turns on when it answers. `irq` is optional: the PN532 pulls it low when it has a result, so the tool
// waits on it instead of polling (kNoPin falls back to polling). `rst` (optional, kNoPin if not wired)
// is the module's RSTPDN: pulsed at boot and in begin() to hard-reset the chip, so it never stays stuck
// in target mode after emulation (the PN532 has no reset of its own over I2C).
struct NfcDef {
    int8_t irq;
    int8_t rst;
};

// Infrared: a 3-pin 38 kHz demodulating IR receiver (VS1838B-compatible) on `rx` - its OUT pin idles
// high and pulses low on a mark - and a 940 nm IR LED on `tx`, driven with a 38 kHz carrier. `tx`
// gates the LED through an NPN transistor (2N2222) so the LED runs off 5 V, not the GPIO's few mA:
// `tx` -> 1k to the base (10k base-to-GND pull-down), 5 V -> 47R -> LED -> collector, emitter to
// GND. The drive is non-inverting (GPIO high = LED on), so the firmware is identical to a direct
// resistor hookup; only the range changes (a metre direct, ~10 m through the transistor). There is no
// way to probe an IR part, so CapInfrared turns on simply when `rx` is set in the profile. kNoPin on a
// board without IR.
struct IrDef {
    int8_t rx;
    int8_t tx;
};

// The inter-board link (S3 <-> C5) on a UART. `tx` sends to the other board's RX, `rx` receives its
// TX; `master` true means this board drives the exchange (sends PING), false means it replies (PONG).
// Pins stay kNoPin until wired, then CapLink turns on. Framing is in lib/MantisCore (mantis_link).
struct LinkDef {
    int8_t tx;
    int8_t rx;
    uint32_t baud;
    bool master;
    uint8_t uart;      // which UART controller: must not clash with the GPS (UART1 on the S3)
    int8_t resetPeer;  // master only: a GPIO wired to the peer board's EN, to reset/wake it (pulse
                       // low, otherwise high-Z so the peer's own pull-up runs it). kNoPin if unwired.
                       // Lets the master restart the slave and wake it from deep sleep (link is dead
                       // in deep sleep). The slave leaves this kNoPin.
};

// Limits of the Wi-Fi radio on this board. `maxTxPower` caps the transmit power, in the 0.25 dBm
// steps esp_wifi_set_max_tx_power() takes (68 = 17 dBm); 0 leaves the chip default (20 dBm). A board
// whose supply or antenna cannot carry the top power step sends nothing at all up there (an access
// point that reports "up" but nobody sees), while it still receives - so the cap is per board.
struct WifiDef {
    int8_t maxTxPower;
};

// The drive strength of the pads of an SPI bus that runs on dupont wires to several modules: its clock,
// data-out and chip-select pins. `drive` 1..4 is GPIO_DRIVE_CAP_0..3; 0 leaves the chip default
// (CAP_2). Too strong a drive on long wires with several loads gives wrong reads (hal::busPads).
struct BusPadsDef {
    uint8_t drive;
};

struct BoardDef {
    const char* id;            // short name, as in the PlatformIO environment: "esp32s3_nano"
    const char* name;          // shown to the user: "ESP32-S3 Nano (N16R8)"
    Chip chip;
    uint32_t caps;             // Cap bits of the chip and the board
    LedPins led;
    I2cPins i2c;
    ButtonPins buttons;
    BatteryPins battery;
    DisplayDef display;
    TouchDef touch;
    SdDef sd;
    EthernetDef ethernet;
    GpsDef gps;
    Nrf24Def nrf24;
    Cc1101Def cc1101;
    LoraDef lora;
    NfcDef nfc;
    IrDef ir;
    LinkDef link;
    WifiDef wifi;
    BusPadsDef busPads;
    const int8_t* reserved;    // pins that must not be wired: flash, PSRAM, USB
    uint8_t reservedCount;
};

}  // namespace mantis::hal
