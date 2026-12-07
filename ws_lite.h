#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>

// WebSocket client toi gian (ws:// va wss://) - khong can thu vien ngoai, it ton RAM.
// Chi nhan/gui khung text; khung binary (am thanh Opus) duoc doc va bo di (dem so byte).
class WsLite {
public:
    bool connect(const String& url, const String& extraHeaders, uint32_t timeout_ms, String* err = nullptr);
    void close();
    bool connected();
    bool sendText(const String& s);
    bool sendBinary(const uint8_t* p, size_t n);
    bool ping() { return open_ && sendFrame(0x9, nullptr, 0); }   // giu ket noi (NAT/server khong cat khi roi)
    void setBinaryBuffer(uint8_t* b, size_t cap) { bbuf_ = b; bcap_ = cap; }   // khung binary den se duoc luu vao day (neu vua)
    // 0: chua co gi; 1: co 1 khung text (trong text); 2: vua nhan 1 khung binary (bin_len); -1: da dong
    int  poll(String& text, uint32_t* bin_len = nullptr);
    uint32_t binBytes() const { return bin_total_; }
private:
    WiFiClientSecure sec_;
    WiFiClient       plain_;
    Client*          c_ = nullptr;
    bool             open_ = false;
    uint32_t         bin_total_ = 0;
    uint8_t*         bbuf_ = nullptr;
    size_t           bcap_ = 0;
    bool readN(uint8_t* b, size_t n, uint32_t timeout_ms);
    bool sendFrame(uint8_t opcode, const uint8_t* p, size_t n);
};
