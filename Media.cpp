#include "media.h"
#include "config.h"
#include "display.h"
#include "vi_font.h"

MediaApp mediaApp;

void MediaApp::onCreate() {}
void MediaApp::onDestroy() {}

void MediaApp::on_row(lv_event_t* e) {
    AppId id = (AppId)(intptr_t)lv_event_get_user_data(e);
    openApp(id);
}

void MediaApp::onEnter() {
    const int W = screen_w(), H = screen_h();
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    lv_obj_t* btn = lv_btn_create(screen_);                  // Back (duoi thanh trang thai)
    lv_obj_set_size(btn, 60, 32);
    lv_obj_align(btn, LV_ALIGN_TOP_LEFT, 8, 32);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*) { closeApp(); }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* title = lv_label_create(screen_);
    lv_label_set_text(title, "Media");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t* list = lv_obj_create(screen_);                 // danh sach cuon doc, rong theo man hinh
    lv_obj_set_size(list, W - 12, H - 70);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 68);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(list, 6, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);

    struct Item { AppId id; const char* name; const char* sym; uint32_t col; };
    static const Item items[5] = {
        {APP_PHOTO,    "Ảnh",      LV_SYMBOL_IMAGE,    0x8957E5},
        {APP_VIDEO,    "Video",    LV_SYMBOL_PLAY,     0xD29922},
        {APP_MUSIC,    "Nhạc",     LV_SYMBOL_AUDIO,    0xDA3633},
        {APP_RECORDER, "Ghi âm",   LV_SYMBOL_BELL,     0x238636},
        {APP_AUDIOFX,  "Audio FX", LV_SYMBOL_SETTINGS, 0x1F6FEB},
    };
    for (int i = 0; i < 5; i++) {
        lv_obj_t* row = lv_btn_create(list);
        lv_obj_set_size(row, lv_pct(100), 44);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x21262D), 0);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_shadow_width(row, 0, 0);
        lv_obj_t* ic = lv_label_create(row);
        lv_label_set_text(ic, items[i].sym);
        lv_obj_set_style_text_color(ic, lv_color_hex(items[i].col), 0);
        lv_obj_set_style_text_font(ic, &vi_font_16, 0);
        lv_obj_align(ic, LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_t* nm = lv_label_create(row);
        lv_label_set_text(nm, items[i].name);
        lv_obj_set_style_text_font(nm, &vi_font_14, 0);
        lv_obj_align(nm, LV_ALIGN_LEFT_MID, 40, 0);
        lv_obj_add_event_cb(row, on_row, LV_EVENT_CLICKED, (void*)(intptr_t)items[i].id);
    }
}

void MediaApp::onExit() {
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
}
