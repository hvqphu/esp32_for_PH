#include "video.h"
#include "sd_card.h"
#include "applog.h"
#include "display.h"
#include "pins.h"
#include "codec.h"
#include "audio_manager.h"
#include "touch.h"
#include <JPEGDEC.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>
#include <Arduino.h>
#include "vi_font.h"

VideoApp videoApp;
static JPEGDEC jpeg;

// ---- Am thanh (task rieng) ----
static volatile bool    s_audio_done = true;
static volatile bool    s_audio_stop = false;
static volatile bool    s_paused     = false;
static volatile int32_t s_seek_ms    = -1;       // yeu cau tua (ms tinh tu dau phan hien tai)

// ---- Goi khung hinh frames.pak (1 tep / phan video): "VPK1", u16 so khung, u16 0, (n+1) u32 offset (little-endian) roi cac JPEG ----
// Nhanh hon nhieu so voi hang nghin tep 001.jpg...: tai len 1 lan, khong ton thao tac FAT moi khung. Thu muc JPEG kieu cu van phat duoc.
static File      s_pk;
static uint32_t* s_pk_off = nullptr;
static int       s_pk_n = 0;                       // 0 = khong dung goi (che do tep JPEG roi)
static uint8_t*  s_jbuf = nullptr;
static size_t    s_jcap = 0;
static void pack_close() {
    if (s_pk) s_pk.close();
    if (s_pk_off) { heap_caps_free(s_pk_off); s_pk_off = nullptr; }
    s_pk_n = 0;
}
static int pack_count(const char* dir) {           // doc tieu de, tra ve so khung (0 neu khong co / hong)
    char pp[128]; snprintf(pp, sizeof(pp), "%s/frames.pak", dir);
    File f = SD_MMC.open(pp);
    if (!f) return 0;
    uint8_t h[8]; int n = 0;
    if (f.read(h, 8) == 8 && !memcmp(h, "VPK1", 4)) n = h[4] | (h[5] << 8);
    f.close();
    return n;
}
static bool pack_open(const char* dir) {
    pack_close();
    char pp[128]; snprintf(pp, sizeof(pp), "%s/frames.pak", dir);
    s_pk = SD_MMC.open(pp);
    if (!s_pk) return false;
    uint8_t h[8];
    if (s_pk.read(h, 8) != 8 || memcmp(h, "VPK1", 4)) { s_pk.close(); return false; }
    int n = h[4] | (h[5] << 8);
    if (n <= 0) { s_pk.close(); return false; }
    s_pk_off = (uint32_t*)heap_caps_malloc((size_t)(n + 1) * 4, MALLOC_CAP_SPIRAM);
    if (!s_pk_off || s_pk.read((uint8_t*)s_pk_off, (size_t)(n + 1) * 4) != (int)((n + 1) * 4)) { pack_close(); return false; }
    if (s_pk_off[n] > (uint32_t)s_pk.size()) { pack_close(); return false; }   // goi bi cat (upload do) -> bo
    s_pk_n = n;
    return true;
}
static bool pack_frame(int i) {                    // doc JPEG thu i vao s_jbuf, tra ve kich thuoc (0 neu loi)
    if (i < 0 || i >= s_pk_n) return false;
    uint32_t a = s_pk_off[i], b = s_pk_off[i + 1];
    if (b <= a || b - a > 400000) return false;
    size_t sz = b - a;
    if (sz > s_jcap) {
        if (s_jbuf) { heap_caps_free(s_jbuf); s_jbuf = nullptr; s_jcap = 0; }
        size_t cap = sz < 32768 ? 32768 : sz + 8192;
        s_jbuf = (uint8_t*)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
        if (!s_jbuf) return false;
        s_jcap = cap;
    }
    s_pk.seek(a);
    return s_pk.read(s_jbuf, sz) == (int)sz;
}

// ---- Khung hinh ----
static uint16_t*            s_frame = nullptr;   // khung giai ma 320x240 RGB565 (PSRAM)
static lgfx::LGFX_Sprite*   s_spr   = nullptr;   // man hinh ao de ve chong len khung roi day 1 lan

static void* vidOpen(const char *fn, int32_t *sz) {
    File *f = new File(SD_MMC.open(fn));
    if (*f) { *sz = f->size(); return f; }
    delete f;
    return NULL;
}
static void vidClose(void *h) { File *f = (File *)h; f->close(); delete f; }
static int32_t vidRead(JPEGFILE *p, uint8_t *b, int32_t l) { File *f = (File *)p->fHandle; return f->read(b, l); }
static int32_t vidSeek(JPEGFILE *p, int32_t pos) { File *f = (File *)p->fHandle; f->seek(pos); return pos; }
static int vidDraw(JPEGDRAW *d) {
    if (!s_frame || !d || !d->pPixels) return 0;
    const int x0 = d->x < 0 ? 0 : d->x;
    const int x1 = (d->x + d->iWidth > 320) ? 320 : d->x + d->iWidth;
    if (x0 >= x1) return 1;
    const int sx = x0 - d->x;
    const size_t bytes = (size_t)(x1 - x0) * sizeof(uint16_t);
    for (int y = 0; y < d->iHeight; y++) {
        const int dy = d->y + y;
        if (dy < 0 || dy >= 240) continue;
        memcpy(s_frame + (size_t)dy * 320 + x0,
               d->pPixels + (size_t)y * d->iWidth + sx, bytes);
    }
    return 1;
}

void VideoApp::onCreate() {}
void VideoApp::onDestroy() {}

// Vao app: hien DANH SACH video (giong danh sach nhac); chon 1 video -> phat toan man hinh; Back trong player -> ve danh sach
void VideoApp::onEnter() {
    start_pending_ = false;
    scan_videos();

    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x1C2230), 0);
    lv_obj_set_style_bg_grad_color(screen_, lv_color_hex(0x07090D), 0);
    lv_obj_set_style_bg_grad_dir(screen_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xF0F6FC), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 64, 26);
    lv_obj_set_pos(btn, 6, 30);
    lv_obj_set_style_radius(btn, 13, 0);
    lv_obj_set_style_bg_color(btn, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_20, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(bl, &vi_font_12, 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*){ lv_async_call([](void*) { closeApp(); }, NULL); }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* title = lv_label_create(screen_);
    lv_label_set_text_fmt(title, LV_SYMBOL_VIDEO "  Video (%d)", file_count_);
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_set_pos(title, 90, 32);

    build_list();
}

static const char* fmt_dur(char* out, size_t n, uint32_t ms) {
    uint32_t s = ms / 1000;
    snprintf(out, n, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
    return out;
}

void VideoApp::on_row_click(lv_event_t* e) {
    VideoApp* self = (VideoApp*)lv_event_get_user_data(e);
    self->sel_group_ = (int)(intptr_t)lv_obj_get_user_data(lv_event_get_target(e));
    self->start_pending_ = true;           // onUpdate chay player (khong chan trong su kien LVGL)
}

void VideoApp::build_list() {
    list_ = lv_obj_create(screen_);
    lv_obj_set_size(list_, 312, 172);
    lv_obj_set_pos(list_, 4, 64);
    lv_obj_set_style_bg_opa(list_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list_, 0, 0);
    lv_obj_set_style_pad_all(list_, 0, 0);
    lv_obj_set_style_pad_row(list_, 3, 0);
    lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list_, LV_DIR_VER);
    for (int i = 0; i < file_count_; i++) {
        // thoi luong = tong dung luong audio.wav cac phan (WAV mono 16 kHz 16-bit = 32 byte/ms)
        uint32_t dur = 0;
        for (int p = 0; p < group_parts_[i]; p++) {
            char d[96], w[128];
            part_dir(i, p, d, sizeof(d));
            snprintf(w, sizeof(w), "%s/audio.wav", d);
            File f = SD_MMC.open(w);
            if (f) { if (f.size() > 44) dur += (uint32_t)((f.size() - 44) / 32); f.close(); }
        }
        lv_obj_t* r = lv_btn_create(list_);
        lv_obj_set_size(r, 306, 40);
        lv_obj_set_style_radius(r, 14, 0);
        lv_obj_set_style_bg_color(r, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_10, 0);
        lv_obj_set_style_shadow_width(r, 0, 0);
        lv_obj_set_style_border_width(r, 0, 0);
        lv_obj_set_style_pad_all(r, 0, 0);
        lv_obj_set_user_data(r, (void*)(intptr_t)i);

        lv_obj_t* ic = lv_obj_create(r);
        lv_obj_set_size(ic, 30, 30);
        lv_obj_set_pos(ic, 8, 4);
        lv_obj_set_style_radius(ic, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(ic, lv_color_hex(0xFF6A00), 0);
        lv_obj_set_style_border_width(ic, 0, 0);
        lv_obj_set_style_pad_all(ic, 0, 0);
        lv_obj_clear_flag(ic, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t* il = lv_label_create(ic);
        lv_label_set_text(il, LV_SYMBOL_PLAY);
        lv_obj_set_style_text_font(il, &vi_font_12, 0);
        lv_obj_center(il);

        lv_obj_t* tl = lv_label_create(r);
        lv_label_set_text_fmt(tl, "Video %d", group_id_[i]);
        lv_obj_set_style_text_font(tl, &vi_font_14, 0);
        lv_obj_set_style_text_color(tl, lv_color_white(), 0);
        lv_obj_set_pos(tl, 48, 3);

        lv_obj_t* sl = lv_label_create(r);
        char dd[16];
        if (group_parts_[i] > 1) lv_label_set_text_fmt(sl, "%s  -  %d phần", dur ? fmt_dur(dd, sizeof(dd), dur) : "--:--", group_parts_[i]);
        else lv_label_set_text(sl, dur ? fmt_dur(dd, sizeof(dd), dur) : "--:--");
        lv_obj_set_style_text_font(sl, &vi_font_12, 0);
        lv_obj_set_style_text_color(sl, lv_color_hex(0x9AA4B2), 0);
        lv_obj_set_pos(sl, 48, 22);

        // video hong (thu muc khong co khung hinh nao, vi du upload bi ngat): bao do, khong cho phat
        char d0[96], pj[128];
        part_dir(i, 0, d0, sizeof(d0));
        snprintf(pj, sizeof(pj), "%s/001.jpg", d0);
        bool has_frames = pack_count(d0) > 0 || SD_MMC.exists(pj);
        if (!has_frames) { snprintf(pj, sizeof(pj), "%s/000.jpg", d0); has_frames = SD_MMC.exists(pj); }
        if (!has_frames) {
            lv_label_set_text(sl, "Lỗi: không có khung hình (xóa ở Thư viện)");
            lv_obj_set_style_text_color(sl, lv_color_hex(0xFF7B72), 0);
            lv_obj_set_style_bg_color(ic, lv_color_hex(0x6E7681), 0);
            applog_set("video", false, "Video %d không có khung hình", group_id_[i]);
        } else
        lv_obj_add_event_cb(r, on_row_click, LV_EVENT_CLICKED, this);
    }
    if (file_count_ == 0) {
        lv_obj_t* empty = lv_label_create(list_);
        lv_label_set_text(empty, "Chưa có video trên thẻ\nTải lên qua trang web");
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(empty, lv_color_hex(0x9AA4B2), 0);
    }
}

void VideoApp::onExit() {
    start_pending_ = false;
    list_ = nullptr;
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
}

void VideoApp::onUpdate() {
    if (!start_pending_) return;
    start_pending_ = false;
    run_player(sel_group_);
    // Back trong player -> quay lai danh sach (man hinh LVGL con nguyen, chi can ve lai)
    if (screen_) { lv_obj_invalidate(screen_); lv_obj_invalidate(lv_layer_top()); lv_refr_now(NULL); }
}

// Quet thu muc video_G (cu) va video_G_P (moi); gom cac phan cung G thanh 1 video
void VideoApp::scan_videos() {
    file_count_ = 0;
    if (!sd_mount()) return;
    File root = SD_MMC.open("/");
    if (!root) return;
    File f = root.openNextFile();
    while (f) {
        if (f.isDirectory()) {
            const char* nm = f.name();
            const char* base = strrchr(nm, '/');
            base = base ? base + 1 : nm;
            int g = 0, p = 0;
            int n = sscanf(base, "video_%d_%d", &g, &p);
            if (n == 1) p = 0;
            if (n >= 1 && strncmp(base, "video_", 6) == 0) {
                int gi = -1;
                for (int i = 0; i < file_count_; i++) if (group_id_[i] == g) { gi = i; break; }
                if (gi < 0 && file_count_ < MAX_GROUPS) {
                    gi = file_count_++;
                    group_id_[gi] = g;
                    group_parts_[gi] = 0;
                }
                if (gi >= 0 && group_parts_[gi] < MAX_PARTS) {
                    int k = group_parts_[gi]++;
                    while (k > 0 && part_no_[gi][k - 1] > p) { part_no_[gi][k] = part_no_[gi][k - 1]; k--; }
                    part_no_[gi][k] = p;
                }
            }
        }
        f.close();
        f = root.openNextFile();
    }
    root.close();
    for (int i = 1; i < file_count_; i++) {          // sap xep theo G tang dan
        int gid = group_id_[i], np = group_parts_[i], tmp[MAX_PARTS];
        memcpy(tmp, part_no_[i], sizeof(tmp));
        int j = i - 1;
        while (j >= 0 && group_id_[j] > gid) {
            group_id_[j + 1] = group_id_[j]; group_parts_[j + 1] = group_parts_[j];
            memcpy(part_no_[j + 1], part_no_[j], sizeof(tmp));
            j--;
        }
        group_id_[j + 1] = gid; group_parts_[j + 1] = np; memcpy(part_no_[j + 1], tmp, sizeof(tmp));
    }
}

void VideoApp::part_dir(int gi, int pi, char* out, size_t n) {
    int p = part_no_[gi][pi];
    if (p == 0) snprintf(out, n, "/video_%d", group_id_[gi]);
    else snprintf(out, n, "/video_%d_%d", group_id_[gi], p);
}

static void audio_task(void* pv) {
    char* wav = (char*)pv;
    File f = SD_MMC.open(wav);
    if (f) {
        f.seek(44);
        int16_t b[512];
        while (!s_audio_stop) {
            if (s_seek_ms >= 0) {
                uint32_t off = ((uint32_t)s_seek_ms * 32u) & ~1u;       // 16 kHz mono 16-bit = 32 byte/ms
                f.seek(44 + off);
                s_seek_ms = -1;
            }
            if (s_paused) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
            if (!f.available()) break;
            size_t n = f.read((uint8_t*)b, sizeof(b));
            if (n < 2) break;
            AudioMgr::outWriteMono16(b, (int)(n / 2));
        }
        f.close();
    }
    AudioMgr::outClose();
    free(wav);
    s_audio_done = true;
    vTaskDelete(NULL);
}

static void stop_audio() {
    s_audio_stop = true;
    uint32_t t0 = millis();
    while (!s_audio_done && millis() - t0 < 1500) delay(5);
}

// ===================== Giao dien phat toan man hinh =====================
#define FPS 12

// Vung cham (toa do man hinh 320x240)
static const int BACK_X = 2,  BACK_Y = 2,  BACK_W = 66, BACK_H = 26;
static const int HAM_X  = 278, HAM_Y = 2,  HAM_W = 40,  HAM_H = 26;
// Bo cuc giong trinh phat nhac: thoi gian | thanh tien do mong | thoi gian, roi hang nut lap / lui / phat / toi / ngau nhien
static const int TL_X0 = 50, TL_X1 = 270, TL_Y = 190;
static const int BTN_Y = 206, BTN_H = 30;
static const int REP_X = 4,  REP_W = 60;
static const int PRV_X = 74, PRV_W = 56;
static const int PLY_CX = 160, PLY_CY = 222, PLY_R = 20;
static const int NXT_X = 190, NXT_W = 56;
static const int SHF_X = 256, SHF_W = 60;
static const int LST_X = 20, LST_Y = 32, LST_W = 280, LST_H = 152, ROW_H = 26, ROWS_Y = 52;

static inline bool inRect(int x, int y, int rx, int ry, int rw, int rh, int pad = 0) {
    return x >= rx - pad && x < rx + rw + pad && y >= ry - pad && y < ry + rh + pad;
}

static void fmt_ms(char* out, size_t n, uint32_t ms) {
    uint32_t s = ms / 1000;
    snprintf(out, n, "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

void VideoApp::run_player(int first_group) {
    // ---- bo nho: khung giai ma + man hinh ao (PSRAM) ----
    s_frame = (uint16_t*)heap_caps_calloc(320 * 240, 2, MALLOC_CAP_SPIRAM);
    s_spr = new lgfx::LGFX_Sprite(&lcd);
    s_spr->setPsram(true);
    s_spr->setColorDepth(16);
    bool ok = s_frame && s_spr->createSprite(320, 240);
    if (!ok) {
        Serial.println("Video: khong du bo nho PSRAM");
        applog_set("video", false, "không đủ PSRAM để phát");
        if (s_frame) { heap_caps_free(s_frame); s_frame = nullptr; }
        delete s_spr; s_spr = nullptr;
        return;
    }
    auto C = [&](int r, int g, int b) { return s_spr->color565(r, g, b); };

    int gi = first_group;
    int cur_part = 0;
    uint32_t part_dur[MAX_PARTS + 1] = {0}, cum[MAX_PARTS + 2] = {0}, total = 0;
    char cur_dir[96];
    int base_idx = 0, idx = 0;
    uint32_t t_start = 0, pause_part_ms = 0;
    bool paused = false, ended = false, force_frame = false;
    bool ctrl_visible = true, list_open = false, resume_after_list = false, dirty = true;
    uint32_t last_interact = millis(), last_ui_ms = 0;
    int list_off = 0;                                // do cuon danh sach (px)
    bool exit_req = false;
    int  rep_mode = 0;                               // 0 tat, 1 lap tat ca, 2 lap 1 video
    bool shuf = false;                               // phat ngau nhien

    auto pause_play = [&]() {
        if (paused) return;
        pause_part_ms = millis() - t_start;
        paused = true; s_paused = true;
        AudioMgr::ampOff();
    };
    auto resume_play = [&]() {
        if (!paused) return;
        t_start = millis() - pause_part_ms;
        paused = false; s_paused = false;
        AudioMgr::ampOn();
    };
    auto open_part = [&](int pi, uint32_t off_ms) {
        stop_audio();
        cur_part = pi;
        part_dir(gi, pi, cur_dir, sizeof(cur_dir));
        char probe[128];
        snprintf(probe, sizeof(probe), "%s/000.jpg", cur_dir);
        if (pack_open(cur_dir)) base_idx = 0;                      // goi frames.pak: khung 0..n-1
        else base_idx = SD_MMC.exists(probe) ? 0 : 1;
        idx = base_idx + (int)((uint64_t)off_ms * FPS / 1000);
        t_start = millis() - off_ms;
        pause_part_ms = off_ms;
        s_seek_ms = off_ms > 0 ? (int32_t)off_ms : -1;
        s_audio_stop = false;
        s_audio_done = false;
        s_paused = paused;
        AudioMgr::ampOff();
        char* wav = (char*)malloc(128);
        bool started = false;
        if (wav) {
            snprintf(wav, 128, "%s/audio.wav", cur_dir);
            if (AudioMgr::outOpen(16000)) {
                xTaskCreatePinnedToCore(audio_task, "vaudio", 8192, wav, 1, NULL, 0);
                started = true;
            } else free(wav);
        }
        if (!started) { s_audio_done = true; applog_set("video-am", false, "không mở được loa (thiếu RAM DMA?)"); }
        delay(40);
        if (!paused) AudioMgr::ampOn();
        force_frame = true;
        dirty = true;
    };
    auto load_group = [&](int g, bool autoplay) {
        gi = (g % file_count_ + file_count_) % file_count_;
        total = 0;
        for (int p = 0; p < group_parts_[gi]; p++) {
            char wav[128], d[96];
            part_dir(gi, p, d, sizeof(d));
            snprintf(wav, sizeof(wav), "%s/audio.wav", d);
            uint32_t dur = 0;
            File f = SD_MMC.open(wav);
            if (f) {
                if (f.size() > 44) dur = (uint32_t)((f.size() - 44) / 32); // WAV mono 16 kHz, 16-bit
                f.close();
            }
            // Neu video khong co am thanh, tinh thoi luong tu so khung JPEG thuc te.
            if (dur == 0) {
                int pn = pack_count(d);
                File dir = pn > 0 ? File() : SD_MMC.open(d);
                if (pn > 0) dur = (uint32_t)((uint64_t)pn * 1000 / FPS);
                else if (dir && dir.isDirectory()) {
                    File ent = dir.openNextFile();
                    uint32_t frames = 0;
                    while (ent) {
                        String nm = ent.name(); nm.toLowerCase();
                        if (!ent.isDirectory() && (nm.endsWith(".jpg") || nm.endsWith(".jpeg"))) frames++;
                        ent = dir.openNextFile();
                    }
                    dir.close();
                    dur = frames ? (frames * 1000UL / FPS) : 1;
                } else dur = 1;
            }
            part_dur[p] = dur;
            cum[p] = total;
            total += dur;
        }
        cum[group_parts_[gi]] = total;
        ended = false;
        if (autoplay) { paused = false; s_paused = false; }
        open_part(0, 0);
    };
    auto global_ms = [&]() -> uint32_t {
        uint32_t pm = paused ? pause_part_ms : (millis() - t_start);
        uint32_t g = cum[cur_part] + pm;
        return g > total ? total : g;
    };
    auto seek_global = [&](uint32_t ms) {
        if (ms > total) ms = total;
        int p = 0;
        while (p + 1 < group_parts_[gi] && ms >= cum[p + 1]) p++;
        uint32_t off = ms - cum[p];
        if (off > part_dur[p]) off = part_dur[p];
        ended = false;
        if (p == cur_part) {
            idx = base_idx + (int)((uint64_t)off * FPS / 1000);
            t_start = millis() - off;
            pause_part_ms = off;
            s_seek_ms = off > 0 ? (int32_t)off : -1;
            force_frame = true;
        } else open_part(p, off);
        dirty = true;
    };

    // ---- giai ma 1 khung vao s_frame ----
    auto decode_frame = [&](int i) -> bool {
        if (s_pk_n > 0) {                                           // doc tu goi frames.pak
            if (!pack_frame(i)) return false;
            size_t sz = s_pk_off[i + 1] - s_pk_off[i];
            if (!jpeg.openRAM(s_jbuf, (int)sz, vidDraw)) return false;
            jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
            int ox = (320 - jpeg.getWidth()) / 2, oy = (240 - jpeg.getHeight()) / 2;
            if (ox < 0) ox = 0;
            if (oy < 0) oy = 0;
            jpeg.decode(ox, oy, 0);
            jpeg.close();
            return true;
        }
        char jpg[128];
        snprintf(jpg, sizeof(jpg), "%s/%03d.jpg", cur_dir, i);
        if (!jpeg.open(jpg, vidOpen, vidClose, vidRead, vidSeek, vidDraw)) return false;
        jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
        int ox = (320 - jpeg.getWidth()) / 2, oy = (240 - jpeg.getHeight()) / 2;
        if (ox < 0) ox = 0;
        if (oy < 0) oy = 0;
        jpeg.decode(ox, oy, 0);
        jpeg.close();
        return true;
    };

    // ---- ve giao dien chong len khung va day ra man hinh ----
    int seek_preview = -1;                           // ms dang keo thanh thoi gian (-1 = khong)
    auto compose = [&]() {
        s_spr->pushImage(0, 0, 320, 240, (const lgfx::rgb565_t*)s_frame);
        s_spr->setTextSize(1.5f);

        // Back (luon hien)
        s_spr->fillRoundRect(BACK_X, BACK_Y, BACK_W, BACK_H, 6, C(30, 30, 36));
        s_spr->setTextColor(C(255, 255, 255));
        s_spr->setCursor(BACK_X + 8, BACK_Y + 7);
        s_spr->print("< Back");

        if (ctrl_visible) {
            // nut 3 gach (danh sach)
            s_spr->fillRoundRect(HAM_X, HAM_Y, HAM_W, HAM_H, 6, list_open ? C(70, 90, 160) : C(30, 30, 36));
            for (int k = 0; k < 3; k++) s_spr->fillRect(HAM_X + 10, HAM_Y + 6 + k * 6, 20, 2, C(255, 255, 255));

            // thanh thoi gian mong, nut keo tron trang (giong trinh phat nhac)
            uint32_t cur = seek_preview >= 0 ? (uint32_t)seek_preview : global_ms();
            int kx = TL_X0 + (total ? (int)((uint64_t)(TL_X1 - TL_X0) * cur / total) : 0);
            s_spr->fillRoundRect(TL_X0 - 4, TL_Y - 8, TL_X1 - TL_X0 + 8, 20, 8, C(20, 20, 24));   // nen toi de doc duoc tren video
            s_spr->fillRoundRect(TL_X0, TL_Y, TL_X1 - TL_X0, 4, 2, C(110, 110, 120));
            if (kx > TL_X0) s_spr->fillRoundRect(TL_X0, TL_Y, kx - TL_X0, 4, 2, C(255, 255, 255));
            s_spr->fillCircle(kx, TL_Y + 2, 6, C(255, 255, 255));
            char t1[12], t2[12];
            fmt_ms(t1, sizeof(t1), cur);
            fmt_ms(t2, sizeof(t2), total);
            s_spr->setTextColor(C(255, 255, 255), C(20, 20, 24));
            s_spr->setCursor(8, TL_Y - 4);
            s_spr->print(t1);
            s_spr->setCursor(312 - s_spr->textWidth(t2), TL_Y - 4);
            s_spr->print(t2);

            // hang nut: lap | lui | phat/tam dung | toi | ngau nhien
            uint16_t wh = C(255, 255, 255), pill = C(48, 52, 62);
            int cy = BTN_Y + BTN_H / 2;
            s_spr->fillRoundRect(REP_X, BTN_Y, REP_W, BTN_H, 15, pill);
            s_spr->fillRoundRect(PRV_X, BTN_Y, PRV_W, BTN_H, 15, pill);
            s_spr->fillRoundRect(NXT_X, BTN_Y, NXT_W, BTN_H, 15, pill);
            s_spr->fillRoundRect(SHF_X, BTN_Y, SHF_W, BTN_H, 15, pill);
            s_spr->setTextSize(1.0f);
            { const char* rl = rep_mode == 2 ? "Lặp 1" : (rep_mode == 1 ? "Lặp All" : "Lặp");
              s_spr->setTextColor(rep_mode ? wh : C(150, 158, 170), pill);
              s_spr->setCursor(REP_X + (REP_W - s_spr->textWidth(rl)) / 2, cy - 4); s_spr->print(rl); }
            { const char* sl = shuf ? "Xáo trộn" : "Xáo";
              s_spr->setTextColor(shuf ? C(255, 107, 129) : C(150, 158, 170), pill);
              s_spr->setCursor(SHF_X + (SHF_W - s_spr->textWidth(sl)) / 2, cy - 4); s_spr->print(sl); }
            s_spr->setTextSize(1.5f);
            // prev: |<<
            { int cx = PRV_X + PRV_W / 2;
              s_spr->fillRect(cx - 9, cy - 6, 2, 12, wh);
              s_spr->fillTriangle(cx + 1, cy - 6, cx + 1, cy + 6, cx - 6, cy, wh);
              s_spr->fillTriangle(cx + 9, cy - 6, cx + 9, cy + 6, cx + 2, cy, wh); }
            // next: >>|
            { int cx = NXT_X + NXT_W / 2;
              s_spr->fillTriangle(cx - 9, cy - 6, cx - 9, cy + 6, cx - 2, cy, wh);
              s_spr->fillTriangle(cx - 1, cy - 6, cx - 1, cy + 6, cx + 6, cy, wh);
              s_spr->fillRect(cx + 7, cy - 6, 2, 12, wh); }
            // play / pause: vong tron trang, bieu tuong toi
            s_spr->fillCircle(PLY_CX, PLY_CY, PLY_R, wh);
            { uint16_t dk = C(13, 17, 23);
              if (paused) s_spr->fillTriangle(PLY_CX - 5, PLY_CY - 8, PLY_CX - 5, PLY_CY + 8, PLY_CX + 8, PLY_CY, dk);
              else { s_spr->fillRect(PLY_CX - 6, PLY_CY - 8, 4, 16, dk); s_spr->fillRect(PLY_CX + 2, PLY_CY - 8, 4, 16, dk); } }
        }

        if (list_open) {
            s_spr->fillRoundRect(LST_X, LST_Y, LST_W, LST_H, 8, C(16, 20, 28));
            s_spr->drawRoundRect(LST_X, LST_Y, LST_W, LST_H, 8, C(90, 100, 130));
            s_spr->setTextColor(C(140, 170, 255), C(16, 20, 28));
            s_spr->setCursor(LST_X + 10, LST_Y + 6);
            s_spr->print("Danh sách video");
            // cac hang (cat theo vung danh sach)
            s_spr->setClipRect(LST_X + 2, ROWS_Y, LST_W - 4, LST_Y + LST_H - ROWS_Y - 4);
            for (int i = 0; i < file_count_; i++) {
                int y = ROWS_Y + i * ROW_H - list_off;
                if (y + ROW_H < ROWS_Y || y > LST_Y + LST_H) continue;
                uint16_t bg = (i == gi) ? C(40, 60, 110) : C(16, 20, 28);
                s_spr->fillRoundRect(LST_X + 6, y, LST_W - 12, ROW_H - 3, 5, bg);
                char lb[40];
                if (group_parts_[i] > 1) snprintf(lb, sizeof(lb), "Video %d (%d phần)", group_id_[i], group_parts_[i]);
                else snprintf(lb, sizeof(lb), "Video %d", group_id_[i]);
                s_spr->setTextColor(C(255, 255, 255), bg);
                s_spr->setCursor(LST_X + 14, y + 6);
                s_spr->print(lb);
            }
            s_spr->clearClipRect();
        }
        s_spr->pushSprite(0, 0);
    };

    // ---- bat dau ----
    load_group(gi, true);

    enum Mode { M_NONE, M_TAP, M_TIMELINE, M_LIST };
    Mode mode = M_NONE;
    bool was_down = false, moved = false;
    int sx = 0, sy = 0, lx = 0, ly = 0, list_off_start = 0;
    const uint32_t armed = millis() + 500;           // bo qua cu cham vua bam chon app

    while (!exit_req) {
        // ---------------- cham ----------------
        int16_t tx = 0, ty = 0; bool tp = false;
        if (touch.read(&tx, &ty, &tp)) {
            if (tp && !was_down) {
                sx = lx = tx; sy = ly = ty; moved = false;
                if (millis() < armed) mode = M_NONE;
                else if (list_open && inRect(tx, ty, LST_X, ROWS_Y, LST_W, LST_H - (ROWS_Y - LST_Y))) { mode = M_LIST; list_off_start = list_off; }
                else if (ctrl_visible && ty >= TL_Y - 10 && ty <= TL_Y + 14 && tx >= TL_X0 - 10 && tx <= TL_X1 + 10) mode = M_TIMELINE;
                else mode = M_TAP;
                last_interact = millis();
            }
            if (tp && was_down) {
                lx = tx; ly = ty;
                if (abs(tx - sx) > 10 || abs(ty - sy) > 10) moved = true;
                if (mode == M_TIMELINE) {
                    int cx = constrain((int)tx, TL_X0, TL_X1);
                    seek_preview = (int)((uint64_t)total * (cx - TL_X0) / (TL_X1 - TL_X0));
                    dirty = true;
                } else if (mode == M_LIST) {
                    int maxoff = file_count_ * ROW_H - (LST_Y + LST_H - ROWS_Y - 6);
                    if (maxoff < 0) maxoff = 0;
                    list_off = constrain(list_off_start - (ty - sy), 0, maxoff);
                    dirty = true;
                }
                last_interact = millis();
            }
            if (!tp && was_down) {
                last_interact = millis();
                if (mode == M_TIMELINE) {
                    if (seek_preview >= 0) seek_global((uint32_t)seek_preview);
                    seek_preview = -1;
                } else if ((mode == M_TAP || mode == M_LIST) && !moved) {
                    int x = lx, y = ly;
                    if (inRect(x, y, BACK_X, BACK_Y, BACK_W, BACK_H, 4)) {
                        exit_req = true;                                   // Back: ve Media
                    } else if (ctrl_visible && inRect(x, y, HAM_X, HAM_Y, HAM_W, HAM_H, 4)) {
                        if (!list_open) { list_open = true; resume_after_list = !paused; pause_play(); }
                        else { list_open = false; if (resume_after_list && !ended) resume_play(); }
                        dirty = true;
                    } else if (list_open && inRect(x, y, LST_X, ROWS_Y, LST_W, LST_H - (ROWS_Y - LST_Y))) {
                        int row = (y - ROWS_Y + list_off) / ROW_H;
                        if (row >= 0 && row < file_count_) {
                            list_open = false;
                            load_group(row, true);                         // chon video trong danh sach
                        }
                        dirty = true;
                    } else if (ctrl_visible && !list_open) {
                        if (inRect(x, y, REP_X, BTN_Y, REP_W, BTN_H, 3)) rep_mode = (rep_mode + 1) % 3;
                        else if (inRect(x, y, SHF_X, BTN_Y, SHF_W, BTN_H, 3)) shuf = !shuf;
                        else if (inRect(x, y, PRV_X, BTN_Y, PRV_W, BTN_H, 3)) load_group(gi - 1, true);
                        else if (inRect(x, y, NXT_X, BTN_Y, NXT_W, BTN_H, 3)) load_group((shuf && file_count_ > 1) ? gi + 1 + (int)random(file_count_ - 1) : gi + 1, true);
                        else if ((x - PLY_CX) * (x - PLY_CX) + (y - PLY_CY) * (y - PLY_CY) <= (PLY_R + 4) * (PLY_R + 4)) {
                            if (ended) { load_group(gi, true); }
                            else if (paused) resume_play(); else pause_play();
                        } else ctrl_visible = false;                       // cham cho khac: an chi tiet
                        dirty = true;
                    } else if (!ctrl_visible) {
                        ctrl_visible = true; dirty = true;                 // dang an -> hien
                    }
                }
                mode = M_NONE;
            }
            was_down = tp;
        }

        // tu an sau 2 giay khong cham (khong an khi dang mo danh sach / dang keo)
        if (ctrl_visible && !list_open && !was_down && millis() - last_interact > 2000) { ctrl_visible = false; dirty = true; }

        // ---------------- khung hinh ----------------
        if (!paused && !list_open && !ended) {
            int target = base_idx + (int)(((uint64_t)(millis() - t_start) * FPS) / 1000);
            if (idx <= target) {
                if (target - idx > 2) idx = target;
                if (decode_frame(idx)) { idx++; dirty = true; }
                else {                                                   // het phan nay
                    if (cur_part + 1 < group_parts_[gi]) open_part(cur_part + 1, 0);
                    else if (rep_mode == 2) load_group(gi, true);
                    else if (shuf && file_count_ > 1) load_group(gi + 1 + (int)random(file_count_ - 1), true);
                    else if (file_count_ > 1 && gi + 1 < file_count_) load_group(gi + 1, true);
                    else if (rep_mode == 1) load_group(0, true);
                    else { pause_play(); ended = true; ctrl_visible = true; last_interact = millis(); dirty = true; }
                }
            }
        }
        if (force_frame) {                                               // sau khi tua / doi phan: giai ma khung tai vi tri
            force_frame = false;
            if (decode_frame(idx)) { idx++; }
            dirty = true;
        }

        if (ctrl_visible && millis() - last_ui_ms > 250) dirty = true;    // cap nhat dong ho thoi gian
        if (dirty) { compose(); dirty = false; last_ui_ms = millis(); }
        else delay(2);
    }

    // ---- don dep ----
    s_paused = false;
    pack_close();
    if (s_jbuf) { heap_caps_free(s_jbuf); s_jbuf = nullptr; s_jcap = 0; }
    stop_audio();
    AudioMgr::ampOff();
    s_spr->deleteSprite();
    delete s_spr; s_spr = nullptr;
    heap_caps_free(s_frame); s_frame = nullptr;
}