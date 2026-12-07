#include "upload.h"
#include "web_server.h"
#include "wifi_manager.h"
#include "config.h"
#include <WiFi.h>
#include "display.h"
#include "vi_font.h"

UploadApp uploadApp;

void UploadApp::onCreate() {}
void UploadApp::onDestroy() {}

void UploadApp::on_toggle(lv_event_t*) { uploadApp.toggle_ = true; }

static lv_obj_t* mk_label(lv_obj_t* parent, const lv_font_t* font, uint32_t col, int y) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_width(l, screen_w() - 24);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_height(l, lv_font_get_line_height(font) + 2);   // 1 dong: khong xuong dong de chong len nhau
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

void UploadApp::onEnter() {
    toggle_ = false; last_ui_ = 0;
    web_server_set_upload_mode(true);                    // bat web + WiFi toc do cao + dem ghi

    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);
    wallpaper_create(screen_, wp_);

    lv_obj_t* panel = lv_obj_create(screen_);
    lv_obj_set_size(panel, screen_w() - 8, 176); lv_obj_set_pos(panel, 4, 60);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_70, 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_radius(panel, 14, 0);
    lv_obj_set_style_pad_all(panel, 0, 0);
    lv_obj_clear_flag(panel, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));

    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 64, 28); lv_obj_set_pos(btn, 4, 28);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x000000), 0); lv_obj_set_style_bg_opa(btn, LV_OPA_40, 0);
    lv_obj_set_style_radius(btn, 14, 0); lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_color(bl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*) { closeApp(); }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* title = lv_label_create(screen_);
    lv_label_set_text(title, "Tải lên");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_color(title, lv_color_hex(0x000000), 0); lv_obj_set_style_bg_opa(title, LV_OPA_40, 0);
    lv_obj_set_style_radius(title, 10, 0); lv_obj_set_style_pad_hor(title, 12, 0); lv_obj_set_style_pad_ver(title, 3, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 28);

    info_  = mk_label(screen_, &vi_font_12, 0xB8C4D0, 68);
    ip_    = mk_label(screen_, &vi_font_16, 0x7EE787, 88);
    bar_   = lv_bar_create(screen_);
    lv_obj_set_size(bar_, screen_w() - 28, 12); lv_obj_align(bar_, LV_ALIGN_TOP_MID, 0, 122);
    lv_bar_set_range(bar_, 0, 100);
    lv_obj_set_style_bg_color(bar_, lv_color_hex(0x30363D), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar_, lv_color_hex(0x3FB950), LV_PART_INDICATOR);
    file_  = mk_label(screen_, &vi_font_12, 0xE6EDF3, 142);
    speed_ = mk_label(screen_, &vi_font_12, 0xE3B341, 160);

    lv_obj_t* tb = lv_btn_create(screen_);
    lv_obj_set_size(tb, screen_w() - 28, 34); lv_obj_align(tb, LV_ALIGN_TOP_MID, 0, 190);
    lv_obj_set_style_bg_color(tb, lv_color_hex(0x1F6FEB), 0);
    lv_obj_set_style_radius(tb, 10, 0); lv_obj_set_style_shadow_width(tb, 0, 0);
    btn_lbl_ = lv_label_create(tb);
    lv_obj_set_style_text_font(btn_lbl_, &vi_font_12, 0);
    lv_label_set_long_mode(btn_lbl_, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(btn_lbl_, screen_w() - 40);
    lv_obj_set_style_text_align(btn_lbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(btn_lbl_);
    lv_obj_add_event_cb(tb, on_toggle, LV_EVENT_CLICKED, NULL);
    refresh();
}

void UploadApp::onExit() {
    toggle_ = false;
    WifiMgr::setDirectAP(false);                         // tra WiFi ve router
    web_server_set_upload_mode(false);                   // xoa tep dang do, tat web, tra che do tiet kiem dien
    ip_ = info_ = bar_ = file_ = speed_ = btn_lbl_ = nullptr;
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    wallpaper_free(wp_);
}

void UploadApp::refresh() {
    if (!screen_) return;
    const UploadStat& st = web_server_upload_stat();
    bool direct = WifiMgr::isDirectAP();
    bool ap = direct || (WifiMgr::isAPMode() && !WifiMgr::isConnected());
    char b[96];
    if (ap) {
        snprintf(b, sizeof(b), "WiFi: smart display  /  MK: %s", WifiMgr::apPass());
        lv_label_set_text(info_, b);
        snprintf(b, sizeof(b), "http://%s", WifiMgr::getAPIP().c_str());
        lv_label_set_text(ip_, b);
    } else if (WifiMgr::isConnected()) {
        snprintf(b, sizeof(b), "Router: %s", WifiMgr::getCurrentSsid().c_str());
        lv_label_set_text(info_, b);
        snprintf(b, sizeof(b), "http://%s", WifiMgr::localIP().toString().c_str());
        lv_label_set_text(ip_, b);
    } else {
        lv_label_set_text(info_, g_settings.wifi_enabled ? "Đang kết nối WiFi router..." : "WiFi đang tắt (bật ở thanh trạng thái)");
        lv_label_set_text(ip_, "--");
    }
    lv_label_set_text(btn_lbl_, direct ? "Về WiFi router" : (screen_w() < 300 ? "WiFi trực tiếp (nhanh nhất)" : "WiFi trực tiếp (ESP tự phát, nhanh nhất)"));

    if (st.active) {
        int pct = st.total ? (int)((uint64_t)st.bytes * 100 / st.total) : 0;
        lv_bar_set_value(bar_, pct, LV_ANIM_OFF);
        if (st.total) snprintf(b, sizeof(b), "%s  %d%%  (%u/%u KB)", st.name, pct, (unsigned)(st.bytes / 1024), (unsigned)(st.total / 1024));
        else snprintf(b, sizeof(b), "%s  (đang nhận)", st.name);
        lv_label_set_text(file_, b);
    } else {
        lv_bar_set_value(bar_, 0, LV_ANIM_OFF);
        lv_label_set_text(file_, "Sẵn sàng - chọn tệp trong trang web");
    }
    if (st.kbps >= 1024) snprintf(b, sizeof(b), "%u.%u MB/s   Xong: %u   Hủy: %u", (unsigned)(st.kbps / 1024), (unsigned)((st.kbps % 1024) * 10 / 1024), (unsigned)st.files_done, (unsigned)st.aborted);
    else snprintf(b, sizeof(b), "%u KB/s   Xong: %u   Hủy: %u", (unsigned)st.kbps, (unsigned)st.files_done, (unsigned)st.aborted);
    lv_label_set_text(speed_, b);
}

void UploadApp::onUpdate() {
    if (!screen_) return;
    if (toggle_) {
        toggle_ = false;
        WifiMgr::setDirectAP(!WifiMgr::isDirectAP());
        web_server_init();                               // dam bao web chay lai tren mang moi
        last_ui_ = 0;
    }
    uint32_t now = millis();
    if (now - last_ui_ < 400) return;
    last_ui_ = now;
    refresh();
}
