// Mantis - shared TCP port prober. See portscan.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "net/portscan.h"

#include <Arduino.h>
#include <errno.h>
#include <fcntl.h>
#include <lwip/sockets.h>

#include <cstring>

#include "mantis_ports.h"

namespace mantis::portscan {

bool probe(const uint8_t ip[4], uint16_t port, int timeoutMs) {
    const int s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s < 0) return false;
    ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr =
        htonl(((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3]);

    bool open = false;
    const int r = ::connect(s, (struct sockaddr*)&addr, sizeof(addr));
    if (r == 0) {
        open = true;  // connected straight away
    } else if (errno == EINPROGRESS) {
        fd_set wset;
        FD_ZERO(&wset);
        FD_SET(s, &wset);
        struct timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        if (::select(s + 1, nullptr, &wset, nullptr, &tv) > 0) {
            int err = 0;
            socklen_t len = sizeof(err);
            ::getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len);
            open = (err == 0);
        }
    }
    ::close(s);
    return open;
}

int scanCommon(const uint8_t ip[4], uint16_t* open, int maxOpen, int timeoutMs) {
    int count = 0;
    const int n = ports::commonCount();
    for (int i = 0; i < n && count < maxOpen; ++i) {
        const uint16_t port = ports::kCommon[i];
        if (probe(ip, port, timeoutMs)) open[count++] = port;
        delay(1);
    }
    return count;
}

}  // namespace mantis::portscan
