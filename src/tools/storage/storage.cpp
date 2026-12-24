// Mantis - tool "storage": the SD card.
// Command: sd. Guide: docs/tools/storage.md
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <Arduino.h>
#include <SD.h>
#include <esp_rom_crc.h>

#include "core/tool.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"

namespace mantis {

namespace {

void printInfo(Output& out) {
    sdcard::Info i;
    if (!sdcard::info(i)) {
        out.println("  no card mounted - insert one and type 'sd mount'");
        return;
    }
    out.printf("  %-8s %s\r\n", "Type", i.type);
    out.printf("  %-8s %.2f GB\r\n", "Card", i.cardBytes / 1e9);
    out.printf("  %-8s %.2f GB of %.2f GB used, %.2f GB free (%.1f MB used)\r\n", "Files", i.usedBytes / 1e9,
               i.totalBytes / 1e9, (i.totalBytes - i.usedBytes) / 1e9, i.usedBytes / 1048576.0);
}

void list(Output& out, const char* path) {
    File dir = SD.open(path);
    if (!dir || !dir.isDirectory()) {
        out.printf("  not a folder: %s\r\n", path);
        return;
    }
    int n = 0;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
        if (f.isDirectory()) {
            out.printf("  %-32s <folder>\r\n", f.name());
        } else {
            out.printf("  %-32s %10lu bytes\r\n", f.name(), static_cast<unsigned long>(f.size()));
        }
        ++n;
    }
    out.printf("  %d item%s\r\n", n, n == 1 ? "" : "s");
}

// Sends a file to the PC as base64 lines between two markers, with its CRC-32 at the end:
// tools/sdget.py reads it and saves the file. The card stays in the device.
void sendFile(Output& out, const char* path) {
    if (!sdcard::mounted()) {
        out.println("error: no card mounted");
        return;
    }
    File f = SD.open(path);
    if (!f || f.isDirectory()) {
        out.printf("error: not a file: %s\r\n", path);
        return;
    }
    static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    out.printf("MANTIS-FILE %lu %s\r\n", static_cast<unsigned long>(f.size()), path);
    uint8_t in[57];  // 57 bytes make one line of 76 base64 characters
    char line[80];
    uint32_t crc = 0;
    for (;;) {
        const int n = f.read(in, sizeof(in));
        if (n <= 0) break;
        crc = esp_rom_crc32_le(crc, in, static_cast<uint32_t>(n));
        size_t o = 0;
        for (int i = 0; i < n; i += 3) {
            const uint32_t v = (in[i] << 16) | ((i + 1 < n ? in[i + 1] : 0) << 8) | (i + 2 < n ? in[i + 2] : 0);
            line[o++] = kAlphabet[(v >> 18) & 63];
            line[o++] = kAlphabet[(v >> 12) & 63];
            line[o++] = i + 1 < n ? kAlphabet[(v >> 6) & 63] : '=';
            line[o++] = i + 2 < n ? kAlphabet[v & 63] : '=';
        }
        line[o++] = '\r';
        line[o++] = '\n';
        line[o] = '\0';
        out.write(line);
    }
    f.close();
    out.printf("MANTIS-FILE-END %08lX\r\n", static_cast<unsigned long>(crc));
}

void cmdSd(int argc, const char* const argv[], Output& out, void*) {
    if (argc < 2) {
        printInfo(out);
        return;
    }
    if (equalsIgnoreCase(argv[1], "mount")) {
        if (sdcard::mount()) {
            printInfo(out);
        } else {
            out.println("  no card, or not readable: use FAT32 or exFAT");
        }
    } else if (equalsIgnoreCase(argv[1], "unmount")) {
        sdcard::unmount();
        out.println("  unmounted: the card can be removed");
    } else if (equalsIgnoreCase(argv[1], "ls")) {
        if (!sdcard::mounted()) {
            out.println("  no card mounted");
            return;
        }
        list(out, argc > 2 ? argv[2] : "/");
    } else if (equalsIgnoreCase(argv[1], "cat") && argc > 2) {
        if (!sdcard::mounted()) {
            out.println("  no card mounted");
            return;
        }
        File f = SD.open(argv[2]);
        if (!f || f.isDirectory()) {
            out.printf("  not a file: %s\r\n", argv[2]);
            return;
        }
        constexpr size_t kMaxBytes = 16384;  // the console is not a file transfer
        char line[161];
        size_t n = 0, total = 0;
        while (f.available() && total < kMaxBytes) {
            const int c = f.read();
            ++total;
            if (c == '\n' || n == sizeof(line) - 1) {
                line[n] = '\0';
                out.printf("%s\r\n", line);
                n = 0;
                if (c == '\n') continue;
            }
            if (c != '\r') line[n++] = static_cast<char>(c);
        }
        if (n) {
            line[n] = '\0';
            out.printf("%s\r\n", line);
        }
        if (f.available()) out.printf("  ... (first %u bytes shown)\r\n", static_cast<unsigned>(kMaxBytes));
        f.close();
    } else if (equalsIgnoreCase(argv[1], "get") && argc > 2) {
        sendFile(out, argv[2]);
    } else if (equalsIgnoreCase(argv[1], "format")) {
        if (argc < 3 || !equalsIgnoreCase(argv[2], "yes")) {
            out.println("  this deletes EVERY file on the card. To confirm: sd format yes");
            return;
        }
        if (sdcard::eraseAll()) {
            out.println("  card erased");
            printInfo(out);
        } else {
            out.println("  no card mounted");
        }
    } else if (equalsIgnoreCase(argv[1], "probe")) {
        out.println("  trying the SD pins in every order (24), up to a minute...");
        const int hits = sdcard::probeWiring(
            [](int sck, int mosi, int miso, int cs, void* ctx) {
                static_cast<Output*>(ctx)->printf("  the card answers with SCK %d, MOSI %d, MISO %d, CS %d\r\n",
                                                  sck, mosi, miso, cs);
            },
            &out);
        if (hits == 0) out.println("  no order reaches the card: check the card, the wires and the power");
        if (sdcard::mount()) printInfo(out);
    } else {
        out.println("usage: sd [mount|unmount|ls [folder]|cat <file>|get <file>|format yes|probe]");
    }
}

class StorageTool : public Tool {
public:
    const char* id() const override { return "storage"; }
    const char* title() const override { return "SD card"; }
    ToolCategory category() const override { return ToolCategory::Storage; }
    uint32_t requiredCaps() const override { return hal::CapSdCard; }

    void begin(CommandTable& commands) override {
        commands.add({"sd", "[mount|unmount|ls|cat <file>|get <file>|format yes|probe]",
                      "SD card: information, mount, list, show, send, erase files, wiring",
                      cmdSd, this});
        sdcard::mount();
    }
};

}  // namespace

}  // namespace mantis

using mantis::StorageTool;
MANTIS_TOOL(StorageTool)
