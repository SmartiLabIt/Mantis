// Mantis - the update over the air on the S3<->C5 link.
//
// FROZEN: every version of the firmware must keep these operations and layouts exactly, so that any S3
// can update any C5 (and the other way round over the cable) even after the rest of the link protocol
// has changed. Add new operations with new numbers; never change or reuse one. Numbers are little
// endian; strings end with a NUL.
//
// They travel in link frames of type 0x70 (mantis_link.h: Ota); payload[0] is the operation.
//
// Master (S3) -> slave (C5):
//   Hello     -                                   -> Info
//   Begin     size(4) sha256(32)                  -> Status(Begin): the slave opens its free app slot
//   Data      offset(4) bytes...                  -> Ack: the slave wrote them (or says where it is)
//   Finish    -                                   -> Status(Finish): image checked and set to boot; the
//                                                    slave restarts into it a moment later
//   Abort     -                                   -> Status(Abort)
//   NetUp     -                                   -> Net: bring the wired network (W5500) up, report it
//   TcpOpen   port(2) host                        -> Status(TcpOpen): a TCP connection over the wire. The
//                                                    S3 runs TLS and HTTP through it: the C5 has no memory
//                                                    for TLS, and only carries the bytes
//   TcpSend   offset(4) bytes...                  -> Ack: written to the connection
//   TcpAck    next(4)                             (the S3 has the received bytes up to `next`)
//   TcpClose  -                                   -> Status(TcpClose)
//
// Since 0.1.7 the slave is the device's way to the internet for the update (CapsInfo kCapNet): it reaches
// smartilab.it over its Wi-Fi (2.4 or 5 GHz) or its cable, for both boards. The network of a request is
// via(1): 0 = the Wi-Fi network of WifiCreds, 1 = the wired Ethernet; the slave joins or brings it up at the
// first request and keeps it until Leave.
//   Caps      -                                   -> CapsInfo (a slave older than 0.1.7 does not answer)
//   WifiCreds ssid NUL pass NUL                   -> Status(WifiCreds)
//   Fetch     via(1) size(4) sha256(32) url NUL   -> FetchProgress..., then Status(Fetch): the slave downloads
//                                                    its own app, writes it to its free slot and checks it
//                                                    against size and sha256. Staged only: Commit starts it
//   Get       via(1) max(4) sha256(32) url NUL    -> FetchProgress..., then Status(Get): the slave downloads a
//                                                    body (at most max bytes; with a sha256 other than all
//                                                    zeros, exactly max bytes of that hash) and holds it for
//                                                    Pull. value: its length when Ok, else the HTTP status
//   Pull      offset(4) count(1)                  -> up to `count` PullData, back to back, from `offset`
//   Post      via(1) url NUL json NUL             -> Status(Post): value is the HTTP status
//   Leave     -                                   -> Status(Leave): the slave drops the body it holds, and the
//                                                    network it joined or brought up for the requests
//   Commit    -                                   -> Status(Commit): the staged app is set to boot; the slave
//                                                    restarts into it a moment later, and keeps it only on Keep
//   Keep      -                                   -> Status(Keep): the running app, new, is kept (value 1), or
//                                                    was kept already (value 0)
//   Revert    -                                   -> Status(Revert): the running app, new and not kept, is
//                                                    given up: the slave restarts with it still on trial, and
//                                                    its bootloader starts the previous one
//   Speed     baud(4)                             -> Status(Speed) at the present speed, then both ends change
//                                                    to `baud`. The slave goes back to its board's speed by
//                                                    itself after 3 s with no frame
//   Pattern   size(4)                             -> Status(Pattern): the slave holds `size` bytes of the test
//                                                    pattern (testPattern) for Pull: the link test
//   Again     forOp(1)                            -> Status(forOp): the outcome of the last Fetch, Get or Post
//                                                    again (Busy while it runs, NotStarted if none). For a
//                                                    master that may have lost it: one writing its flash
//                                                    loses what arrives on the link meanwhile
// Slave -> master:
//   Info      proto(1) capable(1) pending(1) running(1) slotSize(4) tableSha(32) version NUL board NUL chip NUL
//   Status    forOp(1) code(1) value(4) message
//   Ack       code(1) next(4)
//   TcpData   offset(4) bytes...                  (received; sent again until a TcpAck covers it)
//   TcpEnd    code(1) total(4)                    (the other end closed the connection, or it broke)
//   Net       linkUp(1) hasIp(1) ip(4)
//   CapsInfo  flags(4)
//   FetchProgress done(4) total(4)                (about four a second while it downloads)
//   PullData  offset(4) crc32(4) bytes...         (at most kMaxChunk; none at or past the end). The CRC-32
//                                                    (crc32 below) of the bytes: the link's own 8-bit check
//                                                    lets one damaged frame in 256 through
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::otalink {

constexpr uint8_t kProto = 1;

enum Op : uint8_t {
    Hello = 0x01,
    Begin = 0x02,
    Data = 0x03,
    Finish = 0x04,
    Abort = 0x05,
    NetUp = 0x06,
    TcpOpen = 0x07,
    TcpSend = 0x08,
    TcpAck = 0x09,
    TcpClose = 0x0A,
    Caps = 0x0B,
    WifiCreds = 0x0C,
    Fetch = 0x0D,
    Get = 0x0E,
    Pull = 0x0F,
    Post = 0x10,
    Leave = 0x11,
    Commit = 0x12,
    Keep = 0x13,
    Revert = 0x14,
    Speed = 0x15,
    Pattern = 0x16,
    Again = 0x17,

    Info = 0x81,
    Status = 0x82,
    Ack = 0x83,
    TcpData = 0x84,
    TcpEnd = 0x85,
    Net = 0x86,
    CapsInfo = 0x87,
    FetchProgress = 0x88,
    PullData = 0x89,
};

enum Code : uint8_t {
    Ok = 0,
    Busy = 1,          // another update job is running
    BadArgs = 2,
    NoSlot = 3,        // this board has no second app slot (single-app table)
    FlashError = 4,
    BadOffset = 5,     // the piece is not the next one: Ack.next says which is
    HashMismatch = 6,  // the image written is not the one announced
    ImageInvalid = 7,  // the image does not pass the bootloader's own check
    NetDown = 8,       // no wired network
    NetError = 9,      // the connection broke
    NotStarted = 10,   // Data or Finish with no Begin, TcpSend with no connection
    ConnectFailed = 11,  // TcpOpen: the host could not be reached
    WifiFailed = 12,     // the Wi-Fi network could not be joined (the message says why)
    DownloadFailed = 13, // the HTTPS request failed (the message says why; value: the HTTP status, if any)
    NoPrevious = 14,     // (not used: a Revert always goes back, through the bootloader)
};

// CapsInfo flags.
constexpr uint32_t kCapNet = 1u << 0;  // WifiCreds, Fetch, Get, Pull, Post, Leave, Commit, Keep, Revert, Speed, Pattern, Again

// The link's speeds for a transfer (Speed): the fastest that holds is used, the board's own otherwise.
constexpr uint32_t kMinBaud = 115200;
constexpr uint32_t kMaxBaud = 3000000;

// CRC-32 (IEEE 802.3, as zlib's crc32) of `len` bytes, starting from `crc` (0 for the first piece).
uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0);

// The link test's bytes (Pattern): every byte value, the link's flag and escape included.
void testPattern(uint8_t* out, size_t len);

// Bytes of data per Data/TcpSend/TcpData frame, at most: the frame (op, offset and these) stays under the link's
// 255-byte payload, and its byte-stuffed form under the sender's buffer (see fitStuffed).
constexpr size_t kMaxChunk = 232;

// How many of the first `len` bytes of `data` fit in a piece whose byte-stuffed size (each 0x7E or 0x7D
// takes two bytes) is at most `budget`, and at most kMaxChunk. Lets a sender cut a piece that always
// fits its frame buffer, whatever the image holds.
size_t fitStuffed(const uint8_t* data, size_t len, size_t budget);

inline void put32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}
inline uint32_t get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace mantis::otalink
