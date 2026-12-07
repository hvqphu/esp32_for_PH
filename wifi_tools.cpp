#include "wifi_tools.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>
#include <strings.h>
#include "display.h"
#include "vi_font.h"

CamScanApp camScanApp;
WallApp wallApp;

// ---------------- tien ich giao dien (dung chung) ----------------
static void run_async(void* p) { ((void (*)())p)(); }
static void on_click(lv_event_t* e) { lv_async_call(run_async, lv_event_get_user_data(e)); }   // xu ly sau khi su kien ket thuc (an toan khi xoa man hinh)
static lv_obj_t* mkbtn(lv_obj_t* par, int w, int h, const char* txt, void (*fn)(), uint32_t col) {
    lv_obj_t* b = lv_btn_create(par);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 8, 0); lv_obj_set_style_shadow_width(b, 0, 0); lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(col), 0); lv_obj_set_style_pad_all(b, 2, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, txt); lv_obj_set_style_text_font(l, &vi_font_12, 0); lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, on_click, LV_EVENT_CLICKED, (void*)fn);
    return b;
}
static lv_obj_t* mklabel(lv_obj_t* par, const char* t, const lv_font_t* f, uint32_t col, int w) {
    lv_obj_t* l = lv_label_create(par);
    lv_label_set_text(l, t); lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(l, w);
    return l;
}
static lv_obj_t* new_screen() {
    lv_obj_t* s = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(s, lv_color_hex(0xF0F6FC), 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(s);
    return s;
}
static void go_home() { closeApp(); }

// =====================================================================
//  QUET CAMERA AN (WiFi)
// =====================================================================
#include "oui_cam.h"              // OUI_TAB[] + VENDOR[] (hang camera/an ninh theo 3 byte dau MAC)
static const int TUYA = 20;       // chi so "Tuya" trong VENDOR[]: thiet bi thong minh chung (o cam, den, camera...) -> diem thap

struct Ap { char ssid[33]; uint8_t bssid[6]; int8_t rssi, score; uint8_t ch, open, vendor; };   // vendor = chi so + 1, 0 = khong ro
#define MAXAP 40
static Ap* s_ap = nullptr; static int s_nap = 0;
static lv_obj_t *s_cscr, *s_clist, *s_cinfo, *s_cbig, *s_cbar, *s_cpeak, *s_cbtn;
static bool s_locate = false, s_scanning = false; static int s_loc_i = -1; static float s_ema = -100; static int s_peak = -100; static uint32_t s_loc_t = 0;

static int vendor_of(const uint8_t* m) {
    uint32_t o = ((uint32_t)m[0] << 16) | ((uint32_t)m[1] << 8) | m[2];
    int lo = 0, hi = (int)(sizeof(OUI_TAB) / sizeof(OUI_TAB[0])) - 1;
    while (lo <= hi) { int mid = (lo + hi) / 2; if (OUI_TAB[mid].oui == o) return OUI_TAB[mid].v + 1; if (OUI_TAB[mid].oui < o) lo = mid + 1; else hi = mid - 1; }
    return 0;
}
static bool ssid_cam(const char* s) {
    static const char* const IN[] = {"ipcam", "ip-cam", "wificam", "wifi-cam", "minicam", "camera", "v380", "ycc365", "jooan", "vstarcam", "vstc", "hdwifi", "spycam", "nanny", "ezviz", "hikvision", "dahua", "reolink", "tuya_", "smartlife"};
    static const char* const PRE[] = {"ipc", "cam", "hd-", "a9-", "a9_", "hdcam", "ja-", "pnp", "ipcam"};
    for (auto k : IN) if (strcasestr(s, k)) return true;
    for (auto k : PRE) if (!strncasecmp(s, k, strlen(k))) return true;
    return false;
}
static int ap_cmp(const void* a, const void* b) {
    const Ap *x = (const Ap*)a, *y = (const Ap*)b;
    if (x->score != y->score) return y->score - x->score;
    return y->rssi - x->rssi;
}
static void cam_rows();
static void cam_process() {
    int n = WiFi.scanComplete();
    if (n < 0) return;
    s_scanning = false; s_nap = 0;
    for (int i = 0; i < n && s_nap < MAXAP; i++) {
        Ap& a = s_ap[s_nap++]; memset(&a, 0, sizeof(a));
        strlcpy(a.ssid, WiFi.SSID(i).c_str(), sizeof(a.ssid));
        const uint8_t* b = WiFi.BSSID(i); if (b) memcpy(a.bssid, b, 6);
        a.rssi = WiFi.RSSI(i); a.ch = WiFi.channel(i); a.open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
        a.vendor = vendor_of(a.bssid);
        int sc = 0;
        if (a.vendor) sc += (a.vendor - 1 == TUYA) ? 1 : 3;
        if (ssid_cam(a.ssid)) sc += 3;
        if (sc > 0 && a.open) sc += 1;                      // mang mo + dau hieu camera: dang ngo hon
        a.score = sc;
    }
    WiFi.scanDelete();
    qsort(s_ap, s_nap, sizeof(Ap), ap_cmp);
    cam_rows();
}
static void cam_scan() { if (s_scanning) return; s_scanning = true; WiFi.scanNetworks(true, true); if (s_cinfo) lv_label_set_text(s_cinfo, "Đang quét WiFi..."); }
static void cam_rescan() { if (!s_locate) cam_scan(); }
static void cam_open_row(void* p);
static void row_click(lv_event_t* e) { lv_async_call(cam_open_row, lv_event_get_user_data(e)); }
static void cam_rows() {
    if (!s_clist) return;
    lv_obj_clean(s_clist);
    int hi = 0;
    for (int i = 0; i < s_nap; i++) {
        const Ap& a = s_ap[i];
        if (a.score >= 2) hi++;
        uint32_t col = a.score >= 4 ? 0xB62324 : a.score >= 2 ? 0x9E6A03 : a.score >= 1 ? 0x6E5E10 : 0x21262D;   // the mau theo muc nghi ngo
        lv_obj_t* c = lv_obj_create(s_clist);
        lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(c, lv_color_hex(col), 0); lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(c, 8, 0); lv_obj_set_style_border_width(c, 0, 0); lv_obj_set_style_pad_all(c, 6, 0); lv_obj_set_style_pad_gap(c, 2, 0);
        lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
        lv_obj_add_event_cb(c, row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        char t[48];
        mklabel(c, a.ssid[0] ? a.ssid : " ", &vi_font_14, 0xFFFFFF, lv_pct(100));                       // ten (de trong neu mang an)
        snprintf(t, sizeof(t), "%02X:%02X:%02X:%02X:%02X:%02X", a.bssid[0], a.bssid[1], a.bssid[2], a.bssid[3], a.bssid[4], a.bssid[5]);
        mklabel(c, t, &vi_font_12, 0xE6EDF3, lv_pct(100));
        snprintf(t, sizeof(t), "Kênh %d · %s", a.ch, a.open ? "Không có mật khẩu" : "Có mật khẩu");
        mklabel(c, t, &vi_font_12, 0xE6EDF3, lv_pct(100));
    }
    char t[96]; snprintf(t, sizeof(t), "%d mạng · %d đáng ngờ. Chạm một dòng để dò vị trí.", s_nap, hi);
    lv_label_set_text(s_cinfo, t);
}
static void loc_exit() {
    s_locate = false; s_loc_i = -1;
    if (s_cbig) { lv_obj_add_flag(s_cbig, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_cbar, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_cpeak, LV_OBJ_FLAG_HIDDEN); }
    if (s_clist) lv_obj_clear_flag(s_clist, LV_OBJ_FLAG_HIDDEN);
    if (s_cbtn) lv_label_set_text(lv_obj_get_child(s_cbtn, 0), "Quét lại");
    cam_scan();
}
static void cam_btn() { if (s_locate) loc_exit(); else cam_scan(); }
static void cam_open_row(void* p) {
    int i = (int)(intptr_t)p; if (i < 0 || i >= s_nap) return;
    s_locate = true; s_loc_i = i; s_ema = s_ap[i].rssi; s_peak = s_ap[i].rssi; s_loc_t = 0; s_scanning = false;
    WiFi.scanDelete();
    lv_obj_add_flag(s_clist, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_cbig, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(s_cbar, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(s_cpeak, LV_OBJ_FLAG_HIDDEN);
    char t[96]; snprintf(t, sizeof(t), "Dò vị trí: %s", s_ap[i].ssid[0] ? s_ap[i].ssid : "(mạng ẩn)"); lv_label_set_text(s_cinfo, t);
    lv_label_set_text(lv_obj_get_child(s_cbtn, 0), "Xong");
}

void CamScanApp::onEnter() {
    if (!s_ap) s_ap = (Ap*)heap_caps_calloc(MAXAP, sizeof(Ap), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const int W = screen_w(), H = screen_h();
    screen_ = new_screen(); s_cscr = screen_; s_locate = false; s_scanning = false; s_nap = 0;
    lv_obj_t* b = mkbtn(screen_, 74, 26, LV_SYMBOL_LEFT " Back", go_home, 0x30363D); lv_obj_set_pos(b, 6, 28);
    s_cbtn = mkbtn(screen_, 80, 26, "Quét lại", cam_btn, 0x8957E5); lv_obj_set_pos(s_cbtn, W - 6 - 80, 28);
    s_cinfo = mklabel(screen_, "", &vi_font_12, 0x58A6FF, W - 12); lv_label_set_long_mode(s_cinfo, LV_LABEL_LONG_DOT); lv_obj_set_pos(s_cinfo, 6, 58);
    s_clist = lv_obj_create(screen_);
    lv_obj_set_size(s_clist, W - 8, H - 80); lv_obj_set_pos(s_clist, 4, 76);
    lv_obj_set_style_bg_opa(s_clist, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(s_clist, 0, 0); lv_obj_set_style_pad_all(s_clist, 2, 0);
    lv_obj_set_flex_flow(s_clist, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_gap(s_clist, 8, 0);
    s_cbig = mklabel(screen_, "", &vi_font_24, 0xF0F6FC, W - 12); lv_obj_set_pos(s_cbig, 6, 90); lv_obj_set_style_text_align(s_cbig, LV_TEXT_ALIGN_CENTER, 0);
    s_cbar = lv_bar_create(screen_); lv_obj_set_size(s_cbar, W - 20, 18); lv_obj_set_pos(s_cbar, 10, 140); lv_bar_set_range(s_cbar, 0, 100);
    s_cpeak = mklabel(screen_, "", &vi_font_12, 0x8B949E, W - 12); lv_obj_set_pos(s_cpeak, 6, 170);
    lv_obj_add_flag(s_cbig, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_cbar, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_cpeak, LV_OBJ_FLAG_HIDDEN);
    WiFi.scanDelete();
    cam_scan();
}
void CamScanApp::onExit() {
    WiFi.scanDelete(); s_scanning = false; s_locate = false;
    s_cscr = s_clist = s_cinfo = s_cbig = s_cbar = s_cpeak = s_cbtn = nullptr;
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
}
void CamScanApp::onUpdate() {
    if (!s_cscr) return;
    if (s_locate) {
        const Ap& a = s_ap[s_loc_i];
        int n = WiFi.scanComplete();
        if (n >= 0) {                                         // xong 1 luot quet 1 kenh theo BSSID
            if (n > 0) { s_ema = 0.6f * s_ema + 0.4f * WiFi.RSSI(0); s_scanning = false; } else { s_ema = s_ema - 1.0f; s_scanning = false; }
            WiFi.scanDelete();
            int r = (int)lroundf(s_ema); if (r > s_peak) s_peak = r;
            char t[32]; snprintf(t, sizeof(t), "%d dBm", r); lv_label_set_text(s_cbig, t);
            int pct = (r + 95) * 100 / 65; if (pct < 0) pct = 0; if (pct > 100) pct = 100;
            lv_bar_set_value(s_cbar, pct, LV_ANIM_OFF);
            lv_obj_set_style_bg_color(s_cbar, lv_color_hex(pct > 75 ? 0xF85149 : pct > 45 ? 0xD29922 : 0x3FB950), LV_PART_INDICATOR);
            snprintf(t, sizeof(t), "Mạnh nhất: %d dBm", s_peak);
            char u[160]; snprintf(u, sizeof(u), "%s\nĐi chậm quanh phòng, cầm máy hướng về từng góc: số càng gần -30 dBm thì nguồn phát càng gần. Vị trí tín hiệu mạnh nhất là chỗ cần kiểm tra.", t);
            lv_label_set_text(s_cpeak, u);
        }
        if (!s_scanning && millis() - s_loc_t > 250) { s_loc_t = millis(); s_scanning = true; WiFi.scanNetworks(true, true, false, 120, a.ch, nullptr, a.bssid); }
        return;
    }
    if (s_scanning) cam_process();
}

// =====================================================================
//  QUET XUYEN TUONG (cam bien WiFi CSI, y tuong tu RuView)
//  May ket noi router, gui truy van DNS ~25 lan/giay -> router tra loi -> moi goi tra ve mang theo CSI (bien do 64 song mang con).
//  Nguoi di lai / tho lam doi da duong truyen -> hinh dang bien do thay doi. Khong tao hinh anh, khong nhan dang.
// =====================================================================
#define NS 150                               // 150 mau x 0.2 s = 30 s
#define NSER 5                               // [0] bien do TB, [1..4] TB cua 4 nhom song mang con (da chuan hoa)
struct Ring { float ser[NSER][NS]; float mot[NS]; uint32_t cnt; };
static Ring s_r;                             // ghi boi callback WiFi, doc trong onUpdate (khoa bang s_mux)
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t s_pkts = 0, s_raw = 0; static volatile int s_rssi = 0;
static uint8_t s_gw[6]; static bool s_csi_on = false;
static float s_prev[64]; static bool s_have_prev = false;
static float acc_m = 0, acc_ser[NSER] = {0}; static int acc_n = 0; static uint32_t acc_t = 0;

static void csi_cb(void*, wifi_csi_info_t* info) {
    if (!info || !info->buf) return;
    s_raw++;                                                 // moi goi co CSI (o che do STA chi la goi tu router cua minh)
    int n = info->len / 2; if (n > 64) n = 64; if (n < 8) return;
    float a[64], sum = 0; int cntv = 0;
    for (int k = 0; k < n; k++) { float re = info->buf[2 * k + 1], im = info->buf[2 * k]; a[k] = sqrtf(re * re + im * im); if (a[k] > 0.5f) { sum += a[k]; cntv++; } }
    if (cntv < 8) return;
    float M = sum / cntv, mot = 0; int mc = 0; float g[4] = {0}; int gc[4] = {0};
    for (int k = 0; k < n; k++) {
        if (a[k] <= 0.5f) { s_prev[k] = 0; continue; }
        float s = a[k] / M;                                  // chuan hoa theo muc thu chung: bo anh huong AGC/khoang cach
        if (s_have_prev && s_prev[k] > 0) { mot += fabsf(s - s_prev[k]); mc++; }
        s_prev[k] = s; int gi = k * 4 / n; g[gi] += s; gc[gi]++;
    }
    if (!s_have_prev) { s_have_prev = true; return; }
    if (mc) mot /= mc;
    s_pkts++; s_rssi = info->rx_ctrl.rssi;
    acc_m += mot; acc_ser[0] += M; for (int j = 0; j < 4; j++) acc_ser[j + 1] += gc[j] ? g[j] / gc[j] : 1.0f; acc_n++;
    uint32_t now = millis();
    if (acc_t == 0) acc_t = now;
    if (now - acc_t >= 200 && acc_n > 0) {                   // dong 1 mau 5 Hz
        portENTER_CRITICAL(&s_mux);
        int h = s_r.cnt % NS;
        for (int j = 0; j < NSER; j++) s_r.ser[j][h] = acc_ser[j] / acc_n;
        s_r.mot[h] = acc_m / acc_n; s_r.cnt++;
        portEXIT_CRITICAL(&s_mux);
        acc_m = 0; for (int j = 0; j < NSER; j++) acc_ser[j] = 0; acc_n = 0; acc_t = now;
    }
}

static lv_obj_t *w_scr, *w_state, *w_bar, *w_info, *w_cal_l;
static float* w_snap = nullptr;                              // ban sao 5 chuoi + mot de tinh toan ngoai vung khoa
static WiFiUDP w_udp; static uint32_t w_t0 = 0, w_tx_t = 0, w_seen = 0, w_ui_t = 0, w_br_t = 0, w_pk_t = 0, w_pk_last = 0, w_pk_rate = 0, w_hold = 0;
static bool w_cal = false; static uint32_t w_cal_end = 0; static double w_cs = 0, w_cs2 = 0; static int w_cn = 0;
static float w_mu = -1, w_thr = 0, w_level = 0, w_bpm = 0, w_ratio = 0;
static int w_err = 0;                                        // 1 = chua noi WiFi, 2 = firmware khong ho tro CSI

// Goertzel: cong suat tai tan so f (Hz) cua chuoi x (fs = 5 Hz)
static float goertzel(const float* x, int n, float f) {
    float c = 2.0f * cosf(2.0f * (float)M_PI * f / 5.0f), s1 = 0, s2 = 0;
    for (int i = 0; i < n; i++) { float s = x[i] + c * s1 - s2; s2 = s1; s1 = s; }
    return s1 * s1 + s2 * s2 - c * s1 * s2;
}
// Tim nhip tho: dai 0.10-0.50 Hz (6-30 lan/phut); tra ve ti so dinh/trung vi cua chuoi tot nhat
static void breath(const float* base, int n) {
    float best = 0, bf = 0;
    for (int j = 0; j < NSER; j++) {
        float x[NS]; const float* s = base + j * NS;
        double mean = 0; for (int i = 0; i < n; i++) mean += s[i]; mean /= n;
        double sx = 0, sxy = 0; for (int i = 0; i < n; i++) { sx += (i - (n - 1) / 2.0) * (i - (n - 1) / 2.0); sxy += (i - (n - 1) / 2.0) * (s[i] - mean); }
        double slope = sxy / sx;
        for (int i = 0; i < n; i++) { float w = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * i / (n - 1)); x[i] = (float)(s[i] - mean - slope * (i - (n - 1) / 2.0)) * w; }   // bo xu huong + cua so Hann
        float p[21], q[21]; int pk = 0;
        for (int b = 0; b < 21; b++) { p[b] = goertzel(x, n, 0.10f + 0.02f * b); q[b] = p[b]; if (p[b] > p[pk]) pk = b; }
        for (int a = 1; a < 21; a++) { float v = q[a]; int b = a - 1; while (b >= 0 && q[b] > v) { q[b + 1] = q[b]; b--; } q[b + 1] = v; }
        float med = q[10] + 1e-9f, r = p[pk] / med;
        if (r > best) { best = r; bf = 0.10f + 0.02f * pk; }
    }
    w_ratio = best; w_bpm = bf * 60.0f;
}
static void w_calibrate() {
    if (w_err) return;
    w_cal = true; w_cal_end = millis() + 15000; w_cs = w_cs2 = 0; w_cn = 0; w_seen = s_r.cnt;
}

void WallApp::onEnter() {
    const int W = screen_w();
    screen_ = new_screen(); w_scr = screen_;
    lv_obj_t* b = mkbtn(screen_, 74, 26, LV_SYMBOL_LEFT " Back", go_home, 0x30363D); lv_obj_set_pos(b, 6, 28);
    lv_obj_t* c = mkbtn(screen_, 110, 26, "Hiệu chuẩn (15s)", w_calibrate, 0x1F6FEB); lv_obj_set_pos(c, W - 6 - 110, 28); w_cal_l = c;
    w_state = mklabel(screen_, "...", &vi_font_20, 0xF0F6FC, W - 12); lv_obj_set_pos(w_state, 6, 64); lv_obj_set_style_text_align(w_state, LV_TEXT_ALIGN_CENTER, 0);
    w_bar = lv_bar_create(screen_); lv_obj_set_size(w_bar, W - 20, 16); lv_obj_set_pos(w_bar, 10, 100); lv_bar_set_range(w_bar, 0, 100);
    w_info = mklabel(screen_, "", &vi_font_14, 0xC9D1D9, W - 12); lv_obj_set_pos(w_info, 6, 126);
    lv_obj_t* h = mklabel(screen_, "Đặt máy cố định, cách router vài mét (có thể cách tường). Bấm Hiệu chuẩn khi KHÔNG có ai chuyển động trong vùng giữa máy và router. Chỉ phát hiện chuyển động/nhịp thở, không tạo hình ảnh. Kết quả là thử nghiệm; quạt, điện thoại hoặc nhiễu WiFi có thể gây báo nhầm.", &vi_font_12, 0x8B949E, W - 12);
    lv_obj_set_pos(h, 6, 210);
    if (!w_snap) w_snap = (float*)heap_caps_malloc(sizeof(float) * (NSER + 1) * NS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    memset(&s_r, 0, sizeof(s_r)); s_have_prev = false; acc_n = 0; acc_t = 0; w_seen = 0; w_cal = false; w_hold = 0; w_bpm = 0; w_ratio = 0; w_pk_last = 0; w_pk_rate = 0; w_err = 0;
    s_csi_on = false;
    if (WiFi.status() != WL_CONNECTED) { w_err = 1; return; }
    const uint8_t* bs = WiFi.BSSID(); if (!bs) { w_err = 1; return; }
    memcpy(s_gw, bs, 6);
    WiFi.setSleep(false);                                    // tat ngu WiFi: nhan goi lien tuc
    wifi_csi_config_t cfg; memset(&cfg, 0, sizeof(cfg));
    cfg.lltf_en = true; cfg.htltf_en = true; cfg.stbc_htltf2_en = true; cfg.ltf_merge_en = true; cfg.channel_filter_en = false; cfg.manu_scale = false;
    if (esp_wifi_set_csi_config(&cfg) != ESP_OK || esp_wifi_set_csi_rx_cb(csi_cb, NULL) != ESP_OK || esp_wifi_set_csi(true) != ESP_OK) { w_err = 2; WiFi.setSleep(WIFI_PS_MIN_MODEM); return; }
    s_csi_on = true; w_udp.begin(0); w_tx_t = 0; w_t0 = millis(); s_raw = 0; s_pkts = 0;
}
void WallApp::onExit() {
    if (s_csi_on) { esp_wifi_set_csi(false); esp_wifi_set_csi_rx_cb(NULL, NULL); s_csi_on = false; WiFi.setSleep(WIFI_PS_MIN_MODEM); w_udp.stop(); }
    w_scr = w_state = w_bar = w_info = w_cal_l = nullptr;
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
}
void WallApp::onUpdate() {
    if (!w_scr) return;
    uint32_t now = millis();
    if (w_err) {
        lv_label_set_text(w_state, w_err == 1 ? "Chưa kết nối WiFi" : "Không bật được CSI");
        lv_label_set_text(w_info, w_err == 1 ? "Vào Cài đặt kết nối WiFi router rồi mở lại app." : "Bản firmware WiFi (Arduino-ESP32) không hỗ trợ CSI.");
        return;
    }
    if (WiFi.status() != WL_CONNECTED) { lv_label_set_text(w_state, "Mất kết nối WiFi"); return; }
    if (now - w_tx_t >= 40) {                                // ~25 truy van DNS/giay toi router -> router tra loi -> thu CSI
        w_tx_t = now;
        static const uint8_t q[] = {0x12, 0x34, 0x01, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 1, 'a', 0, 0, 1, 0, 1};
        static bool alt = false; alt = !alt;                  // xen ke DNS (router tra loi that) va cong dong (router tra ICMP) de chac chan co phan hoi
        if (w_udp.beginPacket(WiFi.gatewayIP(), alt ? 53 : 9)) { w_udp.write(q, sizeof(q)); w_udp.endPacket(); }
    }
    if (now - w_pk_t >= 1000) { uint32_t p = s_pkts; w_pk_rate = p - w_pk_last; w_pk_last = p; w_pk_t = now; }
    if (now - w_ui_t < 250) return;
    w_ui_t = now;
    uint32_t cnt; float cur = 0;
    portENTER_CRITICAL(&s_mux);
    cnt = s_r.cnt;
    int n = cnt < NS ? (int)cnt : NS;
    if (w_snap && n > 0) {                                   // sao chep theo thu tu thoi gian: cu -> moi
        for (int i = 0; i < n; i++) {
            int idx = (int)((cnt - n + i) % NS);
            for (int j = 0; j < NSER; j++) w_snap[j * NS + i] = s_r.ser[j][idx];
            w_snap[NSER * NS + i] = s_r.mot[idx];
        }
    }
    portEXIT_CRITICAL(&s_mux);
    if (n < 5 || !w_snap) {
        lv_label_set_text(w_state, "Đang thu tín hiệu...");
        char t[200]; snprintf(t, sizeof(t), "Gói CSI: %u/giây (tổng %u)", (unsigned)w_pk_rate, (unsigned)s_raw);
        if (now - w_t0 > 8000 && s_raw == 0) strlcat(t, "\nKhông nhận được gói CSI nào: router không phản hồi truy vấn của máy. Thử mạng khác (hoặc phát WiFi từ điện thoại) rồi mở lại app.", sizeof(t));
        else if (now - w_t0 > 8000 && s_pkts == 0) strlcat(t, "\nCó gói nhưng không đọc được dữ liệu CSI.", sizeof(t));
        lv_label_set_text(w_info, t); return;
    }
    const float* mot = w_snap + NSER * NS;
    uint32_t fresh = cnt - w_seen; if (fresh > (uint32_t)n) fresh = n; w_seen = cnt;
    if (w_cal) {                                             // hoc nen: trung binh + do lech chuan cua muc chuyen dong luc khong co nguoi
        for (uint32_t i = 0; i < fresh; i++) { float v = mot[n - 1 - i]; w_cs += v; w_cs2 += (double)v * v; w_cn++; }
        if (now >= w_cal_end) {
            w_cal = false;
            if (w_cn > 10) { double mu = w_cs / w_cn, var = w_cs2 / w_cn - mu * mu; if (var < 0) var = 0; w_mu = (float)mu; w_thr = fmaxf((float)(mu + 4.0 * sqrt(var)), (float)(mu * 1.3 + 0.004)); }
        }
    }
    for (int i = 0; i < 5 && i < n; i++) cur += mot[n - 1 - i]; cur /= (n < 5 ? n : 5);
    w_level = cur;
    if (n >= 100 && now - w_br_t > 2000) { w_br_t = now; breath(w_snap, n); }
    const char* st; uint32_t col;
    bool moving = w_mu >= 0 && cur > w_thr;
    if (moving) w_hold = now + 3000;
    if (w_cal) { static char t[40]; snprintf(t, sizeof(t), "HIỆU CHUẨN... %us", (unsigned)((w_cal_end - now) / 1000 + 1)); st = t; col = 0x58A6FF; }
    else if (w_mu < 0) { st = "Chưa hiệu chuẩn"; col = 0x8B949E; }
    else if (moving || now < w_hold) { st = "CÓ CHUYỂN ĐỘNG"; col = 0xF85149; }
    else if (w_ratio >= 12 && w_bpm >= 6) { st = "CÓ NGƯỜI (đứng yên?)"; col = 0xD29922; }
    else { st = "TRỐNG"; col = 0x3FB950; }
    lv_label_set_text(w_state, st); lv_obj_set_style_text_color(w_state, lv_color_hex(col), 0);
    float scale = w_mu >= 0 ? w_thr * 2.0f : 0.2f;
    int pct = (int)(cur / scale * 100.0f); if (pct > 100) pct = 100;
    lv_bar_set_value(w_bar, pct, LV_ANIM_OFF); lv_obj_set_style_bg_color(w_bar, lv_color_hex(col), LV_PART_INDICATOR);
    char t[200], br[48];
    if (w_ratio >= 12 && w_bpm >= 6 && !moving) snprintf(br, sizeof(br), "~%d lần/phút (thử nghiệm)", (int)lroundf(w_bpm)); else strcpy(br, "chưa rõ");
    snprintf(t, sizeof(t), "Chuyển động: %.3f (ngưỡng %s)\nGói CSI: %u/giây · RSSI %d dBm\nNhịp thở: %s", cur, w_mu >= 0 ? String(w_thr, 3).c_str() : "?", (unsigned)w_pk_rate, (int)s_rssi, br);
    lv_label_set_text(w_info, t);
}
