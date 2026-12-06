// Mantis - the common TCP ports a LAN scan probes, and the service name of a port.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_ports.h"

namespace mantis::ports {

// A port and the service usually behind it. Kept short: the ports a scan has a real chance of
// finding on a home or small-office network, the ones whose presence says something.
namespace {
struct Entry {
    uint16_t port;
    const char* name;
};
const Entry kTable[] = {
    {21, "FTP"},        {22, "SSH"},        {23, "Telnet"},     {25, "SMTP"},
    {53, "DNS"},        {80, "HTTP"},       {110, "POP3"},      {139, "NetBIOS"},
    {143, "IMAP"},      {443, "HTTPS"},     {445, "SMB"},       {515, "LPD print"},
    {548, "AFP"},       {554, "RTSP"},      {631, "IPP print"}, {993, "IMAPS"},
    {1883, "MQTT"},     {3306, "MySQL"},    {3389, "RDP"},      {5000, "UPnP"},
    {5900, "VNC"},      {8080, "HTTP alt"}, {8443, "HTTPS alt"},{8883, "MQTT TLS"},
    {9100, "printer"},  {32400, "Plex"},
};
}  // namespace

// The ports a scan probes: the whole table, in the order above.
const uint16_t kCommon[] = {
    21, 22, 23, 25, 53, 80, 110, 139, 143, 443, 445, 515, 548, 554, 631, 993,
    1883, 3306, 3389, 5000, 5900, 8080, 8443, 8883, 9100, 32400,
};

int commonCount() {
    return static_cast<int>(sizeof(kCommon) / sizeof(kCommon[0]));
}

const char* name(uint16_t port) {
    for (const Entry& e : kTable) {
        if (e.port == port) return e.name;
    }
    return "";
}

}  // namespace mantis::ports
