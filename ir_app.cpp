#include <Arduino.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <driver/gpio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include "ir_app.h"
#include "display.h"
#include "pins.h"
#include "sd_card.h"
#include "task_util.h"
#include "vi_font.h"

IrApp irApp;

// ============================================================================
//  Hang so
// ============================================================================
static const char*    IR_ROOT = "/ir";
static const uint64_t IR_CAP  = 1ULL << 30;        // 1 GB danh cho du lieu lenh
#define IR_MAXN   1100                              // so khoang thoi gian toi da cua 1 lenh (Flipper gioi han 1024)
#define MAX_BTN   128                               // so nut toi da cua 1 file remote
#define MAX_ENT   800                               // so muc toi da trong 1 thu muc
#define PAGE_N    30                                // so muc moi trang danh sach
#define MAX_DEPTH 5

// ============================================================================
//  Phat hong ngoai: song mang 38 kHz bang LEDC, dinh thoi bang micros()
// ============================================================================
static uint32_t* T = nullptr;                       // bo dem thoi gian (us): mark, space, mark, ... (PSRAM)
static int   Tn = 0;
static bool  Tlast = false;                         // muc cuoi cung da them (true = mark)
static int   g_freq = 38000;
static float g_duty = 0.33f;
static bool  s_hw = false;
static int   s_cur_freq = 0;
static uint32_t g_hash = 0;                         // dau van tay noi dung lenh (de loai trung khi do ma)

static void ir_hw_init() {
    if (s_hw) return;
    pinMode(IR_TX_PIN, OUTPUT); digitalWrite(IR_TX_PIN, LOW);
    ledcAttach(IR_TX_PIN, 38000, 8);
    ledcWrite(IR_TX_PIN, 0);
    s_cur_freq = 38000; s_hw = true;
}
static void ir_hw_off() {
    if (!s_hw) return;
    ledcWrite(IR_TX_PIN, 0);
    ledcDetach(IR_TX_PIN);
    pinMode(IR_TX_PIN, OUTPUT); digitalWrite(IR_TX_PIN, LOW);      // LED luon tat
    s_hw = false;
}
static void ir_emit_now() {
    if (!T || Tn < 2) return;
    ir_hw_init();
    int duty8 = (int)(g_duty * 255.0f + 0.5f); if (duty8 < 20) duty8 = 20; if (duty8 > 200) duty8 = 200;
    if (g_freq != s_cur_freq) { ledcChangeFrequency(IR_TX_PIN, g_freq, 8); s_cur_freq = g_freq; }
    uint32_t next = micros();
    const uint32_t start = next;
    for (int i = 0; i < Tn; i++) {
        ledcWrite(IR_TX_PIN, (i & 1) ? 0 : duty8);
        next += T[i];
        if ((uint32_t)(next - start) > 1500000u) break;         // an toan: khung dai bat thuong (file loi) khong duoc giu CPU > 1.5 s
        for (;;) {
            int32_t rem = (int32_t)(next - micros());
            if (rem <= 0) break;
            if (rem > 3000) vTaskDelay(pdMS_TO_TICKS((rem - 2000) / 1000));   // khoang cho dai: nhuong CPU (IDLE0 / watchdog), con lai cho bang vong lap chinh xac
        }
    }
    ledcWrite(IR_TX_PIN, 0);
}

// Phat tren task rieng (core 0): vong cho micros() co the keo dai hang tram ms, khong duoc chan giao dien
static volatile bool s_emit_busy = false;
static PsTask s_emit_pt;
static void emit_task(void*) { ir_emit_now(); s_emit_busy = false; vTaskDelete(NULL); }
static void ir_emit() {
    if (!T || Tn < 2 || s_emit_busy) return;
    s_emit_busy = true;
    if (!task_create_any(s_emit_pt, emit_task, "iremit", 3072, NULL, 3, 0)) { s_emit_busy = false; ir_emit_now(); }
}

// ---- Bo ma hoa giao thuc -> T[] ----
static void lvp(bool mark, uint32_t us) {            // them 1 muc, gop cac muc cung muc logic
    if (!T) return;
    if (Tn == 0) { if (!mark) return; T[Tn++] = us; Tlast = true; return; }
    if (mark == Tlast) { T[Tn - 1] += us; return; }
    if (Tn < IR_MAXN) { T[Tn++] = us; Tlast = mark; }
}
static void enc_begin(int freq) { Tn = 0; Tlast = false; g_freq = freq; g_duty = 0.33f; }
static void enc_nec(const uint8_t b[4]) {
    enc_begin(38000); lvp(true, 9000); lvp(false, 4500);
    for (int i = 0; i < 4; i++) for (int k = 0; k < 8; k++) { lvp(true, 560); lvp(false, ((b[i] >> k) & 1) ? 1690 : 560); }
    lvp(true, 560);
}
static void enc_samsung(uint8_t a, uint8_t c) {
    uint8_t b[4] = {a, a, c, (uint8_t)~c};
    enc_begin(38000); lvp(true, 4500); lvp(false, 4500);
    for (int i = 0; i < 4; i++) for (int k = 0; k < 8; k++) { lvp(true, 550); lvp(false, ((b[i] >> k) & 1) ? 1650 : 550); }
    lvp(true, 550);
}
static void enc_sirc(uint32_t cmd, uint32_t addr, int abits) {
    uint32_t v = (cmd & 0x7F) | (addr << 7); int nb = 7 + abits;
    enc_begin(40000);
    for (int r = 0; r < 3; r++) {                    // Sony gui 3 lan, moi 45 ms
        uint32_t len = 2400 + 600;
        lvp(true, 2400); lvp(false, 600);
        for (int k = 0; k < nb; k++) { uint32_t m = ((v >> k) & 1) ? 1200 : 600; lvp(true, m); lvp(false, 600); len += m + 600; }
        lvp(false, 45000 - len);
    }
}
static void man(int bit, uint32_t u, bool rc6) {     // Manchester
    bool hi_first = rc6 ? bit : !bit;                // RC6: 1 = mark roi space; RC5: 1 = space roi mark
    if (hi_first) { lvp(true, u); lvp(false, u); } else { lvp(false, u); lvp(true, u); }
}
static void enc_rc5(uint32_t addr, uint32_t cmd, bool x) {
    enc_begin(36000);
    man(1, 889, false); man(x ? !((cmd >> 6) & 1) : 1, 889, false); man(0, 889, false);
    for (int i = 4; i >= 0; i--) man((addr >> i) & 1, 889, false);
    for (int i = 5; i >= 0; i--) man((cmd >> i) & 1, 889, false);
}
static void enc_rc6(uint32_t addr, uint32_t cmd) {
    enc_begin(36000);
    lvp(true, 2664); lvp(false, 889);
    man(1, 444, true); for (int i = 0; i < 3; i++) man(0, 444, true); man(0, 888, true);
    for (int i = 7; i >= 0; i--) man((addr >> i) & 1, 444, true);
    for (int i = 7; i >= 0; i--) man((cmd >> i) & 1, 444, true);
}

static void enc_kaseikyo(uint32_t addr, uint32_t cmd) {   // Panasonic/Denon... (da doi chieu voi khung raw trong Flipper-IRDB)
    uint32_t v = (addr >> 8) & 0xFFFF;
    uint8_t par = (v ^ (v >> 4) ^ (v >> 8) ^ (v >> 12)) & 0xF, g1 = (addr >> 4) & 0xF, g2 = addr & 0xF, id = (addr >> 24) & 3;
    uint8_t B[6];
    B[0] = v & 0xFF; B[1] = v >> 8; B[2] = par | (g1 << 4); B[3] = g2 | ((cmd & 0xF) << 4); B[4] = ((cmd >> 4) & 0x3F) | (id << 6); B[5] = B[2] ^ B[3] ^ B[4];
    enc_begin(37000); lvp(true, 3456); lvp(false, 1728);
    for (int i = 0; i < 6; i++) for (int k = 0; k < 8; k++) { lvp(true, 432); lvp(false, ((B[i] >> k) & 1) ? 1296 : 432); }
    lvp(true, 432);
}
static void enc_nec42(uint32_t addr, uint32_t cmd, bool ext) {
    enc_begin(38000); lvp(true, 9000); lvp(false, 4500);
    auto bit = [](int b) { lvp(true, 560); lvp(false, b ? 1690 : 560); };
    if (!ext) {
        for (int i = 0; i < 13; i++) bit((addr >> i) & 1);
        for (int i = 0; i < 13; i++) bit(!((addr >> i) & 1));
        for (int i = 0; i < 8; i++) bit((cmd >> i) & 1);
        for (int i = 0; i < 8; i++) bit(!((cmd >> i) & 1));
    } else {
        for (int i = 0; i < 26; i++) bit((addr >> i) & 1);
        for (int i = 0; i < 16; i++) bit((cmd >> i) & 1);
    }
    lvp(true, 560);
}

// ============================================================================
//  Doc file .ir (dinh dang Flipper) theo dong, bo dem 512 B
// ============================================================================
struct Rd {
    File f; uint8_t b[512]; int n = 0, i = 0; uint32_t base = 0;
    int get() { if (i >= n) { base = f.position(); n = f.read(b, sizeof(b)); i = 0; if (n <= 0) { n = 0; return -1; } } return b[i++]; }
    uint32_t pos() const { return base + i; }
};
static Rd* s_rd = nullptr;                           // cap phat 1 lan (trong PSRAM)

// Doc khoa cua 1 dong. Tra ve: 1 = co khoa (da qua dau ':'), 0 = dong khong co khoa (da doc het dong), -1 = het file
static int rd_key(Rd& r, char* key, int kc) {
    int c = r.get(); if (c < 0) return -1;
    if (c == '#' || c == '\n' || c == '\r') { key[0] = 0; while (c >= 0 && c != '\n') c = r.get(); return 0; }
    int n = 0;
    while (c >= 0 && c != ':' && c != '\n') { if (n < kc - 1) key[n++] = (char)c; c = r.get(); }
    key[n] = 0;
    if (c == ':') return 1;
    return 0;
}
static void rd_skip(Rd& r) { int c; do c = r.get(); while (c >= 0 && c != '\n'); }
static void rd_val(Rd& r, char* out, int cap) {
    int c = r.get(), n = 0;
    while (c == ' ' || c == '\t') c = r.get();
    while (c >= 0 && c != '\n') { if (c != '\r' && n < cap - 1) out[n++] = (char)c; c = r.get(); }
    out[n] = 0;
}
static uint32_t hex_bytes(const char* s) {           // "04 00 00 00" -> little-endian
    uint32_t v = 0; int sh = 0;
    while (*s && sh < 32) {
        while (*s == ' ') s++;
        if (!*s) break;
        char* e; unsigned long b = strtoul(s, &e, 16); if (e == s) break;
        v |= (uint32_t)(b & 0xFF) << sh; sh += 8; s = e;
    }
    return v;
}
static uint32_t fnv(uint32_t h, uint32_t v) { h ^= v; h *= 16777619u; return h; }

struct IrBtn { char name[28]; uint32_t pos; };

// Liet ke cac nut (name:) trong file, nho vi tri dong de nap lai khi bam
static int ir_scan_buttons(const char* path, IrBtn* out, int maxn) {
    if (!s_rd) return -1;
    Rd& r = *s_rd; r.n = r.i = 0; r.base = 0;
    r.f = SD_MMC.open(path, FILE_READ);
    if (!r.f) return -1;
    int cnt = 0; char key[16], val[40];
    for (;;) {
        uint32_t lp = r.pos();
        int st = rd_key(r, key, sizeof(key));
        if (st < 0) break;
        if (st == 1) {
            if (!strcmp(key, "name")) {
                rd_val(r, val, sizeof(val));
                if (cnt < maxn) { strncpy(out[cnt].name, val, sizeof(out[cnt].name) - 1); out[cnt].name[sizeof(out[cnt].name) - 1] = 0; out[cnt].pos = lp; cnt++; }
            } else rd_skip(r);
        }
    }
    r.f.close();
    return cnt;
}

// Nap 1 nut (bat dau tai pos) -> T[] / g_freq, tinh dau van tay. why: ly do loi
static bool ir_build(const char* path, uint32_t pos, const char** why) {
    *why = "";
    if (!s_rd || !T) { *why = "Thiếu RAM"; return false; }
    Rd& r = *s_rd; r.n = r.i = 0; r.base = 0;
    r.f = SD_MMC.open(path, FILE_READ);
    if (!r.f) { *why = "Không mở được file"; return false; }
    r.f.seek(pos); r.n = r.i = 0; r.base = pos;
    char key[16], val[64], type[12] = "", proto[20] = "";
    uint32_t addr = 0, cmd = 0; int freq = 38000; float duty = 0.33f; bool first = true, gotraw = false;
    Tn = 0; Tlast = false; g_hash = 2166136261u;
    for (;;) {
        int st = rd_key(r, key, sizeof(key));
        if (st < 0) break;
        if (st == 0) continue;
        if (!strcmp(key, "name")) { if (!first) break; first = false; rd_skip(r); }
        else if (!strcmp(key, "type")) rd_val(r, type, sizeof(type));
        else if (!strcmp(key, "protocol")) rd_val(r, proto, sizeof(proto));
        else if (!strcmp(key, "address")) { rd_val(r, val, sizeof(val)); addr = hex_bytes(val); }
        else if (!strcmp(key, "command")) { rd_val(r, val, sizeof(val)); cmd = hex_bytes(val); }
        else if (!strcmp(key, "frequency")) { rd_val(r, val, sizeof(val)); freq = atoi(val); }
        else if (!strcmp(key, "duty_cycle")) { rd_val(r, val, sizeof(val)); duty = (float)atof(val); }
        else if (!strcmp(key, "data")) {
            Tn = 0; uint32_t v = 0; bool in = false;
            for (;;) {
                int c = r.get();
                if (c >= '0' && c <= '9') { v = v * 10 + (c - '0'); in = true; }
                else { if (in) { if (Tn < IR_MAXN) T[Tn++] = v; v = 0; in = false; } if (c == '\n' || c < 0) break; }
            }
            gotraw = true;
        } else rd_skip(r);
    }
    r.f.close();
    if (!strcmp(type, "raw") || gotraw) {
        if (Tn < 2) { *why = "Dữ liệu raw rỗng"; return false; }
        if (freq < 20000 || freq > 60000) freq = 38000;
        if (duty < 0.05f || duty > 0.9f) duty = 0.33f;
        g_freq = freq; g_duty = duty;
        g_hash = fnv(g_hash, (uint32_t)Tn);
        for (int i = 0; i < Tn && i < 24; i++) g_hash = fnv(g_hash, T[i] / 50);     // lam tron 50 us de gom cac ban gan giong
        return true;
    }
    g_hash = fnv(fnv(fnv(g_hash, proto[0] | (proto[1] << 8) | (proto[2] << 16) | (proto[3] << 24)), addr), cmd);
    if (!strcmp(proto, "NEC")) { uint8_t a = addr & 0xFF, c = cmd & 0xFF; uint8_t b[4] = {a, (uint8_t)~a, c, (uint8_t)~c}; enc_nec(b); }
    else if (!strcmp(proto, "NECext")) { uint8_t b[4] = {(uint8_t)(addr & 0xFF), (uint8_t)((addr >> 8) & 0xFF), (uint8_t)(cmd & 0xFF), (uint8_t)((cmd >> 8) & 0xFF)}; enc_nec(b); }
    else if (!strcmp(proto, "Samsung32")) enc_samsung(addr & 0xFF, cmd & 0xFF);
    else if (!strcmp(proto, "SIRC")) enc_sirc(cmd, addr & 0x1F, 5);
    else if (!strcmp(proto, "SIRC15")) enc_sirc(cmd, addr & 0xFF, 8);
    else if (!strcmp(proto, "SIRC20")) enc_sirc(cmd, addr & 0x1FFF, 13);
    else if (!strcmp(proto, "RC5")) enc_rc5(addr & 0x1F, cmd & 0x3F, false);
    else if (!strcmp(proto, "RC5X")) enc_rc5(addr & 0x1F, cmd & 0x7F, true);
    else if (!strcmp(proto, "RC6")) enc_rc6(addr & 0xFF, cmd & 0xFF);
    else if (!strcmp(proto, "Kaseikyo")) enc_kaseikyo(addr, cmd);
    else if (!strcmp(proto, "NEC42")) enc_nec42(addr, cmd, false);
    else if (!strcmp(proto, "NEC42ext")) enc_nec42(addr, cmd, true);
    else { *why = "Giao thức chưa hỗ trợ"; return false; }
    return Tn >= 2;
}

// ============================================================================
//  Thu hong ngoai (hoc lenh): ngat 2 canh, luu do rong xung vao PSRAM
// ============================================================================
static uint32_t* s_rx = nullptr;
static volatile int  s_rx_n = 0;
static volatile bool s_rx_on = false;
static volatile uint32_t s_rx_last = 0;
static void IRAM_ATTR rx_isr() {
    uint32_t now = micros();
    int lvl = gpio_get_level((gpio_num_t)IR_RX_PIN);
    if (!s_rx_on) { if (lvl == 0) { s_rx_on = true; s_rx_last = now; s_rx_n = 0; } return; }      // mat thu keo xuong = co song mang
    if (s_rx_n < IR_MAXN) s_rx[s_rx_n++] = now - s_rx_last;
    s_rx_last = now;
}
static void rx_start() { s_rx_n = 0; s_rx_on = false; pinMode(IR_RX_PIN, INPUT_PULLUP); attachInterrupt(IR_RX_PIN, rx_isr, CHANGE); }
static void rx_stop() { detachInterrupt(IR_RX_PIN); }

// ============================================================================
//  Thu muc / danh sach
// ============================================================================
struct Ent { char name[84]; bool dir; };
static Ent*   s_ent = nullptr;
static int    s_nent = 0, s_page = 0;
static char   s_dir[160] = "/ir";
static char   s_listed[160] = "";                    // thu muc s_ent dang chua: chuyen trang khong doc lai the SD
static char   s_file[200] = "";                      // file remote dang mo
static IrBtn* s_btn = nullptr;
static int    s_nbtn = 0;

static bool ends_ir(const char* n) { size_t l = strlen(n); return l > 3 && !strcasecmp(n + l - 3, ".ir"); }
static int ent_cmp(const void* a, const void* b) {
    const Ent* x = (const Ent*)a; const Ent* y = (const Ent*)b;
    if (x->dir != y->dir) return x->dir ? -1 : 1;
    return strcasecmp(x->name, y->name);
}
static void list_dir(const char* path) {
    s_nent = 0; strncpy(s_listed, path, sizeof(s_listed) - 1); s_listed[sizeof(s_listed) - 1] = 0;
    if (!s_ent) return;
    File d = SD_MMC.open(path);
    if (!d || !d.isDirectory()) return;
    for (File e = d.openNextFile(); e; e = d.openNextFile()) {
        const char* nm = e.name(); if (!nm) continue;
        const char* sl = strrchr(nm, '/'); if (sl) nm = sl + 1;
        if (nm[0] == '.' || strlen(nm) >= sizeof(s_ent[0].name)) continue;
        bool dir = e.isDirectory();
        if (!dir && !ends_ir(nm)) continue;
        if (s_nent < MAX_ENT) { snprintf(s_ent[s_nent].name, sizeof(s_ent[0].name), "%s", nm); s_ent[s_nent].dir = dir; s_nent++; }
    }
    qsort(s_ent, s_nent, sizeof(Ent), ent_cmp);
}

// ============================================================================
//  Tinh dung luong /ir (tac vu nen)
// ============================================================================
static volatile uint64_t s_used = 0;
static volatile uint32_t s_nfiles = 0;
static bool s_scanned_boot = false;                 // chi tinh dung luong 1 lan moi lan bat may (hoc lenh moi cong them vao s_used)
static uint32_t s_scan_at = 0;
static volatile int  s_scan = 0;                     // 0 chua, 1 dang tinh, 2 xong
static volatile bool s_scan_stop = false, s_scan_done = true;
static PsTask s_scan_pt;
static void scan_dir(const char* path, int depth) {
    File d = SD_MMC.open(path);
    if (!d || !d.isDirectory()) return;
    int k = 0;
    for (File e = d.openNextFile(); e && !s_scan_stop; e = d.openNextFile()) {
        if (e.isDirectory()) {
            if (depth < MAX_DEPTH) {
                char sub[160]; const char* nm = e.name(); const char* sl = strrchr(nm, '/'); if (sl) nm = sl + 1;
                snprintf(sub, sizeof(sub), "%s/%s", path, nm);
                scan_dir(sub, depth + 1);
            }
        } else { s_used += e.size(); s_nfiles++; }
        if ((++k & 7) == 0) delay(2);                  // nhuong the SD / CPU cho giao dien
    }
}
static void scan_task(void*) {
    s_used = 0; s_nfiles = 0; s_scan = 1;
    scan_dir(IR_ROOT, 0);
    s_scan = s_scan_stop ? 0 : 2;
    if (s_scan == 2) s_scanned_boot = true;
    s_scan_done = true;
    vTaskDelete(NULL);
}
static void scan_start() {
    if (!s_scan_done) return;
    s_scan_done = false; s_scan_stop = false;
    if (!task_create_any(s_scan_pt, scan_task, "irscan", 8192, NULL, 1, 0)) s_scan_done = true;
}

// ============================================================================
//  Giao dien
// ============================================================================
enum { ST_BROWSE = 0, ST_REMOTE, ST_LEARN, ST_FIND, ST_FPICK, ST_FAV };
static int  s_state = ST_BROWSE;
static lv_obj_t *s_scr = nullptr, *s_back_l = nullptr, *s_path = nullptr, *s_msg = nullptr, *s_body = nullptr, *s_b_learn = nullptr, *s_b_find = nullptr;
static lv_obj_t *s_b_fav = nullptr, *s_favb_l = nullptr;
static bool s_from_fav = false;                      // remote dang mo tu danh sach yeu thich -> Back ve danh sach do
static lv_obj_t *s_linfo = nullptr, *s_finfo = nullptr, *s_fpause_l = nullptr, *s_fcnt = nullptr, *s_fhint = nullptr, *s_ftype = nullptr, *s_fbrand = nullptr;
static uint32_t s_msg_until = 0;
static char s_msg_last[80] = "";
static bool s_sd_ok = false;
static int  s_W = 240, s_H = 320;

static void say(const char* m, uint32_t hold_ms = 3000) {
    if (!s_msg) return;
    lv_label_set_text(s_msg, m); s_msg_until = millis() + hold_ms; strncpy(s_msg_last, m, sizeof(s_msg_last) - 1);
}
static lv_obj_t* mkbtn(lv_obj_t* par, int w, int h, const char* txt, lv_event_cb_t cb, intptr_t ud, uint32_t col = 0x30363D, const lv_font_t* f = &vi_font_12) {
    lv_obj_t* b = lv_btn_create(par);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 8, 0); lv_obj_set_style_shadow_width(b, 0, 0); lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(col), 0);
    lv_obj_set_style_pad_all(b, 2, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, txt); lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_width(l, w - 8); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)ud);
    return b;
}
static lv_obj_t* mklabel(lv_obj_t* par, const char* t, const lv_font_t* f = &vi_font_12, uint32_t col = 0xC9D1D9) {
    lv_obj_t* l = lv_label_create(par);
    lv_label_set_text(l, t); lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(l, lv_pct(100));
    return l;
}

// ---- hanh dong chay qua lv_async_call (khong xoa doi tuong trong khi no dang xu ly su kien) ----
enum { A_NONE = 0, A_BACK, A_ENTRY, A_BTN, A_PAGE, A_LEARN, A_FIND, A_LNAME, A_LTEST, A_LDONE, A_FPAUSE, A_FSKIP, A_FOPEN, A_LAGAIN, A_FPICK, A_FPPAGE, A_FAV, A_FAVOPEN, A_FAVTOG };
static int s_act = A_NONE; static intptr_t s_arg = 0;
static void show_browse();
static void show_remote();
static void show_learn();
static void show_find();
static void show_fpick();
static void show_fav();
static void do_act(void*);
static void post(int a, intptr_t arg = 0) { s_act = a; s_arg = arg; lv_async_call(do_act, NULL); }
static void cb_act(lv_event_t* e) { intptr_t v = (intptr_t)lv_event_get_user_data(e); post((int)(v >> 16), (intptr_t)(v & 0xFFFF)); }
static intptr_t pack(int act, int arg = 0) { return ((intptr_t)act << 16) | (arg & 0xFFFF); }

static void storage_text(char* out, size_t n) {
    if (s_scan == 2) snprintf(out, n, "Đã dùng %.1f / %.0f MB (%u file)", (double)s_used / 1048576.0, (double)IR_CAP / 1048576.0, (unsigned)s_nfiles);
    else if (s_scan == 1) snprintf(out, n, "Đang tính dung lượng... %.1f MB", (double)s_used / 1048576.0);
    else snprintf(out, n, "Thư mục %s (tối đa 1 GB)", IR_ROOT);
}

static lv_obj_t* s_nav = nullptr;                    // thanh chuyen trang co dinh (khong cuon theo danh sach)
static void nav_hide() {
    if (s_nav) { lv_obj_del(s_nav); s_nav = nullptr; }
    if (s_body) { lv_obj_set_pos(s_body, 4, 92); lv_obj_set_size(s_body, s_W - 8, s_H - 96); }
}
static void nav_show(int act, const char* txt) {
    nav_hide();
    s_nav = lv_obj_create(s_scr);
    lv_obj_set_size(s_nav, s_W - 8, 34); lv_obj_set_pos(s_nav, 4, 92);
    lv_obj_set_style_bg_opa(s_nav, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(s_nav, 0, 0); lv_obj_set_style_pad_all(s_nav, 0, 0);
    lv_obj_clear_flag(s_nav, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(s_nav, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(s_nav, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    mkbtn(s_nav, 60, 30, LV_SYMBOL_LEFT, cb_act, pack(act, 0xFFFF), 0x1F6FEB);
    lv_obj_t* l = lv_label_create(s_nav); lv_label_set_text(l, txt); lv_obj_set_style_text_font(l, &vi_font_12, 0); lv_obj_set_style_text_color(l, lv_color_white(), 0);
    mkbtn(s_nav, 60, 30, LV_SYMBOL_RIGHT, cb_act, pack(act, 1), 0x1F6FEB);
    lv_obj_set_pos(s_body, 4, 128); lv_obj_set_size(s_body, s_W - 8, s_H - 132);
}
static void body_reset() {
    nav_hide();
    lv_obj_clean(s_body); s_linfo = nullptr; s_finfo = nullptr; s_fpause_l = nullptr; s_fcnt = nullptr; s_fhint = nullptr; s_ftype = nullptr; s_fbrand = nullptr;
    lv_obj_set_style_pad_gap(s_body, 6, 0);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_body, LV_DIR_VER);
    lv_obj_scroll_to_y(s_body, 0, LV_ANIM_OFF);
}

// ============================================================================
//  Yeu thich: luu duong dan file remote (moi dong 1 file) trong /ir_fav.txt tren the SD
// ============================================================================
#define FAV_FILE "/ir_fav.txt"
#define MAX_FAV  60
static char (*s_favs)[200] = nullptr;
static int s_nfav = 0;
static int fav_load() {
    s_nfav = 0;
    if (!s_favs) s_favs = (char(*)[200])heap_caps_malloc(200 * MAX_FAV, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_favs || !s_sd_ok) return 0;
    File f = SD_MMC.open(FAV_FILE, FILE_READ);
    if (!f) return 0;
    while (f.available() && s_nfav < MAX_FAV) {
        String ln = f.readStringUntil('\n'); ln.trim();
        if (ln.length() < 5 || ln.length() >= 200) continue;
        snprintf(s_favs[s_nfav++], 200, "%s", ln.c_str());
    }
    f.close();
    return s_nfav;
}
static int fav_index(const char* path) { for (int i = 0; i < s_nfav; i++) if (!strcmp(s_favs[i], path)) return i; return -1; }
static bool fav_save() {
    SD_MMC.remove(FAV_FILE);
    File f = SD_MMC.open(FAV_FILE, FILE_WRITE);
    if (!f) return false;
    for (int i = 0; i < s_nfav; i++) f.println(s_favs[i]);
    f.close();
    return true;
}
// "/ir/TVs/Samsung/ABC.ir" -> "ABC  (Samsung)"
static void fav_label(const char* p, char* out, size_t n) {
    const char* last = strrchr(p, '/'); const char* mdl = last ? last + 1 : p;
    char brand[48] = "";
    if (last) { const char* q = last; while (q > p && *(q - 1) != '/') q--; size_t l = last - q; if (l >= sizeof(brand)) l = sizeof(brand) - 1; memcpy(brand, q, l); brand[l] = 0; }
    char m[96]; strncpy(m, mdl, sizeof(m) - 1); m[sizeof(m) - 1] = 0;
    size_t ml = strlen(m); if (ml > 3 && !strcasecmp(m + ml - 3, ".ir")) m[ml - 3] = 0;
    if (brand[0] && strcmp(brand, "ir")) snprintf(out, n, "%s  (%s)", m, brand); else snprintf(out, n, "%s", m);
}
static void show_fav() {
    s_state = ST_FAV;
    lv_label_set_text(s_back_l, LV_SYMBOL_LEFT " Back");
    lv_label_set_text(s_path, "Yêu thích");
    body_reset();
    if (!s_sd_ok) { mklabel(s_body, "Chưa đọc được thẻ SD.", &vi_font_14, 0xF85149); return; }
    if (fav_load() == 0) { mklabel(s_body, "Chưa có mục yêu thích.\n\nMở một remote (từ danh sách hoặc sau khi Dò) rồi bấm \"Thêm vào yêu thích\".", &vi_font_12); return; }
    for (int i = 0; i < s_nfav; i++) { char t[150]; fav_label(s_favs[i], t, sizeof(t)); mkbtn(s_body, s_W - 16, 32, t, cb_act, pack(A_FAVOPEN, i), 0x9E6A03, &vi_font_14); }
}

static void show_browse() {
    s_state = ST_BROWSE;
    if (strcmp(s_listed, s_dir)) list_dir(s_dir);
    body_reset();
    lv_label_set_text(s_back_l, strcmp(s_dir, IR_ROOT) ? LV_SYMBOL_LEFT " Lên" : LV_SYMBOL_LEFT " Back");
    lv_label_set_text(s_path, s_dir);
    if (!s_sd_ok) { mklabel(s_body, "Chưa đọc được thẻ SD.", &vi_font_14, 0xF85149); return; }
    if (s_nent == 0) {
        mklabel(s_body, "Thư mục trống.\n\nChép dữ liệu (định dạng Flipper .ir, ví dụ kho Flipper-IRDB) vào thư mục /ir trên thẻ SD bằng đầu đọc thẻ, giữ nguyên cấu trúc thư mục Loại/Hãng/Model.\n\nHoặc bấm \"Học\" để tự học lệnh từ remote thật.", &vi_font_12);
        return;
    }
    int pages = (s_nent + PAGE_N - 1) / PAGE_N; if (s_page >= pages) s_page = pages - 1; if (s_page < 0) s_page = 0;
    if (pages > 1) { char t[32]; snprintf(t, sizeof(t), "%d/%d  (%d)", s_page + 1, pages, s_nent); nav_show(A_PAGE, t); }
    for (int i = s_page * PAGE_N; i < s_nent && i < (s_page + 1) * PAGE_N; i++) {
        char t[96]; strcpy(t, LV_SYMBOL_DIRECTORY "  ");
        if (!s_ent[i].dir) strcpy(t, LV_SYMBOL_FILE "  ");
        size_t off = strlen(t); strncat(t, s_ent[i].name, sizeof(t) - off - 1);
        if (!s_ent[i].dir) { size_t l = strlen(t); if (l > 3 && !strcasecmp(t + l - 3, ".ir")) t[l - 3] = 0; }
        mkbtn(s_body, s_W - 16, 32, t, cb_act, pack(A_ENTRY, i), s_ent[i].dir ? 0x21406B : 0x30363D, &vi_font_14);
    }
}

static void show_remote() {
    s_state = ST_REMOTE;
    s_nbtn = ir_scan_buttons(s_file, s_btn, MAX_BTN);
    body_reset();
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_label_set_text(s_back_l, LV_SYMBOL_LEFT " Lên");
    const char* fn = strrchr(s_file, '/'); fn = fn ? fn + 1 : s_file;
    lv_label_set_text(s_path, fn);
    fav_load();
    s_favb_l = nullptr;
    { lv_obj_t* fb = mkbtn(s_body, s_W - 16, 30, fav_index(s_file) >= 0 ? "Bỏ yêu thích" : "Thêm vào yêu thích", cb_act, pack(A_FAVTOG), 0x9E6A03, &vi_font_12); s_favb_l = lv_obj_get_child(fb, 0); }
    if (s_nbtn <= 0) { mklabel(s_body, "File không có nút nào.", &vi_font_14, 0xF85149); return; }
    int cols = (s_W > s_H) ? 3 : 2, gap = 6;
    int bw = (s_W - 8 - 12 - gap * (cols - 1)) / cols;
    for (int i = 0; i < s_nbtn; i++) mkbtn(s_body, bw, 36, s_btn[i].name, cb_act, pack(A_BTN, i), 0x238636, &vi_font_12);
    if (s_nbtn >= MAX_BTN) say("Chỉ hiện 128 nút đầu tiên", 4000);
}

// ---- Hoc lenh ----
static int  s_lphase = 0;                            // 0 nghi, 1 cho tin hieu, 2 chon ten
static uint32_t s_lt0 = 0;
static uint32_t* s_cap = nullptr; static int s_cap_n = 0;
static char s_lfile[80] = ""; static int s_lcount = 0;
static const char* PRESET[] = {"Power", "Vol_up", "Vol_dn", "Ch_up", "Ch_dn", "Mute", "Menu", "Ok", "Up", "Down", "Left", "Right", "Back", "Input", "Home", "Info", "Play", "Pause",
                               "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "Cool_hi", "Heat_hi", "Temp_up", "Temp_dn", "Fan", "Swing", "Khac"};
static const int NPRESET = sizeof(PRESET) / sizeof(PRESET[0]);

static void learn_arm() { rx_start(); s_lphase = 1; s_lt0 = millis(); }
static void show_learn_wait() {
    body_reset();
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    char t[160]; snprintf(t, sizeof(t), "Hướng remote thật vào mắt thu (GPIO%d), cách 2-10 cm và nhấn 1 nút.\nĐã lưu: %d nút.", IR_RX_PIN, s_lcount);
    s_linfo = mklabel(s_body, t, &vi_font_14, 0xF0F6FC);
    if (s_lcount > 0) mkbtn(s_body, s_W - 16, 34, "Xong - mở remote vừa học", cb_act, pack(A_LDONE), 0x238636, &vi_font_14);
    mkbtn(s_body, s_W - 16, 34, "Thoát", cb_act, pack(A_BACK), 0x6E7681, &vi_font_14);
}
static void show_learn() {
    s_state = ST_LEARN; s_lcount = 0; s_lfile[0] = 0; s_cap_n = 0;
    lv_label_set_text(s_back_l, LV_SYMBOL_LEFT " Lên");
    lv_label_set_text(s_path, "Học lệnh từ remote");
    if (!s_sd_ok) { body_reset(); mklabel(s_body, "Chưa đọc được thẻ SD.", &vi_font_14, 0xF85149); return; }
    if (s_scan == 2 && s_used >= IR_CAP) { body_reset(); mklabel(s_body, "Thư mục /ir đã đầy 1 GB. Hãy xóa bớt dữ liệu cũ bằng đầu đọc thẻ.", &vi_font_14, 0xF85149); return; }
    show_learn_wait(); learn_arm();
}
static void show_learn_name() {
    body_reset();
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    uint32_t tot = 0; for (int i = 0; i < s_cap_n; i++) tot += s_cap[i];
    char t[120]; snprintf(t, sizeof(t), "Bắt được %d xung (%u ms). Chọn tên nút để lưu:", s_cap_n, (unsigned)(tot / 1000));
    lv_obj_t* l = mklabel(s_body, t, &vi_font_12, 0xF0F6FC);
    lv_obj_set_width(l, s_W - 16);
    int cols = (s_W > s_H) ? 4 : 3, gap = 5, bw = (s_W - 8 - 12 - gap * (cols - 1)) / cols;
    mkbtn(s_body, bw, 32, "Phát thử", cb_act, pack(A_LTEST), 0xBF8700);
    mkbtn(s_body, bw, 32, "Bỏ", cb_act, pack(A_LAGAIN), 0x7A2323);
    for (int i = 0; i < NPRESET; i++) mkbtn(s_body, bw, 32, PRESET[i], cb_act, pack(A_LNAME, i), 0x1F6FEB);
}
static bool learn_save(const char* name) {
    if (s_scan == 2 && s_used >= IR_CAP) { say("Đã đầy 1 GB, không lưu thêm", 4000); return false; }
    SD_MMC.mkdir(IR_ROOT); SD_MMC.mkdir("/ir/Learned");
    if (!s_lfile[0]) {
        time_t now = time(nullptr); struct tm ti; char ts[24];
        if (now > 1700000000 && localtime_r(&now, &ti)) strftime(ts, sizeof(ts), "%Y%m%d_%H%M%S", &ti); else snprintf(ts, sizeof(ts), "m%lu", (unsigned long)millis());
        snprintf(s_lfile, sizeof(s_lfile), "/ir/Learned/Hoc_%s.ir", ts);
    }
    bool isnew = !SD_MMC.exists(s_lfile);
    if (isnew) s_listed[0] = 0;                      // them file moi -> lan sau phai liet ke lai
    File f = SD_MMC.open(s_lfile, FILE_APPEND);
    if (!f) { say("Không ghi được thẻ SD", 4000); return false; }
    size_t before = f.size();
    if (isnew) f.print("Filetype: IR signals file\nVersion: 1\n#\n");
    char nm[40]; if (!strcmp(name, "Khac")) snprintf(nm, sizeof(nm), "Nut_%d", s_lcount + 1); else snprintf(nm, sizeof(nm), "%s", name);
    f.printf("name: %s\ntype: raw\nfrequency: 38000\nduty_cycle: 0.330000\ndata:", nm);
    for (int i = 0; i < s_cap_n; i++) f.printf(" %u", (unsigned)s_cap[i]);
    f.print("\n#\n");
    size_t after = f.size(); f.close();
    s_used += (after - before); s_lcount++;
    return true;
}

// ---- Do ma ----
static File s_fst[MAX_DEPTH]; static int s_fsp = 0;
static bool s_frun = false, s_fdone = false;
static uint32_t s_fnext = 0; static int s_fsent = 0;
static char s_fcur[200] = "", s_fprev[200] = "";
static uint32_t* s_seen = nullptr; static const int SEEN_N = 4096;

static bool seen_test_add(uint32_t h) {
    if (!s_seen) return false;
    if (h == 0) h = 1;
    uint32_t i = h & (SEEN_N - 1);
    for (int k = 0; k < SEEN_N; k++, i = (i + 1) & (SEEN_N - 1)) { if (s_seen[i] == h) return true; if (s_seen[i] == 0) { s_seen[i] = h; return false; } }
    return false;
}
static bool find_next(char* out, size_t cap) {
    while (s_fsp > 0) {
        File e = s_fst[s_fsp - 1].openNextFile();
        if (!e) { s_fst[--s_fsp] = File(); continue; }
        if (e.isDirectory()) { if (s_fsp < MAX_DEPTH) s_fst[s_fsp++] = e; continue; }
        const char* nm = e.name();
        if (!ends_ir(nm)) continue;
        const char* p = e.path(); if (!p) continue;
        strncpy(out, p, cap - 1); out[cap - 1] = 0;
        return true;
    }
    return false;
}
static bool ci_has(const char* s, const char* sub) {
    size_t n = strlen(sub);
    for (; *s; s++) if (!strncasecmp(s, sub, n)) return true;
    return false;
}
static bool is_power_name(const char* n) {
    return ci_has(n, "power") || ci_has(n, "pwr") || !strcasecmp(n, "on") || !strcasecmp(n, "off") || !strcasecmp(n, "onoff") || !strcasecmp(n, "on_off");
}
// Tim nut Power dau tien va dung doc ngay (khong doc het file nhu ir_scan_buttons)
static bool find_power_pos(const char* path, uint32_t* pos) {
    if (!s_rd) return false;
    Rd& r = *s_rd; r.n = r.i = 0; r.base = 0;
    r.f = SD_MMC.open(path, FILE_READ);
    if (!r.f) return false;
    char key[16], val[40]; bool found = false;
    for (;;) {
        uint32_t lp = r.pos();
        int st = rd_key(r, key, sizeof(key));
        if (st < 0) break;
        if (st == 1) {
            if (!strcmp(key, "name")) { rd_val(r, val, sizeof(val)); if (is_power_name(val)) { *pos = lp; found = true; break; } }
            else rd_skip(r);
        }
    }
    r.f.close();
    return found;
}
static const char* type_vi(const char* n);
static void find_update_ui() {
    if (!s_finfo) return;
    char t[96];
    const char* cn = s_fcur; const char* pc = strstr(cn, "/ir/"); if (pc) cn = pc + 4;
    // cn = Loai/Hang[/...]/Model.ir  -> loai, hang dung yen; model hien rieng ben duoi
    char typ[48] = "", brand[96] = "", model[96] = "";
    if (s_fsent && cn[0]) {
        const char* s1 = strchr(cn, '/');
        const char* last = strrchr(cn, '/');
        if (s1) { size_t n = s1 - cn; if (n >= sizeof(typ)) n = sizeof(typ) - 1; memcpy(typ, cn, n); typ[n] = 0; }
        else strncpy(model, cn, sizeof(model) - 1);
        if (last && last != s1 && s1) { size_t n = last - s1 - 1; if (n >= sizeof(brand)) n = sizeof(brand) - 1; memcpy(brand, s1 + 1, n); brand[n] = 0; }
        if (last) strncpy(model, last + 1, sizeof(model) - 1);
        size_t l = strlen(model); if (l > 3 && !strcasecmp(model + l - 3, ".ir")) model[l - 3] = 0;
    }
    const char* tv = typ[0] ? type_vi(typ) : nullptr;
    char tn[48]; strncpy(tn, tv ? tv : typ, sizeof(tn) - 1); tn[sizeof(tn) - 1] = 0;
    if (!tv) for (char* p = tn; *p; p++) if (*p == '_') *p = ' ';
    const bool land = s_W > s_H;
    if (land) {                                       // man ngang it cho: gop loai + hang 1 dong
        snprintf(t, sizeof(t), "%s%s%s", tn[0] ? tn : "...", brand[0] ? " · " : "", brand);
        if (s_ftype) lv_label_set_text(s_ftype, t);
    } else {
        if (s_ftype) lv_label_set_text_fmt(s_ftype, "Loại: %s", tn[0] ? tn : "...");
        if (s_fbrand) lv_label_set_text_fmt(s_fbrand, "Hãng: %s", brand[0] ? brand : "-");
    }
    if (s_fdone) lv_label_set_text(s_finfo, "Đã dò hết loại này.");
    else lv_label_set_text(s_finfo, s_fsent ? model : "Đang chuẩn bị...");
    snprintf(t, sizeof(t), "Đã thử %d mã khác nhau", s_fsent);
    if (s_fcnt) lv_label_set_text(s_fcnt, t);
}
static lv_obj_t* scroll_label(const char* txt, const lv_font_t* f, uint32_t col) {
    lv_obj_t* l = lv_label_create(s_body);
    lv_label_set_text(l, txt); lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_width(l, s_W - 16); lv_label_set_long_mode(l, LV_LABEL_LONG_SCROLL_CIRCULAR);
    return l;
}
// Chon loai thiet bi truoc khi do (thu muc con cua /ir)
static const char* type_vi(const char* n) {
    static const struct { const char* k; const char* v; } M[] = {
        {"TVs","Tivi"},{"ACs","Điều hòa"},{"Fans","Quạt"},{"Speakers","Loa"},{"Soundbars","Loa thanh"},{"Projectors","Máy chiếu"},
        {"DVD_Players","Đầu DVD"},{"Cable_Boxes","Đầu cáp"},{"Audio_Receivers","Ampli"},{"Streaming_Devices","Streaming"},
        {"Monitors","Màn hình"},{"Cameras","Camera"},{"VCR","Đầu VCR"},{"Air_Purifiers","Lọc không khí"},{"Heaters","Máy sưởi"},
        {"Digital_Signs","Biển số hóa"},{"Multimedia","Đa phương tiện"},{"Window_cleaners","Lau kính"},{"LED_Lighting","Đèn LED"},{"Humidifiers","Máy tạo ẩm"},{"SoundBars","Loa thanh"},{"Audio_and_Video_Receivers","Ampli AV"},{"Blu-Ray","Đầu Blu-ray"},{"Miscellaneous","Khác"},{"Vacuum_Cleaners","Robot hút bụi"},{"Car_Multimedia","Màn hình ô tô"},{"CD_Players","Đầu CD"},{"Toys","Đồ chơi"},{"Consoles","Máy chơi game"},{"Universal_TV_Remotes","Remote TV vạn năng"},{"Touchscreen_Displays","Màn cảm ứng"},{"Fireplaces","Lò sưởi"},{"Learned","Đã học"},
    };
    for (size_t i = 0; i < sizeof(M) / sizeof(M[0]); i++) if (!strcasecmp(n, M[i].k)) return M[i].v;
    return nullptr;
}
static int s_fpage = 0;
static int type_rank(const char* n) {                          // loai pho bien len truoc
    static const char* P[] = {"TVs","ACs","Fans","Projectors","SoundBars","Audio_and_Video_Receivers","Speakers","Cable_Boxes","Streaming_Devices","DVD_Players","Blu-Ray","LED_Lighting","Learned"};
    for (int i = 0; i < (int)(sizeof(P) / sizeof(P[0])); i++) if (!strcasecmp(n, P[i])) return i;
    return 100;
}
static int dir_cmp(const void* a, const void* b) {
    const Ent* x = (const Ent*)a; const Ent* y = (const Ent*)b;
    int rx = type_rank(x->name), ry = type_rank(y->name);
    if (rx != ry) return rx - ry;
    return strcasecmp(x->name, y->name);
}
static void show_fpick() {
    s_state = ST_FPICK;
    lv_label_set_text(s_back_l, LV_SYMBOL_LEFT " Back");
    lv_label_set_text(s_path, "Dò mã: chọn loại thiết bị");
    list_dir(IR_ROOT); s_listed[0] = 0;                // s_ent bi sap theo thu tu rieng cua man hinh nay
    body_reset();
    if (!s_sd_ok) { mklabel(s_body, "Chưa đọc được thẻ SD.", &vi_font_14, 0xF85149); return; }
    int nd = 0; while (nd < s_nent && s_ent[nd].dir) nd++;
    if (nd > 1) qsort(s_ent, nd, sizeof(Ent), dir_cmp);
    if (nd == 0) { mklabel(s_body, "Chưa có thư mục loại thiết bị trong /ir. Chép dữ liệu vào thẻ SD (xem tab Hồng ngoại trên web).", &vi_font_12); return; }
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    int cols = (s_W > s_H) ? 3 : 2, gap = 6, bh = 30;
    int bw = (s_W - 8 - 12 - gap * (cols - 1)) / cols;
    int total = nd + 1;                                           // muc 0 = tat ca
    int rows = (s_H - 132 - 4) / (bh + gap); if (rows < 1) rows = 1;
    int per = rows * cols, pages = (total + per - 1) / per;
    if (s_fpage >= pages) s_fpage = pages - 1; if (s_fpage < 0) s_fpage = 0;
    if (pages > 1) { char t[32]; snprintf(t, sizeof(t), "%d/%d", s_fpage + 1, pages); nav_show(A_FPPAGE, t); }
    for (int v = s_fpage * per; v < total && v < (s_fpage + 1) * per; v++) {
        if (v == 0) { mkbtn(s_body, bw, bh, "Tất cả loại", cb_act, pack(A_FPICK, 0xFFFF), 0x8957E5, &vi_font_12); continue; }
        const char* n = s_ent[v - 1].name; const char* vi = type_vi(n);
        char t[40]; if (vi) snprintf(t, sizeof(t), "%s", vi); else { strncpy(t, n, sizeof(t) - 1); t[sizeof(t) - 1] = 0; for (char* p = t; *p; p++) if (*p == '_') *p = ' '; }
        mkbtn(s_body, bw, bh, t, cb_act, pack(A_FPICK, v - 1), 0x21406B, &vi_font_12);
    }
}
static char s_fdir[160] = "/ir";
static void show_find() {
    s_state = ST_FIND;
    lv_label_set_text(s_back_l, LV_SYMBOL_LEFT " Back");
    char t[170]; snprintf(t, sizeof(t), "Dò trong: %s", s_fdir); lv_label_set_text(s_path, t);
    body_reset();
    lv_obj_clear_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);
    if (!s_sd_ok) { mklabel(s_body, "Chưa đọc được thẻ SD.", &vi_font_14, 0xF85149); return; }
    for (int i = 0; i < MAX_DEPTH; i++) s_fst[i] = File();
    s_fsp = 0; s_fst[0] = SD_MMC.open(s_fdir);
    if (!s_fst[0] || !s_fst[0].isDirectory()) { mklabel(s_body, "Không mở được thư mục.", &vi_font_14, 0xF85149); return; }
    s_fsp = 1; s_fsent = 0; s_fdone = false; s_frun = true; s_fnext = millis() + 1000; s_fcur[0] = s_fprev[0] = 0;
    if (s_seen) memset(s_seen, 0, SEEN_N * sizeof(uint32_t));
    lv_obj_set_style_pad_gap(s_body, 3, 0);
    s_ftype = scroll_label("", &vi_font_14, 0x58A6FF); lv_label_set_long_mode(s_ftype, LV_LABEL_LONG_DOT);    // loai + hang: dung yen
    if (s_W <= s_H) { s_fbrand = scroll_label("", &vi_font_14, 0xF0F6FC); lv_label_set_long_mode(s_fbrand, LV_LABEL_LONG_DOT); }
    s_finfo = scroll_label("", &vi_font_14, 0xFFD33D);                       // model dang thu (ben duoi; qua dai thi chay ngang)
    s_fcnt  = scroll_label("", &vi_font_12, 0x58A6FF); lv_label_set_long_mode(s_fcnt, LV_LABEL_LONG_CLIP);
    s_fhint = scroll_label("Hướng LED vào thiết bị, mỗi mã dừng 1 giây. Thiết bị phản ứng (bật/tắt) thì bấm \"Mở mã vừa gửi\" (bấm chậm thì chọn \"Mở mã trước đó\"). ", &vi_font_12, 0x8B949E);
    lv_obj_t* g = lv_obj_create(s_body);                                      // 4 nut gon trong 2 cot, khong can cuon
    lv_obj_set_size(g, lv_pct(100), LV_SIZE_CONTENT); lv_obj_set_style_bg_opa(g, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(g, 0, 0);
    lv_obj_set_style_pad_all(g, 0, 0); lv_obj_set_style_pad_gap(g, 6, 0); lv_obj_clear_flag(g, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW_WRAP);
    int bw = (s_W - 8 - 12 - 6) / 2, bh = (s_W > s_H) ? 28 : 40;
    lv_obj_t* b = mkbtn(g, bw, bh, "Tạm dừng", cb_act, pack(A_FPAUSE), 0xBF8700, &vi_font_12); s_fpause_l = lv_obj_get_child(b, 0);
    mkbtn(g, bw, bh, "Mở mã vừa gửi", cb_act, pack(A_FOPEN, 0), 0x238636, &vi_font_12);
    mkbtn(g, bw, bh, "Mở mã trước đó", cb_act, pack(A_FOPEN, 1), 0x1F6FEB, &vi_font_12);
    mkbtn(g, bw, bh, "Bỏ qua hãng này", cb_act, pack(A_FSKIP), 0x6E7681, &vi_font_12);
    find_update_ui();
}
static void find_stop() {
    s_frun = false;
    for (int i = 0; i < MAX_DEPTH; i++) s_fst[i] = File();
    s_fsp = 0; s_finfo = nullptr; s_fpause_l = nullptr; s_fcnt = nullptr; s_fhint = nullptr; s_ftype = nullptr; s_fbrand = nullptr;
}
// Tim lenh Power tiep theo chua gui, phat 1 lan
static void find_step() {
    if (s_emit_busy) { s_fnext = millis() + 10; return; }       // ma truoc con dang phat: khong dung T[]
    const uint32_t t0 = millis();
    while (millis() - t0 < 20) {                      // gioi han 20 ms moi luot de giao dien con muot khi co hang nghin file
        char p[200];
        if (!find_next(p, sizeof(p))) { s_fdone = true; s_frun = false; find_update_ui(); return; }
        uint32_t ppos;
        if (!find_power_pos(p, &ppos)) continue;
        const char* why;
        if (!ir_build(p, ppos, &why)) continue;
        if (seen_test_add(g_hash)) continue;
        snprintf(s_fprev, sizeof(s_fprev), "%s", s_fcur); snprintf(s_fcur, sizeof(s_fcur), "%s", p); s_fsent++;
        ir_emit();
        find_update_ui();
        s_fnext = millis() + 1000;
        return;
    }
    s_fnext = millis() + 2;                          // het ngan sach thoi gian: nhuong giao dien, tiep tuc o vong sau
}

// ---- Dieu huong ----
static void open_remote(const char* path) { s_from_fav = false; strncpy(s_file, path, sizeof(s_file) - 1); s_file[sizeof(s_file) - 1] = 0; show_remote(); }
static void go_up_dir() {
    char* sl = strrchr(s_dir, '/');
    if (sl && sl != s_dir && strcmp(s_dir, IR_ROOT)) *sl = 0; else strcpy(s_dir, IR_ROOT);
    if (strncmp(s_dir, IR_ROOT, 3)) strcpy(s_dir, IR_ROOT);
}
static void do_act(void*) {
    int a = s_act; intptr_t g = s_arg; s_act = A_NONE;
    switch (a) {
    case A_BACK:
        if (s_state == ST_LEARN) { rx_stop(); s_lphase = 0; s_state = ST_BROWSE; strcpy(s_dir, IR_ROOT); show_browse(); }
        else if (s_state == ST_FIND) { find_stop(); show_fpick(); }
        else if (s_state == ST_FPICK) { s_state = ST_BROWSE; show_browse(); }
        else if (s_state == ST_FAV) { s_state = ST_BROWSE; show_browse(); }
        else if (s_state == ST_REMOTE) { if (s_from_fav) show_fav(); else { s_state = ST_BROWSE; show_browse(); } }
        else if (strcmp(s_dir, IR_ROOT)) { go_up_dir(); s_page = 0; show_browse(); }
        else closeApp();
        break;
    case A_ENTRY: {
        if (g < 0 || g >= s_nent) break;
        char np[200]; snprintf(np, sizeof(np), "%s/%s", s_dir, s_ent[g].name);
        if (s_ent[g].dir) { strncpy(s_dir, np, sizeof(s_dir) - 1); s_dir[sizeof(s_dir) - 1] = 0; s_page = 0; show_browse(); }
        else open_remote(np);
        break; }
    case A_PAGE: { int pages = (s_nent + PAGE_N - 1) / PAGE_N; s_page += (g == 0xFFFF) ? -1 : 1; if (s_page < 0) s_page = pages - 1; if (s_page >= pages) s_page = 0; show_browse(); break; }
    case A_BTN: {
        if (g < 0 || g >= s_nbtn) break;
        if (s_emit_busy) break;                           // dang phat ma truoc
        const char* why; char m[80];
        if (ir_build(s_file, s_btn[g].pos, &why)) { ir_emit(); snprintf(m, sizeof(m), "Đã gửi: %s", s_btn[g].name); say(m, 2000); }
        else { snprintf(m, sizeof(m), "%s: %s", s_btn[g].name, why); say(m, 3000); }
        break; }
    case A_FAV: if (s_state == ST_BROWSE || s_state == ST_REMOTE) show_fav(); break;
    case A_FAVOPEN: {
        if (g < 0 || g >= s_nfav) break;
        char p[200]; strcpy(p, s_favs[g]);
        if (!SD_MMC.exists(p)) { say("File không còn trên thẻ SD", 3000); break; }
        open_remote(p); s_from_fav = true; break; }
    case A_FAVTOG: {
        if (s_state != ST_REMOTE) break;
        fav_load();
        int k = fav_index(s_file);
        if (k >= 0) { for (int i = k; i < s_nfav - 1; i++) strcpy(s_favs[i], s_favs[i + 1]); s_nfav--; }
        else if (s_nfav >= MAX_FAV) { say("Danh sách yêu thích đã đầy (60)", 3000); break; }
        else strcpy(s_favs[s_nfav++], s_file);
        if (!fav_save()) { say("Không ghi được thẻ SD", 3000); break; }
        if (s_favb_l) lv_label_set_text(s_favb_l, k >= 0 ? "Thêm vào yêu thích" : "Bỏ yêu thích");
        say(k >= 0 ? "Đã bỏ khỏi yêu thích" : "Đã thêm vào yêu thích", 2000);
        break; }
    case A_LEARN: if (s_state == ST_BROWSE) show_learn(); break;
    case A_FIND: if (s_state == ST_BROWSE) { s_fpage = 0; show_fpick(); } break;
    case A_FPICK:
        if (g == 0xFFFF) strcpy(s_fdir, IR_ROOT);
        else if (g >= 0 && g < s_nent) snprintf(s_fdir, sizeof(s_fdir), "%s/%s", IR_ROOT, s_ent[g].name);
        else break;
        show_find(); break;
    case A_FPPAGE: s_fpage += (g == 0xFFFF) ? -1 : 1; if (s_fpage < 0) s_fpage = 1000; show_fpick(); break;
    case A_LNAME: {
        if (g < 0 || g >= NPRESET) break;
        if (learn_save(PRESET[g])) { char m[60]; snprintf(m, sizeof(m), "Đã lưu: %s (%d nút)", PRESET[g], s_lcount); show_learn_wait(); say(m, 3000); learn_arm(); }
        break; }
    case A_LTEST: {
        if (s_emit_busy) break;
        if (s_cap_n >= 2) { memcpy(T, s_cap, (size_t)s_cap_n * 4); Tn = s_cap_n; g_freq = 38000; g_duty = 0.33f; ir_emit(); say("Đã phát thử", 1500); }
        break; }
    case A_LAGAIN: show_learn_wait(); learn_arm(); break;
    case A_LDONE:
        rx_stop(); s_lphase = 0;
        if (s_lfile[0]) { s_state = ST_BROWSE; strcpy(s_dir, "/ir/Learned"); open_remote(s_lfile); }
        else { s_state = ST_BROWSE; strcpy(s_dir, IR_ROOT); show_browse(); }
        break;
    case A_FPAUSE: s_frun = !s_frun; if (s_fpause_l) lv_label_set_text(s_fpause_l, s_frun ? "Tạm dừng" : "Tiếp tục"); if (s_frun) s_fnext = millis() + 300; break;
    case A_FSKIP: if (s_fsp > 1) { s_fst[--s_fsp] = File(); } else if (s_fsp == 1) { s_fst[0] = File(); s_fsp = 0; } s_fnext = millis() + 200; break;
    case A_FOPEN: {
        const char* p = g ? s_fprev : s_fcur;
        if (!p[0]) { say("Chưa có mã nào", 2000); break; }
        find_stop(); strncpy(s_dir, p, sizeof(s_dir) - 1); s_dir[sizeof(s_dir) - 1] = 0;
        { char* sl = strrchr(s_dir, '/'); if (sl) *sl = 0; }
        open_remote(p);
        break; }
    }
}

// ============================================================================
//  App
// ============================================================================
void IrApp::onCreate() {}
void IrApp::onDestroy() {}

void IrApp::onEnter() {
    s_W = screen_w(); s_H = screen_h();
    s_sd_ok = sd_mount();
    if (!T)     T     = (uint32_t*)heap_caps_malloc(IR_MAXN * 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_rx)  s_rx  = (uint32_t*)heap_caps_malloc(IR_MAXN * 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_cap) s_cap = (uint32_t*)heap_caps_malloc(IR_MAXN * 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_ent) s_ent = (Ent*)heap_caps_malloc(sizeof(Ent) * MAX_ENT, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_btn) s_btn = (IrBtn*)heap_caps_malloc(sizeof(IrBtn) * MAX_BTN, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_seen) s_seen = (uint32_t*)heap_caps_calloc(SEEN_N, 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_rd) { void* m = heap_caps_malloc(sizeof(Rd), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); if (m) s_rd = new (m) Rd(); }
    strcpy(s_dir, IR_ROOT); s_page = 0; s_state = ST_BROWSE; s_lphase = 0; s_frun = false; s_listed[0] = 0; s_msg_last[0] = 0; s_msg_until = 0;
    if (s_sd_ok) SD_MMC.mkdir(IR_ROOT);

    screen_ = lv_obj_create(NULL); s_scr = screen_;
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(s_scr, lv_color_hex(0xF0F6FC), 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(s_scr);

    lv_obj_t* back = mkbtn(s_scr, 74, 26, LV_SYMBOL_LEFT " Back", cb_act, pack(A_BACK), 0x30363D);
    lv_obj_set_pos(back, 6, 28); s_back_l = lv_obj_get_child(back, 0);
    s_b_find  = mkbtn(s_scr, 52, 26, "Dò", cb_act, pack(A_FIND), 0x8957E5);   lv_obj_set_pos(s_b_find, s_W - 6 - 52, 28);
    s_b_learn = mkbtn(s_scr, 52, 26, "Học", cb_act, pack(A_LEARN), 0x1F6FEB); lv_obj_set_pos(s_b_learn, s_W - 6 - 52 - 56, 28);

    s_b_fav = mkbtn(s_scr, 44, 26, "Thích", cb_act, pack(A_FAV), 0x9E6A03); lv_obj_set_pos(s_b_fav, 84, 28);

    s_path = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_path, &vi_font_12, 0); lv_obj_set_style_text_color(s_path, lv_color_hex(0x58A6FF), 0);
    lv_label_set_long_mode(s_path, LV_LABEL_LONG_DOT); lv_obj_set_width(s_path, s_W - 12); lv_obj_set_pos(s_path, 6, 58);
    s_msg = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_msg, &vi_font_12, 0); lv_obj_set_style_text_color(s_msg, lv_color_hex(0x8B949E), 0);
    lv_label_set_long_mode(s_msg, LV_LABEL_LONG_DOT); lv_obj_set_width(s_msg, s_W - 12); lv_obj_set_pos(s_msg, 6, 74);
    lv_label_set_text(s_msg, "");

    s_body = lv_obj_create(s_scr);
    lv_obj_set_size(s_body, s_W - 8, s_H - 96); lv_obj_set_pos(s_body, 4, 92);
    lv_obj_set_style_bg_opa(s_body, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(s_body, 0, 0);
    lv_obj_set_style_pad_all(s_body, 2, 0); lv_obj_set_style_pad_gap(s_body, 6, 0);

    show_browse();
    s_scan_at = millis() + 4000;                     // cho 4 s cho giao dien on dinh roi moi tinh dung luong (ngan khong tranh the SD voi giao dien)
}

void IrApp::onUpdate() {
    if (!s_scr) return;
    uint32_t now = millis();
    // dong trang thai / dung luong
    if (s_state == ST_BROWSE && now > s_msg_until) {
        static uint32_t lt = 0;
        if (now - lt > 700) { lt = now; char t[80]; storage_text(t, sizeof(t)); if (strcmp(t, s_msg_last)) { lv_label_set_text(s_msg, t); strcpy(s_msg_last, t); } }
    }
    if (s_sd_ok && !s_scanned_boot && s_scan_done && s_state == ST_BROWSE && (int32_t)(now - s_scan_at) >= 0) scan_start();
    // hoc lenh
    if (s_state == ST_LEARN && s_lphase == 1) {
        if (s_rx_on && (micros() - s_rx_last) > 30000) {                 // het khung: 30 ms khong co canh
            rx_stop();
            int n = s_rx_n;
            if (n >= 8) { memcpy(s_cap, s_rx, (size_t)n * 4); s_cap_n = n; s_lphase = 2; show_learn_name(); }
            else { s_rx_n = 0; s_rx_on = false; rx_start(); }           // nhieu: bat dau lai
        } else if (!s_rx_on && now - s_lt0 > 20000) {
            rx_stop(); s_lphase = 0;
            if (s_linfo) lv_label_set_text(s_linfo, "Hết thời gian chờ. Bấm Back rồi \"Học\" để thử lại.");
        }
    }
    // do ma
    if (s_state == ST_FIND && s_frun && (int32_t)(now - s_fnext) >= 0) find_step();
}

void IrApp::onExit() {
    rx_stop(); s_rx_on = false;
    find_stop();
    { uint32_t te = millis(); while (s_emit_busy && millis() - te < 1500) delay(5); }   // doi task phat xong truoc khi giai phong T[]
    s_scan_stop = true;
    uint32_t t0 = millis(); while (!s_scan_done && millis() - t0 < 4000) delay(10);
    ir_hw_off();
    if (s_scr) { lv_obj_del(s_scr); s_scr = nullptr; screen_ = nullptr; }
    s_nav = nullptr; s_b_fav = s_favb_l = nullptr; s_from_fav = false;
    if (s_favs) { free(s_favs); s_favs = nullptr; }
    s_back_l = s_path = s_msg = s_body = s_b_learn = s_b_find = s_linfo = s_finfo = s_fpause_l = s_fcnt = s_fhint = s_ftype = s_fbrand = nullptr;
    s_state = ST_BROWSE; s_lphase = 0;
    if (s_ent)  { free(s_ent);  s_ent = nullptr; }
    if (s_btn)  { free(s_btn);  s_btn = nullptr; }
    if (s_seen) { free(s_seen); s_seen = nullptr; }
    if (s_cap)  { free(s_cap);  s_cap = nullptr; }
    if (s_rx)   { free(s_rx);   s_rx = nullptr; }
    if (T)      { free(T);      T = nullptr; }
    if (s_rd)   { s_rd->f.close(); s_rd->~Rd(); free(s_rd); s_rd = nullptr; }
}
