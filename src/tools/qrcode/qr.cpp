// Mantis - QR code tool: holds the text, the screen draws it. See qr.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "tools/qrcode/qr.h"

#include <cstdio>
#include <cstring>

#include "core/tool.h"

namespace mantis {

namespace qr {

namespace {
char g_text[256] = "";
}

void set(const char* t) {
    strncpy(g_text, t ? t : "", sizeof(g_text) - 1);
    g_text[sizeof(g_text) - 1] = '\0';
}
const char* text() { return g_text; }
bool has() { return g_text[0] != '\0'; }

}  // namespace qr

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdQr(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        if (qr::has()) out.printf("  QR text: \"%s\" - open the QR screen to show it\r\n", qr::text());
        else out.println("  usage: qr <text>   (a URL, or WIFI:T:WPA;S:<ssid>;P:<pass>;; to share Wi-Fi)");
        return;
    }
    // Join the arguments back into one string, so spaces work without quoting.
    char text[256];
    int p = 0;
    for (int i = 1; i < argc; ++i) {
        if (i > 1 && p < static_cast<int>(sizeof(text)) - 1) text[p++] = ' ';
        const int left = static_cast<int>(sizeof(text)) - p;
        if (left <= 1) break;
        p += snprintf(text + p, left, "%s", argv[i]);
    }
    text[p < static_cast<int>(sizeof(text)) ? p : static_cast<int>(sizeof(text)) - 1] = '\0';
    qr::set(text);
    out.printf("  QR set - open the QR screen (System -> Utilities) to show \"%s\"\r\n", qr::text());
}

class QrTool : public Tool {
public:
    const char* id() const override { return "qr"; }
    const char* title() const override { return "QR code"; }
    ToolCategory category() const override { return ToolCategory::System; }
    uint32_t requiredCaps() const override { return 0; }  // no hardware needed

    void begin(CommandTable& commands) override {
        commands.add({"qr", "<text>", "Show a QR code on the screen (URL, Wi-Fi, a handoff note)", cmdQr,
                      this});
    }
};

}  // namespace

}  // namespace mantis

using mantis::QrTool;
MANTIS_TOOL(QrTool)
