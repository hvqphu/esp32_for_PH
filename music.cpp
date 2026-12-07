#include "task_util.h"
#include <esp_heap_caps.h>
#include "music.h"
#include "sd_card.h"
#include "pins.h"
#include "audio_manager.h"
#include "codec.h"
#include "pcmfile.h"
#include "display.h"
#include <freertos/semphr.h>
#include <Arduino.h>
#include <math.h>
#include "vi_font.h"

MusicApp musicApp;

// ---- Cot LED nhay theo nhac (pho tan cua am thanh dang phat, khong dung mic) ----
#define LED_COLS 16
#define LED_SEGS 7
static lv_obj_t*   s_leds = nullptr;
static lv_timer_t* s_led_timer = nullptr;
static uint8_t     s_lvl[LED_COLS];

static void leds_draw(lv_event_t* e) {
    lv_obj_t* o = lv_event_get_target(e);
    lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
    lv_area_t a; lv_obj_get_coords(o, &a);
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.radius = 1; d.bg_opa = LV_OPA_COVER; d.border_width = 0;
    const int cw = 8, gap = 1, sh = 4, sg = 1;
    for (int c = 0; c < LED_COLS; c++) {
        int on = (s_lvl[c] * LED_SEGS + 127) / 255;
        for (int s = 0; s < LED_SEGS; s++) {
            uint32_t col = s >= on ? 0x1E2733 : (s < 4 ? 0x2EE66B : (s < 6 ? 0xF2C94C : 0xF2504B));
            d.bg_color = lv_color_hex(col);
            lv_area_t r;
            r.x1 = a.x1 + c * (cw + gap); r.x2 = r.x1 + cw - 1;
            r.y2 = a.y2 - s * (sh + sg);  r.y1 = r.y2 - sh + 1;
            lv_draw_rect(ctx, &d, &r);
        }
    }
}
static void leds_timer(lv_timer_t*) {
    if (!s_leds) return;
    uint8_t raw[LED_COLS];
    bool act = musicApp.ledActive();
    if (act) AudioMgr::spectrum(raw);
    for (int i = 0; i < LED_COLS; i++) {
        int t = act ? raw[i] : 0;
        if (t > s_lvl[i]) s_lvl[i] = (uint8_t)((s_lvl[i] * 1 + t * 3) / 4);      // len nhanh
        else              s_lvl[i] = (uint8_t)(s_lvl[i] * 3 / 4);                // xuong cham
    }
    lv_obj_invalidate(s_leds);
}


// ====== Phat WAV / MP3 qua PcmFile (MP3 luon ra mono) ======
static volatile bool s_run = false, s_done = false, s_paused = false, s_task_done = true;

static void wav_task(void*) {
    while (s_run) {
        if (s_paused) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
        if (!PcmFile::pump()) { s_done = true; break; }
    }
    s_task_done = true;
    vTaskDelete(NULL);
}

void MusicApp::stop_engine() {
    s_run = false;
    uint32_t t0 = millis();
    while (!s_task_done && millis() - t0 < 1500) delay(5);
    PcmFile::close();
    AudioMgr::outClose();
}


// ---------- Anh bia tu tao (file nhac thuong khong co anh bia) ----------
static uint32_t name_hash(const char* s) { uint32_t h = 2166136261u; while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; } return h; }
static const char* base_name(const char* p) { const char* b = strrchr(p, '/'); return b ? b + 1 : p; }
static void title_from(const char* path, char* out, size_t n) {   // "Kieu_Hoa_Remix.wav" -> "Kieu Hoa Remix"
    snprintf(out, n, "%s", base_name(path));
    char* dot = strrchr(out, '.'); if (dot) *dot = 0;
    for (char* c = out; *c; c++) if (*c == '_') *c = ' ';
}
static lv_color_t cover_c1(const char* path) { return lv_color_hsv_to_rgb(name_hash(base_name(path)) % 360, 65, 90); }
static lv_color_t cover_c2(const char* path) { return lv_color_hsv_to_rgb((name_hash(base_name(path)) % 360 + 40) % 360, 80, 60); }
static void cover_style(lv_obj_t* cv, lv_obj_t* letter, const char* path) {
    lv_obj_set_style_bg_color(cv, cover_c1(path), 0);
    lv_obj_set_style_bg_grad_color(cv, cover_c2(path), 0);
    lv_obj_set_style_bg_grad_dir(cv, LV_GRAD_DIR_VER, 0);
    char t[96]; title_from(path, t, sizeof(t));
    char l[2] = { (char)toupper((unsigned char)(t[0] ? t[0] : '?')), 0 };
    lv_label_set_text(letter, l);
}
static lv_obj_t* make_cover(lv_obj_t* parent, int size, const lv_font_t* f, lv_obj_t** letter_out) {
    lv_obj_t* cv = lv_obj_create(parent);
    lv_obj_set_size(cv, size, size);
    lv_obj_set_style_radius(cv, size / 5, 0);
    lv_obj_set_style_border_width(cv, 0, 0);
    lv_obj_set_style_pad_all(cv, 0, 0);
    lv_obj_set_style_bg_opa(cv, LV_OPA_COVER, 0);
    lv_obj_clear_flag(cv, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* l = lv_label_create(cv);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
    lv_label_set_text(l, LV_SYMBOL_AUDIO);
    lv_obj_center(l);
    if (letter_out) *letter_out = l;
    return cv;
}
static lv_obj_t* glass_btn(lv_obj_t* parent, int w, int h, int x, int y, const char* sym, const lv_font_t* f) {
    lv_obj_t* b = lv_btn_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_style_radius(b, h / 2, 0);
    lv_obj_set_style_bg_color(b, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, sym);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_center(l);
    return b;
}

void MusicApp::onCreate() {}
void MusicApp::onDestroy() {}

void MusicApp::onEnter() {
    playing_ = false;
    current_idx_ = -1;
    file_count_ = 0;

    AudioMgr::ampOff();
    // Giai phong I2S neu app khac (Video/Ghi am) con giu kenh -> tranh Audio() khong tao duoc kenh
    AudioMgr::outClose();
    AudioMgr::micClose();
    Serial.printf("[Music] enter heap=%u internal=%u largest=%u psram=%u\n", (unsigned)ESP.getFreeHeap(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)ESP.getFreePsram());
    s_run = false; s_task_done = true; s_paused = false; s_done = false;

    scan_files();

    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x1C2230), 0);
    lv_obj_set_style_bg_grad_color(screen_, lv_color_hex(0x07090D), 0);
    lv_obj_set_style_bg_grad_dir(screen_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xF0F6FC), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);
    muted_ = false; paused_ = false; seeking_ = false;

    const bool P = screen_h() > screen_w();          // man hinh doc 240x320
    // ---- Hang tren: Back | anh bia + Now Playing | Mute ----
    lv_obj_t* back = glass_btn(screen_, 64, 26, 6, 30, LV_SYMBOL_LEFT " Back", &vi_font_12);
    lv_obj_add_event_cb(back, [](lv_event_t*) { lv_async_call([](void*) { closeApp(); }, NULL); }, LV_EVENT_CLICKED, NULL);

    now_cover_ = make_cover(screen_, 38, &vi_font_16, &now_letter_);
    if (P) lv_obj_set_pos(now_cover_, 10, 62); else lv_obj_set_pos(now_cover_, 84, 28);
    // cot LED thay cho dong "Đang phát" + ten bai (ten bai van nam trong danh sach, nhan o duoi bi an)
    s_leds = lv_obj_create(screen_);
    lv_obj_set_size(s_leds, LED_COLS * 9, 34);
    if (P) lv_obj_set_pos(s_leds, 62, 62); else lv_obj_set_pos(s_leds, 130, 29);
    lv_obj_set_style_bg_opa(s_leds, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_leds, 0, 0);
    lv_obj_set_style_pad_all(s_leds, 0, 0);
    lv_obj_clear_flag(s_leds, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_leds, leds_draw, LV_EVENT_DRAW_MAIN, NULL);
    memset(s_lvl, 0, sizeof(s_lvl));
    s_led_timer = lv_timer_create(leds_timer, 60, NULL);
    now_title_ = lv_label_create(screen_);
    lv_obj_add_flag(now_title_, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(now_title_, "Chọn bài để phát");
    lv_obj_set_style_text_font(now_title_, &vi_font_12, 0);
    lv_obj_set_style_text_color(now_title_, lv_color_hex(0xC9D1D9), 0);
    lv_label_set_long_mode(now_title_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_size(now_title_, 150, 16);
    lv_obj_set_pos(now_title_, P ? 62 : 128, P ? 100 : 48);

    btn_mute_ = glass_btn(screen_, 30, 26, P ? 204 : 286, 30, LV_SYMBOL_VOLUME_MAX, &vi_font_12);
    lv_obj_add_event_cb(btn_mute_, on_mute, LV_EVENT_CLICKED, this);

    // ---- Danh sach (kinh mo): anh bia tu tao + ten + ten file ----
    list_ = lv_obj_create(screen_);
    lv_obj_set_size(list_, P ? 232 : 312, P ? 148 : 112);
    lv_obj_set_pos(list_, 4, P ? 102 : 70);
    lv_obj_set_style_bg_opa(list_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list_, 0, 0);
    lv_obj_set_style_pad_all(list_, 0, 0);
    lv_obj_set_style_pad_row(list_, 2, 0);
    lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list_, LV_DIR_VER);
    for (int i = 0; i < 20; i++) { rows_[i] = nullptr; row_title_[i] = row_sub_[i] = nullptr; }
    for (int i = 0; i < file_count_; i++) {
        lv_obj_t* r = lv_btn_create(list_);
        rows_[i] = r;
        lv_obj_set_size(r, P ? 226 : 306, 40);
        lv_obj_set_style_radius(r, 14, 0);
        lv_obj_set_style_bg_color(r, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
        lv_obj_set_style_shadow_width(r, 0, 0);
        lv_obj_set_style_border_width(r, 1, 0);
        lv_obj_set_style_border_color(r, lv_color_white(), 0);
        lv_obj_set_style_border_opa(r, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_all(r, 0, 0);
        lv_obj_t* lt;
        lv_obj_t* cv = make_cover(r, 30, &vi_font_14, &lt);
        cover_style(cv, lt, file_names_[i]);
        lv_obj_set_pos(cv, 8, 5);
        char t[96]; title_from(file_names_[i], t, sizeof(t));
        lv_obj_t* tl = lv_label_create(r);
        lv_label_set_text(tl, t);
        lv_obj_set_style_text_font(tl, &vi_font_14, 0);
        lv_obj_set_style_text_color(tl, lv_color_white(), 0);
        lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
        lv_obj_set_size(tl, P ? 170 : 250, 18);          // chieu cao co dinh -> 1 dong, thua thi "..."
        lv_obj_set_style_anim_speed(tl, 30, 0);
        lv_obj_set_pos(tl, 48, 3);
        row_title_[i] = tl;
        lv_obj_t* sl = lv_label_create(r);
        lv_label_set_text(sl, base_name(file_names_[i]));
        lv_obj_set_style_text_font(sl, &vi_font_12, 0);
        lv_obj_set_style_text_color(sl, lv_color_hex(0x9AA4B2), 0);
        lv_label_set_long_mode(sl, LV_LABEL_LONG_DOT);
        lv_obj_set_size(sl, P ? 170 : 250, 14);
        lv_obj_set_style_anim_speed(sl, 30, 0);
        lv_obj_set_pos(sl, 48, 22);
        row_sub_[i] = sl;
        lv_obj_set_user_data(r, (void*)(intptr_t)i);
        lv_obj_add_event_cb(r, on_file_click, LV_EVENT_CLICKED, this);
    }
    if (file_count_ == 0) {
        lv_obj_t* empty = lv_label_create(list_);
        lv_label_set_text(empty, "Chưa có file .wav / .mp3\nTải lên qua trang web");
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(empty, lv_color_hex(0x9AA4B2), 0);
    }

    // ---- Tien do: 00:04 ----o------- 02:33 ----
    time_cur_ = lv_label_create(screen_);
    lv_label_set_text(time_cur_, "--:--");
    lv_obj_set_style_text_font(time_cur_, &vi_font_12, 0);
    lv_obj_set_pos(time_cur_, P ? 6 : 8, P ? 258 : 186);
    slider_ = lv_slider_create(screen_);
    lv_obj_set_size(slider_, P ? 136 : 220, 4);
    lv_obj_set_pos(slider_, 50, P ? 263 : 191);
    lv_slider_set_range(slider_, 0, 100);
    lv_slider_set_value(slider_, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(slider_, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider_, LV_OPA_30, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider_, lv_color_hex(0xFF6B81), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider_, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider_, 3, LV_PART_KNOB);
    lv_obj_add_event_cb(slider_, on_slider, LV_EVENT_ALL, this);
    time_dur_ = lv_label_create(screen_);
    lv_label_set_text(time_dur_, "--:--");
    lv_obj_set_style_text_font(time_dur_, &vi_font_12, 0);
    lv_obj_set_width(time_dur_, 44);
    lv_obj_set_style_text_align(time_dur_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(time_dur_, P ? 190 : 272, P ? 258 : 186);

    // ---- Dieu khien: lap lai | lui | phat | toi | ngau nhien ----
    btn_rep_ = glass_btn(screen_, P ? 44 : 60, 30, 4, P ? 286 : 206, LV_SYMBOL_LOOP, &vi_font_14);
    lv_obj_set_style_bg_opa(btn_rep_, LV_OPA_TRANSP, 0);
    lv_obj_set_ext_click_area(btn_rep_, 8);
    lv_obj_add_event_cb(btn_rep_, on_repeat, LV_EVENT_CLICKED, this);
    lv_obj_t* bp = glass_btn(screen_, P ? 44 : 56, 30, P ? 52 : 74, P ? 286 : 206, LV_SYMBOL_PREV, &vi_font_16);
    lv_obj_set_style_bg_opa(bp, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(bp, on_prev, LV_EVENT_CLICKED, this);
    btn_play_ = lv_btn_create(screen_);
    lv_obj_set_size(btn_play_, 40, 40);
    lv_obj_set_pos(btn_play_, P ? 100 : 140, P ? 281 : 202);
    lv_obj_set_style_radius(btn_play_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(btn_play_, lv_color_white(), 0);
    lv_obj_set_style_shadow_width(btn_play_, 0, 0);
    lv_obj_t* pl = lv_label_create(btn_play_);
    lv_label_set_text(pl, LV_SYMBOL_PLAY);
    lv_obj_set_style_text_font(pl, &vi_font_16, 0);
    lv_obj_set_style_text_color(pl, lv_color_hex(0x0D1117), 0);
    lv_obj_center(pl);
    lv_obj_add_event_cb(btn_play_, on_play, LV_EVENT_CLICKED, this);
    lv_obj_t* bn = glass_btn(screen_, P ? 44 : 56, 30, P ? 144 : 190, P ? 286 : 206, LV_SYMBOL_NEXT, &vi_font_16);
    lv_obj_set_style_bg_opa(bn, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(bn, on_next, LV_EVENT_CLICKED, this);
    btn_shuf_ = glass_btn(screen_, P ? 44 : 60, 30, P ? 192 : 256, P ? 286 : 206, LV_SYMBOL_SHUFFLE, &vi_font_14);
    lv_obj_set_style_bg_opa(btn_shuf_, LV_OPA_TRANSP, 0);
    lv_obj_set_ext_click_area(btn_shuf_, 8);
    lv_obj_add_event_cb(btn_shuf_, on_shuffle, LV_EVENT_CLICKED, this);
    repeat_ = 0; shuffle_ = false;
    on_repeat(nullptr);   // ve lai mau nut (khong doi trang thai neu e == nullptr)
}

void MusicApp::onExit() {
    if (s_led_timer) { lv_timer_del(s_led_timer); s_led_timer = nullptr; }
    s_leds = nullptr;
    stop_engine();
    AudioMgr::ampOff();
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    title_label_ = nullptr;
    now_cover_ = now_letter_ = now_title_ = now_sub_ = btn_rep_ = btn_shuf_ = nullptr;
    for (int i = 0; i < 20; i++) row_title_[i] = row_sub_[i] = nullptr;
    btn_play_ = nullptr;
    list_ = nullptr;
    slider_ = time_cur_ = time_dur_ = btn_mute_ = nullptr;
    for (int i = 0; i < 20; i++) rows_[i] = nullptr;
    playing_ = false;
    current_idx_ = -1;
}

void MusicApp::scan_files() {
    file_count_ = 0;
    if (!sd_mount()) return;
    File r = SD_MMC.open("/");
    if (!r) return;
    File f = r.openNextFile();
    while (f && file_count_ < 20) {
        if (!f.isDirectory()) {
            String n = f.name();
            n.toLowerCase();
            if (PcmFile::supported(n.c_str())) {
                const char* nm = f.name();
                const char* base = strrchr(nm, '/');
                base = base ? base + 1 : nm;
                if (strncasecmp(base, "rec_", 4) == 0) { f = r.openNextFile(); continue; }   // bo qua file ghi am (rec_XXXX.wav)
                snprintf(file_names_[file_count_], sizeof(file_names_[file_count_]), "/%s", base);
                file_count_++;
            }
        }
        f = r.openNextFile();
    }
    r.close();
}

static void fmt_time(char* out, size_t n, uint32_t s) {
    snprintf(out, n, "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

void MusicApp::highlight_row() {
    for (int i = 0; i < file_count_; i++) {
        if (!rows_[i]) continue;
        bool cur = (i == current_idx_);
        lv_obj_set_style_bg_opa(rows_[i], cur ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_opa(rows_[i], cur ? LV_OPA_50 : LV_OPA_TRANSP, 0);
        // bai dang chon: chu chay ngang; bai khac: cat bang "..."
        lv_label_long_mode_t mode = cur ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT;
        if (row_title_[i]) lv_label_set_long_mode(row_title_[i], mode);
        if (row_sub_[i])   lv_label_set_long_mode(row_sub_[i], mode);
        // bai dang chon: chu chay ngang; bai khac: cat bang "..."
        lv_obj_t* tl = lv_obj_get_child(rows_[i], 1);
        if (tl) lv_label_set_long_mode(tl, cur ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
    }
}

void MusicApp::update_now() {
    if (!now_cover_ || current_idx_ < 0) return;
    const char* p = file_names_[current_idx_];
    cover_style(now_cover_, now_letter_, p);
    char t[96]; title_from(p, t, sizeof(t));
    lv_label_set_text(now_title_, t);
    // nen chuyen sang tong mau cua bai dang phat
    lv_color_t top = lv_color_hsv_to_rgb(name_hash(base_name(p)) % 360, 60, 32);
    lv_obj_set_style_bg_color(screen_, top, 0);
}

int MusicApp::pick_next(bool forward) {
    if (file_count_ <= 0) return -1;
    if (shuffle_ && file_count_ > 1) {
        int i; do { i = random(file_count_); } while (i == current_idx_);
        return i;
    }
    if (forward) return (current_idx_ + 1 >= file_count_) ? 0 : current_idx_ + 1;
    return (current_idx_ <= 0) ? file_count_ - 1 : current_idx_ - 1;
}

void MusicApp::on_repeat(lv_event_t* e) {
    MusicApp* s = &musicApp;
    if (e) s->repeat_ = (s->repeat_ + 1) % 3;
    if (!s->btn_rep_) return;
    lv_obj_t* l = lv_obj_get_child(s->btn_rep_, 0);
    lv_label_set_text(l, s->repeat_ == 2 ? LV_SYMBOL_LOOP " 1" : (s->repeat_ == 1 ? LV_SYMBOL_LOOP " All" : LV_SYMBOL_LOOP));
    if (e) Serial.printf("[Music] repeat=%d\n", s->repeat_);
    lv_obj_set_style_text_color(l, s->repeat_ ? lv_color_hex(0xFF6B81) : lv_color_hex(0x9AA4B2), 0);
}
void MusicApp::on_shuffle(lv_event_t* e) {
    MusicApp* s = &musicApp;
    s->shuffle_ = !s->shuffle_;
    Serial.printf("[Music] shuffle=%d\n", (int)s->shuffle_);
    lv_label_set_text(lv_obj_get_child(s->btn_shuf_, 0), s->shuffle_ ? LV_SYMBOL_SHUFFLE " On" : LV_SYMBOL_SHUFFLE);
    lv_obj_set_style_text_color(lv_obj_get_child(s->btn_shuf_, 0), s->shuffle_ ? lv_color_hex(0xFF6B81) : lv_color_hex(0x9AA4B2), 0);
}

void MusicApp::play_file(int idx) {
    if (idx < 0 || idx >= file_count_) return;
    current_idx_ = idx;
    stop_engine();
    AudioMgr::ampOff();
    bool ok = false;
    if (PcmFile::open(file_names_[idx])) {
        ok = AudioMgr::outOpen(PcmFile::sampleRate());
        if (ok) {
            s_paused = false; s_done = false;
            s_run = true; s_task_done = false;
            static PsTask s_pt;
            if (!task_create_any(s_pt, wav_task, "wav", PcmFile::taskStack(), NULL, 3, 0)) { s_run = false; s_task_done = true; AudioMgr::outClose(); PcmFile::close(); ok = false; }
            else AudioMgr::ampOn();
            if (ok && muted_) Codec::mute(true);
        } else PcmFile::close();
    }
    Serial.printf("[Music] play %s ok=%d sr=%u mp3=%d dur=%us internal=%u\n", file_names_[idx], (int)ok,
                  (unsigned)PcmFile::sampleRate(), (int)PcmFile::isMp3(), (unsigned)PcmFile::durationSec(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    play_start_ms_ = millis();
    playing_ = ok;
    paused_ = false;
    lv_label_set_text(lv_obj_get_child(btn_play_, 0), ok ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    if (slider_) lv_slider_set_value(slider_, 0, LV_ANIM_OFF);
    if (time_cur_) lv_label_set_text(time_cur_, "00:00");
    if (time_dur_) {
        if (ok) { char t[8]; uint32_t d = PcmFile::durationSec(); fmt_time(t, sizeof(t), d); lv_label_set_text(time_dur_, t);
                  if (slider_) lv_slider_set_range(slider_, 0, d > 0 ? d : 1); }
        else lv_label_set_text(time_dur_, "Lỗi file");
    }
    update_now();
    highlight_row();
    if (rows_[idx]) lv_obj_scroll_to_view(rows_[idx], LV_ANIM_ON);
}

void MusicApp::stop_file() {
    stop_engine();
    AudioMgr::ampOff();
    playing_ = false;
    paused_ = false;
    lv_label_set_text(lv_obj_get_child(btn_play_, 0), LV_SYMBOL_PLAY);
    if (slider_) lv_slider_set_value(slider_, 0, LV_ANIM_OFF);
    if (time_cur_) lv_label_set_text(time_cur_, "--:--");
    if (time_dur_) lv_label_set_text(time_dur_, "--:--");
}

// Phat / tam dung / tiep tuc
void MusicApp::on_play(lv_event_t* e) {
    MusicApp* s = (MusicApp*)lv_event_get_user_data(e);
    if (!s->playing_) {
        if (s->current_idx_ >= 0) s->play_file(s->current_idx_);
        else if (s->file_count_ > 0) s->play_file(0);
        return;
    }
    s->paused_ = !s->paused_;
    s_paused = s->paused_;
    lv_label_set_text(lv_obj_get_child(s->btn_play_, 0), s->paused_ ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);
}

void MusicApp::on_prev(lv_event_t* e) {
    MusicApp* s = (MusicApp*)lv_event_get_user_data(e);
    if (s->file_count_ == 0) return;
    s->play_file(s->pick_next(false));
}

void MusicApp::on_next(lv_event_t* e) {
    MusicApp* s = (MusicApp*)lv_event_get_user_data(e);
    if (s->file_count_ == 0) return;
    s->play_file(s->pick_next(true));
}

void MusicApp::on_mute(lv_event_t* e) {
    MusicApp* s = (MusicApp*)lv_event_get_user_data(e);
    s->muted_ = !s->muted_;
    Codec::mute(s->muted_);
    if (s->btn_mute_) lv_label_set_text(lv_obj_get_child(s->btn_mute_, 0), s->muted_ ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX);
}

// Keo thanh tien do de tua
void MusicApp::on_slider(lv_event_t* e) {
    MusicApp* s = (MusicApp*)lv_event_get_user_data(e);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) s->seeking_ = true;
    else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        s->seeking_ = false;
        if (s->playing_) {
            uint32_t v = (uint32_t)lv_slider_get_value(s->slider_);
            PcmFile::requestSeek(v);
        }
    } else if (code == LV_EVENT_VALUE_CHANGED && s->seeking_ && s->time_cur_) {
        char t[8]; fmt_time(t, sizeof(t), lv_slider_get_value(s->slider_));
        lv_label_set_text(s->time_cur_, t);
    }
}

void MusicApp::on_file_click(lv_event_t* e) {
    MusicApp* s = (MusicApp*)lv_event_get_user_data(e);
    int i = (int)(intptr_t)lv_obj_get_user_data(lv_event_get_target(e));
    if (i >= 0) s->play_file(i);
}

void MusicApp::onUpdate() {
    if (!screen_) return;
    uint32_t now = millis();
    if (now - last_ui_ms_ < 400) return;
    last_ui_ms_ = now;

    if (playing_) {
        uint32_t cur = PcmFile::positionSec(), dur = PcmFile::durationSec();
        if (!paused_ && s_done) {
            Serial.printf("[Music] het bai idx=%d repeat=%d shuffle=%d\n", current_idx_, repeat_, (int)shuffle_);
            if (repeat_ == 2) play_file(current_idx_);
            else if (shuffle_ || current_idx_ + 1 < file_count_ || repeat_ == 1) play_file(pick_next(true));
            else stop_file();
            return;
        }
        if (!seeking_ && slider_) {
            lv_slider_set_value(slider_, cur, LV_ANIM_OFF);
            char t[8];
            fmt_time(t, sizeof(t), cur);
            lv_label_set_text(time_cur_, t);
            if (dur > 0) { fmt_time(t, sizeof(t), dur); lv_label_set_text(time_dur_, t); }
        }
    }
}