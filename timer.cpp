#include "screen_sleep.h"
#include "timer.h"
#include "audio_manager.h"
#include "sd_card.h"
#include "codec.h"
#include "lunar.h"
#include "display.h"
#include <Arduino.h>
#include <Preferences.h>
#include <time.h>
#include <cstdio>
#include <cstring>
#include <math.h>
#include <esp_heap_caps.h>
#include "vi_font.h"

TimerApp timerApp;

// ================= Mau sac =================
#define C_BG      0x0B0F14
#define C_CARD    0x161B22
#define C_ACCENT  0x2F81F7
#define C_TEXT    0xF0F6FC
#define C_DIM     0x8B949E
#define C_GREEN   0x3FB950
#define C_RED     0xF85149

#if defined(LV_FONT_MONTSERRAT_48) && LV_FONT_MONTSERRAT_48
  #define BIG_FONT lv_font_montserrat_48
#elif defined(LV_FONT_MONTSERRAT_40) && LV_FONT_MONTSERRAT_40
  #define BIG_FONT lv_font_montserrat_40
#elif defined(LV_FONT_MONTSERRAT_32) && LV_FONT_MONTSERRAT_32
  #define BIG_FONT lv_font_montserrat_32
#else
  #define BIG_FONT vi_font_24
#endif

// ================= Du lieu (giu khi roi app) =================
struct AlarmItem { uint8_t h, m; bool en; bool daily; char sound[40]; };
#define MAX_ALARMS 5
static AlarmItem s_alarms[MAX_ALARMS];
static int       s_alarm_n = 0;
static int       s_last_fired_min = -1;      // phut da bao trong ngay (chong lap)

static bool     sw_running = false;
static uint32_t sw_acc_ms = 0, sw_start_ms = 0;

static bool     cd_running = false, cd_active = false;     // active = da bam bat dau (ke ca tam dung)
static uint32_t cd_remain_ms = 0, cd_end_ms = 0;
static int      cd_sel_h = 0, cd_sel_m = 10, cd_sel_s = 0;

static void alarms_save() {
    Preferences p; p.begin("alarms", false);
    p.putInt("n", s_alarm_n);
    p.putBytes("a", s_alarms, sizeof(s_alarms));
    p.end();
}
static void alarms_load() {
    Preferences p; p.begin("alarms", true);
    s_alarm_n = p.getInt("n", 0);
    if (s_alarm_n < 0 || s_alarm_n > MAX_ALARMS) s_alarm_n = 0;
    if (p.getBytesLength("a") == sizeof(s_alarms)) p.getBytes("a", s_alarms, sizeof(s_alarms));
    p.end();
}

// ================= Phat am thanh bao thuc (task rieng) =================
static File     r_file;
static uint32_t r_data_start = 0, r_data_size = 0, r_sr = 16000;
static uint8_t  r_ch = 2;
static volatile bool r_run = false, r_task_done = true;
static bool     r_active = false;
static uint32_t r_started = 0;
static int16_t  r_buf[1024];

static bool r_parse_wav(File& f) {
    uint8_t h[12];
    if (f.read(h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
    bool have = false; uint16_t fmt = 0, ch = 0, bits = 0; uint32_t sr = 0;
    while (f.available()) {
        uint8_t ck[8];
        if (f.read(ck, 8) != 8) return false;
        uint32_t sz = ck[4] | (ck[5] << 8) | (ck[6] << 16) | ((uint32_t)ck[7] << 24);
        if (!memcmp(ck, "fmt ", 4)) {
            uint8_t b[16];
            if (sz < 16 || f.read(b, 16) != 16) return false;
            fmt = b[0] | (b[1] << 8); ch = b[2] | (b[3] << 8);
            sr = b[4] | (b[5] << 8) | (b[6] << 16) | ((uint32_t)b[7] << 24);
            bits = b[14] | (b[15] << 8); have = true;
            uint32_t rest = sz - 16 + (sz & 1);
            if (rest) f.seek(f.position() + rest);
        } else if (!memcmp(ck, "data", 4)) {
            if (!have || !((fmt == 1 || fmt == 0xFFFE) && bits == 16 && (ch == 1 || ch == 2) && sr >= 8000 && sr <= 48000)) return false;
            r_data_start = f.position();
            uint32_t left = f.size() - r_data_start;
            r_data_size = (sz > left || sz == 0) ? left : sz;
            r_data_size -= r_data_size % (ch * 2);
            r_sr = sr; r_ch = (uint8_t)ch;
            return true;
        } else f.seek(f.position() + sz + (sz & 1));
    }
    return false;
}

static void ring_task(void*) {
    uint32_t phase = 0;
    while (r_run && millis() - r_started < 90000) {
        if (r_file) {
            r_file.seek(r_data_start);
            uint32_t pos = 0;
            while (r_run && pos < r_data_size) {
                uint32_t want = 512u * r_ch * 2;
                if (want > r_data_size - pos) want = r_data_size - pos;
                int n = r_file.read((uint8_t*)r_buf, want);
                if (n <= 0) break;
                pos += n;
                if (r_ch == 1) AudioMgr::outWriteMono16(r_buf, n / 2);
                else           AudioMgr::outWriteStereo16(r_buf, n / 4);
            }
            if (pos == 0) vTaskDelay(pdMS_TO_TICKS(200));
        } else {
            // bip bip bip ... nghi
            for (int burst = 0; burst < 3 && r_run; burst++) {
                for (int blk = 0; blk < 12 && r_run; blk++) {
                    for (int i = 0; i < 256; i++) { r_buf[i] = (int16_t)(9000.0f * sinf(2.0f * 3.14159f * 1000.0f * (phase++) / 16000.0f)); }
                    AudioMgr::outWriteMono16(r_buf, 256);
                }
                for (int i = 0; i < 256; i++) r_buf[i] = 0;
                for (int blk = 0; blk < 12 && r_run; blk++) AudioMgr::outWriteMono16(r_buf, 256);
            }
            for (int blk = 0; blk < 24 && r_run; blk++) AudioMgr::outWriteMono16(r_buf, 256);
        }
    }
    r_task_done = true;
    vTaskDelete(NULL);
}

static lv_obj_t* ring_overlay = nullptr;

static void ring_stop() {
    if (!r_active) return;
    r_run = false;
    uint32_t t0 = millis();
    while (!r_task_done && millis() - t0 < 1500) delay(5);
    if (r_file) r_file.close();
    AudioMgr::outClose();
    AudioMgr::ampOff();
    r_active = false;
    if (ring_overlay) { lv_obj_del(ring_overlay); ring_overlay = nullptr; }
}

static void ring_start(const char* title, const char* sub, const char* sound) {
    if (r_active) return;
    screen_sleep_wake();          // bao thuc keu -> bat lai man hinh
    // Nhuong I2S: neu dang o app dung am thanh thi ve man hinh chinh
    AppId cur = AppManager::instance().getCurrentAppId();
    if (cur == APP_MUSIC || cur == APP_VISUALIZER || cur == APP_RECORDER || cur == APP_VIDEO || cur == APP_RADIO)
        AppManager::instance().openApp(APP_HOME);
    AudioMgr::ampOff();
    AudioMgr::outClose();
    AudioMgr::micClose();

    r_sr = 16000; r_ch = 1;
    if (r_file) r_file.close();
    if (sound && sound[0] && sd_mount()) {
        r_file = SD_MMC.open(sound);
        if (!(r_file && r_parse_wav(r_file))) { if (r_file) r_file.close(); }
    }
    if (AudioMgr::outOpen(r_sr)) {
        r_started = millis(); r_run = true; r_task_done = false; r_active = true;
        xTaskCreatePinnedToCore(ring_task, "ring", 4096, NULL, 3, NULL, 0);
        AudioMgr::ampOn();
    }

    // Man hinh bao: phu len moi app
    ring_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(ring_overlay, screen_w(), screen_h());
    lv_obj_set_pos(ring_overlay, 0, 0);
    lv_obj_set_style_bg_color(ring_overlay, lv_color_hex(0x0B0F14), 0);
    lv_obj_set_style_bg_opa(ring_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ring_overlay, 0, 0);
    lv_obj_set_style_radius(ring_overlay, 0, 0);
    lv_obj_clear_flag(ring_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* l1 = lv_label_create(ring_overlay);
    lv_label_set_text(l1, title);
    lv_obj_set_style_text_font(l1, &BIG_FONT, 0);
    lv_obj_set_style_text_color(l1, lv_color_hex(C_TEXT), 0);
    lv_obj_align(l1, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t* l2 = lv_label_create(ring_overlay);
    lv_label_set_text(l2, sub);
    lv_obj_set_style_text_font(l2, &vi_font_16, 0);
    lv_obj_set_style_text_color(l2, lv_color_hex(C_DIM), 0);
    lv_obj_align(l2, LV_ALIGN_TOP_MID, 0, 110);
    lv_obj_t* b = lv_btn_create(ring_overlay);
    lv_obj_set_size(b, 200, 52);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -30);
    lv_obj_set_style_radius(b, 26, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_RED), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* bl = lv_label_create(b);
    lv_label_set_text(bl, LV_SYMBOL_CLOSE "  Tắt");
    lv_obj_set_style_text_font(bl, &vi_font_16, 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(b, [](lv_event_t*) { lv_async_call([](void*) { ring_stop(); }, NULL); }, LV_EVENT_CLICKED, NULL);
}

// ================= Kiem tra bao thuc / dem nguoc (chay moi app) =================
void timer_alarm_loop() {
    static uint32_t last = 0;
    uint32_t now = millis();
    if (now - last < 250) return;
    last = now;

    // dem nguoc
    if (cd_running && (int32_t)(now - cd_end_ms) >= 0) {
        cd_running = false; cd_active = false; cd_remain_ms = 0;
        ring_start("Hết giờ!", "Đếm ngược đã kết thúc", "");
    }
    // bao thuc
    time_t t = time(nullptr);
    if (t < 1700000000) return;
    struct tm tmv; localtime_r(&t, &tmv);
    int key = tmv.tm_yday * 1440 + tmv.tm_hour * 60 + tmv.tm_min;
    if (tmv.tm_sec > 5 || key == s_last_fired_min) return;
    for (int i = 0; i < s_alarm_n; i++) {
        AlarmItem& a = s_alarms[i];
        if (a.en && a.h == tmv.tm_hour && a.m == tmv.tm_min) {
            s_last_fired_min = key;
            if (!a.daily) { a.en = false; alarms_save(); }
            char sub[24]; snprintf(sub, sizeof(sub), "Báo thức %02d:%02d", a.h, a.m);
            char big[8];  snprintf(big, sizeof(big), "%02d:%02d", a.h, a.m);
            ring_start(big, sub, a.sound);
            break;
        }
    }
}

// ================= Giao dien =================
static lv_obj_t* screen_ = nullptr;
static lv_obj_t* pages_[4] = {nullptr};
static lv_obj_t* tabs_[4] = {nullptr};
static int       cur_page_ = 0;

// trang 0: dong ho
static lv_obj_t *clk_time_, *clk_date_, *clk_lunar_;
// trang 1: bam gio
static lv_obj_t *sw_lbl_, *sw_btn_play_, *sw_btn_reset_;
// trang 2: dem nguoc
static lv_obj_t *cd_roll_[3], *cd_lbl_, *cd_btn_play_, *cd_btn_cancel_, *cd_colon_[2];
// trang 3: bao thuc
static lv_obj_t *al_list_, *al_dlg_ = nullptr;
static int       al_edit_ = -1;
static lv_obj_t *dlg_roll_h_, *dlg_roll_m_, *dlg_daily_, *dlg_drop_;
static char      snd_list_[20][40];
static int       snd_n_ = 0;

static const char* WD[7] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư", "Thứ năm", "Thứ sáu", "Thứ bảy"};

// Chi doi chu khi noi dung thuc su khac -> bot ve lai man hinh, muot hon
static void set_text_if(lv_obj_t* o, const char* t) {
    if (o && strcmp(lv_label_get_text(o), t) != 0) lv_label_set_text(o, t);
}

static void make_digits(char* out, int n, int count) {   // "00\n01\n..."
    char* p = out;
    for (int i = 0; i < count; i++) p += sprintf(p, i ? "\n%02d" : "%02d", i);
    (void)n;
}


// Dinh dang con lan chon gio/phut. Phai dat font/khoang dong cho CA phan SELECTED (LVGL 8 khong ke thua tu phan chinh),
// roi moi dat so dong hien thi de chieu cao tu khop (khong bi cat / lech hang).
static void style_roller(lv_obj_t* r, int w) {
    for (int part = 0; part < 2; part++) {
        lv_style_selector_t sel = part ? LV_PART_SELECTED : 0;
        lv_obj_set_style_text_font(r, &vi_font_24, sel);
        lv_obj_set_style_text_line_space(r, 4, sel);
    }
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_set_style_text_color(r, lv_color_hex(0x6E7681), 0);
    lv_obj_set_style_text_color(r, lv_color_hex(C_TEXT), LV_PART_SELECTED);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x21262D), LV_PART_SELECTED);   // thanh sang o hang giua
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_PART_SELECTED);
    lv_obj_set_style_radius(r, 10, LV_PART_SELECTED);
    lv_obj_set_style_anim_time(r, 180, 0);
    lv_roller_set_visible_row_count(r, 3);
    lv_obj_set_width(r, w);
    lv_obj_clear_flag(r, LV_OBJ_FLAG_GESTURE_BUBBLE);          // keo doc khong doi trang
    // khong "nem" (momentum) / khong nay (elastic): vuot nhanh khong lam so nhay loan; giu che do NORMAL (khong vong lap) cho on dinh
    lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLL_MOMENTUM);
    lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLL_ELASTIC);
}

static void set_play_icon(lv_obj_t* btn, bool playing) {
    lv_obj_t* l = lv_obj_get_child(btn, 0);
    lv_label_set_text(l, playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

static lv_obj_t* make_round_btn(lv_obj_t* parent, int d, uint32_t bg, const char* sym, lv_event_cb_t cb, uint32_t fg = C_ACCENT) {
    lv_obj_t* b = lv_btn_create(parent);
    lv_obj_set_size(b, d, d);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, sym);
    lv_obj_set_style_text_font(l, &vi_font_16, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(fg), 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static lv_obj_t* make_text(lv_obj_t* p, const char* t, const lv_font_t* f, uint32_t col) {
    lv_obj_t* l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    return l;
}

static lv_obj_t* make_page(lv_obj_t* parent) {
    lv_obj_t* p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, screen_w(), screen_h() - 64);      // ngang 320x176, doc 240x256
    lv_obj_set_pos(p, 0, 64);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_GESTURE_BUBBLE);
    return p;
}

// ---------- Tab icon ----------
static lv_obj_t* part(lv_obj_t* tab, int role, int x, int y, int w, int h, int radius) {
    lv_obj_t* o = lv_obj_create(tab);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(o, (void*)(intptr_t)role);   // 1 = vien tron, 2 = net dac
    return o;
}
static const lv_point_t HG_PTS[5] = {{0, 0}, {13, 0}, {0, 18}, {13, 18}, {0, 0}};

static void tab_style(lv_obj_t* tab, bool active) {
    lv_obj_set_style_bg_color(tab, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_bg_opa(tab, active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    uint32_t col = active ? 0xFFFFFF : C_DIM;
    uint32_t n = lv_obj_get_child_cnt(tab);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t* c = lv_obj_get_child(tab, i);
        int role = (int)(intptr_t)lv_obj_get_user_data(c);
        if (role == 1) { lv_obj_set_style_border_color(c, lv_color_hex(col), 0); }
        else if (role == 2) { lv_obj_set_style_bg_color(c, lv_color_hex(col), 0); lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0); }
        else if (role == 3) { lv_obj_set_style_text_color(c, lv_color_hex(col), 0); }
        else if (role == 4) { lv_obj_set_style_line_color(c, lv_color_hex(col), 0); }
    }
}

static lv_obj_t* make_tab(lv_obj_t* parent, int type, int x, int y) {
    lv_obj_t* t = lv_obj_create(parent);
    lv_obj_remove_style_all(t);
    lv_obj_set_size(t, 36, 36);
    lv_obj_set_pos(t, x, y);
    lv_obj_set_style_radius(t, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(t, LV_OBJ_FLAG_GESTURE_BUBBLE);
    if (type == 0 || type == 1 || type == 3) {
        lv_obj_t* r = part(t, 1, 6, type == 1 ? 9 : 6, 24, 24, LV_RADIUS_CIRCLE);
        lv_obj_set_style_border_width(r, 2, 0);
        lv_obj_set_style_border_opa(r, LV_OPA_COVER, 0);
        int cy = (type == 1 ? 9 : 6) + 12;
        if (type == 3) {
            lv_obj_t* l = lv_label_create(t);
            lv_label_set_text(l, LV_SYMBOL_BELL);
            lv_obj_set_style_text_font(l, &vi_font_14, 0);
            lv_obj_set_user_data(l, (void*)(intptr_t)3);
            lv_obj_center(l);
        } else {
            part(t, 2, 17, cy - 8, 2, 9, 1);       // kim doc
            if (type == 0) part(t, 2, 17, cy - 1, 7, 2, 1);   // kim ngang
        }
        if (type == 1) part(t, 2, 14, 4, 8 + 0, 3, 1);        // nut tren dong ho bam gio
    } else {   // dem nguoc: clepsydra
        lv_obj_t* ln = lv_line_create(t);
        lv_line_set_points(ln, HG_PTS, 5);
        lv_obj_set_style_line_width(ln, 2, 0);
        lv_obj_set_style_line_rounded(ln, true, 0);
        lv_obj_set_pos(ln, 11, 9);
        lv_obj_set_user_data(ln, (void*)(intptr_t)4);
    }
    tab_style(t, false);
    return t;
}

static void show_page(int p) {
    if (p < 0) p = 3;
    if (p > 3) p = 0;
    cur_page_ = p;
    for (int i = 0; i < 4; i++) {
        if (pages_[i]) { if (i == p) lv_obj_clear_flag(pages_[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(pages_[i], LV_OBJ_FLAG_HIDDEN); }
        if (tabs_[i]) tab_style(tabs_[i], i == p);
    }
}

// ---------- Trang 0 ----------
static void update_clock_page() {
    if (!clk_time_) return;
    time_t t = time(nullptr);
    if (t < 1700000000) {
        lv_label_set_text(clk_time_, "--:--:--");
        lv_label_set_text(clk_date_, "Chưa có giờ (WiFi / GPS)");
        lv_label_set_text(clk_lunar_, "");
        return;
    }
    struct tm tm; localtime_r(&t, &tm);
    char b[40];
    snprintf(b, sizeof(b), "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    set_text_if(clk_time_, b);
    static int last_day = -1;
    int dk = tm.tm_yday + tm.tm_year * 400;
    if (dk != last_day) {
        last_day = dk;
        snprintf(b, sizeof(b), "Dương lịch: %02d/%02d/%04d", tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900);
        lv_label_set_text(clk_date_, b);
        int ld = 0, lm = 0, ly = 0;
        lunar_convert(tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900, &ld, &lm, &ly);
        snprintf(b, sizeof(b), "Âm lịch: %02d/%02d/%04d  (%s)", ld, lm, ly, WD[tm.tm_wday % 7]);
        lv_label_set_text(clk_lunar_, b);
    }
}

// ---------- Trang 1: bam gio ----------
static uint32_t sw_ms() { return sw_acc_ms + (sw_running ? (millis() - sw_start_ms) : 0); }
static void update_sw() {
    if (!sw_lbl_) return;
    uint32_t ms = sw_ms();
    char b[16];
    snprintf(b, sizeof(b), "%02u:%02u.%02u", (unsigned)(ms / 60000 % 100), (unsigned)(ms / 1000 % 60), (unsigned)(ms / 10 % 100));
    set_text_if(sw_lbl_, b);
}
static void on_sw_play(lv_event_t*) {
    if (sw_running) { sw_acc_ms += millis() - sw_start_ms; sw_running = false; }
    else { sw_start_ms = millis(); sw_running = true; }
    set_play_icon(sw_btn_play_, sw_running);
}
static void on_sw_reset(lv_event_t*) {
    sw_running = false; sw_acc_ms = 0;
    set_play_icon(sw_btn_play_, false);
    update_sw();
}

// ---------- Trang 2: dem nguoc ----------
static void cd_show_mode() {
    bool run = cd_active;
    for (int i = 0; i < 3; i++) { if (run) lv_obj_add_flag(cd_roll_[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(cd_roll_[i], LV_OBJ_FLAG_HIDDEN); }
    for (int i = 0; i < 2; i++) { if (run) lv_obj_add_flag(cd_colon_[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(cd_colon_[i], LV_OBJ_FLAG_HIDDEN); }
    if (run) lv_obj_clear_flag(cd_lbl_, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(cd_lbl_, LV_OBJ_FLAG_HIDDEN);
    if (run) lv_obj_clear_flag(cd_btn_cancel_, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(cd_btn_cancel_, LV_OBJ_FLAG_HIDDEN);
    set_play_icon(cd_btn_play_, cd_running);
}
static uint32_t cd_ms() {
    if (!cd_active) return 0;
    if (!cd_running) return cd_remain_ms;
    int32_t d = (int32_t)(cd_end_ms - millis());
    return d > 0 ? (uint32_t)d : 0;
}
static void update_cd() {
    if (!cd_lbl_) return;
    if (cd_active) {
        uint32_t s = (cd_ms() + 999) / 1000;
        char b[16];
        snprintf(b, sizeof(b), "%02u:%02u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60));
        set_text_if(cd_lbl_, b);
    } else if (cd_lbl_ && !lv_obj_has_flag(cd_lbl_, LV_OBJ_FLAG_HIDDEN)) cd_show_mode();   // het gio -> ve che do chon
}
static void on_cd_play(lv_event_t*) {
    if (!cd_active) {
        uint32_t s = lv_roller_get_selected(cd_roll_[0]) * 3600u + lv_roller_get_selected(cd_roll_[1]) * 60u + lv_roller_get_selected(cd_roll_[2]);
        if (s == 0) return;
        cd_sel_h = lv_roller_get_selected(cd_roll_[0]); cd_sel_m = lv_roller_get_selected(cd_roll_[1]); cd_sel_s = lv_roller_get_selected(cd_roll_[2]);
        cd_remain_ms = s * 1000u; cd_end_ms = millis() + cd_remain_ms;
        cd_active = true; cd_running = true;
    } else if (cd_running) {
        cd_remain_ms = cd_ms(); cd_running = false;
    } else {
        cd_end_ms = millis() + cd_remain_ms; cd_running = true;
    }
    cd_show_mode(); update_cd();
}
static void on_cd_cancel(lv_event_t*) { cd_active = false; cd_running = false; cd_show_mode(); }

// ---------- Trang 3: bao thuc ----------
static void al_rebuild();
static void sounds_scan() {
    snd_n_ = 0;
    if (!sd_mount()) return;
    File r = SD_MMC.open("/");
    if (!r) return;
    File f = r.openNextFile();
    while (f && snd_n_ < 20) {
        if (!f.isDirectory()) {
            String n = f.name(); String low = n; low.toLowerCase();
            if (low.endsWith(".wav")) {
                const char* nm = f.name(); const char* base = strrchr(nm, '/'); base = base ? base + 1 : nm;
                snprintf(snd_list_[snd_n_++], sizeof(snd_list_[0]), "/%s", base);
            }
        }
        f = r.openNextFile();
    }
    r.close();
}

static void dlg_close() { if (al_dlg_) { lv_obj_del(al_dlg_); al_dlg_ = nullptr; } }
static void on_dlg_save(lv_event_t*) {
    AlarmItem a; memset(&a, 0, sizeof(a));
    a.h = lv_roller_get_selected(dlg_roll_h_); a.m = lv_roller_get_selected(dlg_roll_m_);
    a.daily = lv_obj_has_state(dlg_daily_, LV_STATE_CHECKED);
    a.en = true;
    uint16_t sel = lv_dropdown_get_selected(dlg_drop_);
    if (sel > 0 && sel - 1 < snd_n_) strncpy(a.sound, snd_list_[sel - 1], sizeof(a.sound) - 1);
    if (al_edit_ >= 0 && al_edit_ < s_alarm_n) s_alarms[al_edit_] = a;
    else if (s_alarm_n < MAX_ALARMS) s_alarms[s_alarm_n++] = a;
    alarms_save();
    lv_async_call([](void*) { dlg_close(); al_rebuild(); }, NULL);
}
static void on_dlg_del(lv_event_t*) {
    if (al_edit_ >= 0 && al_edit_ < s_alarm_n) {
        for (int i = al_edit_; i < s_alarm_n - 1; i++) s_alarms[i] = s_alarms[i + 1];
        s_alarm_n--; alarms_save();
    }
    lv_async_call([](void*) { dlg_close(); al_rebuild(); }, NULL);
}
static void on_dlg_cancel(lv_event_t*) { lv_async_call([](void*) { dlg_close(); }, NULL); }

static void open_dialog(int idx) {
    if (al_dlg_) return;
    al_edit_ = idx;
    sounds_scan();
    AlarmItem a; memset(&a, 0, sizeof(a)); a.h = 7; a.m = 0; a.daily = true;
    if (idx >= 0 && idx < s_alarm_n) a = s_alarms[idx];

    al_dlg_ = lv_obj_create(lv_scr_act());
    const bool P = screen_h() > screen_w();
    lv_obj_set_size(al_dlg_, screen_w(), screen_h() - 26);
    lv_obj_set_pos(al_dlg_, 0, 26);
    lv_obj_set_style_bg_color(al_dlg_, lv_color_hex(C_CARD), 0);
    lv_obj_set_style_bg_opa(al_dlg_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(al_dlg_, 0, 0);
    lv_obj_set_style_radius(al_dlg_, 0, 0);
    lv_obj_set_style_pad_all(al_dlg_, 0, 0);
    lv_obj_clear_flag(al_dlg_, LV_OBJ_FLAG_SCROLLABLE);

    static char hopt[24 * 3 + 4], mopt[60 * 3 + 4];
    make_digits(hopt, 0, 24); make_digits(mopt, 0, 60);
    dlg_roll_h_ = lv_roller_create(al_dlg_);
    lv_roller_set_options(dlg_roll_h_, hopt, LV_ROLLER_MODE_NORMAL);
    dlg_roll_m_ = lv_roller_create(al_dlg_);
    lv_roller_set_options(dlg_roll_m_, mopt, LV_ROLLER_MODE_NORMAL);
    lv_obj_t* rs[2] = {dlg_roll_h_, dlg_roll_m_};
    for (int i = 0; i < 2; i++) {
        style_roller(rs[i], 80);
        lv_obj_set_pos(rs[i], i ? (P ? 132 : 170) : (P ? 28 : 66), 4);
    }
    lv_roller_set_selected(dlg_roll_h_, a.h, LV_ANIM_OFF);
    lv_roller_set_selected(dlg_roll_m_, a.m, LV_ANIM_OFF);
    lv_obj_t* colon = make_text(al_dlg_, ":", &vi_font_24, C_TEXT);
    lv_obj_set_pos(colon, P ? 116 : 154, 34);

    // Lap lai
    lv_obj_t* dl = make_text(al_dlg_, "Mỗi ngày", &vi_font_14, C_TEXT);
    lv_obj_set_pos(dl, 16, 100);
    dlg_daily_ = lv_switch_create(al_dlg_);
    lv_obj_set_size(dlg_daily_, 44, 22);
    lv_obj_set_pos(dlg_daily_, 96, 97);
    if (a.daily) lv_obj_add_state(dlg_daily_, LV_STATE_CHECKED);

    // Am bao thuc
    lv_obj_t* sl = make_text(al_dlg_, "Âm báo:", &vi_font_14, C_TEXT);
    lv_obj_set_pos(sl, 16, 134);
    static char sopt[20 * 42 + 24];
    strcpy(sopt, "Mặc định (bíp)");
    int sel = 0;
    for (int i = 0; i < snd_n_; i++) {
        strcat(sopt, "\n"); strcat(sopt, snd_list_[i] + 1);
        if (a.sound[0] && strcmp(a.sound, snd_list_[i]) == 0) sel = i + 1;
    }
    dlg_drop_ = lv_dropdown_create(al_dlg_);
    lv_dropdown_set_options_static(dlg_drop_, sopt);
    lv_dropdown_set_selected(dlg_drop_, sel);
    lv_obj_set_size(dlg_drop_, P ? 140 : 220, 30);
    lv_obj_set_pos(dlg_drop_, 84, 128);
    lv_obj_set_style_text_font(dlg_drop_, &vi_font_12, 0);
    lv_obj_set_style_bg_color(dlg_drop_, lv_color_hex(0x21262D), 0);
    lv_obj_set_style_text_color(dlg_drop_, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_border_color(dlg_drop_, lv_color_hex(0x30363D), 0);
    lv_obj_t* dl_list = lv_dropdown_get_list(dlg_drop_);
    if (dl_list) {
        lv_obj_set_style_bg_color(dl_list, lv_color_hex(0x21262D), 0);
        lv_obj_set_style_text_color(dl_list, lv_color_hex(C_TEXT), 0);
        lv_obj_set_style_text_font(dl_list, &vi_font_12, 0);
        lv_obj_set_style_border_color(dl_list, lv_color_hex(0x30363D), 0);
        lv_obj_set_style_bg_color(dl_list, lv_color_hex(C_ACCENT), LV_PART_SELECTED | LV_STATE_CHECKED);
    }

    // Nut
    lv_obj_t* bc = make_round_btn(al_dlg_, 34, 0x30363D, LV_SYMBOL_CLOSE, on_dlg_cancel, C_TEXT);
    const int BY = P ? 236 : 172;                       // man doc: nut nam sat day hop thoai
    lv_obj_set_pos(bc, 16, BY);
    lv_obj_t* bs = lv_btn_create(al_dlg_);
    lv_obj_set_size(bs, P ? 120 : 150, 34);
    lv_obj_set_pos(bs, P ? 104 : 154, BY);
    lv_obj_set_style_radius(bs, 17, 0);
    lv_obj_set_style_bg_color(bs, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_shadow_width(bs, 0, 0);
    lv_obj_t* bsl = make_text(bs, LV_SYMBOL_OK "  Xong", &vi_font_14, 0xFFFFFF);
    lv_obj_center(bsl);
    lv_obj_add_event_cb(bs, on_dlg_save, LV_EVENT_CLICKED, NULL);
    if (idx >= 0) {
        lv_obj_t* bd = make_round_btn(al_dlg_, 34, 0x30363D, LV_SYMBOL_TRASH, on_dlg_del, C_RED);
        lv_obj_set_pos(bd, 60, BY);
    }
}

static void on_al_toggle(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i >= 0 && i < s_alarm_n) { s_alarms[i].en = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); alarms_save(); }
}
static void on_al_row(lv_event_t* e) { open_dialog((int)(intptr_t)lv_event_get_user_data(e)); }
static void on_al_add(lv_event_t*) { if (s_alarm_n < MAX_ALARMS) open_dialog(-1); }

static void al_rebuild() {
    if (!al_list_) return;
    lv_obj_clean(al_list_);
    for (int i = 0; i < s_alarm_n; i++) {
        AlarmItem& a = s_alarms[i];
        lv_obj_t* row = lv_obj_create(al_list_);
        lv_obj_set_size(row, screen_w() < screen_h() ? 224 : 300, 44);
        lv_obj_set_style_bg_color(row, lv_color_hex(C_CARD), 0);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_radius(row, 14, 0);
        lv_obj_set_style_pad_all(row, 0, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(row, LV_OBJ_FLAG_GESTURE_BUBBLE);
        char b[40]; snprintf(b, sizeof(b), "%02d:%02d", a.h, a.m);
        lv_obj_t* t = make_text(row, b, &vi_font_24, a.en ? C_TEXT : 0x6E7681);
        lv_obj_set_pos(t, 14, 3);
        snprintf(b, sizeof(b), "%s%s%s", a.daily ? "Mỗi ngày" : "Một lần", a.sound[0] ? "  " LV_SYMBOL_AUDIO : "", "");
        lv_obj_t* s = make_text(row, b, &vi_font_12, a.en ? C_DIM : 0x484F58);
        lv_obj_set_pos(s, screen_w() < screen_h() ? 84 : 100, 18);
        lv_obj_t* sw = lv_switch_create(row);
        lv_obj_set_size(sw, 46, 24);
        lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -12, 0);
        if (a.en) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(sw, on_al_toggle, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)i);
        lv_obj_add_event_cb(row, on_al_row, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    if (s_alarm_n == 0) {
        lv_obj_t* e = make_text(al_list_, "Chưa có báo thức.\nNhấn + để thêm.", &vi_font_14, C_DIM);
        lv_obj_set_style_text_align(e, LV_TEXT_ALIGN_CENTER, 0);
    }
}

// ---------- Dieu huong ----------
static void on_tab(lv_event_t* e) { show_page((int)(intptr_t)lv_event_get_user_data(e)); }
static void on_screen(lv_event_t* e) {
    if (lv_event_get_code(e) != LV_EVENT_GESTURE || al_dlg_) return;
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_get_act());
    if (d == LV_DIR_LEFT) show_page(cur_page_ + 1);
    else if (d == LV_DIR_RIGHT) show_page(cur_page_ - 1);
}

// ================= Vong doi app =================
void TimerApp::onCreate() { alarms_load(); }
void TimerApp::onDestroy() {}

void TimerApp::onEnter() {
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(C_BG), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(C_TEXT), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(screen_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(screen_, on_screen, LV_EVENT_GESTURE, NULL);
    lv_scr_load(screen_);

    // Back
    lv_obj_t* back = lv_btn_create(screen_);
    lv_obj_set_size(back, 62, 28);
    lv_obj_set_pos(back, 6, 30);
    lv_obj_set_style_radius(back, 14, 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(C_CARD), 0);
    lv_obj_set_style_border_width(back, 1, 0);
    lv_obj_set_style_border_color(back, lv_color_hex(0x30363D), 0);
    lv_obj_set_style_shadow_width(back, 0, 0);
    lv_obj_t* bl = make_text(back, LV_SYMBOL_LEFT " Back", &vi_font_12, C_TEXT);
    lv_obj_center(bl);
    lv_obj_add_event_cb(back, [](lv_event_t*) { lv_async_call([](void*) { closeApp(); }, NULL); }, LV_EVENT_CLICKED, NULL);

    // Tab icon: dong ho / bam gio / dem nguoc / bao thuc
    for (int i = 0; i < 4; i++) {
        tabs_[i] = make_tab(screen_, i, screen_w() < screen_h() ? 80 + i * 39 : 92 + i * 56, 26);
        lv_obj_add_event_cb(tabs_[i], on_tab, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    for (int i = 0; i < 4; i++) pages_[i] = make_page(screen_);

    // ---- Trang 0: Dong ho ----
    clk_time_ = make_text(pages_[0], "--:--:--", &BIG_FONT, C_TEXT);
    lv_obj_align(clk_time_, LV_ALIGN_TOP_MID, 0, 14);
    clk_date_ = make_text(pages_[0], "", &vi_font_16, C_DIM);
    lv_obj_align(clk_date_, LV_ALIGN_TOP_MID, 0, 92);
    clk_lunar_ = make_text(pages_[0], "", &vi_font_16, C_ACCENT);
    lv_obj_align(clk_lunar_, LV_ALIGN_TOP_MID, 0, 122);
    if (screen_w() < screen_h()) {      // man doc 240: dong dai tu xuong dong, can giua
        lv_obj_set_width(clk_date_, 232);  lv_obj_set_style_text_align(clk_date_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(clk_lunar_, 232); lv_obj_set_style_text_align(clk_lunar_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(clk_date_, LV_ALIGN_TOP_MID, 0, 80);
        lv_obj_align(clk_lunar_, LV_ALIGN_TOP_MID, 0, 128);
    }
    update_clock_page();

    // ---- Trang 1: Bam gio ----
    sw_lbl_ = make_text(pages_[1], "00:00.00", &BIG_FONT, C_TEXT);
    lv_obj_align(sw_lbl_, LV_ALIGN_TOP_MID, 0, 18);
    sw_btn_reset_ = make_round_btn(pages_[1], 44, C_CARD, LV_SYMBOL_STOP, on_sw_reset, C_DIM);
    lv_obj_align(sw_btn_reset_, LV_ALIGN_BOTTOM_MID, -70, -8);
    sw_btn_play_ = make_round_btn(pages_[1], 60, 0xFFFFFF, sw_running ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY, on_sw_play, C_ACCENT);
    lv_obj_align(sw_btn_play_, LV_ALIGN_BOTTOM_MID, 0, -2);
    update_sw();

    // ---- Trang 2: Dem nguoc ----
    static char hopt[24 * 3 + 4], mopt[60 * 3 + 4];
    make_digits(hopt, 0, 24); make_digits(mopt, 0, 60);
    for (int i = 0; i < 3; i++) {
        cd_roll_[i] = lv_roller_create(pages_[2]);
        lv_roller_set_options(cd_roll_[i], i == 0 ? hopt : mopt, LV_ROLLER_MODE_NORMAL);
        style_roller(cd_roll_[i], 76);
        lv_obj_set_pos(cd_roll_[i], (screen_w() < screen_h() ? 8 : 26) + i * (screen_w() < screen_h() ? 78 : 90), 4);
    }
    lv_roller_set_selected(cd_roll_[0], cd_sel_h, LV_ANIM_OFF);
    lv_roller_set_selected(cd_roll_[1], cd_sel_m, LV_ANIM_OFF);
    lv_roller_set_selected(cd_roll_[2], cd_sel_s, LV_ANIM_OFF);
    for (int i = 0; i < 2; i++) {
        cd_colon_[i] = make_text(pages_[2], ":", &vi_font_24, C_DIM);
        lv_obj_set_pos(cd_colon_[i], screen_w() < screen_h() ? 86 + i * 78 : 106 + i * 90, 34);
    }
    cd_lbl_ = make_text(pages_[2], "00:00:00", &BIG_FONT, C_TEXT);
    lv_obj_align(cd_lbl_, LV_ALIGN_TOP_MID, 0, 18);
    cd_btn_cancel_ = make_round_btn(pages_[2], 44, C_CARD, LV_SYMBOL_STOP, on_cd_cancel, C_DIM);
    lv_obj_align(cd_btn_cancel_, LV_ALIGN_BOTTOM_MID, -70, -8);
    cd_btn_play_ = make_round_btn(pages_[2], 60, 0xFFFFFF, LV_SYMBOL_PLAY, on_cd_play, C_ACCENT);
    lv_obj_align(cd_btn_play_, LV_ALIGN_BOTTOM_MID, 0, -2);
    cd_show_mode(); update_cd();

    // ---- Trang 3: Bao thuc ----
    al_list_ = lv_obj_create(pages_[3]);
    lv_obj_set_size(al_list_, screen_w() - 4, screen_h() - 64 - 56);   // chua cho cho nut +
    lv_obj_set_pos(al_list_, 2, 0);
    lv_obj_set_style_bg_opa(al_list_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(al_list_, 0, 0);
    lv_obj_set_style_pad_all(al_list_, 2, 0);
    lv_obj_set_style_pad_row(al_list_, 6, 0);
    lv_obj_set_flex_flow(al_list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(al_list_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(al_list_, LV_DIR_VER);
    lv_obj_add_flag(al_list_, LV_OBJ_FLAG_GESTURE_BUBBLE);
    al_rebuild();
    lv_obj_t* add = make_round_btn(pages_[3], 44, 0xFFFFFF, LV_SYMBOL_PLUS, on_al_add, C_ACCENT);
    lv_obj_align(add, LV_ALIGN_BOTTOM_MID, 0, -2);

    cur_page_ = 0;
    show_page(0);
}

void TimerApp::onExit() {
    dlg_close();
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    for (int i = 0; i < 4; i++) { pages_[i] = nullptr; tabs_[i] = nullptr; }
    clk_time_ = clk_date_ = clk_lunar_ = sw_lbl_ = sw_btn_play_ = sw_btn_reset_ = nullptr;
    cd_lbl_ = cd_btn_play_ = cd_btn_cancel_ = nullptr;
    for (int i = 0; i < 3; i++) cd_roll_[i] = nullptr;
    cd_colon_[0] = cd_colon_[1] = nullptr;
    al_list_ = nullptr;
}

void TimerApp::onUpdate() {
    if (!screen_) return;
    static uint32_t last = 0;
    uint32_t now = millis();
    uint32_t gap = (cur_page_ == 1) ? 40 : (cur_page_ == 0 ? 100 : 200);     // bam gio can muot hon (so 1/100 giay)
    if (now - last < gap) return;
    last = now;
    if (cur_page_ == 0) update_clock_page();
    else if (cur_page_ == 1) update_sw();
    else if (cur_page_ == 2) update_cd();
}
