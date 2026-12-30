// Mantis - tool "update": the part both boards share. See fwupdate.h.
//
// Keeping a new app only once it has proved itself. Both bootloaders can go back to the previous app
// (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE), but the Arduino core marks a new app as good the moment it
// starts, unless verifyRollbackLater() says to wait - so here it does, and the app is marked good only
// once it works. If the new app crashes or restarts before that, the bootloader starts the previous one.
// The two boards keep their new apps together, as they update together:
//  - the S3 keeps its own once its main loop has run for ten seconds and the C5 answers with the same
//    version; then it tells a C5 still on trial to keep its own (Keep). An S3 on trial that does not get
//    there in two minutes goes back, and takes a C5 on trial back with it (Revert). An S3 that finds the
//    C5 on trial with another version (its own new app went back) takes the C5 back too. (fwupdate_main.cpp)
//  - the C5, installed by an S3 of 0.1.7 or later (Commit), waits for that Keep; installed piece by piece
//    by an older S3 (Begin/Data/Finish), it keeps its new app when the link to the S3 is up, as that S3
//    expects. (fwupdate_radio.cpp)
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <Arduino.h>
#include <esp_flash.h>
#include <esp_ota_ops.h>

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "core/tool.h"
#include "hal/hal.h"
#include "mantis_otalink.h"
#include "mantis_version.h"
#include "tools/fwupdate/fwupdate_internal.h"
#include "tools/link/link.h"

// The Arduino core asks this before it marks a new app good at start (esp32-hal-misc.c): true = we do it.
extern "C" bool verifyRollbackLater() { return true; }

namespace mantis::fwupdate::detail {

namespace ol = mantis::otalink;

namespace {

constexpr uint32_t kTableOffset = 0x8000;
constexpr uint32_t kTableSize = 3072;
constexpr uint32_t kProveMainMs = 10000;  // the S3's main loop must run this long before the app is kept

bool isRadioBoard() {
    const hal::LinkDef& l = hal::board().link;
    return hal::has(hal::CapLink) && !l.master;
}

}  // namespace

const char* ownBoard() { return isRadioBoard() ? kBoardC5 : kBoardS3; }
const char* ownChip() { return isRadioBoard() ? kChipC5 : kChipS3; }

bool ownTableSha(uint8_t out[32]) {
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    uint8_t buf[256];
    bool ok = true;
    for (uint32_t off = 0; off < kTableSize; off += sizeof(buf)) {
        if (esp_flash_read(nullptr, buf, kTableOffset + off, sizeof(buf)) != ESP_OK) {
            ok = false;
            break;
        }
        mbedtls_sha256_update(&c, buf, sizeof(buf));
    }
    if (ok) mbedtls_sha256_finish(&c, out);
    mbedtls_sha256_free(&c);
    return ok;
}

const esp_partition_t* freeSlot() { return esp_ota_get_next_update_partition(nullptr); }

uint8_t writerBegin(Writer& w, uint32_t size, const uint8_t sha[32]) {
    writerAbort(w);
    w.ready = false;
    w.staged = false;
    w.part = freeSlot();
    if (w.part == nullptr) return ol::NoSlot;
    if (size == 0 || size > w.part->size) return ol::BadArgs;
    // Sequential writes: each sector is erased as the image reaches it, so no call blocks for seconds.
    if (esp_ota_begin(w.part, OTA_WITH_SEQUENTIAL_WRITES, &w.handle) != ESP_OK) return ol::FlashError;
    mbedtls_sha256_init(&w.sha);
    mbedtls_sha256_starts(&w.sha, 0);
    memcpy(w.want, sha, 32);
    w.size = size;
    w.written = 0;
    w.open = true;
    MLOGI("update", "writing %lu bytes to %s", static_cast<unsigned long>(size), w.part->label);
    return ol::Ok;
}

uint8_t writerWrite(Writer& w, const uint8_t* data, size_t len) {
    if (!w.open) return ol::NotStarted;
    if (w.written + len > w.size) return ol::BadArgs;
    if (esp_ota_write(w.handle, data, len) != ESP_OK) {
        writerAbort(w);
        return ol::FlashError;
    }
    mbedtls_sha256_update(&w.sha, data, len);
    w.written += static_cast<uint32_t>(len);
    return ol::Ok;
}

uint8_t writerEnd(Writer& w, bool setBoot) {
    if (!w.open) return ol::NotStarted;
    uint8_t got[32];
    mbedtls_sha256_finish(&w.sha, got);
    mbedtls_sha256_free(&w.sha);
    w.open = false;
    if (w.written != w.size || memcmp(got, w.want, 32) != 0) {
        esp_ota_abort(w.handle);
        MLOGW("update", "the image written is not the one announced (%lu of %lu bytes)",
              static_cast<unsigned long>(w.written), static_cast<unsigned long>(w.size));
        return ol::HashMismatch;
    }
    const esp_err_t e = esp_ota_end(w.handle);  // the bootloader's own check of the image
    if (e != ESP_OK) {
        MLOGW("update", "the image does not pass the check: %s", esp_err_to_name(e));
        return e == ESP_ERR_OTA_VALIDATE_FAILED ? ol::ImageInvalid : ol::FlashError;
    }
    w.staged = true;
    if (!setBoot) {
        MLOGI("update", "new app in %s, checked; not set to start yet", w.part->label);
        return ol::Ok;
    }
    return writerCommit(w);
}

uint8_t writerCommit(Writer& w) {
    if (!w.staged || w.part == nullptr) return ol::NotStarted;
    if (esp_ota_set_boot_partition(w.part) != ESP_OK) return ol::FlashError;
    w.staged = false;
    w.ready = true;
    MLOGI("update", "new app in %s, set to start", w.part->label);
    return ol::Ok;
}

bool runningPending() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    return running != nullptr && esp_ota_get_state_partition(running, &st) == ESP_OK &&
           st == ESP_OTA_IMG_PENDING_VERIFY;
}

void writerAbort(Writer& w) {
    if (w.open) {
        esp_ota_abort(w.handle);
        mbedtls_sha256_free(&w.sha);
        w.open = false;
    }
}

}  // namespace mantis::fwupdate::detail

namespace mantis {

namespace {

using namespace fwupdate::detail;

// Marks the running app good once it has proved itself (see the top of the file). Runs every loop. The S3
// with its display proves itself with the C5 in fwupdate_main.cpp.
void proveRunningApp() {
    static bool settled = false;
    if (settled) return;
    if (!runningPending()) {
        settled = true;  // an app flashed from the PC, or one already kept
        return;
    }
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY
    return;  // the S3: with the C5, in fwupdate_main.cpp
#else
    const bool radio = hal::has(hal::CapLink) && !hal::board().link.master;
    if (radio && radioAwaitsKeep()) return;  // the S3 keeps it (Keep), or takes it back (Revert)
    const bool proved = radio ? c5::linkUp() : millis() > kProveMainMs;
    if (!proved) return;
    esp_ota_mark_app_valid_cancel_rollback();
    settled = true;
    MLOGI("update", "the new app %s works: kept", MANTIS_VERSION_FULL);
#endif
}

void printOwn(Output& out) {
    const esp_partition_t* running = esp_ota_get_running_partition();
    const esp_partition_t* next = freeSlot();
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    if (running) esp_ota_get_state_partition(running, &st);
    out.printf("  board      %s (%s), firmware %s\r\n", ownBoard(), ownChip(), MANTIS_VERSION_FULL);
    out.printf("  running    %s%s\r\n", running ? running->label : "?",
               st == ESP_OTA_IMG_PENDING_VERIFY ? " (new, on trial: not kept yet)" : "");
#if !(defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY)
    if (st == ESP_OTA_IMG_PENDING_VERIFY)
        out.printf("  trial      %s\r\n", radioAwaitsKeep() ? "kept when the S3 says so (Keep)" : "kept when the link is up");
#endif
    if (next)
        out.printf("  free slot  %s, %lu KB\r\n", next->label, static_cast<unsigned long>(next->size >> 10));
    else
        out.printf("  free slot  none: a single-app table, updated from the PC only\r\n");
    uint8_t sha[32];
    if (ownTableSha(sha)) {
        out.printf("  table      sha256 ");
        for (int i = 0; i < 32; ++i) out.printf("%02x", sha[i]);
        out.printf("\r\n");
    }
}

class UpdateTool : public Tool {
public:
    const char* id() const override { return "update"; }
    const char* title() const override { return "Update"; }
    ToolCategory category() const override { return ToolCategory::System; }

    void begin(CommandTable& commands) override {
        radio_ = hal::has(hal::CapLink) && !hal::board().link.master;
        if (radio_) {
#if !(defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY)
            radioBegin();
#endif
            commands.add({"update", "", "this board's app slots and version (the S3 runs the updates)", cmdRadio,
                          this});
        } else {
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY
            mainBegin(commands);
#endif
        }
    }

    void loop() override {
        proveRunningApp();
        if (radio_) {
#if !(defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY)
            radioLoop();
#endif
        } else {
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY
            mainLoop();
#endif
        }
    }

    static void cmdRadio(int argc, const char* const argv[], Output& out, void*) {
#if defined(MANTIS_OTA_TEST) && !(defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY)
        if (argc > 1 && strcmp(argv[1], "awaitkeep") == 0) {  // test builds only
            radioTestAwaitKeep();
            out.printf("  test: the running app waits for the S3's Keep\r\n");
            return;
        }
#endif
        (void)argc;
        (void)argv;
        printOwn(out);
    }

private:
    bool radio_ = false;
};

}  // namespace

// For the S3's console (fwupdate_main.cpp).
namespace fwupdate::detail {
void printOwnSlots(Output& out) { printOwn(out); }
}  // namespace fwupdate::detail

}  // namespace mantis

using mantis::UpdateTool;
MANTIS_TOOL(UpdateTool)
