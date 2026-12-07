#include "settings.h"
#include <WiFi.h>
#include "config.h"
#include "autorotate.h"
#include "display.h"
#include "audio_manager.h"
#include "wifi_manager.h"
#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include "sd_card.h"
#include "home.h"
#include "pins.h"
#include "gps.h"
#include "applog.h"
#include <esp_sleep.h>
#include "screen_sleep.h"
#include "power.h"
#include "vi_font.h"

SettingsApp settingsApp;
extern HomeApp homeApp;

static void build_root();
static void build_wireless();
static void build_brightness();
static void build_sleep();
static void build_inset();
static void build_rotate();
static void build_poweroff();
static void build_xiaozhi_config();
static void build_factory_reset();
static void build_webpass();
static bool s_want_webpass;
static lv_obj_t* web_pass_ta = nullptr;
static void build_performance();
static void build_log();
static void build_library();
static void build_diagnostics();
#define FW(n) ((n) > screen_w() - 16 ? screen_w() - 16 : (n))   // rong toi da theo chieu rong man hinh (ngang 320 / doc 240)
static void build_audiotest();

static lv_obj_t* page_screen = nullptr;
static char g_pending_ssid[33] = {0};

static void cleanup_page_state();
static void del_page_deferred() {
    lv_obj_t* old = page_screen;     // giu lai truoc khi cleanup xoa con tro
    cleanup_page_state();
    if (old) lv_obj_del_async(old);
}

static lv_obj_t* make_back_btn(lv_obj_t* parent, lv_event_cb_t cb) {
    lv_obj_t* btn = lv_btn_create(parent);
    lv_obj_set_size(btn, 60, 32);
    lv_obj_align(btn, LV_ALIGN_TOP_LEFT, 8, 32);
    lv_obj_t* lbl = lv_label_create(btn);
    lv_label_set_text(lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_center(lbl);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);
    return btn;
}

// Ghi chu: rong theo man hinh, tu xuong dong (khong tran vien khi doc)
static void fit_hint(lv_obj_t* l) {
    lv_obj_set_width(l, screen_w() - 16);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
}

static lv_obj_t* make_row(lv_obj_t* parent, const char* icon, const char* text, lv_event_cb_t cb) {
    lv_obj_t* row = lv_btn_create(parent);
    lv_obj_set_size(row, FW(260), 44);
    lv_obj_set_style_bg_color(row, lv_color_hex(0x21262D), 0);
    lv_obj_set_style_radius(row, 8, 0);
    lv_obj_t* lbl = lv_label_create(row);
    lv_label_set_text_fmt(lbl, "%s  %s", icon, text);
    lv_obj_set_style_text_font(lbl, &vi_font_14, 0);
    lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 10, 0);
    if (cb) lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, nullptr);
    return row;
}

// ============== SLIDE SHOW TÙY CHỈNH ==============
static lv_obj_t* g_slideshow_sec_label = nullptr;
static void slideshow_dec_cb(lv_event_t*) {
    uint16_t sec = g_settings.slideshow_delay_ms / 1000;
    if (sec > 1) sec--;
    g_settings.slideshow_delay_ms = sec * 1000;
    if (g_slideshow_sec_label) lv_label_set_text_fmt(g_slideshow_sec_label, "%u", sec);
    config_save_to_nvs();
}
static void slideshow_inc_cb(lv_event_t*) {
    uint16_t sec = g_settings.slideshow_delay_ms / 1000;
    if (sec < 10) sec++;
    g_settings.slideshow_delay_ms = sec * 1000;
    if (g_slideshow_sec_label) lv_label_set_text_fmt(g_slideshow_sec_label, "%u", sec);
    config_save_to_nvs();
}
static lv_obj_t* make_slideshow_row(lv_obj_t* parent) {
    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_set_size(row, FW(260), 44);
    lv_obj_set_style_bg_color(row, lv_color_hex(0x21262D), 0);
    lv_obj_set_style_radius(row, 8, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_text_color(row, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* lbl = lv_label_create(row);
    lv_label_set_text_fmt(lbl, "%s  Slide speed", LV_SYMBOL_IMAGE);
    lv_obj_set_style_text_font(lbl, &vi_font_14, 0);
    lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 10, 0);

    lv_obj_t* btn_dec = lv_btn_create(row);
    lv_obj_set_size(btn_dec, 28, 28);
    lv_obj_align(btn_dec, LV_ALIGN_RIGHT_MID, -70, 0);
    lv_obj_set_style_bg_color(btn_dec, lv_color_hex(0x30363D), 0);
    lv_obj_set_style_radius(btn_dec, LV_RADIUS_CIRCLE, 0);
    lv_obj_t* dl = lv_label_create(btn_dec);
    lv_label_set_text(dl, LV_SYMBOL_LEFT);
    lv_obj_center(dl);
    lv_obj_add_event_cb(btn_dec, slideshow_dec_cb, LV_EVENT_CLICKED, NULL);

    g_slideshow_sec_label = lv_label_create(row);
    uint16_t sec = g_settings.slideshow_delay_ms / 1000;
    if (sec < 1) sec = 1;
    if (sec > 10) sec = 10;
    lv_label_set_text_fmt(g_slideshow_sec_label, "%u", sec);
    lv_obj_set_style_text_color(g_slideshow_sec_label, lv_color_hex(0x58A6FF), 0);
    lv_obj_align(g_slideshow_sec_label, LV_ALIGN_RIGHT_MID, -40, 0);

    lv_obj_t* btn_inc = lv_btn_create(row);
    lv_obj_set_size(btn_inc, 28, 28);
    lv_obj_align(btn_inc, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_set_style_bg_color(btn_inc, lv_color_hex(0x30363D), 0);
    lv_obj_set_style_radius(btn_inc, LV_RADIUS_CIRCLE, 0);
    lv_obj_t* il = lv_label_create(btn_inc);
    lv_label_set_text(il, LV_SYMBOL_RIGHT);
    lv_obj_center(il);
    lv_obj_add_event_cb(btn_inc, slideshow_inc_cb, LV_EVENT_CLICKED, NULL);
    return row;
}

// ============== ĐIỀU HƯỚNG ==============
static void open_wireless(lv_event_t*)  { if (page_screen) del_page_deferred(); build_wireless(); }
static void open_sleep(lv_event_t*)     { if (page_screen) del_page_deferred(); build_sleep(); }
static void open_rotate(lv_event_t*)    { if (page_screen) del_page_deferred(); build_rotate(); }
static void open_inset(lv_event_t*)     { if (page_screen) del_page_deferred(); build_inset(); }
static void open_factory_reset(lv_event_t*) { if (page_screen) del_page_deferred(); build_factory_reset(); }
static void open_webpass(lv_event_t*) {
    s_want_webpass = true;
    lv_obj_t* old = page_screen;
    autorotate_force_land(true);                         // dang doc -> doi sang ngang, dung lai Cai dat, onEnter mo trang nay
    if (page_screen == old) { s_want_webpass = false; del_page_deferred(); build_webpass(); }   // da ngang san
}
static void open_performance(lv_event_t*) { if (page_screen) del_page_deferred(); build_performance(); }
static void open_log(lv_event_t*)       { if (page_screen) del_page_deferred(); build_log(); }
static void open_library(lv_event_t*)   { if (page_screen) del_page_deferred(); build_library(); }
static void open_audiotest(lv_event_t*) { if (page_screen) del_page_deferred(); build_audiotest(); }
static void open_diagnostics(lv_event_t*) { if (page_screen) del_page_deferred(); build_diagnostics(); }

// ============== MENU GỐC ==============
static void build_root() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { closeApp(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Cài đặt");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t* list = lv_obj_create(page_screen);
    lv_obj_set_size(list, FW(268), screen_h() - 64 - 8);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 64);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(list, 6, 0);
    lv_obj_set_style_pad_hor(list, 0, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);

    make_row(list, LV_SYMBOL_DIRECTORY,  "Thư viện",        open_library);
    make_row(list, LV_SYMBOL_SETTINGS,   "Chẩn đoán",       open_diagnostics);
    make_row(list, LV_SYMBOL_WIFI,       "Không dây",       open_wireless);
    make_row(list, LV_SYMBOL_REFRESH,    "Xoay màn hình",   open_rotate);
    make_row(list, LV_SYMBOL_EDIT,       "Viền cảm ứng",    open_inset);
    make_row(list, LV_SYMBOL_POWER,      "Màn hình ngủ",    open_sleep);
    make_row(list, LV_SYMBOL_EYE_CLOSE,  "Mật khẩu web",    open_webpass);
    make_slideshow_row(list);
    make_row(list, LV_SYMBOL_TRASH,      "Khôi phục gốc",   open_factory_reset);
}

// ============== PAGE DIAGNOSTICS ==============
static void build_diagnostics() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Chẩn đoán");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t* list = lv_obj_create(page_screen);
    lv_obj_set_size(list, FW(268), screen_h() - 64 - 8);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 64);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(list, 6, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_NONE);   // 3 muc luon vua man hinh, khong cho vuot
    lv_obj_set_style_pad_hor(list, 0, 0);       // hang 260 + pad mac dinh > 268 => tran => vuot ngang
    lv_obj_clear_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(page_screen, LV_OBJ_FLAG_SCROLLABLE);   // cu chi vuot khong day nguoc len man hinh
    make_row(list, LV_SYMBOL_EYE_OPEN, "Hiệu suất", open_performance);
    make_row(list, LV_SYMBOL_LIST,     "Log",       open_log);
    make_row(list, LV_SYMBOL_VOLUME_MAX, "Test loa",  open_audiotest);
}

static lv_obj_t* at_label = nullptr;
static void build_audiotest() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { at_label = nullptr; del_page_deferred(); build_diagnostics(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Test loa");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);
    at_label = lv_label_create(page_screen);
    lv_obj_set_width(at_label, FW(280));
    lv_label_set_text(at_label, "Bấm từng nút: kích loa mức LOW / HIGH. Nút nào ra tiếng bíp sạch -> nhớ lại.");
    fit_hint(at_label);
    lv_obj_align(at_label, LV_ALIGN_TOP_LEFT, 20, 70);
    for (int k = 0; k < 2; k++) {
        lv_obj_t* btn = lv_btn_create(page_screen);
        { const int bw = screen_w() < 300 ? 108 : 140; lv_obj_set_size(btn, bw, 40);
        lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, k ? bw / 2 + 5 : -(bw / 2 + 5), -10); }
        lv_obj_t* bl = lv_label_create(btn);
        lv_label_set_text(bl, k ? "Loa: HIGH" : "Loa: LOW");
        lv_obj_center(bl);
        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            static char rep[300];
            AudioMgr::setAmpActiveHigh((bool)(intptr_t)lv_event_get_user_data(e));
            if (at_label) { lv_label_set_text(at_label, "Đang phát..."); lv_refr_now(NULL); }
            AudioMgr::testTone(rep, sizeof(rep));
            Serial.println(rep);
            if (at_label) lv_label_set_text(at_label, rep);
        }, LV_EVENT_CLICKED, (void*)(intptr_t)k);
    }
}

// ============== PAGE WIRELESS ==============
static void wireless_on_wifi(lv_event_t* e) {
    lv_obj_t* sw = lv_event_get_target(e);
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    g_settings.wifi_enabled = on;
    if (on) WifiMgr::connectBest(); else WifiMgr::disconnect();
    config_save_to_nvs();
    if (page_screen) { del_page_deferred(); page_screen = nullptr; build_wireless(); }
}
static void wireless_on_gps(lv_event_t* e) {
    lv_obj_t* sw = lv_event_get_target(e);
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    g_settings.gps_enabled = on;
    config_save_to_nvs();
    if (!on) gps_sleep();       // module van co dien nhung vao che do ngu
    else gps_wake();
}
static void wireless_on_bt(lv_event_t* e) {
    lv_obj_t* sw = lv_event_get_target(e);
    g_settings.bluetooth_enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
    config_save_to_nvs();
}

// O dai co cong tac: chạm bất kỳ đâu trên ô là đổi trạng thái (công tắc chỉ để hiển thị)
static lv_obj_t* make_toggle_row(int y, int h, const char* text, bool on, lv_event_cb_t cb) {
    lv_obj_t* row = lv_obj_create(page_screen);
    lv_obj_set_size(row, FW(296), h);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_color(row, lv_color_hex(0x21262D), 0);
    lv_obj_set_style_radius(row, 8, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 10, 0);
    lv_obj_set_style_text_color(row, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* l = lv_label_create(row);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &vi_font_14, 0);
    lv_obj_align(l, h > 48 ? LV_ALIGN_TOP_LEFT : LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* sw = lv_switch_create(row);
    lv_obj_set_size(sw, 44, 22);
    lv_obj_align(sw, h > 48 ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_clear_flag(sw, LV_OBJ_FLAG_CLICKABLE);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(row, [](lv_event_t* e) {
        lv_obj_t* sw = lv_obj_get_child(lv_event_get_target(e), 1);   // child 0 = nhan, 1 = cong tac
        if (lv_obj_has_state(sw, LV_STATE_CHECKED)) lv_obj_clear_state(sw, LV_STATE_CHECKED);
        else lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_event_send(sw, LV_EVENT_VALUE_CHANGED, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    return row;
}

static void build_wireless() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Không dây");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);

    const bool wifi_on = g_settings.wifi_enabled;

    // Dong thong tin ngay duoi tieu de: AP -> "ssid: ... pass: ..." ; ket noi nha -> chi "ssid: ..." (khong hien mat khau)
    lv_obj_t* info = lv_label_create(page_screen);
    lv_obj_set_width(info, FW(300));
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(info, LV_LABEL_LONG_DOT);
    if (wifi_on && WifiMgr::isAPMode()) {
        lv_label_set_text_fmt(info, "ssid: %s   pass: %s", WiFi.softAPSSID().c_str(), WifiMgr::apPass());
        lv_obj_set_style_text_color(info, lv_color_hex(0xD29922), 0);
    } else if (wifi_on && WifiMgr::isConnected()) {
        lv_label_set_text_fmt(info, "ssid: %s", WiFi.SSID().c_str());
        lv_obj_set_style_text_color(info, lv_color_hex(0x8B949E), 0);
    } else {
        lv_label_set_text(info, "");
    }
    lv_obj_align(info, LV_ALIGN_TOP_MID, 0, 62);

    // 3 o dai (chạm bất kỳ đâu trên ô để bật/tắt): WiFi / Bluetooth / GPS
    const bool PW = screen_w() < 300;                       // man doc: IP nam dong thu 2 trong o WiFi
    const int ROW0 = PW ? 98 : 88, STEP = PW ? 62 : 50, RH = PW ? 54 : 44;

    lv_obj_t* r1 = make_toggle_row(ROW0, RH, "WiFi", wifi_on, wireless_on_wifi);
    lv_obj_t* ssid_l = lv_label_create(r1);
    if (!wifi_on) {
        lv_label_set_text(ssid_l, "Tắt");
        lv_obj_set_style_text_color(ssid_l, lv_color_hex(0x8B949E), 0);
    } else if (WifiMgr::isAPMode()) {
        lv_label_set_text_fmt(ssid_l, "IP: %s", WiFi.softAPIP().toString().c_str());
        lv_obj_set_style_text_color(ssid_l, lv_color_hex(0xD29922), 0);
    } else if (WifiMgr::isConnected()) {
        String ip = WifiMgr::localIP().toString();
        lv_label_set_text_fmt(ssid_l, "IP: %s", ip.c_str());
        lv_obj_set_style_text_color(ssid_l, lv_color_hex(0x3FB950), 0);
    } else {
        lv_label_set_text(ssid_l, "Đang kết nối...");
        lv_obj_set_style_text_color(ssid_l, lv_color_hex(0x8B949E), 0);
    }
    lv_label_set_long_mode(ssid_l, LV_LABEL_LONG_DOT);
    if (PW) { lv_obj_set_width(ssid_l, FW(296) - 20); lv_obj_align(ssid_l, LV_ALIGN_BOTTOM_LEFT, 0, 0); }
    else    { lv_obj_set_width(ssid_l, 150);          lv_obj_align(ssid_l, LV_ALIGN_LEFT_MID, 64, 0); }

    make_toggle_row(ROW0 + STEP,     RH, "Bluetooth", g_settings.bluetooth_enabled, wireless_on_bt);
    make_toggle_row(ROW0 + 2 * STEP, RH, "GPS",       g_settings.gps_enabled,       wireless_on_gps);
}

static void brightness_changed(lv_event_t* e) {
    int v = lv_slider_get_value(lv_event_get_target(e));
    g_settings.brightness = v;
    display_set_brightness(v);
    config_save_to_nvs();
}
static void build_brightness() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Độ sáng");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t* slider = lv_slider_create(page_screen);
    lv_obj_set_width(slider, FW(200));
    lv_obj_align(slider, LV_ALIGN_CENTER, 0, -10);
    lv_slider_set_range(slider, 10, 100);
    lv_slider_set_value(slider, g_settings.brightness, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, brightness_changed, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_t* val = lv_label_create(page_screen);
    lv_label_set_text_fmt(val, "%d %%", g_settings.brightness);
    lv_obj_align(val, LV_ALIGN_CENTER, 0, 30);
}

// ============== PAGE TAT NGUON ==============
static void build_poweroff() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Tắt nguồn");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t* hint = lv_label_create(page_screen);
    lv_label_set_text(hint, "Tắt màn hình, loa và nguồn GPS/MPU, thiết bị ngủ sâu. Nhấn BOOT để bật lại.");
    fit_hint(hint);
    lv_obj_set_style_text_font(hint, &vi_font_12, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x8B949E), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 70);
    lv_obj_t* b = lv_btn_create(page_screen);
    lv_obj_set_size(b, 180, 56);
    lv_obj_align(b, LV_ALIGN_CENTER, 0, 36);
    lv_obj_set_style_bg_color(b, lv_color_hex(0xDA3633), 0);
    lv_obj_t* bl = lv_label_create(b);
    lv_label_set_text(bl, LV_SYMBOL_POWER "  Tắt nguồn");
    lv_obj_set_style_text_font(bl, &vi_font_16, 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(b, [](lv_event_t*) {
        lv_obj_t* ov = lv_obj_create(lv_layer_top());
        lv_obj_set_size(ov, screen_w(), screen_h());
        lv_obj_set_style_bg_color(ov, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
        lv_obj_t* l = lv_label_create(ov);
        lv_label_set_text(l, "Đang tắt nguồn...");
        lv_obj_center(l);
        lv_refr_now(NULL);
        delay(800);
        power_shutdown();
    }, LV_EVENT_CLICKED, nullptr);
}

// ============== PAGE MAN HINH NGU ==============
static const uint16_t SLEEP_OPTS[6] = {15, 30, 60, 120, 300, 0};
static void sleep_changed(lv_event_t* e) {
    uint16_t i = lv_roller_get_selected(lv_event_get_target(e));
    if (i > 5) i = 2;
    g_settings.sleep_s = SLEEP_OPTS[i];
    screen_sleep_activity();
    config_save_to_nvs();
}
static void build_sleep() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Màn hình ngủ");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t* hint = lv_label_create(page_screen);
    lv_label_set_text(hint, "Tự tắt màn hình sau (chạm 2 lần để đánh thức; các dịch vụ nền vẫn chạy)");
    fit_hint(hint);
    lv_obj_set_style_text_font(hint, &vi_font_12, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x8B949E), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_t* r = lv_roller_create(page_screen);
    lv_roller_set_options(r, "15 giây\n30 giây\n1 phút\n2 phút\n5 phút\nKhông tắt", LV_ROLLER_MODE_NORMAL);
    lv_roller_set_visible_row_count(r, 4);
    lv_obj_set_width(r, 180);
    lv_obj_align(r, LV_ALIGN_BOTTOM_MID, 0, -20);
    uint16_t sel = 2;
    for (uint16_t i = 0; i < 6; i++) if (SLEEP_OPTS[i] == g_settings.sleep_s) sel = i;
    lv_roller_set_selected(r, sel, LV_ANIM_OFF);
    lv_obj_add_event_cb(r, sleep_changed, LV_EVENT_VALUE_CHANGED, nullptr);
}

// ============== PAGE XOAY MAN HINH ==============
static void rotate_changed(lv_event_t* e) {
    uint16_t i = lv_roller_get_selected(lv_event_get_target(e));
    if (i > 5) i = 0;
    g_settings.rot_mode = (uint8_t)i;
    config_save_to_nvs();
    autorotate_init();               // ap dung ngay (che do co dinh xoay luon, tu dong thi theo MPU)
}
static void build_rotate() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Xoay màn hình");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t* hint = lv_label_create(page_screen);
    lv_label_set_text(hint, "Tự động: xoay theo MPU (dọc chỉ ở Media / Audio FX, app khác chỉ ngang và lật 180). Bị ngược chiều: chọn \"Tự động đảo chiều\". Có thể bật/tắt ngay ở bảng cài đặt nhanh (vuốt xuống từ thanh trên).");
    fit_hint(hint);
    lv_obj_set_style_text_font(hint, &vi_font_12, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x8B949E), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_t* r = lv_roller_create(page_screen);
    lv_roller_set_options(r, "Tự động (MPU)\nTự động đảo chiều\nNgang\nNgang lật 180\nDọc (chỉ Media/Audio FX)\nDọc lật (chỉ Media/Audio FX)", LV_ROLLER_MODE_NORMAL);
    lv_roller_set_visible_row_count(r, 3);
    lv_obj_set_width(r, FW(200));
    lv_obj_align(r, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_roller_set_selected(r, g_settings.rot_mode > 5 ? 0 : g_settings.rot_mode, LV_ANIM_OFF);
    lv_obj_add_event_cb(r, rotate_changed, LV_EVENT_VALUE_CHANGED, nullptr);
}

// ============== PAGE VIEN CAM UNG ==============
static const uint8_t INSET_OPTS[7] = {0, 4, 8, 12, 16, 20, 24};
static void inset_changed(lv_event_t* e) {
    uint16_t i = lv_roller_get_selected(lv_event_get_target(e));
    if (i > 6) i = 3;
    g_settings.touch_inset = INSET_OPTS[i];
    config_save_to_nvs();
}
static void build_inset() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Viền cảm ứng");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t* hint = lv_label_create(page_screen);
    lv_label_set_text(hint, "Hộp che viền làm khó chạm sát mép? Tăng số này: vùng chạm giữa được kéo giãn ra sát mép (nút Back, thanh trên...). Có hiệu ngay.");
    fit_hint(hint);
    lv_obj_set_style_text_font(hint, &vi_font_12, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x8B949E), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_t* r = lv_roller_create(page_screen);
    lv_roller_set_options(r, "0 px (không)\n4 px\n8 px\n12 px\n16 px\n20 px\n24 px", LV_ROLLER_MODE_NORMAL);
    lv_roller_set_visible_row_count(r, 3);
    lv_obj_set_width(r, 180);
    lv_obj_align(r, LV_ALIGN_BOTTOM_MID, 0, -14);
    uint16_t sel = 3;
    for (uint16_t i = 0; i < 7; i++) if (INSET_OPTS[i] == g_settings.touch_inset) sel = i;
    lv_roller_set_selected(r, sel, LV_ANIM_OFF);
    lv_obj_add_event_cb(r, inset_changed, LV_EVENT_VALUE_CHANGED, nullptr);
}

// ============== PAGE XIAOZHI ==============
static lv_obj_t* xz_url_ta = nullptr; static lv_obj_t* xz_token_ta = nullptr;
static lv_obj_t* xz_port_ta = nullptr; static lv_obj_t* xz_path_ta = nullptr; static lv_obj_t* xz_mcp_ta = nullptr;
static void xiaozhi_save_cb(lv_event_t*) {
    if (xz_url_ta) strncpy(g_settings.xiaozhi.server_url, lv_textarea_get_text(xz_url_ta), sizeof(g_settings.xiaozhi.server_url) - 1);
    if (xz_token_ta) strncpy(g_settings.xiaozhi.token, lv_textarea_get_text(xz_token_ta), sizeof(g_settings.xiaozhi.token) - 1);
    if (xz_port_ta) g_settings.xiaozhi.port = (uint16_t)atoi(lv_textarea_get_text(xz_port_ta));
    if (xz_path_ta) strncpy(g_settings.xiaozhi.websocket_path, lv_textarea_get_text(xz_path_ta), sizeof(g_settings.xiaozhi.websocket_path) - 1);
    if (xz_mcp_ta) strncpy(g_settings.xiaozhi.mcp_endpoint, lv_textarea_get_text(xz_mcp_ta), sizeof(g_settings.xiaozhi.mcp_endpoint) - 1);
    config_save_to_nvs();
}
static void build_xiaozhi_config() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Cấu hình AI (XiaoZhi)");
    lv_obj_set_style_text_font(title, &vi_font_14, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_t* cont = lv_obj_create(page_screen);
    lv_obj_set_size(cont, FW(300), 180);
    lv_obj_align(cont, LV_ALIGN_TOP_MID, 0, 56);
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(cont, 4, 0);
    lv_obj_set_style_bg_opa(cont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(cont, 0, 0);
    lv_obj_set_style_text_color(cont, lv_color_hex(0xE6EDF3), 0);

    lv_obj_t* l1 = lv_label_create(cont); lv_label_set_text(l1, "Server URL (ws://...)"); lv_obj_set_style_text_font(l1, &vi_font_10, 0);
    xz_url_ta = lv_textarea_create(cont); lv_obj_set_size(xz_url_ta, FW(300) - 20, 32); lv_textarea_set_one_line(xz_url_ta, true); lv_textarea_set_text(xz_url_ta, g_settings.xiaozhi.server_url);
    lv_obj_t* l2 = lv_label_create(cont); lv_label_set_text(l2, "Token"); lv_obj_set_style_text_font(l2, &vi_font_10, 0);
    xz_token_ta = lv_textarea_create(cont); lv_obj_set_size(xz_token_ta, FW(300) - 20, 32); lv_textarea_set_one_line(xz_token_ta, true); lv_textarea_set_password_mode(xz_token_ta, true); lv_textarea_set_text(xz_token_ta, g_settings.xiaozhi.token);
    lv_obj_t* l3 = lv_label_create(cont); lv_label_set_text(l3, "Port"); lv_obj_set_style_text_font(l3, &vi_font_10, 0);
    xz_port_ta = lv_textarea_create(cont); lv_obj_set_size(xz_port_ta, 100, 32); lv_textarea_set_one_line(xz_port_ta, true); char pb[8]; snprintf(pb, sizeof(pb), "%u", g_settings.xiaozhi.port); lv_textarea_set_text(xz_port_ta, pb);
    lv_obj_t* l4 = lv_label_create(cont); lv_label_set_text(l4, "WebSocket Path"); lv_obj_set_style_text_font(l4, &vi_font_10, 0);
    xz_path_ta = lv_textarea_create(cont); lv_obj_set_size(xz_path_ta, FW(300) - 20, 32); lv_textarea_set_one_line(xz_path_ta, true); lv_textarea_set_text(xz_path_ta, g_settings.xiaozhi.websocket_path);

    lv_obj_t* btn = lv_btn_create(page_screen); lv_obj_set_size(btn, 100, 36); lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -8); lv_obj_set_style_bg_color(btn, lv_color_hex(0x238636), 0);
    lv_obj_t* bl = lv_label_create(btn); lv_label_set_text(bl, "Lưu"); lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*) {
        xiaozhi_save_cb(NULL);
        lv_obj_t* toast = lv_label_create(lv_scr_act()); lv_label_set_text(toast, "Đã lưu!"); lv_obj_set_style_text_color(toast, lv_color_hex(0x3FB950), 0);
        lv_obj_align(toast, LV_ALIGN_TOP_MID, 0, 44);
        lv_timer_create([](lv_timer_t* t){ lv_obj_del((lv_obj_t*)t->user_data); }, 1500, toast);
    }, LV_EVENT_CLICKED, NULL);
}

// ============== PAGE MAT KHAU WEB (chi ngang; ban phim phu toan man hinh) ==============
// s_want_webpass: dung lai giao dien do doi huong -> onEnter ve thang trang nay
static lv_obj_t *wp_title = nullptr, *wp_hint = nullptr, *wp_back = nullptr, *wp_kb = nullptr;
static void wp_show_kb(bool on) {
    if (!web_pass_ta || !wp_kb) return;
    if (on) { lv_obj_add_flag(wp_title, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(wp_hint, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(wp_back, LV_OBJ_FLAG_HIDDEN);
              lv_obj_clear_flag(wp_kb, LV_OBJ_FLAG_HIDDEN); lv_obj_align(web_pass_ta, LV_ALIGN_TOP_MID, 0, 32); }
    else    { lv_obj_add_flag(wp_kb, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(wp_title, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(wp_hint, LV_OBJ_FLAG_HIDDEN);
              lv_obj_clear_flag(wp_back, LV_OBJ_FLAG_HIDDEN); lv_obj_align(web_pass_ta, LV_ALIGN_TOP_MID, 0, 90); }
}
static void build_webpass() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    wp_back = make_back_btn(page_screen, [](lv_event_t*) {
        lv_obj_t* old = page_screen;
        autorotate_force_land(false);                    // co the dung lai Cai dat (ve menu goc)
        if (page_screen == old) { del_page_deferred(); build_root(); }
    });
    wp_title = lv_label_create(page_screen);
    lv_label_set_text(wp_title, "Mật khẩu trang web");
    lv_obj_set_style_text_font(wp_title, &vi_font_16, 0);
    lv_obj_align(wp_title, LV_ALIGN_TOP_MID, 0, 36);
    wp_hint = lv_label_create(page_screen);
    lv_label_set_text(wp_hint, "Tên đăng nhập: admin  -  để trống = tắt. Chạm vào ô bên dưới để nhập, bấm nút OK trên bàn phím để lưu.");
    fit_hint(wp_hint);
    lv_obj_set_style_text_align(wp_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(wp_hint, &vi_font_10, 0);
    lv_obj_set_style_text_color(wp_hint, lv_color_hex(0x8B949E), 0);
    lv_obj_align(wp_hint, LV_ALIGN_TOP_MID, 0, 62);
    web_pass_ta = lv_textarea_create(page_screen);
    lv_obj_set_size(web_pass_ta, screen_w() - 16, 36);
    lv_obj_align(web_pass_ta, LV_ALIGN_TOP_MID, 0, 90);
    lv_textarea_set_one_line(web_pass_ta, true);
    lv_textarea_set_max_length(web_pass_ta, 20);
    lv_textarea_set_text(web_pass_ta, g_settings.web_pass);
    wp_kb = lv_keyboard_create(page_screen);
    lv_obj_set_size(wp_kb, screen_w(), screen_h() - 74);          // ben duoi o nhap (o nhap nam duoi thanh trang thai)
    lv_obj_set_style_pad_all(wp_kb, 2, 0); lv_obj_set_style_pad_column(wp_kb, 2, LV_PART_MAIN); lv_obj_set_style_pad_row(wp_kb, 3, LV_PART_MAIN);   // phim rong hon
    lv_obj_align(wp_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(wp_kb, web_pass_ta);
    lv_btnmatrix_set_btn_ctrl_all(wp_kb, (lv_btnmatrix_ctrl_t)(LV_BTNMATRIX_CTRL_NO_REPEAT | LV_BTNMATRIX_CTRL_CLICK_TRIG));   // 1 cham = 1 ky tu (khong lap khi giu, tinh khi nha tay)
    lv_obj_add_event_cb(web_pass_ta, [](lv_event_t*) {   // chong doi phim: cham 1 lan ra nhieu ky tu -> bo ky tu den trong 150 ms sau ky tu truoc
        static uint32_t last = 0; uint32_t n = lv_tick_get();
        bool dup = last && n - last < 200; last = n; if (dup) lv_textarea_set_insert_replace(web_pass_ta, "");   // cap nhat moc ca khi bo: chuoi nay lien tuc chi con 1 ky tu
    }, LV_EVENT_INSERT, NULL);
    lv_obj_add_flag(wp_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(web_pass_ta, [](lv_event_t*) { wp_show_kb(true); }, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(wp_kb, [](lv_event_t* e) {
        lv_event_code_t c = lv_event_get_code(e);
        if (c != LV_EVENT_READY && c != LV_EVENT_CANCEL) return;   // chi dong ban phim khi bam OK / huy (khong phai moi su kien ve/cham)
        if (c == LV_EVENT_READY) {
            strncpy(g_settings.web_pass, lv_textarea_get_text(web_pass_ta), sizeof(g_settings.web_pass) - 1);
            g_settings.web_pass[sizeof(g_settings.web_pass) - 1] = 0;
            config_save_to_nvs();
            lv_label_set_text(wp_hint, g_settings.web_pass[0] ? "Đã lưu mật khẩu." : "Đã lưu: tắt mật khẩu.");
        }
        wp_show_kb(false);
    }, LV_EVENT_ALL, NULL);
}

// ============== PAGE FACTORY RESET ==============
static void build_factory_reset() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Khôi phục cài đặt gốc");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t* warn = lv_label_create(page_screen);
    lv_label_set_text(warn, "Thao tác này sẽ xóa toàn bộ cài đặt WiFi, thông tin cá nhân, và khôi phục trạng thái mặc định. Cấu hình XiaoZhi được giữ lại.\n\nBạn có chắc chắn?");
    fit_hint(warn);
    lv_obj_set_style_text_align(warn, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(warn, &vi_font_12, 0);
    lv_obj_set_style_text_color(warn, lv_color_hex(0x8B949E), 0);
    lv_obj_align(warn, LV_ALIGN_CENTER, 0, 0);

    lv_obj_t* btn = lv_btn_create(page_screen);
    lv_obj_set_size(btn, 160, 44);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xDA3633), 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, "Xóa và khôi phục");
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*) {
        config_factory_reset_keep_xiaozhi();
        esp_restart();
    }, LV_EVENT_CLICKED, NULL);
}

// ============== PAGE PERFORMANCE ==============
static void build_performance() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Hiệu suất");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t* info = lv_label_create(page_screen);
    char buf[256];
    snprintf(buf, sizeof(buf),
        "Heap free: %u bytes\nHeap min: %u bytes\nPSRAM free: %u bytes\nPSRAM total: %u bytes\nCPU freq: %u MHz",
        (unsigned)ESP.getFreeHeap(),
        (unsigned)ESP.getMinFreeHeap(),
        (unsigned)ESP.getFreePsram(),
        (unsigned)ESP.getPsramSize(),
        (unsigned)getCpuFrequencyMhz());
    lv_label_set_text(info, buf);
    lv_obj_set_style_text_font(info, &vi_font_12, 0);
    lv_obj_align(info, LV_ALIGN_TOP_LEFT, 20, 84);
}

// ============== PAGE LOG ==============
static lv_obj_t* log_list = nullptr;
static lv_obj_t* log_title = nullptr;

static void log_fill() {
    if (!log_list) return;
    lv_obj_clean(log_list);
    int n = applog_count();
    // loi len dau, ok o duoi
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < n; i++) {
            const char *tag, *msg; bool ok;
            if (!applog_get(i, &tag, &msg, &ok)) continue;
            if ((pass == 0) == ok) continue;      // pass 0: chi loi; pass 1: chi ok
            lv_obj_t* row = lv_obj_create(log_list);
            lv_obj_set_size(row, FW(288), LV_SIZE_CONTENT);
            lv_obj_set_style_bg_color(row, lv_color_hex(ok ? 0x161B22 : 0x3A1D1D), 0);
            lv_obj_set_style_border_width(row, 0, 0);
            lv_obj_set_style_radius(row, 6, 0);
            lv_obj_set_style_pad_all(row, 5, 0);
            lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_t* l = lv_label_create(row);
            lv_obj_set_width(l, FW(288) - 12);
            lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
            lv_obj_set_style_text_font(l, &vi_font_12, 0);
            lv_obj_set_style_text_color(l, lv_color_hex(ok ? 0x3FB950 : 0xFF7B72), 0);
            lv_label_set_text_fmt(l, "%s ..... %s", tag, msg);
        }
    }
    if (n == 0) {
        lv_obj_t* l = lv_label_create(log_list);
        lv_label_set_text(l, "Chưa có mục nào");
        lv_obj_set_style_text_color(l, lv_color_hex(0x8B949E), 0);
    }
    if (log_title) {
        int e = applog_error_count();
        if (e) lv_label_set_text_fmt(log_title, "Log (%d lỗi)", e); else lv_label_set_text(log_title, "Log");
    }
}

static void build_log() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { log_list = nullptr; log_title = nullptr; del_page_deferred(); build_diagnostics(); });
    log_title = lv_label_create(page_screen);
    lv_label_set_text(log_title, "Log");
    lv_obj_set_style_text_font(log_title, &vi_font_16, 0);
    lv_obj_align(log_title, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t* clr = lv_btn_create(page_screen);
    lv_obj_set_size(clr, 78, 32);
    lv_obj_align(clr, LV_ALIGN_TOP_RIGHT, -8, 32);
    lv_obj_set_style_bg_color(clr, lv_color_hex(0xDA3633), 0);
    lv_obj_t* cl = lv_label_create(clr);
    lv_label_set_text(cl, LV_SYMBOL_TRASH " Xóa hết");
    lv_obj_set_style_text_font(cl, &vi_font_12, 0);
    lv_obj_center(cl);
    lv_obj_add_event_cb(clr, [](lv_event_t*) { applog_clear_all(); log_fill(); }, LV_EVENT_CLICKED, nullptr);

    log_list = lv_obj_create(page_screen);
    lv_obj_set_size(log_list, FW(304), screen_h() - 70 - 8);
    lv_obj_align(log_list, LV_ALIGN_TOP_MID, 0, 70);
    lv_obj_set_style_bg_opa(log_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(log_list, 0, 0);
    lv_obj_set_style_pad_all(log_list, 2, 0);
    lv_obj_set_flex_flow(log_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(log_list, 4, 0);
    lv_obj_set_scroll_dir(log_list, LV_DIR_VER);
    log_fill();
}

// ============== PAGE LIBRARY (xem / xoa file tren the SD) ==============
#define LIB_PAGE 12          // so dong moi trang (it doi tuong LVGL -> khong het RAM)
#define LIB_MAX_ROWS LIB_PAGE
static int lib_page = 0;
static bool lib_more = false;
static lv_obj_t* lib_page_lbl = nullptr;
static lv_obj_t* lib_list = nullptr;
static lv_obj_t* lib_info = nullptr;
static char lib_path[160] = "/";
static char lib_pending[200] = "";

static void lib_fill();

static void lib_fmt_size(char* out, size_t n, uint64_t b) {
    if (b >= 1024ULL * 1024ULL * 1024ULL) snprintf(out, n, "%.1f GB", b / 1073741824.0);
    else if (b >= 1024ULL * 1024ULL)      snprintf(out, n, "%.1f MB", b / 1048576.0);
    else if (b >= 1024ULL)                snprintf(out, n, "%u KB", (unsigned)(b / 1024ULL));
    else                                  snprintf(out, n, "%u B", (unsigned)b);
}

static String lib_join(const String& dir, const String& name) {
    if (name.startsWith("/")) return name;
    return (dir == "/") ? ("/" + name) : (dir + "/" + name);
}

static void lib_remove_rec(const String& p, int depth) {
    File f = SD_MMC.open(p);
    if (!f) return;
    if (!f.isDirectory()) { f.close(); SD_MMC.remove(p); return; }
    String names[48]; int cnt = 0;
    bool more = true; int guard = 0;
    while (more && guard++ < 40) {                          // lap den khi thu muc rong (moi lan toi da 48 muc)
        cnt = 0;
        f.rewindDirectory();
        File c = f.openNextFile();
        while (c && cnt < 48) { names[cnt++] = String(c.name()); c.close(); c = f.openNextFile(); }
        if (c) c.close();
        for (int i = 0; i < cnt; i++) {
            String cp = lib_join(p, names[i]);
            if (depth < 4) lib_remove_rec(cp, depth + 1);
            else SD_MMC.remove(cp);
        }
        more = (cnt == 48);
    }
    f.close();
    SD_MMC.rmdir(p);
}

static void lib_confirm_cb(lv_event_t* e) {
    lv_obj_t* mb = lv_event_get_current_target(e);
    if (lv_msgbox_get_active_btn(mb) == 0) {
        lib_remove_rec(String(lib_pending), 0);
        applog_set("thư viện", true, "đã xóa %s", lib_pending);
        lib_fill();
    }
    lv_msgbox_close_async(mb);
}
static void lib_del_cb(lv_event_t* e) {
    lv_obj_t* btn = lv_event_get_target(e);
    lv_obj_t* row = lv_obj_get_parent(btn);
    lv_obj_t* nm = lv_obj_get_child(row, 0);
    String full = lib_join(String(lib_path), String(lv_obj_get_user_data(nm) ? (const char*)lv_obj_get_user_data(nm) : ""));
    strlcpy(lib_pending, full.c_str(), sizeof(lib_pending));
    static char msg[240];
    snprintf(msg, sizeof(msg), "Xóa %s ?\nKhông thể khôi phục.", lib_pending);
    static const char* btns[] = { "Xóa", "Hủy", "" };
    lv_obj_t* mb = lv_msgbox_create(NULL, "Xóa file", msg, btns, false);
    lv_obj_set_width(mb, FW(280));
    lv_obj_add_event_cb(mb, lib_confirm_cb, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_center(mb);
}
static void lib_enter_dir_cb(lv_event_t* e) {
    lv_obj_t* row = lv_event_get_target(e);
    lv_obj_t* nm = lv_obj_get_child(row, 0);
    const char* name = (const char*)lv_obj_get_user_data(nm);
    if (!name) return;
    String full = lib_join(String(lib_path), String(name));
    strlcpy(lib_path, full.c_str(), sizeof(lib_path));
    lib_page = 0;
    lib_fill();
}

// ten luu trong bo nho tinh (user_data cua label); toi da LIB_MAX_ROWS ten
static char lib_names[LIB_MAX_ROWS][48];

static void lib_fill() {
    if (!lib_list) return;
    lv_obj_clean(lib_list);
    if (!sd_mounted() && !sd_mount()) {
        lv_label_set_text_fmt(lib_info, "Thẻ nhớ: %s", sd_error());
        return;
    }
    char t[24], buf[200];
    lib_fmt_size(t, sizeof(t), SD_MMC.cardSize());     // cardSize() tuc thi; usedBytes()/totalBytes() quet FAT rat lau
    snprintf(buf, sizeof(buf), "%s   (thẻ %s)", lib_path, t);
    lv_label_set_text(lib_info, buf);
    lib_more = false;

    int shown = 0;
    int idx_all = 0;                         // chi so tuyet doi cua muc dang duyet
    const int first = lib_page * LIB_PAGE, last = first + LIB_PAGE;   // [first, last)
    // len thu muc cha
    if (strcmp(lib_path, "/") != 0) {
        lv_obj_t* up = lv_btn_create(lib_list);
        lv_obj_set_size(up, FW(288), 30);
        lv_obj_set_style_bg_color(up, lv_color_hex(0x30363D), 0);
        lv_obj_t* ul = lv_label_create(up);
        lv_obj_set_style_text_color(ul, lv_color_hex(0xE6EDF3), 0);
        lv_label_set_text(ul, LV_SYMBOL_LEFT "  ..");
        lv_obj_center(ul);
        lv_obj_add_event_cb(up, [](lv_event_t*) {
            char* sl = strrchr(lib_path, '/');
            if (sl && sl != lib_path) *sl = 0; else strcpy(lib_path, "/");
            lib_page = 0;
            lib_fill();
        }, LV_EVENT_CLICKED, nullptr);
    }
    File dir = SD_MMC.open(lib_path);
    if (!dir || !dir.isDirectory()) { if (dir) dir.close(); strcpy(lib_path, "/"); return; }
    for (int pass = 0; pass < 2 && !lib_more; pass++) {
        dir.rewindDirectory();
        File c = dir.openNextFile();
        while (c && !lib_more) {
            bool isdir = c.isDirectory();
            String nm = String(c.name());
            int sl = nm.lastIndexOf('/'); if (sl >= 0) nm = nm.substring(sl + 1);
            uint64_t sz = c.size();
            c.close();
            if (nm.length() && nm != "System Volume Information" && ((pass == 0) == isdir)) {
                int my = idx_all++;
                if (my >= last) { lib_more = true; break; }
                if (my < first) { c = dir.openNextFile(); continue; }
                strlcpy(lib_names[shown], nm.c_str(), sizeof(lib_names[shown]));
                lv_obj_t* row = lv_obj_create(lib_list);
                lv_obj_set_size(row, FW(288), 36);
                lv_obj_set_style_bg_color(row, lv_color_hex(isdir ? 0x1C2A3F : 0x161B22), 0);
                lv_obj_set_style_border_width(row, 0, 0);
                lv_obj_set_style_radius(row, 6, 0);
                lv_obj_set_style_pad_all(row, 0, 0);
                lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_t* l = lv_label_create(row);
                lv_obj_set_width(l, 176);
                lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
                lv_obj_set_style_text_font(l, &vi_font_12, 0);
                lv_obj_set_style_text_color(l, lv_color_hex(isdir ? 0x79C0FF : 0xE6EDF3), 0);   // lv_obj_create khong ke thua mau chu tu man hinh
                lv_label_set_text_fmt(l, "%s %s", isdir ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE, lib_names[shown]);
                lv_obj_align(l, LV_ALIGN_LEFT_MID, 8, 0);
                lv_obj_set_user_data(l, lib_names[shown]);
                if (!isdir) {
                    char sb[24]; lib_fmt_size(sb, sizeof(sb), sz);
                    lv_obj_t* s2 = lv_label_create(row);
                    lv_label_set_text(s2, sb);
                    lv_obj_set_style_text_font(s2, &vi_font_12, 0);
                    lv_obj_set_style_text_color(s2, lv_color_hex(0x8B949E), 0);
                    lv_obj_align(s2, LV_ALIGN_RIGHT_MID, -46, 0);
                } else {
                    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
                    lv_obj_add_event_cb(row, lib_enter_dir_cb, LV_EVENT_CLICKED, nullptr);
                }
                lv_obj_t* del = lv_btn_create(row);
                lv_obj_set_size(del, 34, 26);
                lv_obj_align(del, LV_ALIGN_RIGHT_MID, -4, 0);
                lv_obj_set_style_bg_color(del, lv_color_hex(0xDA3633), 0);
                lv_obj_t* dl = lv_label_create(del);
                lv_label_set_text(dl, LV_SYMBOL_TRASH);
                lv_obj_center(dl);
                lv_obj_add_event_cb(del, lib_del_cb, LV_EVENT_CLICKED, nullptr);
                shown++;
            }
            c = dir.openNextFile();
        }
        if (c) c.close();
    }
    dir.close();
    if (lib_page_lbl) lv_label_set_text_fmt(lib_page_lbl, "%d", lib_page + 1);
    if (shown == 0) {
        lv_obj_t* l = lv_label_create(lib_list);
        lv_label_set_text(l, "Thư mục trống");
        lv_obj_set_style_text_color(l, lv_color_hex(0x8B949E), 0);
    }
}

static void build_library() {
    page_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(page_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(page_screen, lv_color_hex(0xE6EDF3), 0);
    lv_scr_load(page_screen);
    make_back_btn(page_screen, [](lv_event_t*) { lib_list = nullptr; lib_info = nullptr; lib_page_lbl = nullptr; del_page_deferred(); build_root(); });
    lv_obj_t* title = lv_label_create(page_screen);
    lv_label_set_text(title, "Thư viện");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t* sp = lv_btn_create(page_screen);                       // do toc do the SD
    lv_obj_set_size(sp, 78, 26);
    lv_obj_align(sp, LV_ALIGN_TOP_RIGHT, -8, 32);
    lv_obj_t* spl = lv_label_create(sp);
    lv_label_set_text(spl, "Tốc độ SD"); lv_obj_set_style_text_font(spl, &vi_font_12, 0); lv_obj_center(spl);
    lv_obj_add_event_cb(sp, [](lv_event_t*) {
        if (lib_info) { lv_label_set_text(lib_info, "Đang đo tốc độ thẻ..."); lv_refr_now(NULL); }
        SdBench r; bool ok = sd_benchmark(&r, 2048);
        static char msg[160];
        if (r.w_kbs > 0 || r.r_kbs > 0) snprintf(msg, sizeof(msg), "Chế độ: %s\nGhi: %.2f MB/s\nĐọc: %.2f MB/s%s", r.mode, r.w_kbs / 1024.0f, r.r_kbs / 1024.0f, ok ? "" : "\n(có lỗi khi đo)");
        else snprintf(msg, sizeof(msg), "Không đo được: %s", sd_error());
        static const char* btns[] = { "OK", "" };
        lv_obj_t* mb = lv_msgbox_create(NULL, "Tốc độ thẻ SD", msg, btns, false);
        lv_obj_set_width(mb, FW(260));
        lv_obj_add_event_cb(mb, [](lv_event_t* e) { lv_msgbox_close_async(lv_event_get_current_target(e)); }, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_center(mb);
        if (lib_info) lib_fill();
    }, LV_EVENT_CLICKED, nullptr);

    lib_info = lv_label_create(page_screen);
    lv_obj_set_width(lib_info, screen_w() - 100);
    lv_label_set_long_mode(lib_info, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(lib_info, &vi_font_12, 0);
    lv_obj_set_style_text_color(lib_info, lv_color_hex(0x8B949E), 0);
    lv_obj_align(lib_info, LV_ALIGN_TOP_LEFT, 10, 72);

    // chuyen trang: < n >
    for (int k = 0; k < 2; k++) {
        lv_obj_t* b = lv_btn_create(page_screen);
        lv_obj_set_size(b, 30, 24);
        lv_obj_align(b, LV_ALIGN_TOP_RIGHT, k ? -8 : -70, 64);
        lv_obj_t* l = lv_label_create(b);
        lv_label_set_text(l, k ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, [](lv_event_t* e) {
            bool next = (bool)(intptr_t)lv_event_get_user_data(e);
            if (next) { if (lib_more) lib_page++; else return; }
            else { if (lib_page > 0) lib_page--; else return; }
            lib_fill();
        }, LV_EVENT_CLICKED, (void*)(intptr_t)k);
    }
    lib_page_lbl = lv_label_create(page_screen);
    lv_label_set_text(lib_page_lbl, "1");
    lv_obj_set_style_text_font(lib_page_lbl, &vi_font_14, 0);
    lv_obj_align(lib_page_lbl, LV_ALIGN_TOP_RIGHT, -45, 68);

    lib_list = lv_obj_create(page_screen);
    lv_obj_set_size(lib_list, FW(304), screen_h() - 88 - 8);
    lv_obj_align(lib_list, LV_ALIGN_TOP_MID, 0, 88);
    lv_obj_set_style_bg_opa(lib_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(lib_list, 0, 0);
    lv_obj_set_style_pad_all(lib_list, 2, 0);
    lv_obj_set_flex_flow(lib_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(lib_list, 4, 0);
    lv_obj_set_scroll_dir(lib_list, LV_DIR_VER);
    strcpy(lib_path, "/");
    lib_page = 0;
    lib_fill();
}

// ============== CLEANUP ==============
static void cleanup_page_state() {
    page_screen = nullptr;
    g_slideshow_sec_label = nullptr;
    log_list = nullptr; log_title = nullptr; lib_list = nullptr; lib_info = nullptr; lib_page_lbl = nullptr;
    xz_url_ta = nullptr;
    xz_token_ta = nullptr;
    xz_port_ta = nullptr;
    xz_path_ta = nullptr; web_pass_ta = nullptr;
    xz_mcp_ta = nullptr;
}

// ============== SETTINGS APP LIFECYCLE ==============
void SettingsApp::onCreate() {}
void SettingsApp::onDestroy() {}
void SettingsApp::onEnter() {
    page_screen = nullptr;
    g_slideshow_sec_label = nullptr;
    xz_url_ta = nullptr; xz_token_ta = nullptr; xz_port_ta = nullptr;
    xz_path_ta = nullptr; xz_mcp_ta = nullptr; web_pass_ta = nullptr;
    if (s_want_webpass) { s_want_webpass = false; build_webpass(); } else build_root();
}
void SettingsApp::onExit() {
    lv_obj_t* old = page_screen;
    cleanup_page_state();
    if (old) lv_obj_del_async(old);   // man hinh Home da duoc load truoc khi onExit chay
}