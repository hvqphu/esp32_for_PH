#include "boot_screen.h"
#include "display.h"
#include "config.h"
#include "pins.h"
#include "applog.h"
#include "vi_font.h"
#include "sd_card.h"
#include "mpu9250.h"
#include "baro.h"
#include "wifi_manager.h"
#include <Preferences.h>
#include <LittleFS.h>
#include <Wire.h>
#include <WiFi.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_sleep.h>
#include <stdarg.h>

#define BOOT_TOTAL      12
#define BOOT_MIN_MS     2000
#define BOOT_MAX_MS     5000
#define LOGO_BOX        112
#define TITLE_DEFAULT   "SMART DISPLAY"
#define TAG_DEFAULT     "ESP32-S3  2.8 inch"

static uint32_t s_t0 = 0;
static int      s_step = 0, s_ok = 0, s_fail = 0;
static String   s_report;

#define BOOT_TXT_T 64
#define BOOT_TXT_S 120
static uint16_t C(uint8_t r, uint8_t g, uint8_t b) { return lcd.color565(r, g, b); }
static uint16_t BG() { return C(13, 17, 23); }

// Giu nguyen UTF-8 (tieng Viet co dau), toi da maxcp ky tu, bo ky tu dieu khien / ky tu khong hop le
static void utf8_clean(char* out, size_t on, const char* in, int maxcp) {
    size_t n = 0; int cp = 0;
    for (const unsigned char* c = (const unsigned char*)in; *c && cp < maxcp; ) {
        int len = (*c < 0x80) ? 1 : ((*c >> 5) == 6) ? 2 : ((*c >> 4) == 14) ? 3 : 0;
        if (!len) { c++; continue; }
        bool okc = true; for (int k = 1; k < len; k++) if ((c[k] & 0xC0) != 0x80) okc = false;
        if (!okc) { c++; continue; }
        if (len == 1 && (*c < 32 || *c == 127)) { c++; continue; }
        if (n + len + 1 > on) break;
        for (int k = 0; k < len; k++) out[n++] = (char)c[k];
        c += len; cp++;
    }
    out[n] = 0;
}

// ---- Ve chu tieng Viet bang font LVGL (vi_font_*) truc tiep len lcd, khong can lv_init ----
static uint32_t u8next(const char*& p) {
    const unsigned char* c = (const unsigned char*)p;
    if (*c < 0x80) { p += 1; return *c; }
    if ((*c >> 5) == 6 && c[1]) { p += 2; return ((*c & 0x1F) << 6) | (c[1] & 0x3F); }
    if ((*c >> 4) == 14 && c[1] && c[2]) { p += 3; return ((*c & 0x0F) << 12) | ((c[1] & 0x3F) << 6) | (c[2] & 0x3F); }
    p += 1; return '?';
}
static int vi_width(const lv_font_t* f, const char* t) {
    int w = 0;
    while (*t) { uint32_t cp = u8next(t); lv_font_glyph_dsc_t g; if (lv_font_get_glyph_dsc(f, &g, cp, 0)) w += g.adv_w; }
    return w;
}
static uint16_t mix565(uint16_t fg, uint16_t bg, int a) {           // a = 0..15
    int fr = (fg >> 11) & 31, fgc = (fg >> 5) & 63, fb = fg & 31, br = (bg >> 11) & 31, bgc = (bg >> 5) & 63, bb = bg & 31;
    int r = (fr * a + br * (15 - a)) / 15, g = (fgc * a + bgc * (15 - a)) / 15, b = (fb * a + bb * (15 - a)) / 15;
    return (uint16_t)((r << 11) | (g << 5) | b);
}
// Ve 1 dong o giua man hinh, chon font vua be rong; fonts[] giam dan kich co
static void vi_draw_center(const lv_font_t* const* fonts, int nf, const char* t, int ytop, uint16_t fg, uint16_t bg) {
    const int W = lcd.width();
    const lv_font_t* f = fonts[nf - 1];
    for (int i = 0; i < nf; i++) if (vi_width(fonts[i], t) <= W - 8) { f = fonts[i]; break; }
    int x = (W - vi_width(f, t)) / 2; if (x < 0) x = 0;
    while (*t) {
        uint32_t cp = u8next(t);
        lv_font_glyph_dsc_t g;
        if (!lv_font_get_glyph_dsc(f, &g, cp, 0)) continue;
        if (g.resolved_font == f && g.box_w > 0 && g.box_h > 0) {
            const uint8_t* bm = lv_font_get_glyph_bitmap(f, cp);
            if (bm) {
                int gy = ytop + (f->line_height - f->base_line) - g.box_h - g.ofs_y, gx = x + g.ofs_x;
                for (int yy = 0; yy < g.box_h; yy++) for (int xx = 0; xx < g.box_w; xx++) {
                    int idx = yy * g.box_w + xx; uint8_t v = bm[idx >> 1]; int a = (idx & 1) ? (v & 15) : (v >> 4);
                    if (a) lcd.drawPixel(gx + xx, gy + yy, mix565(fg, bg, a));
                }
            }
        }
        x += g.adv_w;
    }
}
static const lv_font_t* const TITLE_FONTS[] = { &vi_font_24, &vi_font_20, &vi_font_16, &vi_font_14 };
static const lv_font_t* const TAG_FONTS[]   = { &vi_font_14, &vi_font_12, &vi_font_10 };

void bootscreen_get_text(char* title, size_t tn, char* tag, size_t sn) {
    Preferences p; p.begin("boot", false);
    String t = p.getString("t", TITLE_DEFAULT), s = p.getString("s", TAG_DEFAULT);
    p.end();
    strlcpy(title, t.c_str(), tn);
    strlcpy(tag, s.c_str(), sn);
}
void bootscreen_set_text(const char* title, const char* tag) {
    char t[BOOT_TXT_T], s[BOOT_TXT_S];
    utf8_clean(t, sizeof(t), title, 20);
    utf8_clean(s, sizeof(s), tag, 36);
    Preferences p; p.begin("boot", false);
    p.putString("t", t); p.putString("s", s);
    p.end();
}

// Man doc (cao 320): day toan bo bo cuc xuong de nam giua; man ngang (cao 240) giu nguyen
static int OY() { int o = ((int)lcd.height() - 240) / 2; return o > 0 ? o : 0; }

// Logo mac dinh (tu ve, don gian): man hinh may tinh
static void draw_default_logo(int cx, int y0) {
    uint16_t frame = C(41, 56, 102), scr = C(33, 150, 243), scr2 = C(15, 90, 130);
    lcd.fillRoundRect(cx - 46, y0 + 6, 92, 66, 9, frame);
    lcd.fillRoundRect(cx - 38, y0 + 14, 76, 50, 4, scr);
    lcd.fillRoundRect(cx - 30, y0 + 22, 60, 34, 3, scr2);
    lcd.fillRect(cx - 6, y0 + 72, 12, 10, frame);
    lcd.fillRoundRect(cx - 24, y0 + 82, 48, 7, 3, frame);
}

static bool draw_file_logo(int cx, int y0) {
    if (!LittleFS.exists(BOOT_LOGO_PATH)) return false;
    File f = LittleFS.open(BOOT_LOGO_PATH, "r");
    if (!f) return false;
    uint8_t h[4];
    if (f.read(h, 4) != 4 || h[0] != 'L' || h[1] != 'G') { f.close(); return false; }
    int w = h[2], hh = h[3];
    if (w < 8 || hh < 8 || w > LOGO_BOX || hh > LOGO_BOX || (size_t)f.size() != (size_t)(4 + w * hh * 2)) { f.close(); return false; }
    size_t bytes = (size_t)w * hh * 2;
    uint16_t* buf = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
    if (!buf) { f.close(); return false; }
    bool ok = f.read((uint8_t*)buf, bytes) == (int)bytes;
    f.close();
    if (ok) {
        for (size_t i = 0; i < (size_t)w * hh; i++) buf[i] = (uint16_t)((buf[i] >> 8) | (buf[i] << 8));   // pushImage(uint16_t*) cua LovyanGFX doc kieu dao byte
        lcd.pushImage(cx - w / 2, y0 + (LOGO_BOX - hh) / 2, w, hh, buf);
    }
    free(buf);
    return ok;
}

static void draw_progress(const char* label) {
    const int W = lcd.width();
    const int oy = OY();
    lcd.fillRect(0, 184 + oy, W, lcd.height() - 184 - oy, BG());
    const int bw = 200, bx = (W - bw) / 2, by = 190 + oy;
    lcd.fillRoundRect(bx, by, bw, 6, 3, C(33, 38, 45));
    int fw = bw * s_step / BOOT_TOTAL; if (fw > bw) fw = bw;
    if (fw > 0) lcd.fillRoundRect(bx, by, fw, 6, 3, s_fail ? C(227, 179, 65) : C(35, 134, 54));
    static const lv_font_t* const PF[] = { &vi_font_14, &vi_font_12, &vi_font_10 };
    vi_draw_center(PF, 3, label, 202 + oy, C(139, 148, 158), BG());
    char cnt[48]; snprintf(cnt, sizeof(cnt), "OK %d   LỖI %d", s_ok, s_fail);
    vi_draw_center(PF, 3, cnt, 220 + oy, s_fail ? C(255, 123, 114) : C(63, 185, 80), BG());
}

void bootscreen_begin() {
    s_t0 = millis(); s_step = s_ok = s_fail = 0; s_report = "";
    const int W = lcd.width();
    lcd.fillScreen(BG());
    const int oy = OY();
    if (!draw_file_logo(W / 2, 8 + oy)) draw_default_logo(W / 2, 14 + oy);
    char t[BOOT_TXT_T], s[BOOT_TXT_S];
    bootscreen_get_text(t, sizeof(t), s, sizeof(s));
    vi_draw_center(TITLE_FONTS, 4, t, 124 + oy, TFT_WHITE, BG());
    vi_draw_center(TAG_FONTS, 3, s, 158 + oy, C(139, 148, 158), BG());
    draw_progress("Đang khởi động...");
}

// Ghi 1 ket qua: applog (cung tag voi cac module) + bao cao day du + tien do tren man hinh
static void rec(const char* tag, bool ok, const char* fmt, ...) {
    char msg[56];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof(msg), fmt, ap); va_end(ap);
    applog_set(tag, ok, "%s", msg);
    Serial.printf("[BOOT] %-7s %s %s\n", tag, ok ? "OK  " : "LOI ", msg);
    char line[96]; snprintf(line, sizeof(line), "%lu|%s|%s|%s\n", (unsigned long)(millis() - s_t0), tag, ok ? "OK" : "LOI", msg);
    s_report += line;
    s_step++; if (ok) s_ok++; else s_fail++;
    char lab[64]; snprintf(lab, sizeof(lab), "%s: %s", tag, ok ? "ok" : "LOI");
    draw_progress(lab);
}
static void skipped(const char* tag) { rec(tag, true, "bo qua (het gio)"); }
static bool late() { return millis() - s_t0 > BOOT_MAX_MS; }

static bool psram_test() {
    const size_t N = 128 * 1024;
    uint8_t* p = (uint8_t*)heap_caps_malloc(N, MALLOC_CAP_SPIRAM);
    if (!p) return false;
    for (size_t i = 0; i < N; i++) p[i] = (uint8_t)(i * 7 + 3);
    bool ok = true;
    for (size_t i = 0; i < N; i += 13) if (p[i] != (uint8_t)(i * 7 + 3)) { ok = false; break; }
    heap_caps_free(p);
    return ok;
}
static bool i2c_ack(uint8_t addr) { Wire.beginTransmission(addr); return Wire.endTransmission() == 0; }
static bool gps_probe(uint32_t baud, uint32_t ms) {
    Serial2.begin(baud, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
    while (Serial2.available()) Serial2.read();
    uint32_t t = millis(); bool got = false;
    while (millis() - t < ms && !got) { while (Serial2.available()) if (Serial2.read() == '$') { got = true; break; } delay(5); }
    Serial2.end();
    return got;
}

void bootscreen_checks(bool touch_ok) {
    // 1) bo nho flash (LittleFS)
    { size_t tot = LittleFS.totalBytes(), used = LittleFS.usedBytes();
      rec("flash", tot > 0, tot ? "ok dung %u/%u KB" : "LittleFS loi", (unsigned)(used / 1024), (unsigned)(tot / 1024)); }
    // 2) PSRAM (ghi/doc thu 128 KB)
    { size_t ps = ESP.getPsramSize();
      bool ok = ps > 0 && psram_test();
      rec("psram", ok, ps ? (ok ? "ok %u KB, doc/ghi dung" : "%u KB, doc/ghi SAI") : "khong co (chon OPI PSRAM)", (unsigned)(ps / 1024)); }
    // 3) RAM trong
    { size_t fr = heap_caps_get_free_size(MALLOC_CAP_INTERNAL), mx = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
      rec("ram", mx >= 8192, "trong %uK, khoi lon nhat %uK", (unsigned)(fr / 1024), (unsigned)(mx / 1024)); }
    // 4) man hinh
    rec("display", lcd.width() > 0, "ok %dx%d", (int)lcd.width(), (int)lcd.height());
    // 5) cam ung
    rec("touch", touch_ok, touch_ok ? "ok" : "khong khoi tao duoc");
    // 6) codec ES8311 (I2C 0x18 / 0x19)
    { bool a = i2c_ack(0x18), b = !a && i2c_ack(0x19);
      rec("codec", a || b, (a || b) ? "ES8311 ok (0x%02X)" : "khong thay ES8311", a ? 0x18 : 0x19); }
    // 7) pin
    { uint32_t sum = 0; for (int i = 0; i < 16; i++) { sum += analogReadMilliVolts(BAT_ADC); delay(1); }
      float v = (sum / 16.0f) * 2.0f / 1000.0f;
      if (v < 2.5f) rec("pin", true, "khong do duoc (chay nguon USB?)");
      else rec("pin", v >= 3.3f, v >= 3.3f ? "ok %.2f V" : "yeu %.2f V - nen sac", v); }
    // 8) GPS (chi khi dang bat trong Cai dat): nghe cau NMEA o 9600 roi 115200 baud
    if (!g_settings.gps_enabled) rec("gps", true, "tat trong Cai dat");
    else if (late()) skipped("gps");
    else { uint32_t b = 0;
           if (gps_probe(9600, 1100)) b = 9600; else if (gps_probe(115200, 700)) b = 115200;
           rec("gps", b != 0, b ? "ok %u baud" : "khong thay du lieu NMEA", (unsigned)b); }
    // 9) MPU (gia toc: do lon ~1 g khi dung yen)
    if (late()) skipped("mpu");
    else { bool ok = mpu.begin(); MpuData d; memset(&d, 0, sizeof(d));
           bool rd = ok && mpu.read(&d) && d.valid;
           float g = sqrtf(d.accel_x * d.accel_x + d.accel_y * d.accel_y + d.accel_z * d.accel_z);
           if (!ok) rec("mpu", false, "khong tim thay");
           else if (!rd) rec("mpu", false, "khong doc duoc du lieu");
           else rec("mpu", true, "ok %.2f g %s", g, mpu.hasMag() ? "co la ban" : "khong tu truong"); }
    // 10) khi ap BMP280
    if (late()) skipped("bmp280");
    else { bool ok = Baro::begin(); float p = 0, t = 0; bool rdok = false;
           // Vua cau hinh xong: lan do dau chua xong (thanh ghi con 0x80000) -> doi toi da ~200 ms
           for (int k = 0; ok && k < 10 && !(rdok = Baro::read(&p, &t)); k++) delay(20);
           if (ok && rdok) rec("bmp280", true, "ok %.1f hPa %.1f C", p, t);
           else rec("bmp280", false, ok ? "khong doc duoc" : "khong tim thay"); }
    // 11) the nho SD (neu qua han thi bo qua de khong cham khoi dong)
    if (millis() - s_t0 > 3500) skipped("sd");
    else { bool ok = sd_mount();
           if (ok) { rec("sd", true, "ok %u MB", (unsigned)(SD_MMC.cardSize() / (1024ULL * 1024ULL))); sd_unmount(); }   // app nao can the se tu mount lai
           else rec("sd", false, "khong co the / khong doc duoc"); }
    // 12) WiFi (ket noi chay nen; chi ghi trang thai luc nay)
    if (WifiMgr::isConnected()) rec("wifi", true, "ok %s", WiFi.SSID().c_str());
    else rec("wifi", true, "dang ket noi...");

    // luu bao cao day du (ghi de moi lan khoi dong)
    esp_reset_reason_t rr = esp_reset_reason();
    esp_sleep_wakeup_cause_t wc = esp_sleep_get_wakeup_cause();
    File f = LittleFS.open("/boot_log.txt", "w");
    if (f) {
        f.printf("# Khoi dong: reset=%d wake=%d, ok=%d loi=%d, %lu ms\n", (int)rr, (int)wc, s_ok, s_fail, (unsigned long)(millis() - s_t0));
        f.print(s_report);
        f.close();
    }
    applog_set("boot", s_fail == 0, s_fail ? "%d muc loi - xem Log" : "kiem tra OK (%d muc)", s_fail ? s_fail : s_ok);
}

void bootscreen_end() {
    char lab[40]; snprintf(lab, sizeof(lab), s_fail ? "Xong - %d mục lỗi (xem Log)" : "Sẵn sàng", s_fail);
    draw_progress(lab);
    while (millis() - s_t0 < BOOT_MIN_MS) delay(20);
}
