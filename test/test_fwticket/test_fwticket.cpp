// Host unit tests of the update ticket (lib/MantisCore/src/mantis_fwticket): pio test -e native
//
// The JSON below has the shape the SmartiLab console signs (Firmware\Manual::update, UpdateTicket):
// notes as an array of lines, partitions as the SHA-256 of the table or null, absolute file addresses.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include <unity.h>

#include <cstring>
#include <string>

#include "mantis_fwticket.h"

namespace fw = mantis::fwticket;

void setUp() {}
void tearDown() {}

namespace {

const char* kShaA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
const char* kShaB = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

std::string ticketJson(const char* partitions = nullptr) {
    std::string s = "{\"v\":1,\"type\":\"fw-update\",\"product\":\"mantis\",\"board\":\"mantis-s3\",\"chip\":\"ESP32-S3\","
                    "\"version\":\"0.2.0\",\"release\":7,\"at\":1798000000,"
                    "\"notes\":[\"Aggiornamento senza cavo\",\"Il logo è visibile\"],\"partitions\":";
    s += partitions ? std::string("\"") + partitions + "\"" : std::string("null");
    s += ",\"parts\":[";
    s += std::string("{\"kind\":\"bootloader\",\"offset\":0,\"size\":20976,\"sha256\":\"") + kShaA +
         "\",\"url\":\"https://smartilab.it/sc/api/firmware/file/aa/bootloader.bin\"},";
    s += std::string("{\"kind\":\"partitions\",\"offset\":32768,\"size\":3072,\"sha256\":\"") + kShaB +
         "\",\"url\":\"https://smartilab.it/sc/api/firmware/file/bb/partitions.bin\"},";
    s += std::string("{\"kind\":\"app\",\"offset\":65536,\"size\":2229296,\"sha256\":\"") + kShaA +
         "\",\"url\":\"https://smartilab.it/sc/api/firmware/file/cc/firmware.bin\"}";
    s += "]}";
    return s;
}

std::string b64url(const std::string& in) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    uint32_t acc = 0;
    int bits = 0;
    for (unsigned char c : in) {
        acc = (acc << 8) | c;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            out += k[(acc >> bits) & 63];
        }
    }
    if (bits > 0) out += k[(acc << (6 - bits)) & 63];
    return out;
}

}  // namespace

void test_base64url_decode() {
    uint8_t out[16];
    TEST_ASSERT_EQUAL_INT(0, fw::base64urlDecode("", 0, out, sizeof(out)));
    TEST_ASSERT_EQUAL_INT(1, fw::base64urlDecode("Zg", 2, out, sizeof(out)));
    TEST_ASSERT_EQUAL_UINT8('f', out[0]);
    TEST_ASSERT_EQUAL_INT(3, fw::base64urlDecode("Zm9v", 4, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY("foo", out, 3);
    TEST_ASSERT_EQUAL_INT(2, fw::base64urlDecode("Zm8=", 4, out, sizeof(out)));
    TEST_ASSERT_EQUAL_INT(2, fw::base64urlDecode("-_8", 3, out, sizeof(out)));  // 0xFB 0xFF
    TEST_ASSERT_EQUAL_UINT8(0xFB, out[0]);
    TEST_ASSERT_EQUAL_UINT8(0xFF, out[1]);
    TEST_ASSERT_EQUAL_INT(-1, fw::base64urlDecode("Zm9v!", 5, out, sizeof(out)));  // not base64
    TEST_ASSERT_EQUAL_INT(-1, fw::base64urlDecode("Z", 1, out, sizeof(out)));      // a length that cannot be
    TEST_ASSERT_EQUAL_INT(-1, fw::base64urlDecode("Zm9vZm9v", 8, out, 5));          // does not fit
}

void test_split_good_ticket() {
    const std::string json = ticketJson(kShaB);
    std::string sig(64, '\x5a');
    const std::string t = std::string("SLFW1.") + b64url(json) + "." + b64url(sig);
    uint8_t data[2048];
    size_t n = 0;
    uint8_t s[64];
    TEST_ASSERT_TRUE(fw::split(t.c_str(), data, sizeof(data), &n, s));
    TEST_ASSERT_EQUAL_size_t(json.size(), n);
    TEST_ASSERT_EQUAL_MEMORY(json.data(), data, n);
    TEST_ASSERT_EQUAL_MEMORY(sig.data(), s, 64);
    // A line end after the ticket (as read from an HTTP body) is fine.
    TEST_ASSERT_TRUE(fw::split((t + "\n").c_str(), data, sizeof(data), &n, s));
}

void test_split_rejects() {
    const std::string body = b64url(ticketJson(kShaB));
    const std::string sig = b64url(std::string(64, '\x5a'));
    uint8_t data[2048];
    size_t n;
    uint8_t s[64];
    TEST_ASSERT_FALSE(fw::split((std::string("SLFW2.") + body + "." + sig).c_str(), data, sizeof(data), &n, s));
    TEST_ASSERT_FALSE(fw::split((std::string("SLFW1.") + body).c_str(), data, sizeof(data), &n, s));
    TEST_ASSERT_FALSE(fw::split((std::string("SLFW1.") + body + "." + sig + ".x").c_str(), data, sizeof(data), &n, s));
    TEST_ASSERT_FALSE(fw::split((std::string("SLFW1.") + body + "." + b64url(std::string(63, 'a'))).c_str(), data,
                                sizeof(data), &n, s));  // the signature is not 64 bytes
    TEST_ASSERT_FALSE(fw::split((std::string("SLFW1.") + body + "!." + sig).c_str(), data, sizeof(data), &n, s));
    TEST_ASSERT_FALSE(fw::split((std::string("SLFW1.") + body + "." + sig).c_str(), data, 100, &n, s));  // too long
    TEST_ASSERT_FALSE(fw::split(nullptr, data, sizeof(data), &n, s));
}

void test_parse_ticket() {
    const std::string json = ticketJson(kShaB);
    fw::Ticket t;
    TEST_ASSERT_TRUE(fw::parse(json.data(), json.size(), t));
    TEST_ASSERT_EQUAL_INT(1, t.v);
    TEST_ASSERT_EQUAL_STRING("fw-update", t.type);
    TEST_ASSERT_EQUAL_STRING("mantis", t.product);
    TEST_ASSERT_EQUAL_STRING("mantis-s3", t.board);
    TEST_ASSERT_EQUAL_STRING("ESP32-S3", t.chip);
    TEST_ASSERT_EQUAL_STRING("0.2.0", t.version);
    TEST_ASSERT_EQUAL_UINT32(7, t.release);
    TEST_ASSERT_EQUAL_UINT32(1798000000u, t.at);
    TEST_ASSERT_EQUAL_STRING("Aggiornamento senza cavo\nIl logo è visibile", t.notes);
    TEST_ASSERT_TRUE(t.hasPartitions);
    TEST_ASSERT_EQUAL_UINT8(0xFE, t.partitions[0]);
    TEST_ASSERT_EQUAL_UINT8(0x10, t.partitions[31]);
    TEST_ASSERT_EQUAL_UINT8(3, t.partCount);
    const fw::Part* app = fw::findPart(t, "app");
    TEST_ASSERT_NOT_NULL(app);
    TEST_ASSERT_EQUAL_UINT32(0x10000, app->offset);
    TEST_ASSERT_EQUAL_UINT32(2229296, app->size);
    TEST_ASSERT_EQUAL_UINT8(0x01, app->sha256[0]);
    TEST_ASSERT_EQUAL_STRING("https://smartilab.it/sc/api/firmware/file/cc/firmware.bin", app->url);
    TEST_ASSERT_NULL(fw::findPart(t, "merged"));
    TEST_ASSERT_EQUAL_UINT32(0, fw::findPart(t, "bootloader")->offset);
}

void test_parse_merged_image_has_no_table() {
    const std::string json = ticketJson(nullptr);
    fw::Ticket t;
    TEST_ASSERT_TRUE(fw::parse(json.data(), json.size(), t));
    TEST_ASSERT_FALSE(t.hasPartitions);
}

void test_parse_escapes_and_unknown_fields() {
    const char* json =
        "{ \"v\": 1, \"type\": \"fw-update\", \"extra\": {\"a\": [1, 2.5e3, true, null, {\"b\": \"c\"}]},"
        " \"product\": \"mantis\", \"board\": \"mantis-c5\", \"chip\": \"ESP32-C5\", \"version\": \"0.2.1\","
        " \"notes\": \"one line \\u00e8 \\ud83d\\ude00 a\\/b\","
        " \"parts\": [ {\"kind\": \"app\", \"offset\": 65536, \"size\": 10, \"sha256\": "
        "\"0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef\","
        " \"url\": \"https:\\/\\/smartilab.it\\/f\", \"note\": \"x\"} ] }";
    fw::Ticket t;
    TEST_ASSERT_TRUE(fw::parse(json, strlen(json), t));
    TEST_ASSERT_EQUAL_STRING("one line \xC3\xA8 \xF0\x9F\x98\x80 a/b", t.notes);
    TEST_ASSERT_EQUAL_STRING("https://smartilab.it/f", t.parts[0].url);
    TEST_ASSERT_EQUAL_UINT8(0xAB, t.parts[0].sha256[5]);
}

void test_parse_long_notes_are_cut() {
    std::string json = "{\"v\":1,\"type\":\"fw-update\",\"product\":\"mantis\",\"board\":\"mantis-s3\",\"chip\":\"ESP32-S3\","
                       "\"version\":\"0.2.0\",\"notes\":[";
    for (int i = 0; i < 20; ++i) json += std::string(i ? "," : "") + "\"" + std::string(60, 'n') + "\"";
    json += std::string("],\"parts\":[{\"kind\":\"app\",\"offset\":65536,\"size\":1,\"sha256\":\"") + kShaA +
            "\",\"url\":\"u\"}]}";
    fw::Ticket t;
    TEST_ASSERT_TRUE(fw::parse(json.data(), json.size(), t));
    TEST_ASSERT_TRUE(strlen(t.notes) < sizeof(t.notes));
    TEST_ASSERT_EQUAL_UINT8('n', t.notes[0]);
    TEST_ASSERT_EQUAL_UINT8('\n', t.notes[60]);
    TEST_ASSERT_EQUAL_UINT32(sizeof(t.notes) - 1, strlen(t.notes));  // all the room is used
    TEST_ASSERT_EQUAL_STRING("...", t.notes + strlen(t.notes) - 3);
}

static bool parseNotesOf(const std::string& notes, fw::Ticket& t) {
    const std::string json = "{\"v\":1,\"type\":\"fw-update\",\"product\":\"mantis\",\"board\":\"mantis-s3\",\"chip\":"
                             "\"ESP32-S3\",\"version\":\"0.2.0\",\"notes\":" + notes +
                             ",\"parts\":[{\"kind\":\"app\",\"offset\":65536,\"size\":1,\"sha256\":\"" + kShaA +
                             "\",\"url\":\"u\"}]}";
    return fw::parse(json.data(), json.size(), t);
}

// A line longer than 159 characters used to lose its end.
void test_parse_long_line_is_whole() {
    fw::Ticket t;
    const std::string line(300, 'a');
    TEST_ASSERT_TRUE(parseNotesOf("[\"" + line + "\",\"second\"]", t));
    TEST_ASSERT_EQUAL_STRING((line + "\nsecond").c_str(), t.notes);
    // Exactly the room there is: whole, with no "...".
    const std::string full(sizeof(t.notes) - 1, 'b');
    TEST_ASSERT_TRUE(parseNotesOf("[\"" + full + "\"]", t));
    TEST_ASSERT_EQUAL_STRING(full.c_str(), t.notes);
}

// Too long: "..." at the end, never half a UTF-8 character, whatever its place.
void test_parse_cut_notes_stay_utf8() {
    fw::Ticket t;
    for (size_t lead = 470; lead < 480; ++lead) {
        for (const char* form : {"[\"%\"]", "\"%\"", "[\"%\",\"x\",\"y\"]"}) {
            std::string notes = form;
            notes.replace(notes.find('%'), 1, std::string(lead, 'a') + "\xC3\xA8\xC3\xA8\xC3\xA8\xC3\xA8\xC3\xA8");
            TEST_ASSERT_TRUE(parseNotesOf(notes, t));
            const size_t n = strlen(t.notes);
            TEST_ASSERT_TRUE(n < sizeof(t.notes));
            TEST_ASSERT_EQUAL_STRING("...", t.notes + n - 3);
            size_t i = 0;
            while (t.notes[i] == 'a') ++i;
            while (static_cast<unsigned char>(t.notes[i]) == 0xC3) {
                TEST_ASSERT_EQUAL_UINT8(0xA8, static_cast<unsigned char>(t.notes[i + 1]));
                i += 2;
            }
            TEST_ASSERT_EQUAL_UINT32(n - 3, i);
        }
    }
}

void test_parse_rejects() {
    fw::Ticket t;
    const std::string good = ticketJson(kShaB);
    // Each required field missing in turn.
    for (const char* field : {"\"v\":1,", "\"type\":\"fw-update\",", "\"product\":\"mantis\",", "\"board\":\"mantis-s3\",",
                              "\"chip\":\"ESP32-S3\",", "\"version\":\"0.2.0\","}) {
        std::string j = good;
        const size_t at = j.find(field);
        TEST_ASSERT_TRUE(at != std::string::npos);
        j.erase(at, strlen(field));
        TEST_ASSERT_FALSE_MESSAGE(fw::parse(j.data(), j.size(), t), field);
    }
    std::string noParts = good.substr(0, good.find(",\"parts\"")) + ",\"parts\":[]}";
    TEST_ASSERT_FALSE(fw::parse(noParts.data(), noParts.size(), t));
    std::string badSha = good;
    badSha.replace(badSha.find(kShaA), 64, std::string(63, 'a') + "g");
    TEST_ASSERT_FALSE(fw::parse(badSha.data(), badSha.size(), t));
    std::string trailing = good + "x";
    TEST_ASSERT_FALSE(fw::parse(trailing.data(), trailing.size(), t));
    std::string cutShort = good.substr(0, good.size() - 3);
    TEST_ASSERT_FALSE(fw::parse(cutShort.data(), cutShort.size(), t));
    std::string longUrl = good;
    longUrl.replace(longUrl.find("cc/firmware.bin"), 3, std::string(300, 'c'));
    TEST_ASSERT_FALSE(fw::parse(longUrl.data(), longUrl.size(), t));  // an address that does not fit
    const char* notObject = "[1,2]";
    TEST_ASSERT_FALSE(fw::parse(notObject, strlen(notObject), t));
}

void test_compare_versions() {
    TEST_ASSERT_EQUAL_INT(0, fw::compareVersions("0.1.0", "0.1.0"));
    TEST_ASSERT_EQUAL_INT(0, fw::compareVersions("0.1.0+f2305b2-dirty", "0.1.0"));
    TEST_ASSERT_EQUAL_INT(-1, fw::compareVersions("0.1.0+f2305b2", "0.1.1"));
    TEST_ASSERT_EQUAL_INT(1, fw::compareVersions("0.10.0", "0.9.9"));
    TEST_ASSERT_EQUAL_INT(1, fw::compareVersions("1.0", "0.99.99"));
    TEST_ASSERT_EQUAL_INT(-1, fw::compareVersions("0.2", "0.2.1"));
    TEST_ASSERT_EQUAL_INT(0, fw::compareVersions("0.2", "0.2.0"));
    TEST_ASSERT_EQUAL_INT(1, fw::compareVersions("2.0.0", "1.99.0"));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_base64url_decode);
    RUN_TEST(test_split_good_ticket);
    RUN_TEST(test_split_rejects);
    RUN_TEST(test_parse_ticket);
    RUN_TEST(test_parse_merged_image_has_no_table);
    RUN_TEST(test_parse_escapes_and_unknown_fields);
    RUN_TEST(test_parse_long_notes_are_cut);
    RUN_TEST(test_parse_long_line_is_whole);
    RUN_TEST(test_parse_cut_notes_stay_utf8);
    RUN_TEST(test_parse_rejects);
    RUN_TEST(test_compare_versions);
    return UNITY_END();
}
