#include "bms_jk.h"
#include "bms_jk_parse.h"
#include <Arduino.h>
#include <string.h>
#include <strings.h>
#include <Preferences.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEClient.h>
#include "display.h"
#include "vi_font.h"
#include "config.h"
#include "touch.h"
#include <esp_system.h>

BmsApp bmsApp;

// =====================================================================
//  BLE (chay trong 1 task rieng; callback notify chi rap khung roi dat vao s_d)
// =====================================================================
enum { ST_IDLE, ST_SCAN, ST_LIST, ST_CONN, ST_OK, ST_RETRY, ST_NOSVC, ST_NOBT, ST_NOMEM };
enum { CMD_NONE = 0, CMD_SCAN = 1, CMD_CONNECT = 2 };

static JkData s_d;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t s_last_ms = 0;
static volatile int s_state = ST_IDLE, s_cmd = CMD_NONE;
static volatile bool s_stop = false, s_alive = false;
static char s_mac[18] = {0};                       // MAC BMS da chon (luu NVS "jkbms"/"mac")
struct Dev { char name[20]; char mac[18]; int rssi; };
static Dev s_dev[8];
static volatile int s_ndev = 0, s_dev_ver = 0;
static uint8_t s_fb[400];
static int s_fl = 0;
static BLEClient* s_cli = nullptr;
static char s_pin[10] = {0};                       // ma PIN ghep doi (luu NVS "jkbms"/"pin"); rong = khong dung
#if defined(CONFIG_BLUEDROID_ENABLED) || defined(CONFIG_NIMBLE_ENABLED)
// Chi dung khi BMS doi ma PIN khi ghep doi: tra ma da luu cho yeu cau nhap passkey. (khong dung 'override': khac ten ham giua cac ban se khong gay loi bien dich)
struct JkSec : public BLESecurityCallbacks {
    uint32_t onPassKeyRequest() { return (uint32_t)atol(s_pin); }
    void onPassKeyNotify(uint32_t) {}
    bool onSecurityRequest() { return true; }
    bool onConfirmPIN(uint32_t) { return true; }
};
static JkSec s_sec;
#endif

static void on_notify(BLERemoteCharacteristic*, uint8_t* p, size_t n, bool) {
    if (n >= 4 && p[0] == 0x55 && p[1] == 0xAA && p[2] == 0xEB && p[3] == 0x90) s_fl = 0;   // dau khung moi
    else if (s_fl == 0) return;                                                               // manh le khong co dau khung
    if (s_fl + (int)n > (int)sizeof(s_fb)) { s_fl = 0; return; }
    memcpy(s_fb + s_fl, p, n); s_fl += (int)n;
    if (s_fl >= 300) {
        if (jk_crc_ok(s_fb, 300) && s_fb[4] == 0x02) {
            JkData t;
            if (jk_parse_cell(s_fb, t)) { portENTER_CRITICAL(&s_mux); s_d = t; portEXIT_CRITICAL(&s_mux); s_last_ms = millis(); s_state = ST_OK; }
        }
        s_fl = 0;
    }
}

// thu vien BLE doi kieu tra ve giua cac ban (doi tuong hay con tro) -> 2 ham ho tro nhan ca hai
template <class T> static int rcount(T& r) { return r.getCount(); }
template <class T> static int rcount(T* r) { return r->getCount(); }
template <class T> static BLEAdvertisedDevice rget(T& r, int i) { return r.getDevice(i); }
template <class T> static BLEAdvertisedDevice rget(T* r, int i) { return r->getDevice(i); }

static void do_scan() {
    s_state = ST_SCAN; s_ndev = 0; s_dev_ver++;
    BLEScan* sc = BLEDevice::getScan();
    sc->setActiveScan(true); sc->setInterval(100); sc->setWindow(99);
    auto r = sc->start(5, false);
    int n = rcount(r);
    for (int i = 0; i < n && s_ndev < 8; i++) {
        BLEAdvertisedDevice d = rget(r, i);
        auto nm = d.getName(); auto ad = d.getAddress().toString();
        const char* cn = nm.c_str(); const char* ca = ad.c_str();
        bool jk = (cn[0] == 'J' || cn[0] == 'j') && (cn[1] == 'K' || cn[1] == 'k');
        if (!jk && !(d.haveServiceUUID() && d.isAdvertisingService(BLEUUID((uint16_t)0xFFE0)))) continue;
        bool dup = false;
        for (int k = 0; k < s_ndev; k++) if (!strcasecmp(s_dev[k].mac, ca)) dup = true;
        if (dup) continue;
        Dev& v = s_dev[s_ndev];
        strncpy(v.name, cn, sizeof(v.name) - 1); v.name[sizeof(v.name) - 1] = 0;
        strncpy(v.mac, ca, sizeof(v.mac) - 1); v.mac[sizeof(v.mac) - 1] = 0;
        v.rssi = d.getRSSI();
        s_ndev++;
    }
    sc->clearResults();
    s_dev_ver++; s_state = ST_LIST;
}

static void send_req(BLERemoteCharacteristic* ch, uint8_t cmd) {
    uint8_t b[20]; jk_build_request(cmd, b);
    ch->writeValue(b, 20, false);                    // chi lenh yeu cau du lieu (0x96/0x97), khong bao gio ghi cau hinh
}

// true = mat ket noi / that bai -> thu lai sau; false = dung hoac co lenh khac
static bool do_connect() {
    s_state = ST_CONN; s_fl = 0;
    if (!s_cli) s_cli = BLEDevice::createClient();
#if defined(CONFIG_BLUEDROID_ENABLED) || defined(CONFIG_NIMBLE_ENABLED)
    if (s_pin[0]) {                                  // shortcut: chua thu voi BMS that doi PIN; BMS khong doi PIN thi de trong o PIN
        BLEDevice::setSecurityCallbacks(&s_sec);
        BLESecurity::setCapability(ESP_IO_CAP_IN);
        BLESecurity::setAuthenticationMode(ESP_LE_AUTH_REQ_SC_MITM_BOND);
#if defined(CONFIG_BLUEDROID_ENABLED)
        BLESecurity::setEncryptionLevel(ESP_BLE_SEC_ENCRYPT_MITM);   // chi co o Bluedroid
#endif
        BLESecurity::setForceAuthentication(true);
    }
#endif
    if (!s_cli->connect(BLEAddress(s_mac))) { s_state = ST_RETRY; return true; }
    BLERemoteService* sv = s_cli->getService(BLEUUID((uint16_t)0xFFE0));
    BLERemoteCharacteristic *wr = nullptr; bool sub = false;
    if (sv) {
        sv->getCharacteristics();                     // ep thu vien truy van het dac tinh truoc
        auto* m = sv->getCharacteristicsByHandle();   // module JK moi co 2 dac tinh FFE1 (ghi / thong bao) -> duyet theo handle
        if (m) for (auto& kv : *m) {
            BLERemoteCharacteristic* ch = kv.second;
            if (!ch->getUUID().equals(BLEUUID((uint16_t)0xFFE1))) continue;
            if (!sub && ch->canNotify()) { ch->registerForNotify(on_notify); sub = true; }
            if (!wr && (ch->canWrite() || ch->canWriteNoResponse())) wr = ch;
        }
    }
    if (!sub || !wr) { s_cli->disconnect(); s_state = ST_NOSVC; return true; }
    send_req(wr, 0x97); vTaskDelay(pdMS_TO_TICKS(300)); send_req(wr, 0x96);
    uint32_t t = millis();
    while (!s_stop && s_cmd == CMD_NONE && s_cli->isConnected()) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (millis() - t > 2000) { t = millis(); send_req(wr, 0x96); }
    }
    if (s_cli->isConnected()) s_cli->disconnect();
    if (!s_stop && s_cmd == CMD_NONE) s_state = ST_RETRY;
    return !(s_stop || s_cmd != CMD_NONE);
}

static char s_err[64] = {0};
#define BMS_MAGIC 0xB35A11E5u
RTC_NOINIT_ATTR static uint32_t s_bms_flag;
static bool s_bms_mode = false, s_ble_pre = false;
bool bms_mode_requested() { s_bms_mode = (esp_reset_reason() == ESP_RST_SW && s_bms_flag == BMS_MAGIC); s_bms_flag = 0; return s_bms_mode; }
bool bms_mode_active() { return s_bms_mode; }
void bms_early_ble() { s_ble_pre = BLEDevice::init(""); Serial.printf("[BMS] BLE init som: %s, RAM trong %u B, khoi lon nhat %u B\n", s_ble_pre ? "OK" : "LOI", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)); }
static void bms_restart(bool to_bms) { s_bms_flag = to_bms ? BMS_MAGIC : 0; delay(150); esp_restart(); }
static void bms_task(void*) {
    unsigned fr = heap_caps_get_free_size(MALLOC_CAP_INTERNAL), lg = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    Serial.printf("[BMS] truoc BLE init: RAM trong %u B, khoi lon nhat %u B\n", fr, lg);
    if (!s_ble_pre && !BLEDevice::init("")) {                      // that bai (thuong thieu RAM trong): khong duoc goi tiep BLEDevice::getScan() (con tro rong -> crash)
        snprintf(s_err, sizeof(s_err), "BLE lỗi khởi tạo. RAM trống %uK, khối lớn nhất %uK", fr / 1024, lg / 1024);
        Serial.printf("[BMS] %s\n", s_err);
        s_state = ST_NOMEM; s_alive = false; vTaskDelete(NULL); return;
    }
    while (!s_stop) {
        int c = s_cmd;
        if (c == CMD_SCAN) { s_cmd = CMD_NONE; do_scan(); }
        else if (c == CMD_CONNECT) {
            s_cmd = CMD_NONE;
            if (do_connect()) {                      // cho 3 giay roi thu noi lai
                for (int i = 0; i < 30 && !s_stop && s_cmd == CMD_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
                if (!s_stop && s_cmd == CMD_NONE) s_cmd = CMD_CONNECT;
            }
        } else vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (s_cli && s_cli->isConnected()) s_cli->disconnect();
    s_cli = nullptr;
    BLEDevice::deinit(false);                        // false: true se khoa BT cho toi khi khoi dong lai
    Serial.printf("[BMS] thoat, heap trong con %u B\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    s_alive = false;
    vTaskDelete(NULL);
}

// =====================================================================
//  Giao dien GFX (KHONG dung LVGL, nhu che do AI): ve vao sprite 240x320 (PSRAM) roi day len man hinh. Chu co dau ve bang font LVGL co san.
// =====================================================================
static const uint32_t C_GRN = 0x3FB950, C_RED = 0xF85149, C_BLU = 0x58A6FF, C_ORG = 0xD29922, C_GRY = 0x8B949E, C_CARD = 0x161B22;
static const uint32_t C_BG = 0x000000, C_TXT = 0xF0F6FC, C_BTN = 0x30363D, C_ACT = 0x238636, C_SCAN = 0x1F6FEB;
static const int W = 240, H = 320, PY = 70;          // PY: dau vung trang (duoi 3 hang: nut / trang thai / Sac-Xa-Can bang)

static lgfx::LovyanGFX* G = nullptr;
static lgfx::LGFX_Sprite* s_spr = nullptr;
static int s_page = 0, s_view_res = 0, s_scroll = 0;
static char s_pin_in[10] = "", s_toast[64] = "";
static uint32_t s_toast_ms = 0;

static uint16_t rgb(uint32_t c) { return lgfx::color565((c >> 16) & 255, (c >> 8) & 255, c & 255); }
static uint32_t mixc(uint32_t fg, uint32_t bg, int a) {
    uint32_t r = 0;
    for (int sh = 16; sh >= 0; sh -= 8) { int f = (fg >> sh) & 255, b = (bg >> sh) & 255; r |= (uint32_t)((b * (255 - a) + f * a) / 255) << sh; }
    return r;
}
static uint32_t u8next(const char*& p) {
    uint8_t c = (uint8_t)*p++;
    if (c < 0x80) return c;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    uint32_t u = c & (0x3F >> n);
    while (n-- && (*p & 0xC0) == 0x80) u = (u << 6) | (*p++ & 0x3F);
    return u;
}
static int twidth(const char* s, const lv_font_t* f) {
    int w = 0; lv_font_glyph_dsc_t g;
    while (*s) { uint32_t u = u8next(s); if (lv_font_get_glyph_dsc(f, &g, u, 0)) w += g.adv_w; }
    return w;
}
// al: 0 trai tai x, 1 giua trong [x, x+w], 2 phai. bg: mau nen de pha anti-alias (chu chi dung ky tu co trong font co dau, khong dung ky hieu LV_SYMBOL)
static void vt(int x, int y, const char* s, const lv_font_t* f, uint32_t fg, uint32_t bg, int al = 0, int w = 0) {
    if (al) { int tw = twidth(s, f); x += al == 1 ? (w - tw) / 2 : (w - tw); }
    const int yb = y + f->line_height - f->base_line;
    lv_font_glyph_dsc_t g;
    while (*s) {
        uint32_t u = u8next(s);
        if (!lv_font_get_glyph_dsc(f, &g, u, 0)) continue;
        const uint8_t* bm = (g.box_w && g.box_h) ? lv_font_get_glyph_bitmap(f, u) : nullptr;
        if (bm) {
            const int bpp = g.bpp ? g.bpp : 4, mk = (1 << bpp) - 1, gx = x + g.ofs_x, gy = yb - g.ofs_y - g.box_h;
            int bit = 0;
            for (int r = 0; r < g.box_h; r++) for (int c = 0; c < g.box_w; c++) {
                int sh = 8 - bpp - (bit & 7); int a = sh >= 0 ? (bm[bit >> 3] >> sh) & mk : 0; bit += bpp;   // shortcut: bpp 3 (cat ngang byte) khong ho tro, font du an dung bpp 4
                if (a) G->drawPixel(gx + c, gy + r, rgb(mixc(fg, bg, a * 255 / mk)));
            }
        }
        x += g.adv_w;
    }
}

struct Hit { int16_t x, y, w, h; int id; };
static Hit s_hit[40]; static int s_nh = 0;
enum { B_BACK = 1, B_SCAN, B_PAGE, B_VOLT, B_RES, B_PINOPEN, B_PDEL, B_POK, B_PCLOSE, B_DEV0 = 20, B_KEY0 = 40 };
static void hit(int x, int y, int w, int h, int id) { if (s_nh < 40) s_hit[s_nh++] = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id }; }
static void btn(int x, int y, int w, int h, const char* t, uint32_t col, int id, const lv_font_t* f = &vi_font_12) {
    G->fillRoundRect(x, y, w, h, 6, rgb(col));
    vt(x, y + (h - f->line_height) / 2, t, f, 0xFFFFFF, col, 1, w);
    hit(x, y, w, h, id);
}

static void fmt_runtime(uint32_t s, char* b, size_t n) {
    uint32_t y = s / 31536000, d = (s / 86400) % 365, h = (s / 3600) % 24, m = (s / 60) % 60, sec = s % 60;
    if (y) snprintf(b, n, "%uY%uD%uH%uM", (unsigned)y, (unsigned)d, (unsigned)h, (unsigned)m);
    else snprintf(b, n, "%uD%uH%uM%uS", (unsigned)d, (unsigned)h, (unsigned)m, (unsigned)sec);
}
static const char* state_text(int st, uint32_t& col) {
    col = C_ORG;
    switch (st) {
        case ST_SCAN: return "Đang quét BLE...";
        case ST_CONN: return "Đang kết nối...";
        case ST_RETRY: return "Mất kết nối - thử lại...";
        case ST_NOSVC: col = C_RED; return "BMS không có dịch vụ JK (FFE0)";
        case ST_NOMEM: col = C_RED; return s_err[0] ? s_err : "Không đủ RAM để chạy BLE";
        case ST_LIST: return s_mac[0] ? "Chọn thiết bị" : "Chọn JK BMS để kết nối";
        default: col = C_GRY; return "";
    }
}

static void draw_pin() {
    G->fillScreen(rgb(C_BG));
    vt(0, 10, "Mã PIN BMS", &vi_font_16, C_TXT, C_BG, 1, W);
    vt(0, 32, "Chỉ cần khi BMS yêu cầu mã PIN. Để trống = không dùng.", &vi_font_10, C_GRY, C_BG, 1, W);
    G->drawRoundRect(10, 52, W - 20, 36, 6, rgb(C_BTN));
    vt(10, 56, s_pin_in, &vi_font_24, C_TXT, C_BG, 1, W - 20);
    static const char* K[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "Xóa", "0", "Lưu" };
    for (int i = 0; i < 12; i++) {
        int x = 6 + (i % 3) * 78, y = 100 + (i / 3) * 52;
        int id = i < 9 ? B_KEY0 + i + 1 : i == 9 ? B_PDEL : i == 10 ? B_KEY0 : B_POK;
        btn(x, y, 72, 46, K[i], i == 11 ? C_ACT : C_BTN, id, &vi_font_20);
    }
    btn(W - 66, 4, 62, 26, "Đóng", C_BTN, B_PCLOSE);
}

static void draw_home(const JkData& d, bool fresh, int hi, int lo, float tmax, float pw, const char* stt, const char* tl) {
    uint32_t pc = d.soc > 30 ? C_GRN : d.soc > 15 ? C_ORG : C_RED;
    const int cx = W / 2, cy = PY + 49;
    G->fillArc(cx, cy, 39, 48, 135, 45, rgb(C_BTN));
    if (fresh && d.soc > 0) G->fillArc(cx, cy, 39, 48, 135, (float)(((int)(135 + 270 * d.soc / 100)) % 360), rgb(pc));
    char b[64];
    if (fresh) snprintf(b, sizeof(b), "%d%%", d.soc); else strcpy(b, "--%");
    vt(cx - 40, PY + 22, b, &vi_font_24, fresh ? pc : C_GRY, C_BG, 1, 80);
    if (fresh) snprintf(b, sizeof(b), "%.2fV", d.vtot); else strcpy(b, "--.--V");
    vt(cx - 40, PY + 50, b, &vi_font_12, C_TXT, C_BG, 1, 80);
    if (fresh) snprintf(b, sizeof(b), "%.2fA", d.cur); else strcpy(b, "--.--A");
    vt(cx - 40, PY + 64, b, &vi_font_12, C_TXT, C_BG, 1, 80);
    if (fresh && d.err) { snprintf(b, sizeof(b), "Cảnh báo / lỗi BMS: mã 0x%X", (unsigned)d.err); vt(4, PY + 98, b, &vi_font_10, C_RED, C_BG, 1, W - 8); }
    else if (fresh) vt(4, PY + 98, "Pin hoạt động bình thường", &vi_font_10, C_GRN, C_BG, 1, W - 8);
    G->fillRoundRect(4, PY + 114, W - 8, 62, 6, rgb(C_CARD));
    static const char* cap[8] = { "Cell cao", "Cell thấp", "Chênh áp", "Cân bằng A", "Dung lượng", "Còn lại", "Nhiệt max", "Chu kỳ" };
    char v[8][12];
    for (int i = 0; i < 8; i++) strcpy(v[i], "--");
    if (fresh) {
        snprintf(v[0], 12, "%.3f", hi * 0.001); snprintf(v[1], 12, "%.3f", lo * 0.001); snprintf(v[2], 12, "%.3f", (hi - lo) * 0.001); snprintf(v[3], 12, "%.3f", d.balcur);
        snprintf(v[4], 12, "%.1f", d.cap_full); snprintf(v[5], 12, "%.1f", d.cap_rem); snprintf(v[6], 12, "%.1f", tmax); snprintf(v[7], 12, "%u", (unsigned)d.cycles);
    }
    const int cw = (W - 8) / 4;
    for (int i = 0; i < 8; i++) {
        int x = 4 + (i % 4) * cw, y = PY + 116 + (i / 4) * 32;
        uint32_t col = i == 0 ? C_BLU : i == 1 ? C_RED : C_GRN;
        vt(x, y, v[i], &vi_font_14, fresh ? col : C_GRY, C_CARD, 1, cw);
        vt(x, y + 16, cap[i], &vi_font_10, C_GRY, C_CARD, 1, cw);
    }
    if (fresh) {
        snprintf(b, sizeof(b), "Dòng: %.2f A    Công suất: %.0f W", d.cur, pw); vt(6, PY + 182, b, &vi_font_12, C_TXT, C_BG);
        snprintf(b, sizeof(b), "Trạng thái: %s    Còn: %s", stt, tl); vt(6, PY + 198, b, &vi_font_12, C_TXT, C_BG);
    }
}

static void draw_status(const JkData& d, bool fresh, int hi, int lo, int sum, int n, float pw) {
    char b[48];
    uint32_t pc = d.soc > 30 ? C_GRN : d.soc > 15 ? C_ORG : C_RED;
    if (fresh) snprintf(b, sizeof(b), "%.2fV", d.vtot); else strcpy(b, "--V");
    vt(4, PY, b, &vi_font_20, C_GRN, C_BG, 0);
    if (fresh) snprintf(b, sizeof(b), "%.1fA", d.cur); else strcpy(b, "--A");
    vt(90, PY, b, &vi_font_20, C_GRN, C_BG, 1, 70);
    if (fresh) snprintf(b, sizeof(b), "%d%%", d.soc); else strcpy(b, "--%");
    vt(W - 70, PY, b, &vi_font_20, fresh ? pc : C_GRY, C_BG, 2, 66);
    static const char* kc[10] = { "Công suất", "Dung lượng", "Dung lượng chu kỳ", "Số chu kỳ", "Cell TB", "Chênh cell", "Dòng cân bằng", "Nhiệt MOS", "Nhiệt T1", "Nhiệt T2" };
    char v[10][20];
    for (int i = 0; i < 10; i++) strcpy(v[i], "--");
    if (fresh) {
        snprintf(v[0], 20, "%.1f W", pw); snprintf(v[1], 20, "%.1f/%.1f Ah", d.cap_rem, d.cap_full); snprintf(v[2], 20, "%.1f Ah", d.cyc_cap); snprintf(v[3], 20, "%u", (unsigned)d.cycles);
        snprintf(v[4], 20, "%.3f V", n ? sum * 0.001 / n : 0.0); snprintf(v[5], 20, "%.3f V", (hi - lo) * 0.001); snprintf(v[6], 20, "%.3f A", d.balcur);
        snprintf(v[7], 20, "%.0f C", d.tmos); snprintf(v[8], 20, "%.0f C", d.t1); snprintf(v[9], 20, "%.0f C", d.t2);
    }
    for (int i = 0; i < 10; i++) {
        int x = (i % 2) * (W / 2) + 4, y = PY + 26 + (i / 2) * 14, w = W / 2 - 8;
        vt(x, y, kc[i], &vi_font_10, C_GRY, C_BG, 0);
        vt(x, y, v[i], &vi_font_10, C_GRN, C_BG, 2, w);
    }
    btn(4, PY + 98, W / 2 - 6, 22, "Điện áp cell", s_view_res ? C_BTN : C_ACT, B_VOLT);
    btn(W / 2 + 2, PY + 98, W / 2 - 6, 22, "Điện trở cell", s_view_res ? C_ACT : C_BTN, B_RES);
    const int gy = PY + 124, gh = H - 4 - gy;
    const uint16_t* src = s_view_res ? d.cr : d.cv;
    int mx = 0, mn = 0xFFFF;
    for (int i = 0; i < d.ncell; i++) if (src[i]) { if (src[i] > mx) mx = src[i]; if (src[i] < mn) mn = src[i]; }
    int rows = (d.ncell + 2) / 3, maxs = rows * 16 - gh; if (maxs < 0) maxs = 0;
    if (s_scroll > maxs) s_scroll = maxs;
    if (s_scroll < 0) s_scroll = 0;
    G->setClipRect(0, gy, W, gh);
    for (int i = 0; i < d.ncell && fresh; i++) {
        if (src[i]) snprintf(b, sizeof(b), s_view_res ? "%02d %.3f" : "%02d %.3fV", i + 1, src[i] * 0.001); else snprintf(b, sizeof(b), "%02d --", i + 1);
        uint32_t col = C_GRN;
        if (src[i] && mx != mn) { if (src[i] == mx) col = C_RED; else if (src[i] == mn && !s_view_res) col = C_BLU; }
        vt((i % 3) * (W / 3) + 2, gy + (i / 3) * 16 - s_scroll, b, &vi_font_12, col, C_BG);
    }
    G->clearClipRect();
}

static void draw_devs() {
    int n = s_ndev; if (n > 4) n = 4;
    if (n == 0) {
        static const char* L[4] = { "Không thấy JK BMS.", "Bật nguồn BMS, đóng app JK trên", "điện thoại (BMS chỉ cho 1 kết nối),", "rồi bấm Quét." };
        for (int i = 0; i < 4; i++) vt(4, PY + 6 + i * 16, L[i], &vi_font_12, C_GRY, C_BG, 1, W - 8);
    }
    for (int i = 0; i < n; i++) {
        int y = PY + 4 + i * 44;
        G->fillRoundRect(4, y, W - 8, 40, 8, rgb(C_CARD));
        char b[40];
        vt(10, y + 4, s_dev[i].name[0] ? s_dev[i].name : "(không tên)", &vi_font_12, C_TXT, C_CARD);
        snprintf(b, sizeof(b), "%s   %d dBm", s_dev[i].mac, s_dev[i].rssi);
        vt(10, y + 21, b, &vi_font_10, C_GRY, C_CARD);
        hit(4, y, W - 8, 40, B_DEV0 + i);
    }
    btn(4, PY + 4 + 4 * 44 + 2, W - 8, 28, "Mã PIN BMS (nếu BMS yêu cầu)", C_BTN, B_PINOPEN);
}

static void draw_frame() {
    s_nh = 0;
    if (s_page == 3) { draw_pin(); return; }
    G->fillScreen(rgb(C_BG));
    btn(4, 2, 72, 24, "Quay lại", C_BTN, B_BACK);
    btn(W - 66, 2, 62, 24, "Quét", C_SCAN, B_SCAN);
    btn(W - 66, 28, 62, 22, s_page == 0 ? "Trạng thái" : "Trang chủ", C_ACT, B_PAGE);   // 1 nut doi qua lai Trang chu <-> Trang thai
    vt(78, 6, "JK BMS", &vi_font_14, C_TXT, C_BG, 1, W - 158);
    JkData d;
    portENTER_CRITICAL(&s_mux); d = s_d; portEXIT_CRITICAL(&s_mux);
    uint32_t now = millis();
    bool fresh = d.valid && s_last_ms && (now - s_last_ms) < 7000;
    int st = s_state;
    char b[48]; uint32_t col = C_GRY; const char* t = "";
    if (s_toast[0] && now - s_toast_ms < 3000) { t = s_toast; col = C_GRN; }
    else if (fresh) { char rt[24]; fmt_runtime(d.runtime, rt, sizeof(rt)); snprintf(b, sizeof(b), "Chạy: %s", rt); t = b; }
    else t = state_text(st == ST_OK ? ST_RETRY : st, col);
    vt(0, 32, t, twidth(t, &vi_font_12) > W - 72 ? &vi_font_10 : &vi_font_12, col, C_BG, 1, W - 70);
    auto chip = [&](int i, const char* cap, bool on) {
        char c[24]; snprintf(c, sizeof(c), "%s %s", cap, fresh ? (on ? "BẬT" : "TẮT") : "--");
        vt(i * W / 3, 52, c, &vi_font_12, fresh ? (on ? C_GRN : C_RED) : C_GRY, C_BG, 1, W / 3);
    };
    chip(0, "Sạc", d.chg); chip(1, "Xả", d.dsg); chip(2, "Cân bằng", d.bal);
    int hi = 0, lo = 0, sum = 0, n = 0;
    for (int i = 0; i < d.ncell; i++) if (d.cv[i]) { if (!hi || d.cv[i] > hi) hi = d.cv[i]; if (!lo || d.cv[i] < lo) lo = d.cv[i]; sum += d.cv[i]; n++; }
    float tmax = d.t1 > d.t2 ? d.t1 : d.t2; if (d.tmos > tmax) tmax = d.tmos;
    float pw = d.vtot * d.cur; if (pw < 0) pw = -pw;
    const char* stt = d.cur < -0.05f ? "Xả" : d.cur > 0.05f ? "Sạc" : "Nghỉ";
    char tl[24] = "--";
    float a = d.cur < 0 ? -d.cur : d.cur;
    if (a > 0.05f) { float h = (d.cur < 0 ? d.cap_rem : (d.cap_full - d.cap_rem)) / a; if (h < 0) h = 0; uint32_t s = (uint32_t)(h * 3600); if (s > 359999) s = 359999; snprintf(tl, sizeof(tl), "%u:%02u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60)); }
    if (s_page == 0) draw_home(d, fresh, hi, lo, tmax, pw, stt, tl);
    else if (s_page == 1) draw_status(d, fresh, hi, lo, sum, n, pw);
    else draw_devs();
}

static void toast(const char* t) { strncpy(s_toast, t, sizeof(s_toast) - 1); s_toast[sizeof(s_toast) - 1] = 0; s_toast_ms = millis(); }
static void bms_restart(bool to_bms);
static void on_tap(int x, int y) {
    int id = 0;
    for (int i = s_nh - 1; i >= 0; i--) if (x >= s_hit[i].x && x < s_hit[i].x + s_hit[i].w && y >= s_hit[i].y && y < s_hit[i].y + s_hit[i].h) { id = s_hit[i].id; break; }
    if (!id) return;
    if (id >= B_KEY0 && id < B_KEY0 + 10) { int l = (int)strlen(s_pin_in); if (l < 8) { s_pin_in[l] = (char)('0' + id - B_KEY0); s_pin_in[l + 1] = 0; } return; }
    if (id >= B_DEV0 && id < B_DEV0 + 4) {
        int i = id - B_DEV0; if (i >= s_ndev) return;
        strncpy(s_mac, s_dev[i].mac, sizeof(s_mac) - 1); s_mac[sizeof(s_mac) - 1] = 0;
        Preferences p; p.begin("jkbms", false); p.putString("mac", s_mac); p.end();
        s_cmd = CMD_CONNECT; s_page = 0; return;
    }
    switch (id) {
        case B_BACK: bms_restart(false); break;
        case B_SCAN: if (s_alive) { s_ndev = 0; s_state = ST_SCAN; s_cmd = CMD_SCAN; s_page = 2; } break;
        case B_PAGE: s_page = s_page == 0 ? 1 : 0; s_scroll = 0; break;
        case B_VOLT: s_view_res = 0; break;
        case B_RES: s_view_res = 1; break;
        case B_PINOPEN: strncpy(s_pin_in, s_pin, sizeof(s_pin_in) - 1); s_pin_in[sizeof(s_pin_in) - 1] = 0; s_page = 3; break;
        case B_PDEL: { int l = (int)strlen(s_pin_in); if (l) s_pin_in[l - 1] = 0; break; }
        case B_PCLOSE: s_page = 2; break;
        case B_POK: {
            strncpy(s_pin, s_pin_in, sizeof(s_pin) - 1); s_pin[sizeof(s_pin) - 1] = 0;
            Preferences p; p.begin("jkbms", false); p.putString("pin", s_pin); p.end();
            toast(s_pin[0] ? "Đã lưu mã PIN. Đang kết nối lại..." : "Đã lưu: không dùng mã PIN.");
            if (s_alive) s_cmd = CMD_CONNECT;
            s_page = s_mac[0] ? 0 : 2; break;
        }
    }
}

// Che do BMS: khong bao gio tro ve (thoat bang khoi dong lai). Goi sau display_init() + touch.begin().
void bms_mode_run() {
    s_spr = new lgfx::LGFX_Sprite(&lcd);
    s_spr->setPsram(true); s_spr->setColorDepth(16);
    if (s_spr->createSprite(W, H)) G = s_spr; else { delete s_spr; s_spr = nullptr; G = &lcd; }   // that bai: ve thang len man hinh (nhap nhay nhung van dung duoc)
    { Preferences p; p.begin("jkbms", true); String m = p.getString("mac", ""); String pn = p.getString("pin", ""); p.end();
      strncpy(s_mac, m.c_str(), sizeof(s_mac) - 1); s_mac[sizeof(s_mac) - 1] = 0; strncpy(s_pin, pn.c_str(), sizeof(s_pin) - 1); s_pin[sizeof(s_pin) - 1] = 0; }
    memset(&s_d, 0, sizeof(s_d));
    s_stop = false; s_cmd = s_mac[0] ? CMD_CONNECT : CMD_SCAN; s_alive = true; s_page = s_mac[0] ? 0 : 2;
    if (xTaskCreatePinnedToCore(bms_task, "bms", 8192, NULL, 2, NULL, tskNO_AFFINITY) != pdPASS) { s_alive = false; s_state = ST_NOMEM; }
    bool down = false, moved = false, dirty = true; int x0 = 0, y0 = 0, ly = 0, lx = 0; uint32_t last = 0, tap_ms = 0; int ver = -1;
    for (;;) {
        int16_t x = 0, y = 0; bool p = false;
        if (!touch.read(&x, &y, &p)) p = false;
        if (p && !down) { down = true; moved = false; x0 = lx = x; y0 = ly = y; }
        else if (p && down) {
            if (abs(x - x0) > 8 || abs(y - y0) > 8) moved = true;
            if (s_page == 1 && x0 > 0 && y0 >= PY + 124 && moved) { s_scroll -= (y - ly); dirty = true; }
            ly = y; lx = x;
        } else if (!p && down) {
            down = false;
            if (!moved && millis() - tap_ms > 200) { tap_ms = millis(); on_tap(x0, y0); dirty = true; }
        }
        if (s_dev_ver != ver) { ver = s_dev_ver; dirty = true; }
        if (s_state == ST_LIST && !s_mac[0] && s_page == 0) { s_page = 2; dirty = true; }
        if (dirty || millis() - last > 400) {
            draw_frame();
            if (s_spr) s_spr->pushSprite(0, 0);
            last = millis(); dirty = false;
        }
        delay(15);
    }
}

// App BMS trong giao dien thuong: chi la cong vao che do BMS (khoi dong lai toi gian)
void BmsApp::onEnter() { bms_restart(true); }
void BmsApp::onExit() {}
void BmsApp::onUpdate() {}
