#include "home.h"
#include "config.h"
#include <cstdio>
#include <LittleFS.h>
#include <JPEGDEC.h>
#include <esp_heap_caps.h>
#include <Preferences.h>
#include "screen_sleep.h"
#include "display.h"
#include "vi_font.h"

HomeApp homeApp;

// ---- Anh nen dung chung: giai ma JPEG (LittleFS) vao bo dem RGB565 trong PSRAM ----
static JPEGDEC       bg_jpeg;
static uint8_t*      bg_dec_target = nullptr;     // bo dem dang giai ma

static void* bgOpen(const char* fn, int32_t* sz) {
    File* f = new File(LittleFS.open(fn, "r"));
    if (*f) { *sz = f->size(); return f; }
    delete f; return NULL;
}
static void  bgClose(void* h) { File* f = (File*)h; f->close(); delete f; }
static int32_t bgRead(JPEGFILE* p, uint8_t* b, int32_t l) { return ((File*)p->fHandle)->read(b, l); }
static int32_t bgSeek(JPEGFILE* p, int32_t pos) { ((File*)p->fHandle)->seek(pos); return pos; }
static int bgDraw(JPEGDRAW* d) {
    if (!bg_dec_target || !d || !d->pPixels) return 0;
    uint16_t* dest = (uint16_t*)bg_dec_target;
    const int x0 = d->x < 0 ? 0 : d->x;
    const int x1 = (d->x + d->iWidth > 320) ? 320 : d->x + d->iWidth;
    if (x0 >= x1) return 1;
    const int sx = x0 - d->x;
    for (int row = 0; row < d->iHeight; row++) {
        int dy = d->y + row;
        if (dy < 0 || dy >= 240) continue;
        memcpy(dest + (size_t)dy * 320 + x0, d->pPixels + (size_t)row * d->iWidth + sx, (size_t)(x1 - x0) * 2);
    }
    return 1;
}

void wallpaper_free(Wallpaper& w) {
    if (w.buf) { heap_caps_free(w.buf); w.buf = nullptr; }
}

lv_obj_t* wallpaper_create(lv_obj_t* parent, Wallpaper& w) {
    wallpaper_free(w);
    if (!home_bg_exists()) return nullptr;
    w.buf = (uint8_t*)heap_caps_malloc(320 * 240 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!w.buf) return nullptr;
    memset(w.buf, 0, 320 * 240 * 2);
    bg_dec_target = w.buf;
    bool ok = false;
    if (bg_jpeg.open(HOME_BG_PATH, bgOpen, bgClose, bgRead, bgSeek, bgDraw)) {
        bg_jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
        const int jw = bg_jpeg.getWidth(), jh = bg_jpeg.getHeight();
        int opt = 0, div = 1;
        if (jw > 640 || jh > 480) { opt = JPEG_SCALE_HALF; div = 2; }
        const int ow = (jw + div - 1) / div, oh = (jh + div - 1) / div;
        ok = bg_jpeg.decode(ow < 320 ? (320 - ow) / 2 : 0, oh < 240 ? (240 - oh) / 2 : 0, opt);
        bg_jpeg.close();
    }
    bg_dec_target = nullptr;
    if (!ok) { wallpaper_free(w); return nullptr; }
    w.dsc.header.always_zero = 0;
    w.dsc.header.w = 320; w.dsc.header.h = 240;
    w.dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    w.dsc.data_size = 320 * 240 * 2;
    w.dsc.data = w.buf;
    lv_obj_t* img = lv_img_create(parent);
    lv_img_set_src(img, &w.dsc);
    lv_obj_align(img, LV_ALIGN_CENTER, 0, 0);
    if (screen_h() > screen_w()) {                    // man doc: giu anh nen kieu NGANG (khong xoay, khong cat), thu vua chieu rong man hinh
        lv_img_set_pivot(img, 160, 120);
        lv_img_set_zoom(img, (uint16_t)(256 * screen_w() / 320));
    }
    lv_obj_move_background(img);
    lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);
    return img;
}

void HomeApp::onCreate()  {}
void HomeApp::onDestroy() {}

void HomeApp::onExit() {
    if (screen_) {
        lv_obj_del(screen_);
        screen_ = nullptr; drawer_ = nullptr; row_ = nullptr;
    }
    wallpaper_free(wp_);
}

void HomeApp::onEnter() { create_ui(); }

void HomeApp::onUpdate() {
    if (g_home_bg_dirty) { g_home_bg_dirty = false; refresh_background(); }
}

void HomeApp::refresh_background() {
    if (screen_) {
        lv_obj_del(screen_);
        screen_ = nullptr; drawer_ = nullptr; row_ = nullptr;
        wallpaper_free(wp_);
        create_ui();
    }
}

// Thu tu: AI chat, BMS, GPS, ban do, thoi tiet, media, giai tri, hong ngoai, roi cac app con lai
const HomeApp::AppIcon HomeApp::icons_[] = {
    {APP_AI_CHAT,    "AI Chat",    LV_SYMBOL_CALL,      lv_color_hex(0xA371F7)},
    {APP_BMS,        "BMS pin",     LV_SYMBOL_BATTERY_FULL, lv_color_hex(0x2EA043)},
    {APP_GPS,        "GPS",        LV_SYMBOL_GPS,       lv_color_hex(0x1F6FEB)},
    {APP_MAP,        "Bản đồ",    LV_SYMBOL_IMAGE,     lv_color_hex(0x0E8A7D)},
    {APP_WEATHER,    "Thời tiết",  LV_SYMBOL_HOME,      lv_color_hex(0x58A6FF)},
    {APP_MEDIA,      "Media",      LV_SYMBOL_DIRECTORY, lv_color_hex(0x8957E5)},
    {APP_GAMES,      "Giải trí",   LV_SYMBOL_SHUFFLE,   lv_color_hex(0xDA3633)},
    {APP_IR,         "Hồng ngoại", LV_SYMBOL_EYE_OPEN,  lv_color_hex(0xD29922)},
    {APP_RADIO,      "Radio",      LV_SYMBOL_WIFI,      lv_color_hex(0xE5534B)},
    {APP_CAMSCAN,    "WiFi power", LV_SYMBOL_EYE_CLOSE, lv_color_hex(0xF85149)},
    {APP_WALL,       "Xuyên tường", LV_SYMBOL_LOOP,     lv_color_hex(0x2EA8A8)},
    {APP_VISUALIZER, "Nhảy nhạc",  LV_SYMBOL_CHARGE,    lv_color_hex(0xBF8700)},
    {APP_TIMER,      "Đồng hồ",    LV_SYMBOL_BELL,      lv_color_hex(0x1F6FEB)},
    {APP_COMPASS,    "MPU",        LV_SYMBOL_GPS,       lv_color_hex(0x3FB950)},
    {APP_CALCULATOR, "Máy tính",   LV_SYMBOL_EDIT,      lv_color_hex(0x238636)},
    {APP_UPLOAD,     "Tải lên",    LV_SYMBOL_UPLOAD,    lv_color_hex(0x0E8A7D)},
    {APP_SETTINGS,   "Cài đặt",    LV_SYMBOL_SETTINGS,  lv_color_hex(0x6E7681)},
};
const int HomeApp::icon_count_ = sizeof(HomeApp::icons_) / sizeof(HomeApp::icons_[0]);

// ---- Ngan keo: kich thuoc va vi tri ----
// Ngang: 1 hang icon cuon ngang. Doc (240 rong): luoi 3 cot x 2 hang hien, cuon doc. Tinh lai moi lan dung giao dien (dr_calc).
static const int DR_HANDLE_H = 22;      // phan tay nam (luon nhin thay)
static const int DR_CELL_H = 64;
static int DR_CELL_W = 72, DR_ROWS = 1, DR_H = 0, DR_Y_OPEN = 0, DR_Y_CLOSED = 0, DR_GAP = 8, DR_PAD = 8;
static void dr_calc() {
    const bool P = screen_h() > screen_w();
    DR_ROWS = P ? 2 : 1;
    DR_CELL_W = P ? 70 : 72;
    DR_GAP = P ? 6 : 8;
    DR_PAD = P ? 9 : 8;
    DR_H = DR_HANDLE_H + DR_ROWS * DR_CELL_H + (DR_ROWS - 1) * DR_GAP + 6;
    DR_Y_OPEN = screen_h() - DR_H;
    DR_Y_CLOSED = screen_h() - DR_HANDLE_H;
}

static bool drawer_load() {          // nho trang thai qua khoi dong lai / thoat app
    Preferences p; p.begin("home", true);
    bool v = p.getBool("dr_open", true);
    p.end(); return v;
}
static void drawer_save(bool v) {
    Preferences p; p.begin("home", false);
    if (p.getBool("dr_open", true) != v) p.putBool("dr_open", v);
    p.end();
}

void HomeApp::create_ui() {
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    if (lv_obj_t* wi = wallpaper_create(screen_, wp_)) lv_obj_clear_flag(wi, LV_OBJ_FLAG_CLICKABLE);   // cham len anh nen = cham len man hinh
    lv_obj_add_event_cb(screen_, on_screen_click, LV_EVENT_CLICKED, NULL);
    drawer_open_ = drawer_load();
    dr_calc();
    create_row(screen_);
    set_drawer(drawer_open_, false);
}

void HomeApp::set_drawer(bool open, bool anim) {
    drawer_open_ = open;
    drawer_save(open);
    if (!drawer_) return;
    int y = open ? DR_Y_OPEN : DR_Y_CLOSED;
    if (!anim) { lv_obj_set_y(drawer_, y); return; }
    lv_anim_t a; lv_anim_init(&a);
    lv_anim_set_var(&a, drawer_);
    lv_anim_set_values(&a, lv_obj_get_y(drawer_), y);
    lv_anim_set_time(&a, 220);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_start(&a);
}

void HomeApp::on_drawer_gesture(lv_event_t* e) {
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_get_act());
    if (d == LV_DIR_TOP && !homeApp.drawer_open_) homeApp.set_drawer(true, true);
    else if (d == LV_DIR_BOTTOM && homeApp.drawer_open_) homeApp.set_drawer(false, true);
}
// Cham 2 lan len nen Home (ngoai icon / ngan keo) -> man hinh ngu
void HomeApp::on_screen_click(lv_event_t* e) {
    static uint32_t last = 0;
    uint32_t now = millis();
    if (last && now - last < 500) { last = 0; screen_sleep_now(); }
    else last = now;
}
void HomeApp::on_handle_click(lv_event_t* e) { homeApp.set_drawer(!homeApp.drawer_open_, true); }

// Ngan keo o duoi man hinh: tay nam + 1 hang app ngang (vuot ngang de xem them, vuot len/xuong tren ngan keo de mo/dong)
void HomeApp::create_row(lv_obj_t* parent) {
    const bool P = screen_h() > screen_w();
    const int gap = DR_GAP, pad = DR_PAD, SW = screen_w();

    drawer_ = lv_obj_create(parent);
    lv_obj_set_size(drawer_, SW, DR_H);
    lv_obj_set_pos(drawer_, 0, DR_Y_OPEN);
    lv_obj_set_style_bg_color(drawer_, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(drawer_, LV_OPA_50, 0);       // nen mo de icon doc duoc tren moi anh
    lv_obj_set_style_border_width(drawer_, 0, 0);
    lv_obj_set_style_radius(drawer_, 14, 0);
    lv_obj_set_style_pad_all(drawer_, 0, 0);
    lv_obj_clear_flag(drawer_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(drawer_, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(drawer_, on_drawer_gesture, LV_EVENT_GESTURE, NULL);

    // tay nam (cham de dong/mo, vuot len/xuong cung duoc)
    lv_obj_t* handle = lv_obj_create(drawer_);
    lv_obj_set_size(handle, SW, DR_HANDLE_H);
    lv_obj_set_pos(handle, 0, 0);
    lv_obj_set_style_bg_opa(handle, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(handle, 0, 0);
    lv_obj_set_style_pad_all(handle, 0, 0);
    lv_obj_clear_flag(handle, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(handle, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_event_cb(handle, on_handle_click, LV_EVENT_CLICKED, NULL);
    lv_obj_t* bar = lv_obj_create(handle);
    lv_obj_set_size(bar, 40, 4);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0xC9D1D9), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_80, 0);
    lv_obj_set_style_radius(bar, 2, 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_clear_flag(bar, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

    row_ = lv_obj_create(drawer_);
    lv_obj_set_size(row_, SW, DR_ROWS * DR_CELL_H + (DR_ROWS - 1) * gap + 6);
    lv_obj_set_pos(row_, 0, DR_HANDLE_H);
    lv_obj_set_style_bg_opa(row_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row_, 0, 0);
    lv_obj_set_style_radius(row_, 0, 0);
    lv_obj_set_style_pad_all(row_, 0, 0);
    lv_obj_set_style_pad_left(row_, pad, 0);
    lv_obj_set_style_pad_right(row_, pad, 0);
    lv_obj_set_style_pad_column(row_, gap, 0);
    lv_obj_set_style_pad_row(row_, gap, 0);
    lv_obj_set_flex_flow(row_, P ? LV_FLEX_FLOW_ROW_WRAP : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(row_, P ? LV_DIR_VER : LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(row_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(row_, LV_OBJ_FLAG_GESTURE_BUBBLE);

    for (int i = 0; i < icon_count_; i++) {
        lv_obj_t* btn = lv_obj_create(row_);
        lv_obj_set_size(btn, DR_CELL_W, DR_CELL_H);
        lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(btn, 0, 0);
        lv_obj_set_style_pad_all(btn, 0, 0);
        lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(btn, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLL_CHAIN | LV_OBJ_FLAG_GESTURE_BUBBLE));

        lv_obj_t* icon_bg = lv_obj_create(btn);
        lv_obj_set_size(icon_bg, 44, 44);
        lv_obj_align(icon_bg, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_bg_color(icon_bg, icons_[i].color, 0);
        lv_obj_set_style_radius(icon_bg, 12, 0);
        lv_obj_set_style_border_width(icon_bg, 0, 0);
        lv_obj_clear_flag(icon_bg, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(icon_bg, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(icon_bg, LV_OBJ_FLAG_GESTURE_BUBBLE);

        lv_obj_t* icon_label = lv_label_create(icon_bg);
        lv_label_set_text(icon_label, icons_[i].symbol);
        lv_obj_set_style_text_font(icon_label, &vi_font_16, 0);
        lv_obj_set_style_text_color(icon_label, lv_color_white(), 0);
        lv_obj_center(icon_label);

        lv_obj_t* name_label = lv_label_create(btn);          // ten ngay duoi icon (khoang cach 3 px)
        lv_label_set_text(name_label, icons_[i].name);
        lv_obj_set_style_text_font(name_label, &vi_font_12, 0);
        lv_obj_set_style_text_color(name_label, lv_color_white(), 0);
        lv_obj_align(name_label, LV_ALIGN_TOP_MID, 0, 47);

        lv_obj_set_user_data(btn, (void*)(intptr_t)icons_[i].id);
        lv_obj_add_event_cb(btn, on_icon_clicked, LV_EVENT_CLICKED, NULL);
    }
}

void HomeApp::on_icon_clicked(lv_event_t* e) {
    lv_obj_t* btn = lv_event_get_target(e);
    AppId id = (AppId)(intptr_t)lv_obj_get_user_data(btn);
    if (id != APP_HOME) openApp(id);
}
