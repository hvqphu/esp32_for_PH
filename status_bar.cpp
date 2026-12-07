#include "status_bar.h"
#include "config.h"
#include "wifi_manager.h"
#include "pins.h"
#include "display.h"
#include "audio_manager.h"
#include "gps.h"
#include "power.h"
#include "autorotate.h"
#include "timesrc.h"
#include <esp_sleep.h>
#include <Arduino.h>
#include <time.h>
#include "app_manager.h"
#include <cstdio>
#include <cstring>
#include "vi_font.h"

static lv_obj_t* status_bar = nullptr;
static lv_obj_t* label_wifi = nullptr;
static lv_obj_t* label_bt = nullptr;
static lv_obj_t* label_gps = nullptr;
static lv_obj_t* label_bat = nullptr;       // chu %
static lv_obj_t* bat_body = nullptr;        // khung pin (ve bang doi tuong LVGL, giong che do AI)
static lv_obj_t* bat_fill = nullptr;        // ruot pin: do rong theo %, mau theo muc
static lv_obj_t* label_time = nullptr;

// ---- Pin: doc ADC (BAT_ADC = IO9) qua cau chia ap, uoc luong % theo duong cong xa Li-ion ----
#define BAT_DIVIDER      2.0f      // he so cau chia ap tren board (neu so % lech, chinh gia tri nay)
#define BAT_REFRESH_MS   30000UL   // lam moi moi 30 giay

static int get_battery_percent() {      // tra ve -1 neu khong co pin / khong doc duoc
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) { sum += analogReadMilliVolts(BAT_ADC); delay(1); }
    float mv = (sum / 16.0f) * BAT_DIVIDER;
    if (mv < 2500.0f) return -1;                      // chan ADC troi noi, chua gan pin
    static const float V[] = {3000, 3300, 3500, 3650, 3750, 3820, 3920, 4020, 4100};   // 0% = 3.0 V (BMS cat o 2.9 V), tu 4.1 V tro len = 100%
    static const int   P[] = {   0,    5,   15,   30,   45,   55,   70,   85,  100};
    if (mv <= V[0]) return 0;
    if (mv >= V[8]) return 100;
    for (int i = 1; i < 9; i++) {
        if (mv <= V[i]) return P[i-1] + (int)((mv - V[i-1]) * (P[i] - P[i-1]) / (V[i] - V[i-1]));
    }
    return 100;
}


static lv_obj_t* bat_box = nullptr;         // khung chua than pin (xay lai khi doi ngang <-> doc)
static bool      bat_vert = false;
static int       s_bat_pct = -2;            // -2 chua doc, -1 khong co pin

// Ve pin: man ngang nam ngang (26x12), man doc dung dung (12x22, dau cuc o tren), cung kieu dang
static void bat_build() {
    if (!bat_box) return;
    lv_obj_clean(bat_box);
    bat_fill = nullptr; bat_body = nullptr;
    bat_vert = screen_w() < screen_h();
    lv_obj_set_size(bat_box, bat_vert ? 12 : 29, bat_vert ? 22 : 12);

    bat_body = lv_obj_create(bat_box);
    lv_obj_set_pos(bat_body, 0, bat_vert ? 3 : 0);
    lv_obj_set_size(bat_body, bat_vert ? 12 : 26, bat_vert ? 19 : 12);
    lv_obj_set_style_bg_opa(bat_body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bat_body, 1, 0);
    lv_obj_set_style_border_color(bat_body, lv_color_white(), 0);
    lv_obj_set_style_radius(bat_body, 3, 0);
    lv_obj_set_style_pad_all(bat_body, 1, 0);
    lv_obj_clear_flag(bat_body, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

    bat_fill = lv_obj_create(bat_body);
    lv_obj_set_size(bat_fill, bat_vert ? 8 : 2, bat_vert ? 2 : 8);
    lv_obj_set_pos(bat_fill, 0, bat_vert ? 13 : 0);
    lv_obj_set_style_radius(bat_fill, 1, 0);
    lv_obj_set_style_border_width(bat_fill, 0, 0);
    lv_obj_set_style_pad_all(bat_fill, 0, 0);
    lv_obj_set_style_bg_opa(bat_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(bat_fill, lv_color_hex(0x8B949E), 0);
    lv_obj_clear_flag(bat_fill, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

    lv_obj_t* tip = lv_obj_create(bat_box);                       // dau cuc pin (sat than pin)
    if (bat_vert) { lv_obj_set_pos(tip, 3, 0); lv_obj_set_size(tip, 6, 2); }
    else          { lv_obj_set_pos(tip, 26, 3); lv_obj_set_size(tip, 2, 6); }
    lv_obj_set_style_radius(tip, 1, 0);
    lv_obj_set_style_border_width(tip, 0, 0);
    lv_obj_set_style_pad_all(tip, 0, 0);
    lv_obj_set_style_bg_color(tip, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(tip, LV_OPA_COVER, 0);
    lv_obj_clear_flag(tip, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
}

// To lai ruot pin + chu % theo s_bat_pct
static void bat_apply() {
    if (!label_bat || !bat_fill) return;
    int bat = s_bat_pct;
    char bat_buf[16];
    uint32_t col = 0xFFFFFF, fcol = 0x3FB950;
    int fl = 2;                                        // chieu dai ruot: toi da 22 (ngang) / 15 (doc)
    const int maxl = bat_vert ? 15 : 22;
    if (bat < 0) { snprintf(bat_buf, sizeof(bat_buf), "--%%"); col = 0x8B949E; fcol = 0x8B949E; }
    else {
        if (bat <= 20) { col = 0xF85149; fcol = 0xF85149; }
        else if (bat <= 40) fcol = 0xE3B341;
        fl = (bat * maxl) / 100; if (fl < 2) fl = 2;
        snprintf(bat_buf, sizeof(bat_buf), "%d%%", bat);
    }
    if (bat_vert) { lv_obj_set_height(bat_fill, fl); lv_obj_set_y(bat_fill, maxl - fl); }
    else lv_obj_set_width(bat_fill, fl);
    lv_obj_set_style_bg_color(bat_fill, lv_color_hex(fcol), 0);
    lv_label_set_text(label_bat, bat_buf);
    lv_obj_set_style_text_color(label_bat, lv_color_hex(col), 0);
}

// Pin 0% (<= 3.0 V) 2 lan lien tiep -> bao, tat GPS/loa/den nen roi ngu sau (danh thuc bang nut BOOT).
// Khong tat han nguon duoc bang phan mem; ngu sau chi con vai chuc uA (GPS da cho ngu).
static void power_off_low_battery() {
    AppManager::instance().openApp(APP_HOME);        // roi app dang chay (GPS luu Total khi thoat)
    lv_obj_t* ov = lv_obj_create(lv_layer_top());
    lv_obj_set_size(ov, screen_w(), screen_h());
    lv_obj_set_pos(ov, 0, 0);
    lv_obj_set_style_bg_color(ov, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ov, 0, 0);
    lv_obj_t* l = lv_label_create(ov);
    lv_label_set_text(l, "Pin hết\nĐang tắt nguồn...\nSạc pin rồi nhấn BOOT để bật");
    lv_obj_set_style_text_color(l, lv_color_hex(0xF85149), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    lv_refr_now(NULL);
    delay(3000);
    power_shutdown();                                // tat loa, den nen, nguon cam bien roi ngu sau (nut BOOT de bat lai)
}

// =====================================================================
//  BANG CAI DAT NHANH (vuot tu thanh trang thai xuong, nhu rem thong bao dien thoai)
// =====================================================================
#define QP_H 176
static lv_obj_t* qp_backdrop = nullptr;
static lv_obj_t* qp_panel = nullptr;
static lv_obj_t* qp_btn[4] = {nullptr, nullptr, nullptr, nullptr};   // wifi, bt, gps, xoay tu dong
static lv_obj_t* qp_pw = nullptr;
static lv_obj_t* qp_sl_br = nullptr;
static lv_obj_t* qp_sl_vol = nullptr;
static lv_obj_t* qp_sl_mic = nullptr;
static bool qp_open = false;
static lv_coord_t qp_press_y = 0;
static bool qp_gesture_used = false;   // vua mo/dong bang cu vuot -> bo qua CLICKED khi tha tay

static void qp_refresh() {
    if (!qp_panel) return;
    bool st[4] = { g_settings.wifi_enabled, g_settings.bluetooth_enabled, g_settings.gps_enabled, autorotate_is_auto() };
    for (int i = 0; i < 4; i++) {
        if (!qp_btn[i]) continue;
        if (st[i]) lv_obj_add_state(qp_btn[i], LV_STATE_CHECKED); else lv_obj_clear_state(qp_btn[i], LV_STATE_CHECKED);
    }
    if (qp_sl_br)  lv_slider_set_value(qp_sl_br,  g_settings.brightness, LV_ANIM_OFF);
    if (qp_sl_vol) lv_slider_set_value(qp_sl_vol, g_settings.volume, LV_ANIM_OFF);
    if (qp_sl_mic) lv_slider_set_value(qp_sl_mic, g_settings.mic_gain, LV_ANIM_OFF);
}

static void qp_anim_y(void* o, int32_t v) { lv_obj_set_y((lv_obj_t*)o, v); }
static void qp_anim_done_hide(lv_anim_t*) {
    if (qp_panel)    lv_obj_add_flag(qp_panel, LV_OBJ_FLAG_HIDDEN);
    if (qp_backdrop) lv_obj_add_flag(qp_backdrop, LV_OBJ_FLAG_HIDDEN);
}
static void qp_slide(bool open) {
    if (!qp_panel) return;
    lv_anim_t a; lv_anim_init(&a);
    lv_anim_set_var(&a, qp_panel);
    lv_anim_set_exec_cb(&a, qp_anim_y);
    lv_anim_set_time(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (open) { lv_anim_set_values(&a, 24 - QP_H, 24); }
    else      { lv_anim_set_values(&a, lv_obj_get_y(qp_panel), 24 - QP_H); lv_anim_set_ready_cb(&a, qp_anim_done_hide); }
    lv_anim_start(&a);
}
static void qp_show() {
    if (qp_open) return;
    qp_open = true;
    qp_refresh();
    lv_obj_clear_flag(qp_backdrop, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(qp_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(qp_backdrop);
    lv_obj_move_foreground(qp_panel);
    if (status_bar) lv_obj_move_foreground(status_bar);
    qp_slide(true);
}
static void qp_hide() {
    if (!qp_open) return;
    qp_open = false;
    qp_slide(false);
}

static void qp_toggle_cb(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    if (i == 0) {
        g_settings.wifi_enabled = on;
        if (on) WifiMgr::connectBest(); else WifiMgr::disconnect();
    } else if (i == 1) {
        g_settings.bluetooth_enabled = on;
    } else if (i == 3) {
        autorotate_set_auto(on);        // bat: xoay tu dong theo MPU; tat: khoa huong hien tai (tu luu cai dat)
        return;
    } else {
        g_settings.gps_enabled = on;
        if (on) gps_wake(); else gps_sleep();
    }
    config_save_to_nvs();
}

static void qp_power_do(lv_event_t* e) {
    lv_obj_t* mb = lv_event_get_current_target(e);
    uint16_t id = lv_msgbox_get_active_btn(mb);
    if (id == 0) {
        esp_sleep_enable_ext0_wakeup((gpio_num_t)BOOT_BTN, 0);
        gps_sleep();
        Serial.println("Entering Deep Sleep...");
        display_set_brightness(0);
        delay(100);
        esp_deep_sleep_start();
    }
    lv_msgbox_close_async(mb);
}
static void qp_power_cb(lv_event_t*) {
    static const char* btns[] = { "Tắt nguồn", "Hủy", "" };
    lv_obj_t* mb = lv_msgbox_create(NULL, "Tắt nguồn", "Tắt thiết bị?\nNhấn nút BOOT trên board để bật lại.", btns, false);
    lv_obj_set_style_text_font(mb, &vi_font_14, 0);
    lv_obj_add_event_cb(mb, qp_power_do, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_center(mb);
}

static void qp_slider_cb(lv_event_t* e) {
    lv_obj_t* sl = lv_event_get_target(e);
    int v = lv_slider_get_value(sl);
    if (sl == qp_sl_br)       { g_settings.brightness = v; display_set_brightness(v); }
    else if (sl == qp_sl_vol) { AudioMgr::setVolume(v); }
    else if (sl == qp_sl_mic) { AudioMgr::setMicGain(v); }
}
static void qp_slider_save_cb(lv_event_t*) { config_save_to_nvs(); }

// vuot len tren bang / nen mo de dong
static void qp_close_gesture_cb(lv_event_t* e) {
    lv_event_code_t c = lv_event_get_code(e);
    lv_indev_t* in = lv_indev_get_act();
    if (!in) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    if (c == LV_EVENT_PRESSED) { qp_press_y = p.y; qp_gesture_used = false; }
    else if (c == LV_EVENT_PRESSING) { if (qp_press_y - p.y > 24) { qp_press_y = p.y; qp_gesture_used = true; qp_hide(); } }
    else if (c == LV_EVENT_CLICKED) { if (!qp_gesture_used) qp_hide(); }   // cham ra ngoai bang
}

static lv_obj_t* qp_make_round(lv_obj_t* parent, const char* sym, uint32_t on_col, bool checkable, int idx, lv_event_cb_t cb) {
    lv_obj_t* b = lv_btn_create(parent);
    lv_obj_set_size(b, 50, 50);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x30363D), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(on_col), LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(b, 0, 0);
    if (checkable) lv_obj_add_flag(b, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, sym);
    lv_obj_set_style_text_font(l, &vi_font_16, 0);
    lv_obj_center(l);
    if (checkable) lv_obj_add_event_cb(b, cb, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)idx);
    else lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    return b;
}

static lv_obj_t* qp_make_slider(lv_obj_t* parent, int y, const char* icon, int min_v, uint32_t col) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, icon);
    lv_obj_set_style_text_font(l, &vi_font_14, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0xC9D1D9), 0);
    lv_obj_set_width(l, 30);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 8, y + 4);
    lv_obj_t* s = lv_slider_create(parent);
    lv_slider_set_range(s, min_v, 100);
    lv_obj_set_size(s, screen_w() - 78, 8);
    lv_obj_align(s, LV_ALIGN_TOP_LEFT, 48, y + 8);
    lv_obj_set_ext_click_area(s, 12);
    lv_obj_set_style_bg_color(s, lv_color_hex(0x30363D), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, lv_color_hex(col), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 4, LV_PART_KNOB);
    lv_obj_add_event_cb(s, qp_slider_cb, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(s, qp_slider_save_cb, LV_EVENT_RELEASED, nullptr);
    return s;
}

static void qp_build() {
    lv_obj_t* top = lv_layer_top();
    qp_backdrop = lv_obj_create(top);
    lv_obj_set_size(qp_backdrop, screen_w(), screen_h());
    lv_obj_set_pos(qp_backdrop, 0, 0);
    lv_obj_set_style_bg_color(qp_backdrop, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(qp_backdrop, LV_OPA_50, 0);
    lv_obj_set_style_border_width(qp_backdrop, 0, 0);
    lv_obj_set_style_radius(qp_backdrop, 0, 0);
    lv_obj_clear_flag(qp_backdrop, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(qp_backdrop, qp_close_gesture_cb, LV_EVENT_ALL, nullptr);
    lv_obj_add_flag(qp_backdrop, LV_OBJ_FLAG_HIDDEN);

    qp_panel = lv_obj_create(top);
    lv_obj_set_size(qp_panel, screen_w(), QP_H);
    lv_obj_set_pos(qp_panel, 0, 24 - QP_H);
    lv_obj_set_style_bg_color(qp_panel, lv_color_hex(0x161B22), 0);
    lv_obj_set_style_bg_opa(qp_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(qp_panel, 0, 0);
    lv_obj_set_style_radius(qp_panel, 0, 0);
    lv_obj_set_style_pad_all(qp_panel, 0, 0);
    lv_obj_set_style_text_color(qp_panel, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(qp_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(qp_panel, qp_close_gesture_cb, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(qp_panel, qp_close_gesture_cb, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_flag(qp_panel, LV_OBJ_FLAG_HIDDEN);

    // Hang nut tron: WiFi, Bluetooth, GPS, Xoay tu dong, Nguon  (5 nut, cach deu; nho lai khi man hinh doc 240 rong)
    qp_btn[0] = qp_make_round(qp_panel, LV_SYMBOL_WIFI,      0x1F6FEB, true,  0, qp_toggle_cb);
    qp_btn[1] = qp_make_round(qp_panel, LV_SYMBOL_BLUETOOTH, 0x1F6FEB, true,  1, qp_toggle_cb);
    qp_btn[2] = qp_make_round(qp_panel, LV_SYMBOL_GPS,       0x238636, true,  2, qp_toggle_cb);
    qp_btn[3] = qp_make_round(qp_panel, LV_SYMBOL_REFRESH,   0xD29922, true,  3, qp_toggle_cb);   // xoay tu dong
    qp_pw = qp_make_round(qp_panel, LV_SYMBOL_POWER,  0xDA3633, false, 4, qp_power_cb);
    lv_obj_set_style_bg_color(qp_pw, lv_color_hex(0x8E1519), 0);
    lv_obj_t* bt[5] = { qp_btn[0], qp_btn[1], qp_btn[2], qp_btn[3], qp_pw };
    const int bw = screen_w() >= 320 ? 48 : 40;
    const int gap = (screen_w() - 5 * bw) / 6;
    for (int i = 0; i < 5; i++) { lv_obj_set_size(bt[i], bw, bw); lv_obj_set_pos(bt[i], gap + i * (bw + gap), 8); }

    // 3 thanh truot: do sang, am luong, mic
    qp_sl_br  = qp_make_slider(qp_panel, 68,  LV_SYMBOL_EYE_OPEN,   5, 0xE3B341);
    qp_sl_vol = qp_make_slider(qp_panel, 100, LV_SYMBOL_VOLUME_MAX, 0, 0x58A6FF);
    qp_sl_mic = qp_make_slider(qp_panel, 132, "MIC",                0, 0x3FB950);
    // tay nam keo
    lv_obj_t* h = lv_obj_create(qp_panel);
    lv_obj_set_size(h, 36, 4);
    lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -3);
    lv_obj_set_style_bg_color(h, lv_color_hex(0x484F58), 0);
    lv_obj_set_style_border_width(h, 0, 0);
    lv_obj_set_style_radius(h, 2, 0);
    lv_obj_clear_flag(h, LV_OBJ_FLAG_CLICKABLE);
}

// vuot xuong tu thanh trang thai
static void sb_gesture_cb(lv_event_t* e) {
    lv_event_code_t c = lv_event_get_code(e);
    lv_indev_t* in = lv_indev_get_act();
    if (!in) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    if (c == LV_EVENT_PRESSED) { qp_press_y = p.y; qp_gesture_used = false; }
    else if (c == LV_EVENT_PRESSING) {
        if (!qp_open && p.y - qp_press_y > 14) {
            if (!qp_panel) qp_build();
            qp_gesture_used = true;
            qp_show();
        }
    } else if (c == LV_EVENT_CLICKED) {      // cham nhe: dong neu dang mo (bo qua neu vua vuot mo)
        if (qp_open && !qp_gesture_used) qp_hide();
    }
}

void status_bar_release_panel() {
    if (qp_open) { qp_open = false; }
    if (qp_panel)    { lv_obj_del_async(qp_panel);    qp_panel = nullptr; }      // async: co the duoc goi tu chinh su kien cua nut trong bang
    if (qp_backdrop) { lv_obj_del_async(qp_backdrop); qp_backdrop = nullptr; }
    qp_btn[0] = qp_btn[1] = qp_btn[2] = qp_btn[3] = nullptr; qp_pw = nullptr;
    qp_sl_br = qp_sl_vol = qp_sl_mic = nullptr;
}

// Goi sau khi doi huong man hinh: dat lai chieu rong thanh trang thai, bo bang cai dat nhanh (tu dung lai theo chieu rong moi)
void status_bar_relayout() {
    status_bar_release_panel();
    if (!status_bar) return;
    lv_obj_set_size(status_bar, screen_w(), 24);
    lv_obj_align(status_bar, LV_ALIGN_TOP_MID, 0, 0);
    if (bat_box && ((screen_w() < screen_h()) != bat_vert)) { bat_build(); bat_apply(); }   // pin dung (man doc) / nam ngang
    if (label_time) lv_label_set_text(label_time, "");      // buoc status_bar_update() ve lai theo dinh dang moi
}

void status_bar_init() {
    lv_obj_t* top_layer = lv_layer_top();
    
    status_bar = lv_obj_create(top_layer);
    lv_obj_set_size(status_bar, screen_w(), 24);
    lv_obj_align(status_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(status_bar, lv_color_hex(0x161B22), 0);
    lv_obj_set_style_bg_opa(status_bar, LV_OPA_80, 0);
    lv_obj_set_style_border_width(status_bar, 0, 0);
    lv_obj_set_style_radius(status_bar, 0, 0);
    lv_obj_clear_flag(status_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(status_bar, LV_OBJ_FLAG_IGNORE_LAYOUT); 
    lv_obj_set_ext_click_area(status_bar, 6);
    lv_obj_add_event_cb(status_bar, sb_gesture_cb, LV_EVENT_ALL, nullptr);

    lv_obj_t* left_box = lv_obj_create(status_bar);
    lv_obj_set_size(left_box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(left_box, LV_ALIGN_LEFT_MID, 5, 0);
    lv_obj_set_style_bg_opa(left_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left_box, 0, 0);
    lv_obj_set_style_pad_all(left_box, 0, 0);
    lv_obj_clear_flag(left_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(left_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(left_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    label_wifi = lv_label_create(left_box);
    lv_label_set_text(label_wifi, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_color(label_wifi, lv_color_hex(0x3FB950), 0);
    lv_obj_set_style_text_font(label_wifi, &vi_font_12, 0);

    label_bt = lv_label_create(left_box);
    lv_label_set_text(label_bt, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_text_color(label_bt, lv_color_hex(0x1F6FEB), 0);
    lv_obj_set_style_text_font(label_bt, &vi_font_12, 0);

    label_gps = lv_label_create(left_box);
    lv_label_set_text(label_gps, LV_SYMBOL_GPS);
    lv_obj_set_style_text_color(label_gps, lv_color_hex(0x58A6FF), 0);
    lv_obj_set_style_text_font(label_gps, &vi_font_12, 0);

    // Pin: bieu tuong + % ngay sau cac bieu tuong WiFi / Bluetooth / GPS
    {
        lv_obj_t* sp = lv_obj_create(left_box);                       // khoang cach truoc pin
        lv_obj_set_size(sp, 8, 1);
        lv_obj_set_style_bg_opa(sp, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(sp, 0, 0); lv_obj_set_style_pad_all(sp, 0, 0);
        lv_obj_clear_flag(sp, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

        bat_box = lv_obj_create(left_box);                            // 1 khung chua ca than pin + dau cuc -> dau cuc dinh sat than, khong bi flex tach ra
        lv_obj_set_style_bg_opa(bat_box, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(bat_box, 0, 0);
        lv_obj_set_style_pad_all(bat_box, 0, 0);
        lv_obj_clear_flag(bat_box, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
        bat_build();
    }

    label_bat = lv_label_create(left_box);
    lv_label_set_text(label_bat, "--%");
    lv_obj_set_style_text_color(label_bat, lv_color_white(), 0);
    lv_obj_set_style_text_font(label_bat, &vi_font_12, 0);
    lv_obj_set_style_pad_left(label_bat, 1, 0);

    lv_obj_t* right_box = lv_obj_create(status_bar);
    lv_obj_set_size(right_box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(right_box, LV_ALIGN_RIGHT_MID, -5, 0);
    lv_obj_set_style_bg_opa(right_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(right_box, 0, 0);
    lv_obj_set_style_pad_all(right_box, 0, 0);
    lv_obj_clear_flag(right_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(right_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(right_box, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    label_time = lv_label_create(right_box);
    lv_label_set_text(label_time, "--:-- -- --/--/----");
    lv_obj_set_style_text_color(label_time, lv_color_white(), 0);
    lv_obj_set_style_text_font(label_time, &vi_font_12, 0);
    lv_obj_set_style_pad_left(label_time, 10, 0);
}

void status_bar_update() {
    if (!status_bar) return;
    { static uint32_t s_last = 0; uint32_t t = millis(); if (t - s_last < 200) return; s_last = t; }   // 5 lan/giay la du (truoc: moi vong lap ~200 lan/giay)

    // Bieu tuong WiFi / Bluetooth / GPS chi hien khi dang BAT (WiFi: xanh la khi da ket noi, xam khi chua ket noi)
    auto show = [](lv_obj_t* o, bool on) {
        if (!o) return;
        bool hidden = lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN);
        if (on && hidden) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        else if (!on && !hidden) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    };
    show(label_wifi, g_settings.wifi_enabled);
    show(label_bt, g_settings.bluetooth_enabled);
    show(label_gps, g_settings.gps_enabled);
    if (label_wifi) {
        static int s_wc = -1; int c = WifiMgr::isConnected() ? 1 : 0;
        if (c != s_wc) { s_wc = c; lv_obj_set_style_text_color(label_wifi, lv_color_hex(c ? 0x3FB950 : 0x6E7681), 0); }
    }

    if (label_bat && bat_fill) {
        static uint32_t last_bat_ms = 0;
        static bool bat_first = true;
        if (bat_first || millis() - last_bat_ms >= BAT_REFRESH_MS) {
            bat_first = false;
            last_bat_ms = millis();
            int bat = get_battery_percent();
            static int low_cnt = 0;
            low_cnt = (bat == 0) ? low_cnt + 1 : 0;
            if (low_cnt >= 2) power_off_low_battery();     // khong tro ve
            s_bat_pct = bat;
            bat_apply();
        }
    }

    if (label_time) {
        // Dinh dang: "7:39 T2 09/11/2026"; mat internet / chua co gio -> "--:-- -- --/--/----"
        static const char* WD[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
        time_t now = time(nullptr);
        struct tm ti;
        localtime_r(&now, &ti);
        char tb[32];
        bool narrow = screen_w() < 300;       // man hinh doc: bo thu + nam cho vua thanh trang thai
        if (timesrc_valid()) {                // gio he thong: WiFi (NTP) hoac GPS, xem timesrc.cpp
            if (narrow) snprintf(tb, sizeof(tb), "%d:%02d %02d/%02d", ti.tm_hour, ti.tm_min, ti.tm_mday, ti.tm_mon + 1);
            else snprintf(tb, sizeof(tb), "%d:%02d %s %02d/%02d/%04d", ti.tm_hour, ti.tm_min,
                     WD[ti.tm_wday % 7], ti.tm_mday, ti.tm_mon + 1, ti.tm_year + 1900);
        } else {
            snprintf(tb, sizeof(tb), narrow ? "--:-- --/--" : "--:-- -- --/--/----");
        }
        if (strcmp(lv_label_get_text(label_time), tb) != 0) lv_label_set_text(label_time, tb);
    }
}