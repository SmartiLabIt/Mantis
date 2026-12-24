// Mantis - the device's own HTTPS requests. See https.h.
//
// TLS runs in mbedTLS directly, over whatever Transport the caller gives (the Wi-Fi socket or the C5's
// wired connection). Its buffers (16 KB each way) go to PSRAM for the time of a request: the S3's internal
// RAM is short, and the Wi-Fi needs it.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#if defined(MANTIS_HAS_DISPLAY) && MANTIS_HAS_DISPLAY

#include "net/https.h"

#include <Arduino.h>
#include <NetworkClient.h>
#include <esp_heap_caps.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/platform.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

#include "core/log.h"
#include "mantis_version.h"
#include "net/https_roots.h"


namespace mantis::https {

namespace {

constexpr uint32_t kTimeoutMs = 20000;  // connect, and each wait for data

// ---- the Wi-Fi socket ----

class SocketTransport : public Transport {
public:
    bool connect(const char* host, uint16_t port) override {
        c_.stop();
        return c_.connect(host, port, kTimeoutMs) == 1;
    }
    bool write(const uint8_t* data, size_t len) override {
        size_t done = 0;
        uint32_t t0 = millis();
        while (done < len) {
            const size_t w = c_.write(data + done, len - done);
            if (w == 0) {
                if (!c_.connected() || millis() - t0 > kTimeoutMs) return false;
                delay(2);
                continue;
            }
            done += w;
            t0 = millis();
        }
        return true;
    }
    int read(uint8_t* buf, size_t len, uint32_t timeoutMs) override {
        const uint32_t t0 = millis();
        while (true) {
            const int a = c_.available();
            if (a > 0) {
                const int r = c_.read(buf, len < static_cast<size_t>(a) ? len : static_cast<size_t>(a));
                return r > 0 ? r : -1;
            }
            if (!c_.connected()) return 0;
            if (millis() - t0 >= timeoutMs) return -2;
            delay(2);
        }
    }
    void close() override { c_.stop(); }

private:
    NetworkClient c_;
};

// ---- mbedTLS in PSRAM for the time of a request ----

void* psramCalloc(size_t n, size_t size) {
    void* p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
// What ESP-IDF's own allocator does with CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC (esp_mem.c), put back after a
// request. (Its own functions are declared without C linkage in the headers, so they cannot be named.)
void* internalCalloc(size_t n, size_t size) { return heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
void capsFree(void* p) { heap_caps_free(p); }

// Every free is heap_caps_free, so a block allocated on either side of the switch is freed right.
struct TlsInPsram {
    TlsInPsram() { mbedtls_platform_set_calloc_free(psramCalloc, capsFree); }
    ~TlsInPsram() { mbedtls_platform_set_calloc_free(internalCalloc, capsFree); }
};

int bioSend(void* ctx, const unsigned char* buf, size_t len) {
    return static_cast<Transport*>(ctx)->write(buf, len) ? static_cast<int>(len) : MBEDTLS_ERR_NET_SEND_FAILED;
}

int bioRecv(void* ctx, unsigned char* buf, size_t len, uint32_t timeout) {
    const int n = static_cast<Transport*>(ctx)->read(buf, len, timeout ? timeout : kTimeoutMs);
    if (n == -2) return MBEDTLS_ERR_SSL_TIMEOUT;
    if (n < 0) return MBEDTLS_ERR_NET_RECV_FAILED;
    return n;  // 0: the other end closed
}

struct Tls {
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt ca;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_entropy_context entropy;

    Tls() {
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&conf);
        mbedtls_x509_crt_init(&ca);
        mbedtls_ctr_drbg_init(&drbg);
        mbedtls_entropy_init(&entropy);
    }
    ~Tls() {
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&conf);
        mbedtls_x509_crt_free(&ca);
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    }

    // 0 or an mbedTLS error.
    int setup(const char* host, Transport& t) {
        static const char kPers[] = "mantis-update";
        int r = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                                      reinterpret_cast<const unsigned char*>(kPers), sizeof(kPers) - 1);
        if (r != 0) return r;
        r = mbedtls_x509_crt_parse(&ca, reinterpret_cast<const unsigned char*>(kRootCerts), strlen(kRootCerts) + 1);
        if (r < 0) return r;  // > 0: that many roots did not parse, the others are in
        r = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT);
        if (r != 0) return r;
        mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&conf, &ca, nullptr);
        mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
        mbedtls_ssl_conf_read_timeout(&conf, kTimeoutMs);
        r = mbedtls_ssl_setup(&ssl, &conf);
        if (r != 0) return r;
        r = mbedtls_ssl_set_hostname(&ssl, host);
        if (r != 0) return r;
        mbedtls_ssl_set_bio(&ssl, &t, bioSend, nullptr, bioRecv);
        return 0;
    }

    int handshake() {
        int r;
        while ((r = mbedtls_ssl_handshake(&ssl)) != 0) {
            if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) return r;
        }
        return 0;
    }

    bool writeAll(const uint8_t* p, size_t n) {
        while (n > 0) {
            const int r = mbedtls_ssl_write(&ssl, p, n);
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (r <= 0) return false;
            p += r;
            n -= static_cast<size_t>(r);
        }
        return true;
    }
};

// Buffered reading of the decrypted stream: lines for the head, pieces for the body.
class Reader {
public:
    explicit Reader(Tls& tls) : tls_(tls) {}

    int byte() {
        if (pos_ >= len_ && !fill()) return -1;
        return buf_[pos_++];
    }
    size_t some(uint8_t* out, size_t n) {
        if (pos_ >= len_ && !fill()) return 0;
        const size_t k = n < len_ - pos_ ? n : len_ - pos_;
        memcpy(out, buf_ + pos_, k);
        pos_ += k;
        return k;
    }
    // One line without its CR LF (cut to cap). False at the end of the stream.
    bool line(char* out, size_t cap) {
        size_t k = 0;
        while (true) {
            const int c = byte();
            if (c < 0) return false;
            if (c == '\n') break;
            if (c != '\r' && k + 1 < cap) out[k++] = static_cast<char>(c);
        }
        out[k] = '\0';
        return true;
    }
    bool failed() const { return err_ != 0; }

private:
    bool fill() {
        if (eof_) return false;
        int r;
        while (true) {
            r = mbedtls_ssl_read(&tls_.ssl, buf_, sizeof(buf_));
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
            if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;  // TLS 1.3: nothing for us
#endif
            break;
        }
        if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
            eof_ = true;
            return false;
        }
        if (r < 0) {
            err_ = r;
            eof_ = true;
            return false;
        }
        pos_ = 0;
        len_ = static_cast<size_t>(r);
        return true;
    }

    Tls& tls_;
    uint8_t buf_[1024];
    size_t pos_ = 0;
    size_t len_ = 0;
    bool eof_ = false;
    int err_ = 0;
};

struct Url {
    char host[64];
    uint16_t port;
    char path[256];
};

bool parseUrl(const char* url, Url& u) {
    if (strncmp(url, "https://", 8) != 0) return false;
    const char* h = url + 8;
    const char* slash = strchr(h, '/');
    const char* end = slash ? slash : h + strlen(h);
    const char* colon = static_cast<const char*>(memchr(h, ':', static_cast<size_t>(end - h)));
    const size_t hl = static_cast<size_t>((colon ? colon : end) - h);
    if (hl == 0 || hl >= sizeof(u.host)) return false;
    memcpy(u.host, h, hl);
    u.host[hl] = '\0';
    u.port = colon ? static_cast<uint16_t>(atoi(colon + 1)) : 443;
    if (u.port == 0) return false;
    const char* path = slash ? slash : "/";
    if (strlen(path) >= sizeof(u.path)) return false;
    strcpy(u.path, path);
    return true;
}

void say(Result& r, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void say(Result& r, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(r.error, sizeof(r.error), fmt, ap);
    va_end(ap);
}

bool startsWithNoCase(const char* s, const char* prefix) {
    for (; *prefix; ++s, ++prefix)
        if (tolower(static_cast<unsigned char>(*s)) != tolower(static_cast<unsigned char>(*prefix))) return false;
    return true;
}

bool dropSink(const uint8_t*, size_t, void*) { return true; }

// Hands the next `n` body bytes to the sink. False if the stream ended early or the sink said stop.
bool pass(Reader& rd, uint32_t n, Sink sink, void* ctx, Result& r, uint32_t maxBytes) {
    uint8_t piece[512];
    while (n > 0) {
        const size_t k = rd.some(piece, n < sizeof(piece) ? n : sizeof(piece));
        if (k == 0) {
            say(r, "%s", rd.failed() ? "the connection broke" : "the answer ended early");
            return false;
        }
        if (r.received + k > maxBytes) {
            say(r, "longer than expected");
            return false;
        }
        if (!sink(piece, k, ctx)) {
            say(r, "stopped");
            return false;
        }
        r.received += static_cast<uint32_t>(k);
        n -= static_cast<uint32_t>(k);
    }
    return true;
}

Result request(Transport& t, const char* method, const char* url, const char* body, Sink sink, void* ctx,
               uint32_t maxBytes, int depth) {
    Result r{};
    r.length = -1;
    Url u;
    if (!parseUrl(url, u)) {
        say(r, "bad address");
        return r;
    }
    TlsInPsram psram;
    std::unique_ptr<Tls> tls(new (std::nothrow) Tls);
    if (!tls) {
        say(r, "no memory for the connection");
        return r;
    }
    int e = tls->setup(u.host, t);
    if (e != 0) {
        say(r, "TLS setup failed (-0x%04x)", static_cast<unsigned>(-e));
        return r;
    }
    if (!t.connect(u.host, u.port)) {
        say(r, "cannot reach %s", u.host);
        return r;
    }
    e = tls->handshake();
    if (e != 0) {
        char m[48];
        mbedtls_strerror(e, m, sizeof(m));
        say(r, "secure connection failed: %s", m);
        MLOGW("https", "%s: handshake -0x%04x %s", u.host, static_cast<unsigned>(-e), m);
        t.close();
        return r;
    }

    char head[512];
    const size_t bodyLen = body ? strlen(body) : 0;
    int n = snprintf(head, sizeof(head),
                     "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: Mantis/" MANTIS_VERSION
                     "\r\nAccept: */*\r\nConnection: close\r\n",
                     method, u.path, u.host);
    if (body)
        n += snprintf(head + n, sizeof(head) - n, "Content-Type: application/json\r\nContent-Length: %u\r\n",
                      static_cast<unsigned>(bodyLen));
    n += snprintf(head + n, sizeof(head) - n, "\r\n");
    if (n >= static_cast<int>(sizeof(head)) || !tls->writeAll(reinterpret_cast<uint8_t*>(head), n) ||
        (body && !tls->writeAll(reinterpret_cast<const uint8_t*>(body), bodyLen))) {
        say(r, "the request could not be sent");
        t.close();
        return r;
    }

    Reader rd(*tls);
    char line[256];
    if (!rd.line(line, sizeof(line)) || strncmp(line, "HTTP/1.", 7) != 0 || strlen(line) < 12) {
        say(r, "no answer");
        t.close();
        return r;
    }
    r.status = atoi(line + 9);
    bool chunked = false;
    char location[200] = "";
    while (rd.line(line, sizeof(line)) && line[0] != '\0') {
        if (startsWithNoCase(line, "content-length:")) {
            r.length = static_cast<int32_t>(strtol(line + 15, nullptr, 10));
        } else if (startsWithNoCase(line, "transfer-encoding:")) {
            for (char* c = line; *c; ++c) *c = static_cast<char>(tolower(static_cast<unsigned char>(*c)));
            chunked = strstr(line, "chunked") != nullptr;
        } else if (startsWithNoCase(line, "location:")) {
            const char* v = line + 9;
            while (*v == ' ') ++v;
            snprintf(location, sizeof(location), "%s", v);
        }
    }
    if (rd.failed()) {
        say(r, "the connection broke");
        t.close();
        return r;
    }

    // A redirect: follow it, once or twice.
    if (r.status >= 300 && r.status < 400 && location[0] && depth < 2) {
        mbedtls_ssl_close_notify(&tls->ssl);
        t.close();
        char next[260];
        if (location[0] == '/')
            snprintf(next, sizeof(next), "https://%s%s", u.host, location);
        else
            snprintf(next, sizeof(next), "%s", location);
        tls.reset();
        return request(t, method, next, body, sink, ctx, maxBytes, depth + 1);
    }
    if (r.status < 200 || r.status > 299) {
        say(r, "the server answered %d", r.status);
        mbedtls_ssl_close_notify(&tls->ssl);
        t.close();
        return r;
    }
    if (r.length >= 0 && static_cast<uint32_t>(r.length) > maxBytes) {
        say(r, "too large (%ld bytes)", static_cast<long>(r.length));
        t.close();
        return r;
    }

    bool ok = true;
    if (chunked) {
        while (ok) {
            if (!rd.line(line, sizeof(line))) {
                say(r, "the answer ended early");
                ok = false;
                break;
            }
            const uint32_t size = static_cast<uint32_t>(strtoul(line, nullptr, 16));
            if (size == 0) {
                while (rd.line(line, sizeof(line)) && line[0] != '\0') {
                }  // the trailers, if any
                break;
            }
            ok = pass(rd, size, sink, ctx, r, maxBytes) && rd.line(line, sizeof(line));
        }
    } else if (r.length >= 0) {
        ok = pass(rd, static_cast<uint32_t>(r.length), sink, ctx, r, maxBytes);
    } else {  // no length: up to the end of the connection
        uint8_t piece[512];
        size_t k;
        while (ok && (k = rd.some(piece, sizeof(piece))) > 0) {
            if (r.received + k > maxBytes) {
                say(r, "longer than expected");
                ok = false;
            } else if (!sink(piece, k, ctx)) {
                say(r, "stopped");
                ok = false;
            } else {
                r.received += static_cast<uint32_t>(k);
            }
        }
        if (ok && rd.failed()) {
            say(r, "the connection broke");
            ok = false;
        }
    }
    mbedtls_ssl_close_notify(&tls->ssl);
    t.close();
    r.ok = ok;
    if (!ok) MLOGW("https", "%s %s: %s", method, url, r.error);
    return r;
}

}  // namespace

Transport& socketTransport() {
    static SocketTransport s;
    return s;
}

Result get(Transport& t, const char* url, Sink sink, void* ctx, uint32_t maxBytes) {
    return request(t, "GET", url, nullptr, sink, ctx, maxBytes, 0);
}

Result postJson(Transport& t, const char* url, const char* body) {
    return request(t, "POST", url, body, dropSink, nullptr, 64 * 1024, 0);
}

}  // namespace mantis::https

#endif  // MANTIS_HAS_DISPLAY
