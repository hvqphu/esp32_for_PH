#include "ws_lite.h"
#include <mbedtls/base64.h>
#include <esp_system.h>

bool WsLite::readN(uint8_t* b, size_t n, uint32_t timeout_ms) {
    uint32_t t0 = millis();
    size_t got = 0;
    while (got < n) {
        int a = c_->available();
        if (a > 0) {
            int r = c_->read(b + got, (n - got) < (size_t)a ? (n - got) : (size_t)a);
            if (r > 0) { got += r; continue; }
        }
        if (!c_->connected() && c_->available() == 0) return false;
        if (millis() - t0 > timeout_ms) return false;
        delay(2);
    }
    return true;
}

bool WsLite::connect(const String& url, const String& extra, uint32_t timeout_ms, String* err) {
    close();
    bool tls = url.startsWith("wss://");
    if (!tls && !url.startsWith("ws://")) { if (err) *err = "URL không hợp lệ"; return false; }
    String rest = url.substring(tls ? 6 : 5);
    int slash = rest.indexOf('/');
    String hostport = slash >= 0 ? rest.substring(0, slash) : rest;
    String path = slash >= 0 ? rest.substring(slash) : "/";
    String host = hostport; int port = tls ? 443 : 80;
    int colon = hostport.indexOf(':');
    if (colon >= 0) { host = hostport.substring(0, colon); port = hostport.substring(colon + 1).toInt(); }

    if (tls) { sec_.setInsecure(); c_ = &sec_; } else c_ = &plain_;
    c_->setTimeout(timeout_ms / 1000 + 1);
    if (!(tls ? sec_.connect(host.c_str(), port, timeout_ms) : plain_.connect(host.c_str(), port, timeout_ms))) {
        if (err) {
            char eb[96] = ""; int code = tls ? sec_.lastError(eb, sizeof(eb)) : 0;
            *err = String(tls ? "TLS/TCP thất bại" : "TCP thất bại") + " (" + String(code) + ") max=" + String((unsigned)(ESP.getMaxAllocHeap() / 1024)) + "K";
            Serial.printf("[WS] connect fail: code=%d '%s' heap=%u max=%u\n", code, eb, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
        }
        c_ = nullptr; return false;
    }
    uint8_t rnd[16]; for (int i = 0; i < 16; i++) rnd[i] = (uint8_t)esp_random();
    unsigned char key[32]; size_t kl = 0;
    mbedtls_base64_encode(key, sizeof(key), &kl, rnd, 16); key[kl] = 0;

    String req = "GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " +
                 String((char*)key) + "\r\nSec-WebSocket-Version: 13\r\n" + extra + "\r\n";
    c_->print(req);

    // doc dong trang thai + header den het "\r\n\r\n"
    String resp; uint32_t t0 = millis();
    while (millis() - t0 < timeout_ms) {
        while (c_->available()) {
            char ch = (char)c_->read(); resp += ch;
            if (resp.length() > 1500) break;
        }
        if (resp.endsWith("\r\n\r\n") || resp.length() > 1500) break;
        if (!c_->connected() && !c_->available()) break;
        delay(5);
    }
    if (resp.indexOf(" 101") < 0) {
        int e = resp.indexOf("\r\n");
        if (err) *err = "Handshake: " + (e > 0 ? resp.substring(0, e) : String("không phản hồi"));
        Serial.printf("[WS] handshake fail: %s\n", resp.c_str());
        close(); return false;
    }
    open_ = true; bin_total_ = 0;
    return true;
}

void WsLite::close() {
    if (open_ && c_) { uint8_t cl[2] = {0x03, 0xE8}; sendFrame(0x8, cl, 2); }
    if (c_) c_->stop();
    open_ = false; c_ = nullptr;
}

bool WsLite::connected() { return open_ && c_ && (c_->connected() || c_->available()); }

bool WsLite::sendFrame(uint8_t opcode, const uint8_t* p, size_t n) {
    if (!c_) return false;
    size_t hl = 2 + (n >= 126 ? 2 : 0) + 4;
    uint8_t* f = (uint8_t*)malloc(hl + n);
    if (!f) return false;
    f[0] = 0x80 | opcode;
    size_t o = 1;
    if (n < 126) f[o++] = 0x80 | (uint8_t)n;
    else { f[o++] = 0x80 | 126; f[o++] = (n >> 8) & 0xFF; f[o++] = n & 0xFF; }
    uint8_t m[4]; uint32_t r = esp_random(); memcpy(m, &r, 4);
    memcpy(f + o, m, 4); o += 4;
    for (size_t i = 0; i < n; i++) f[o + i] = p[i] ^ m[i & 3];
    size_t tot = o + n, sent = 0;
    while (sent < tot) { size_t w = c_->write(f + sent, tot - sent); if (!w) break; sent += w; }
    free(f);
    return sent == tot;
}

bool WsLite::sendBinary(const uint8_t* p, size_t n) { return open_ && sendFrame(0x2, p, n); }

bool WsLite::sendText(const String& s) { return open_ && sendFrame(0x1, (const uint8_t*)s.c_str(), s.length()); }

int WsLite::poll(String& text, uint32_t* bin_len) {
    if (!open_ || !c_) return -1;
    if (c_->available() < 2) {
        if (!c_->connected()) { open_ = false; return -1; }
        return 0;
    }
    uint8_t h[2];
    if (!readN(h, 2, 500)) return 0;
    uint8_t op = h[0] & 0x0F; bool fin = h[0] & 0x80;
    uint64_t len = h[1] & 0x7F;
    if (len == 126) { uint8_t e[2]; if (!readN(e, 2, 500)) return 0; len = (e[0] << 8) | e[1]; }
    else if (len == 127) { uint8_t e[8]; if (!readN(e, 8, 500)) return 0; len = 0; for (int i = 0; i < 8; i++) len = (len << 8) | e[i]; }
    (void)fin;

    static uint8_t buf[512];
    if (op == 0x1 || op == 0x0 || op == 0x9 || op == 0x8) {      // text / continuation / ping / close: doc vao String (gioi han 4 KB)
        String t; t.reserve(len < 4096 ? len : 4096);
        uint64_t left = len;
        while (left) {
            size_t n = left > sizeof(buf) ? sizeof(buf) : (size_t)left;
            if (!readN(buf, n, 1500)) break;
            if (t.length() < 4096) t.concat((const char*)buf, n);
            left -= n;
        }
        if (op == 0x9) { sendFrame(0xA, (const uint8_t*)t.c_str(), t.length() > 120 ? 120 : t.length()); return 0; }
        if (op == 0x8) { open_ = false; c_->stop(); return -1; }
        text = t;
        return 1;
    }
    // binary (Opus): luu vao bo dem neu co (va vua), phan con lai bo di
    uint64_t left = len;
    if (bbuf_ && len <= bcap_) {
        if (!readN(bbuf_, (size_t)len, 1500)) return 0;
        left = 0;
    }
    while (left) {
        size_t n = left > sizeof(buf) ? sizeof(buf) : (size_t)left;
        if (!readN(buf, n, 1500)) break;
        left -= n;
    }
    bin_total_ += (uint32_t)len;
    if (bin_len) *bin_len = (bbuf_ && len <= bcap_) ? (uint32_t)len : 0;   // 0 = khung bi bo (qua lon)
    return 2;
}
