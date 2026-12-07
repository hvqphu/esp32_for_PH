#include "photo.h"
#include "sd_card.h"
#include "config.h"
#include <JPEGDEC.h>
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "vi_font.h"

PhotoApp photoApp;
static JPEGDEC jpeg;
static lv_img_dsc_t img_dsc;
static uint8_t* img_buf = nullptr;

static void* myOpen(const char *fn, int32_t *sz) {
    File *f = new File(SD_MMC.open(fn));
    if (*f) { *sz = f->size(); return f; }
    delete f;
    return NULL;
}
static void myClose(void *h) { File *f = (File *)h; f->close(); delete f; }
static int32_t myRead(JPEGFILE *p, uint8_t *b, int32_t l) { File *f = (File *)p->fHandle; return f->read(b, l); }
static int32_t mySeek(JPEGFILE *p, int32_t pos) { File *f = (File *)p->fHandle; f->seek(pos); return pos; }
static int myDraw(JPEGDRAW *d) {
    if (!img_buf || !d || !d->pPixels) return 0;
    uint16_t* dest = (uint16_t*)img_buf;
    // Cat theo hinh chu nhat va copy theo hang, nhanh hon copy tung pixel.
    const int dst_x0 = d->x < 0 ? 0 : d->x;
    const int dst_x1 = (d->x + d->iWidth > 320) ? 320 : d->x + d->iWidth;
    if (dst_x0 >= dst_x1) return 1;
    const int src_x = dst_x0 - d->x;
    const size_t copy_bytes = (size_t)(dst_x1 - dst_x0) * sizeof(uint16_t);
    for (int row = 0; row < d->iHeight; row++) {
        const int dy = d->y + row;
        if (dy < 0 || dy >= 240) continue;
        memcpy(dest + (size_t)dy * 320 + dst_x0,
               d->pPixels + (size_t)row * d->iWidth + src_x,
               copy_bytes);
    }
    return 1;
}

void PhotoApp::onCreate() {}
void PhotoApp::onDestroy() {}

void PhotoApp::onEnter() {
    current_idx_ = 0;
    file_count_ = 0;

    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x000000), 0);
    lv_scr_load(screen_);

    img_obj_ = lv_img_create(screen_);
    lv_obj_set_pos(img_obj_, 0, 0);

    // Back: vien thuoc bo tron, nen toi ban trong suot, luon hien tren anh
    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 68, 28);
    lv_obj_set_pos(btn, 6, 32);
    lv_obj_set_style_radius(btn, 14, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_50, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, lv_color_white(), 0);
    lv_obj_set_style_border_opa(btn, LV_OPA_40, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(bl, &vi_font_14, 0);
    lv_obj_set_style_text_color(bl, lv_color_white(), 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*){ closeApp(); }, LV_EVENT_CLICKED, NULL);

    // Bo dem so anh (goc tren phai)
    info_label_ = lv_label_create(screen_);
    lv_obj_set_style_text_font(info_label_, &vi_font_12, 0);
    lv_obj_set_style_text_color(info_label_, lv_color_white(), 0);
    lv_obj_set_style_bg_color(info_label_, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(info_label_, LV_OPA_50, 0);
    lv_obj_set_style_radius(info_label_, 10, 0);
    lv_obj_set_style_pad_hor(info_label_, 8, 0);
    lv_obj_set_style_pad_ver(info_label_, 3, 0);
    lv_obj_align(info_label_, LV_ALIGN_TOP_RIGHT, -6, 36);

    // Vuot trai/phai de doi anh; giu man hinh de tam dung trinh chieu
    held_ = false;
    lv_obj_add_flag(screen_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(screen_, on_screen_event, LV_EVENT_ALL, this);

    scan_images();
    slideshow_enabled_ = true;
    last_change_ms_ = millis();
    show_image();
}

void PhotoApp::onExit() {
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    img_obj_ = nullptr;
    info_label_ = nullptr;
    if (img_buf) { heap_caps_free(img_buf); img_buf = nullptr; }
}

void PhotoApp::scan_images() {
    file_count_ = 0;
    if (!sd_mount()) return;
    File r = SD_MMC.open("/");
    if (!r) return;
    File f = r.openNextFile();
    while (f && file_count_ < 100) {
        if (!f.isDirectory()) {
            String n = f.name();
            n.toLowerCase();
            if (n.endsWith(".jpg") || n.endsWith(".jpeg")) {
                const char* nm = f.name();
                const char* base = strrchr(nm, '/');
                base = base ? base + 1 : nm;
                snprintf(file_names_[file_count_], sizeof(file_names_[file_count_]), "/%s", base);
                file_count_++;
            }
        }
        f.close();
        f = r.openNextFile();
    }
    r.close();
}

void PhotoApp::show_image() {
    if (!img_obj_) return;
    if (file_count_ == 0) {
        lv_label_set_text(info_label_, "Không có ảnh");
        return;
    }
    char b[32];
    snprintf(b, sizeof(b), "%d / %d", current_idx_ + 1, file_count_);
    lv_label_set_text(info_label_, b);

    // Tai su dung bo dem; uu tien PSRAM de khong lam can RAM trong.
    if (!img_buf) {
        img_buf = (uint8_t*)heap_caps_malloc(320 * 240 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!img_buf) img_buf = (uint8_t*)heap_caps_malloc(320 * 240 * 2, MALLOC_CAP_8BIT);
    }
    if (!img_buf) {
        lv_label_set_text(info_label_, "Hết RAM");
        return;
    }
    memset(img_buf, 0, 320 * 240 * 2);

    int r = jpeg.open(file_names_[current_idx_], myOpen, myClose, myRead, mySeek, myDraw);
    if (!r) {
        lv_label_set_text(info_label_, "Lỗi mở file");
        return;
    }
    jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
    // JPEGDEC co giai ma theo ti le 1x / 1/2 / 1/4 / 1/8.
    // Chon muc giam vua du de anh lon khong ton CPU/RAM qua muc, sau do cat giua de vua man 320x240.
    const int src_w = jpeg.getWidth(), src_h = jpeg.getHeight();
    const float ratio = (src_w > 0 && src_h > 0)
        ? max((float)src_w / 320.0f, (float)src_h / 212.0f) : 1.0f;
    int decode_opts = 0, divisor = 1;
    if (ratio > 8.0f)      { decode_opts = JPEG_SCALE_EIGHTH;  divisor = 8; }
    else if (ratio > 4.0f) { decode_opts = JPEG_SCALE_QUARTER; divisor = 4; }
    else if (ratio > 2.0f) { decode_opts = JPEG_SCALE_HALF;    divisor = 2; }
    const int out_w = (src_w + divisor - 1) / divisor;
    const int out_h = (src_h + divisor - 1) / divisor;
    const int ox = (320 - out_w) / 2;
    const int oy = 28 + (212 - out_h) / 2;   // bat dau duoi thanh trang thai
    jpeg.decode(ox, oy, decode_opts);
    jpeg.close();

    img_dsc.header.always_zero = 0;
    img_dsc.header.w = 320;
    img_dsc.header.h = 240;
    img_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    img_dsc.data_size = 320 * 240 * 2;
    img_dsc.data = img_buf;
    lv_img_set_src(img_obj_, &img_dsc);
    last_change_ms_ = millis();
}

void PhotoApp::on_screen_event(lv_event_t* e) {
    PhotoApp* s = (PhotoApp*)lv_event_get_user_data(e);
    if (!s) return;
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) {
        s->held_ = true;                       // giu -> dung bo dem
    } else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        s->held_ = false;
        s->last_change_ms_ = millis();         // tha ra -> dem lai tu dau
    } else if (c == LV_EVENT_GESTURE && s->file_count_ > 0) {
        lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_get_act());
        if (d == LV_DIR_LEFT)       s->current_idx_ = (s->current_idx_ + 1) % s->file_count_;
        else if (d == LV_DIR_RIGHT) s->current_idx_ = (s->current_idx_ - 1 + s->file_count_) % s->file_count_;
        else return;
        s->show_image();
    }
}

void PhotoApp::onUpdate() {
    if (!screen_ || !slideshow_enabled_ || held_ || file_count_ < 2) return;
    uint16_t delay_ms = g_settings.slideshow_delay_ms;
    if (delay_ms < 1000) delay_ms = 1000;
    if (delay_ms > 10000) delay_ms = 10000;
    if ((uint32_t)(millis() - last_change_ms_) >= delay_ms) {
        current_idx_ = (current_idx_ + 1) % file_count_;
        show_image();
    }
}