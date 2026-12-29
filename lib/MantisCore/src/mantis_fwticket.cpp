// Mantis - the ticket of an update over the air. See mantis_fwticket.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "mantis_fwticket.h"

#include <string.h>

namespace mantis::fwticket {

namespace {

int b64Value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '-' || c == '+') return 62;
    if (c == '_' || c == '/') return 63;
    return -1;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// A small JSON reader over a buffer that is not NUL-terminated: just what a ticket needs.
struct Reader {
    const char* p;
    const char* end;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool eat(char c) {
        ws();
        if (p < end && *p == c) {
            ++p;
            return true;
        }
        return false;
    }
    bool at(char c) {
        ws();
        return p < end && *p == c;
    }

    // Writes one code point as UTF-8 into out[*n], if there is room (keeping one byte for the NUL).
    static bool put(char* out, size_t cap, size_t* n, uint32_t cp) {
        char b[4];
        size_t k;
        if (cp < 0x80) {
            b[0] = static_cast<char>(cp);
            k = 1;
        } else if (cp < 0x800) {
            b[0] = static_cast<char>(0xC0 | (cp >> 6));
            b[1] = static_cast<char>(0x80 | (cp & 0x3F));
            k = 2;
        } else if (cp < 0x10000) {
            b[0] = static_cast<char>(0xE0 | (cp >> 12));
            b[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            b[2] = static_cast<char>(0x80 | (cp & 0x3F));
            k = 3;
        } else {
            b[0] = static_cast<char>(0xF0 | (cp >> 18));
            b[1] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            b[2] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            b[3] = static_cast<char>(0x80 | (cp & 0x3F));
            k = 4;
        }
        if (out == nullptr) return true;  // skipping
        if (*n + k + 1 > cap) return false;
        memcpy(out + *n, b, k);
        *n += k;
        return true;
    }

    bool hex4(uint32_t* v) {
        if (end - p < 4) return false;
        uint32_t x = 0;
        for (int i = 0; i < 4; ++i) {
            const int h = hexValue(p[i]);
            if (h < 0) return false;
            x = (x << 4) | static_cast<uint32_t>(h);
        }
        p += 4;
        *v = x;
        return true;
    }

    // A string into out (NUL-terminated, cap bytes with the NUL; out nullptr = skip it). A string that
    // does not fit is an error, unless `cut` is set: then *cut becomes true and the rest is dropped.
    bool str(char* out, size_t cap, bool* cut = nullptr) {
        if (!eat('"')) return false;
        size_t n = 0;
        bool full = false;
        while (p < end && *p != '"') {
            uint32_t cp;
            if (*p == '\\') {
                ++p;
                if (p >= end) return false;
                const char e = *p++;
                switch (e) {
                    case '"': cp = '"'; break;
                    case '\\': cp = '\\'; break;
                    case '/': cp = '/'; break;
                    case 'b': cp = '\b'; break;
                    case 'f': cp = '\f'; break;
                    case 'n': cp = '\n'; break;
                    case 'r': cp = '\r'; break;
                    case 't': cp = '\t'; break;
                    case 'u': {
                        if (!hex4(&cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {  // a surrogate pair
                            uint32_t lo;
                            if (end - p < 6 || p[0] != '\\' || p[1] != 'u') return false;
                            p += 2;
                            if (!hex4(&lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        }
                        break;
                    }
                    default: return false;
                }
                if (!full && !put(out, cap, &n, cp)) full = true;
            } else {
                const unsigned char c = static_cast<unsigned char>(*p++);
                if (c < 0x20) return false;  // a raw control character is not JSON
                if (out != nullptr && !full) {
                    if (n + 2 > cap) {
                        full = true;
                    } else {
                        out[n++] = static_cast<char>(c);
                    }
                }
            }
            if (full && cut == nullptr && out != nullptr) return false;
        }
        if (p >= end) return false;
        ++p;  // the closing quote
        if (out != nullptr) {
            if (full && cut != nullptr) {
                // Do not leave half a UTF-8 sequence at the end.
                while (n > 0 && (static_cast<unsigned char>(out[n - 1]) & 0xC0) == 0x80) --n;
                if (n > 0 && (static_cast<unsigned char>(out[n - 1]) & 0xC0) == 0xC0) --n;
                *cut = true;
            }
            out[n] = '\0';
        }
        return true;
    }

    // A non-negative integer (a fraction or an exponent is an error: the ticket has none).
    bool uint(uint64_t* v) {
        ws();
        if (p >= end || *p < '0' || *p > '9') return false;
        uint64_t x = 0;
        while (p < end && *p >= '0' && *p <= '9') {
            x = x * 10 + static_cast<uint64_t>(*p - '0');
            if (x > 0xFFFFFFFFull) return false;
            ++p;
        }
        if (p < end && (*p == '.' || *p == 'e' || *p == 'E')) return false;
        *v = x;
        return true;
    }

    bool word(const char* w) {
        ws();
        const size_t n = strlen(w);
        if (static_cast<size_t>(end - p) < n || memcmp(p, w, n) != 0) return false;
        p += n;
        return true;
    }

    // Any value, thrown away (for the fields the device does not use).
    bool skip(int depth = 0) {
        if (depth > 16) return false;
        ws();
        if (p >= end) return false;
        switch (*p) {
            case '"': return str(nullptr, 0);
            case '{': {
                ++p;
                if (eat('}')) return true;
                do {
                    if (!str(nullptr, 0) || !eat(':') || !skip(depth + 1)) return false;
                } while (eat(','));
                return eat('}');
            }
            case '[': {
                ++p;
                if (eat(']')) return true;
                do {
                    if (!skip(depth + 1)) return false;
                } while (eat(','));
                return eat(']');
            }
            case 't': return word("true");
            case 'f': return word("false");
            case 'n': return word("null");
            default: {
                if (*p == '-') ++p;
                const char* start = p;
                while (p < end && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' ||
                                   *p == '-'))
                    ++p;
                return p > start;
            }
        }
    }
};

bool parsePart(Reader& r, Part& part) {
    if (!r.eat('{')) return false;
    bool kind = false, offset = false, size = false, sha = false, url = false;
    if (!r.at('}')) {
        do {
            char key[16];
            bool cut = false;
            if (!r.str(key, sizeof(key), &cut) || !r.eat(':')) return false;
            uint64_t n;
            if (strcmp(key, "kind") == 0) {
                bool kcut = false;
                if (!r.str(part.kind, sizeof(part.kind), &kcut)) return false;
                kind = true;
            } else if (strcmp(key, "offset") == 0) {
                if (!r.uint(&n)) return false;
                part.offset = static_cast<uint32_t>(n);
                offset = true;
            } else if (strcmp(key, "size") == 0) {
                if (!r.uint(&n)) return false;
                part.size = static_cast<uint32_t>(n);
                size = true;
            } else if (strcmp(key, "sha256") == 0) {
                char hex[65];
                if (!r.str(hex, sizeof(hex)) || !hexToSha(hex, strlen(hex), part.sha256)) return false;
                sha = true;
            } else if (strcmp(key, "url") == 0) {
                if (!r.str(part.url, sizeof(part.url)) || part.url[0] == '\0') return false;
                url = true;
            } else if (!r.skip()) {
                return false;
            }
        } while (r.eat(','));
    }
    if (!r.eat('}')) return false;
    return kind && offset && size && sha && url && part.size > 0;
}

// The notes: an array of lines (what the console sends) or one string; joined with '\n'. A line can be as
// long as the room left; what does not fit in `cap` is dropped and the text then ends with "...".
bool parseNotes(Reader& r, char* out, size_t cap) {
    out[0] = '\0';
    if (r.word("null")) return true;
    bool cut = false;
    if (r.at('"')) {
        if (!r.str(out, cap, &cut)) return false;
    } else {
        if (!r.eat('[')) return false;
        if (r.eat(']')) return true;
        size_t n = 0;
        do {
            if (cut || n + 2 >= cap) {  // full: the other lines are only read past
                cut = true;
                if (!r.str(nullptr, 0)) return false;
                continue;
            }
            if (n > 0) out[n++] = '\n';
            if (!r.str(out + n, cap - n, &cut)) return false;
            n += strlen(out + n);
        } while (r.eat(','));
        if (!r.eat(']')) return false;
    }
    if (cut) {
        size_t n = strlen(out);
        if (n > cap - 4) n = cap - 4;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) --n;  // not inside a UTF-8 character
        memcpy(out + n, "...", 4);
    }
    return true;
}

}  // namespace

int base64urlDecode(const char* text, size_t len, uint8_t* out, size_t cap) {
    while (len > 0 && text[len - 1] == '=') --len;
    if (len % 4 == 1) return -1;
    size_t n = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < len; ++i) {
        const int v = b64Value(text[i]);
        if (v < 0) return -1;
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n >= cap) return -1;
            out[n++] = static_cast<uint8_t>(acc >> bits);
        }
    }
    return static_cast<int>(n);
}

bool split(const char* ticket, uint8_t* data, size_t cap, size_t* dataLen, uint8_t signature[kSignatureLen]) {
    if (ticket == nullptr) return false;
    while (*ticket == ' ' || *ticket == '\n' || *ticket == '\r' || *ticket == '\t') ++ticket;
    const char* dot1 = strchr(ticket, '.');
    if (dot1 == nullptr) return false;
    const char* dot2 = strchr(dot1 + 1, '.');
    if (dot2 == nullptr || strchr(dot2 + 1, '.') != nullptr) return false;
    const size_t prefixLen = strlen(kPrefix);
    if (static_cast<size_t>(dot1 - ticket) != prefixLen || memcmp(ticket, kPrefix, prefixLen) != 0) return false;
    size_t sigLen = strlen(dot2 + 1);
    while (sigLen > 0 && (dot2[sigLen] == '\n' || dot2[sigLen] == '\r' || dot2[sigLen] == ' ')) --sigLen;
    const int d = base64urlDecode(dot1 + 1, static_cast<size_t>(dot2 - dot1 - 1), data, cap);
    if (d <= 0) return false;
    uint8_t sig[kSignatureLen + 2];
    if (base64urlDecode(dot2 + 1, sigLen, sig, sizeof(sig)) != static_cast<int>(kSignatureLen)) return false;
    memcpy(signature, sig, kSignatureLen);
    *dataLen = static_cast<size_t>(d);
    return true;
}

bool parse(const char* json, size_t len, Ticket& out) {
    memset(&out, 0, sizeof(out));
    Reader r{json, json + len};
    if (!r.eat('{')) return false;
    bool v = false, type = false, product = false, board = false, chip = false, version = false, parts = false;
    if (!r.at('}')) {
        do {
            char key[16];
            bool cut = false;
            if (!r.str(key, sizeof(key), &cut) || !r.eat(':')) return false;
            uint64_t n;
            if (strcmp(key, "v") == 0) {
                if (!r.uint(&n)) return false;
                out.v = static_cast<int>(n);
                v = true;
            } else if (strcmp(key, "type") == 0) {
                if (!r.str(out.type, sizeof(out.type))) return false;
                type = true;
            } else if (strcmp(key, "product") == 0) {
                if (!r.str(out.product, sizeof(out.product))) return false;
                product = true;
            } else if (strcmp(key, "board") == 0) {
                if (!r.str(out.board, sizeof(out.board))) return false;
                board = true;
            } else if (strcmp(key, "chip") == 0) {
                if (!r.str(out.chip, sizeof(out.chip))) return false;
                chip = true;
            } else if (strcmp(key, "version") == 0) {
                if (!r.str(out.version, sizeof(out.version))) return false;
                version = out.version[0] != '\0';
            } else if (strcmp(key, "release") == 0) {
                if (!r.uint(&n)) return false;
                out.release = static_cast<uint32_t>(n);
            } else if (strcmp(key, "at") == 0) {
                if (!r.uint(&n)) return false;
                out.at = static_cast<uint32_t>(n);
            } else if (strcmp(key, "notes") == 0) {
                if (!parseNotes(r, out.notes, sizeof(out.notes))) return false;
            } else if (strcmp(key, "partitions") == 0) {
                if (r.word("null")) {
                    out.hasPartitions = false;
                } else {
                    char hex[65];
                    if (!r.str(hex, sizeof(hex)) || !hexToSha(hex, strlen(hex), out.partitions)) return false;
                    out.hasPartitions = true;
                }
            } else if (strcmp(key, "parts") == 0) {
                if (!r.eat('[')) return false;
                if (!r.at(']')) {
                    do {
                        if (out.partCount >= kMaxParts) return false;
                        if (!parsePart(r, out.parts[out.partCount])) return false;
                        ++out.partCount;
                    } while (r.eat(','));
                }
                if (!r.eat(']')) return false;
                parts = out.partCount > 0;
            } else if (!r.skip()) {
                return false;
            }
        } while (r.eat(','));
    }
    if (!r.eat('}')) return false;
    r.ws();
    if (r.p != r.end) return false;  // nothing after the object
    return v && type && product && board && chip && version && parts;
}

int compareVersions(const char* a, const char* b) {
    while (true) {
        const bool moreA = *a >= '0' && *a <= '9';
        const bool moreB = *b >= '0' && *b <= '9';
        if (!moreA && !moreB) return 0;
        uint32_t x = 0, y = 0;
        while (*a >= '0' && *a <= '9') x = x * 10 + static_cast<uint32_t>(*a++ - '0');
        while (*b >= '0' && *b <= '9') y = y * 10 + static_cast<uint32_t>(*b++ - '0');
        if (x != y) return x < y ? -1 : 1;
        if (*a == '.') ++a;
        if (*b == '.') ++b;
    }
}

const Part* findPart(const Ticket& t, const char* kind) {
    for (uint8_t i = 0; i < t.partCount; ++i)
        if (strcmp(t.parts[i].kind, kind) == 0) return &t.parts[i];
    return nullptr;
}

bool hexToSha(const char* hex, size_t len, uint8_t out[32]) {
    if (len != 64) return false;
    for (size_t i = 0; i < 32; ++i) {
        const int hi = hexValue(hex[2 * i]);
        const int lo = hexValue(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

}  // namespace mantis::fwticket
