// Mantis - the device's own HTTPS requests (to smartilab.it, for the update over the air).
//
// A small HTTP/1.1 client over TLS (mbedTLS), on a transport the caller picks: a TCP socket on the board's
// own Wi-Fi or Ethernet, or (on the S3) a TCP connection the C5 opens on its wired Ethernet and carries
// over the link. Only the roots in https_roots.h are trusted. One request at a time, blocking: call it
// from a task of its own, never from the main loop. The body of a GET is handed to a sink as it arrives.
// Built for both boards: the C5 fetches its own app with it (its 8 MB of PSRAM hold the TLS buffers).
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mantis::https {

// A byte stream to a host. read() waits at most timeoutMs: it returns the bytes read (> 0), 0 when the
// other end has closed, -1 on an error, -2 on a timeout.
class Transport {
public:
    virtual ~Transport() = default;
    virtual bool connect(const char* host, uint16_t port) = 0;
    virtual bool write(const uint8_t* data, size_t len) = 0;  // all of it, or false
    virtual int read(uint8_t* buf, size_t len, uint32_t timeoutMs) = 0;
    virtual void close() = 0;
};

// A TCP socket on whatever interface is up (the S3's Wi-Fi).
Transport& socketTransport();

// Gets the body in pieces; return false to stop the download (the request then fails).
using Sink = bool (*)(const uint8_t* data, size_t len, void* ctx);

struct Result {
    bool ok;            // the request ran, the status is 2xx and the whole body went to the sink
    int status;         // the HTTP status (0 if none came)
    int32_t length;     // the Content-Length (-1 if the server did not say)
    uint32_t received;  // body bytes handed to the sink
    char error[56];     // what went wrong, for the screen and the log ("" when ok)
};

// GET `url` (https://host[:port]/path), the body to `sink`. A body longer than `maxBytes` fails.
Result get(Transport& t, const char* url, Sink sink, void* ctx, uint32_t maxBytes);

// POST `body` (JSON) to `url`; ok when the status is 2xx. The answer is read and dropped.
Result postJson(Transport& t, const char* url, const char* body);

}  // namespace mantis::https
