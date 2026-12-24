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
// Slave -> master:
//   Info      proto(1) capable(1) pending(1) running(1) slotSize(4) tableSha(32) version NUL board NUL chip NUL
//   Status    forOp(1) code(1) value(4) message
//   Ack       code(1) next(4)
//   TcpData   offset(4) bytes...                  (received; sent again until a TcpAck covers it)
//   TcpEnd    code(1) total(4)                    (the other end closed the connection, or it broke)
//   Net       linkUp(1) hasIp(1) ip(4)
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

    Info = 0x81,
    Status = 0x82,
    Ack = 0x83,
    TcpData = 0x84,
    TcpEnd = 0x85,
    Net = 0x86,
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
};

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
