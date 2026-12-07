#include "timesrc.h"
#include <Arduino.h>
#include <sys/time.h>
#include <time.h>
#include "config.h"
#include "pins.h"
#include "wifi_manager.h"
#include "app_manager.h"

static const char* s_src = "--";
static uint32_t s_gps_set_ms = 0;          // lan cuoi dat gio tu GPS (0 = chua)
static uint32_t s_nowifi_since = 0;

bool timesrc_valid() { return time(nullptr) > 1700000000; }
const char* timesrc_source() { return s_src; }

void timesrc_init() {
    setenv("TZ", "ICT-7", 1);                // UTC+7; configTime() cua WiFi cung dat dung mui gio nay
    tzset();
}

static int64_t days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

// Dat dong ho he thong tu ngay gio UTC cua GPS
void timesrc_from_gps(TinyGPSPlus& g) {
    if (!g.date.isValid() || !g.time.isValid()) return;
    if (g.time.age() > 1500 || g.date.age() > 1500) return;            // chi dung cau con moi
    int y = g.date.year();
    if (y < 2024 || y > 2099) return;
    uint32_t now = millis();
    if (s_gps_set_ms && now - s_gps_set_ms < 30000UL) return;          // 30 s moi lan la du, tranh ghi dong ho lien tuc
    time_t t = (time_t)(days_from_civil(y, g.date.month(), g.date.day()) * 86400LL
                        + g.time.hour() * 3600 + g.time.minute() * 60 + g.time.second());
    struct timeval tv = { t, 0 };
    settimeofday(&tv, nullptr);
    s_gps_set_ms = now ? now : 1;
    s_src = "gps";
    Serial.printf("Gio: dat tu GPS (UTC %04d-%02d-%02d %02d:%02d:%02d)\n", y, g.date.month(), g.date.day(), g.time.hour(), g.time.minute(), g.time.second());
}

void timesrc_resync_wifi() {
    if (!WifiMgr::isConnected()) return;
    configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov", "time.google.com");   // khoi dong lai SNTP -> dong bo ngay
    s_src = "wifi";
}

// ---- Doc gio tu GPS o nen (khong co WiFi) ----
// Khi o app GPS thi GpsApp tu doc UART. O app khac: mo Serial2, tim baud (9600 / 115200), cho cau RMC co gio hop le roi dat dong ho
// va dong UART; lam lai moi 10 phut. Khong co tin hieu thi thu lai sau 60 s.
static TinyGPSPlus s_bg;
static enum { BG_IDLE, BG_LISTEN } s_bg_state = BG_IDLE;
static uint32_t s_bg_t0 = 0, s_bg_next = 0, s_bg_last_ok = 0, s_bg_chars = 0;
static uint32_t s_bg_baud = 9600;
static uint8_t  s_bg_tries = 0;
static bool     s_bg_open = false;

static void bg_close() {
    if (s_bg_open) { Serial2.end(); s_bg_open = false; }
    s_bg_state = BG_IDLE;
}

void timesrc_loop() {
    uint32_t now = millis();
    AppId app = AppManager::instance().getCurrentAppId();
    if (app == APP_GPS || app == APP_COMPASS || app == APP_MAP) {      // 2 app nay tu doc UART GPS (va goi timesrc_from_gps)
        if (s_bg_open) bg_close();
        s_bg_next = now + 2000;
        return;
    }

    bool wifi = WifiMgr::isConnected();
    if (wifi && timesrc_valid()) { s_nowifi_since = 0; s_src = (s_src[0] == 'g' && s_gps_set_ms) ? s_src : "wifi"; if (s_bg_open) bg_close(); return; }
    // Khong co WiFi (hoac co WiFi nhung chua lay duoc gio qua 20 s) va GPS dang bat -> lay gio tu GPS
    if (!s_nowifi_since) s_nowifi_since = now ? now : 1;
    if (wifi && now - s_nowifi_since < 20000UL) return;
    if (!g_settings.gps_enabled) { if (s_bg_open) bg_close(); return; }

    if (s_bg_state == BG_IDLE) {
        if (now < s_bg_next) return;
        if (s_gps_set_ms && now - s_gps_set_ms < 600000UL) return;     // vua dong bo gan day (10 phut)
        if (Serial2) { s_bg_open = false; }                              // UART dang do app GPS mo san (khong dong lai khi xong)
        else { Serial2.begin(s_bg_baud, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN); s_bg_open = true; }
        s_bg_state = BG_LISTEN; s_bg_t0 = now; s_bg_chars = 0;
        return;
    }
    // BG_LISTEN
    int n = 0;
    while (Serial2.available() && n++ < 512) { s_bg_chars++; s_bg.encode((char)Serial2.read()); }
    if (s_bg.date.isValid() && s_bg.time.isValid() && s_bg.time.age() < 1500 && s_bg.date.year() >= 2024) {
        s_gps_set_ms = 0;                                               // cho phep dat ngay
        timesrc_from_gps(s_bg);
        s_bg_tries = 0; s_bg_last_ok = now;
        bg_close(); s_bg_next = now + 600000UL;
        return;
    }
    if (now - s_bg_t0 > (s_bg_chars < 20 ? 2500UL : 90000UL)) {         // khong co du lieu -> doi baud / bo cuoc
        bg_close();
        if (s_bg_chars < 20) {
            s_bg_baud = (s_bg_baud == 9600) ? 115200 : 9600;
            if (++s_bg_tries >= 2) { s_bg_tries = 0; s_bg_next = now + 60000UL; }   // ca 2 baud deu im lang -> nghi 60 s
            else s_bg_next = now + 100;
        } else s_bg_next = now + 60000UL;                               // co du lieu nhung chua co fix -> thu lai sau 60 s
    }
}
