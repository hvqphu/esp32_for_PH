#include "recorder.h"
#include "sd_card.h"
#include "pins.h"
#include "codec.h"
#include "audio_manager.h"
#include "display.h"
#include <driver/i2s_std.h>
#include <math.h>
#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include "vi_font.h"

RecorderApp recorderApp;

#define REC_SAMPLE_RATE 16000

// ---------------- WAV header ----------------
struct WavHeader {
    char     riff[4];        // "RIFF"
    uint32_t chunk_size;
    char     wave[4];        // "WAVE"
    char     fmt[4];         // "fmt "
    uint32_t fmt_size;       // 16
    uint16_t audio_format;   // 1 = PCM
    uint16_t num_channels;   // 1
    uint32_t sample_rate;    // 16000
    uint32_t byte_rate;      // sample_rate * num_channels * bits/8
    uint16_t block_align;    // num_channels * bits/8
    uint16_t bits_per_sample;// 16
    char     data[4];        // "data"
    uint32_t data_size;
};

static void write_wav_header(File& f, uint32_t data_size) {
    WavHeader h;
    memcpy(h.riff, "RIFF", 4);
    h.chunk_size       = 36 + data_size;
    memcpy(h.wave, "WAVE", 4);
    memcpy(h.fmt,  "fmt ", 4);
    h.fmt_size         = 16;
    h.audio_format     = 1;
    h.num_channels     = 1;
    h.sample_rate      = REC_SAMPLE_RATE;
    h.byte_rate        = REC_SAMPLE_RATE * 2;
    h.block_align      = 2;
    h.bits_per_sample  = 16;
    memcpy(h.data, "data", 4);
    h.data_size        = data_size;
    f.write((const uint8_t*)&h, sizeof(h));
}

// ---------------- I2S handles ----------------
static bool i2s_mic_install() { return AudioMgr::micOpen(REC_SAMPLE_RATE); }
static void i2s_mic_uninstall() { AudioMgr::micClose(); }

// ---------------- Lifecycle ----------------
void RecorderApp::onCreate() {}
void RecorderApp::onDestroy() {}

void RecorderApp::onEnter() {
    recording_ = false;
    playing_ = false;
    record_start_ms_ = 0;
    current_file_idx_ = -1;

    paused_ = false;
    seek_req_ = -1;
    play_pos_ = 0;
    play_total_ = 0;
    seeking_ = false;

    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    const bool P = screen_h() > screen_w();          // man hinh doc 240x320
    // ---- Back (trai tren) ----
    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 64, 28);
    lv_obj_set_pos(btn, 4, P ? 28 : 32);
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_color(bl, lv_color_hex(0x58A6FF), 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*){ closeApp(); }, LV_EVENT_CLICKED, NULL);

    // ---- Nut GHI AM (them vao khoang trong tren cung) ----
    btn_rec_ = lv_btn_create(screen_);
    lv_obj_set_size(btn_rec_, 84, P ? 34 : 28);
    if (P) lv_obj_set_pos(btn_rec_, 8, 62); else lv_obj_set_pos(btn_rec_, 120, 32);
    lv_obj_set_style_bg_color(btn_rec_, lv_color_hex(0xDA3633), 0);
    lv_obj_set_style_radius(btn_rec_, 14, 0);
    lv_obj_t* rl = lv_label_create(btn_rec_);
    lv_label_set_text(rl, LV_SYMBOL_AUDIO " REC");
    lv_obj_center(rl);
    lv_obj_add_event_cb(btn_rec_, on_rec, LV_EVENT_CLICKED, this);

    // ---- Nut tam dung / tiep tuc (phai tren, cam) ----
    btn_pause_ = lv_btn_create(screen_);
    lv_obj_set_size(btn_pause_, 34, 34);
    if (P) lv_obj_set_pos(btn_pause_, 198, 62); else lv_obj_set_pos(btn_pause_, 276, 62);
    lv_obj_set_style_radius(btn_pause_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(btn_pause_, lv_color_hex(0xF0883E), 0);
    lv_obj_t* stl = lv_label_create(btn_pause_);
    lv_label_set_text(stl, LV_SYMBOL_PAUSE);
    lv_obj_center(stl);
    lv_obj_add_event_cb(btn_pause_, on_pause, LV_EVENT_CLICKED, this);

    // ---- Thoi gian ghi (--:--) ----
    timer_label_ = lv_label_create(screen_);
    lv_label_set_text(timer_label_, "00:00");
    lv_obj_set_style_text_font(timer_label_, &vi_font_14, 0);
    lv_obj_set_style_text_color(timer_label_, lv_color_hex(0xF85149), 0);
    if (P) lv_obj_set_pos(timer_label_, 176, 34); else lv_obj_set_pos(timer_label_, 216, 38);

    // ---- Trang thai ----
    status_ = lv_label_create(screen_);
    lv_label_set_text(status_, "Sẵn sàng ghi âm");
    lv_obj_set_style_text_font(status_, &vi_font_12, 0);
    lv_obj_set_style_text_color(status_, lv_color_hex(0x8B949E), 0);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(status_, P ? 220 : 240);
    lv_obj_set_pos(status_, P ? 10 : 14, P ? 102 : 64);

    // ---- Thoi gian phat --:--/--:-- ----
    time_lbl_ = lv_label_create(screen_);
    lv_label_set_text(time_lbl_, "--:--/--:--");
    lv_obj_set_style_text_color(time_lbl_, lv_color_hex(0xF0883E), 0);
    if (P) lv_obj_set_pos(time_lbl_, 100, 70); else lv_obj_set_pos(time_lbl_, 27, 80);

    // ---- Thanh tien do ----
    slider_ = lv_slider_create(screen_);
    lv_obj_set_size(slider_, P ? 212 : 240, 6);
    lv_obj_set_pos(slider_, P ? 14 : 27, P ? 126 : 100);
    lv_slider_set_range(slider_, 0, 100);
    lv_obj_set_style_bg_color(slider_, lv_color_hex(0x30363D), LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider_, lv_color_hex(0xF0883E), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider_, lv_color_hex(0xF0883E), LV_PART_KNOB);
    lv_obj_add_event_cb(slider_, on_slider, LV_EVENT_ALL, this);

    // ---- Danh sach file (3 hang hien thi, cuon doc) ----
    file_list_ = lv_obj_create(screen_);
    lv_obj_set_size(file_list_, P ? 228 : 300, P ? 172 : 112);
    lv_obj_set_pos(file_list_, P ? 6 : 10, P ? 142 : 116);
    lv_obj_set_style_bg_opa(file_list_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(file_list_, 0, 0);
    lv_obj_set_style_pad_all(file_list_, 0, 0);
    lv_obj_set_style_pad_row(file_list_, 3, 0);
    lv_obj_set_flex_flow(file_list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(file_list_, LV_DIR_VER);

    scan_recordings();
    build_file_list_ui(file_list_);
}

void RecorderApp::onExit() {
    if (recording_) stop_record();
    if (playing_) stop_playback();
    { uint32_t t0 = millis(); while (play_task_ && millis() - t0 < 1500) delay(10); }
    AudioMgr::ampOff();
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    timer_label_ = nullptr;
    status_ = nullptr;
    btn_rec_ = nullptr;
    btn_pause_ = nullptr;
    slider_ = nullptr;
    time_lbl_ = nullptr;
    for (int i = 0; i < 64; i++) rows_[i] = nullptr;
    file_list_ = nullptr;
}

// ---------------- Ghi âm ----------------
void RecorderApp::rec_task(void* pv) {
    RecorderApp* self = (RecorderApp*)pv;
    int16_t buf[512];
    size_t skip = REC_SAMPLE_RATE * 3 / 10;   // bo 0.3 s dau (codec on dinh, tranh tieng "bup"), tinh theo mau
    // Xu ly tin hieu: loc DC (high-pass ~20 Hz) + tu dong tang am (AGC) dua tren dinh, toi da +30 dB, gioi han mem chong meo
    float dc_x = 0, dc_y = 0, gain = 4.0f;
    const float GMIN = 1.0f, GMAX = 32.0f, TARGET = 9000.0f;
    while (self->recording_) {
        int n = AudioMgr::micRead(buf, 512, 100);
        if (n > 0 && self->rec_file_) {
            if (skip > 0) { skip = ((size_t)n >= skip) ? 0 : skip - n; continue; }
            float pk = 0;
            for (int i = 0; i < n; i++) {                       // loc DC: y = x - x1 + 0.995*y1
                float x = (float)buf[i];
                float y = x - dc_x + 0.995f * dc_y; dc_x = x; dc_y = y;
                buf[i] = (int16_t)constrain((int)y, -32768, 32767);
                float ay = fabsf(y); if (ay > pk) pk = ay;
            }
            if (pk > 60.0f) {                                   // co tieng noi/am thanh -> chinh gain
                float want = TARGET / pk;
                if (want < gain) gain += (want - gain) * 0.5f;  // giam nhanh khi qua to
                else         gain += (want - gain) * 0.02f;     // tang cham khi nho
            }                                                    // im lang (< nguong) -> giu gain, khong khuech dai nhieu nen
            if (gain < GMIN) gain = GMIN; if (gain > GMAX) gain = GMAX;
            for (int i = 0; i < n; i++) {
                float v = buf[i] * gain;
                if (v > 24000.0f) v = 24000.0f + (v - 24000.0f) * 0.2f;       // gioi han mem
                else if (v < -24000.0f) v = -24000.0f + (v + 24000.0f) * 0.2f;
                if (v > 32767.0f) v = 32767.0f; if (v < -32768.0f) v = -32768.0f;
                buf[i] = (int16_t)v;
            }
            self->rec_file_.write((uint8_t*)buf, n * 2);
        }
    }
    self->rec_task_handle_ = nullptr;
    vTaskDelete(NULL);
}

void RecorderApp::start_record() {
    if (playing_) stop_playback();
    if (!sd_mount()) {
        if (status_) lv_label_set_text(status_, "Không có thẻ nhớ");
        return;
    }

    char path[96];
    uint32_t n = 0;
    do {
        snprintf(path, sizeof(path), "/rec_%04u.wav", (unsigned)n);
        n++;
    } while (SD_MMC.exists(path) && n < 9999);

    rec_file_ = SD_MMC.open(path, FILE_WRITE);
    if (!rec_file_) {
        if (status_) lv_label_set_text(status_, "Không tạo được file");
        return;
    }
    write_wav_header(rec_file_, 0);

    AudioMgr::ampOff();     // thu am: tat loa
    if (!i2s_mic_install()) {
        if (status_) lv_label_set_text(status_, "Lỗi I2S mic");
        rec_file_.close();
        return;
    }
    recording_ = true;
    record_start_ms_ = millis();

    xTaskCreatePinnedToCore(rec_task, "rec", 8192, this, 2, &rec_task_handle_, 0);

    if (status_) lv_label_set_text(status_, "Đang ghi âm...");
    if (btn_rec_) lv_label_set_text(lv_obj_get_child(btn_rec_, 0), LV_SYMBOL_STOP " STOP");
}

void RecorderApp::stop_record() {
    if (!recording_) return;
    recording_ = false;
    uint32_t t0 = millis();
    while (rec_task_handle_ && millis() - t0 < 1000) delay(10);
    i2s_mic_uninstall();

    if (rec_file_) {
        uint32_t data_size = rec_file_.size() - sizeof(WavHeader);
        rec_file_.seek(0);
        write_wav_header(rec_file_, data_size);
        rec_file_.close();
    }

    if (status_) lv_label_set_text(status_, "Đã lưu file mới");
    if (btn_rec_) lv_label_set_text(lv_obj_get_child(btn_rec_, 0), LV_SYMBOL_AUDIO " REC");

    scan_recordings();
    if (file_list_) build_file_list_ui(file_list_);
}

// ---------------- Phát lại WAV ----------------
bool RecorderApp::play_wav_file(const char* path) {
    // I2S da duoc mo (va codec da cau hinh) boi play_file() o task chinh
    File wav = SD_MMC.open(path);
    if (!wav) { AudioMgr::outClose(); return false; }
    uint32_t total = wav.size() > 44 ? wav.size() - 44 : 0;
    play_total_ = total;
    play_pos_ = 0;
    wav.seek(44);
    int16_t buf[256];
    while (wav.available() && playing_) {
        if (seek_req_ >= 0) {
            uint32_t off = ((uint32_t)seek_req_ * REC_SAMPLE_RATE * 2) & ~1u;
            if (off > total) off = total;
            wav.seek(44 + off);
            play_pos_ = off;
            seek_req_ = -1;
        }
        if (paused_) { vTaskDelay(pdMS_TO_TICKS(30)); continue; }
        size_t n = wav.read((uint8_t*)buf, sizeof(buf));
        if (n < 2) break;
        AudioMgr::outWriteMono16(buf, (int)(n / 2));
        play_pos_ = play_pos_ + n;
    }
    wav.close();
    AudioMgr::outClose();
    return true;
}

void RecorderApp::scan_recordings() {
    file_count_ = 0;
    if (!sd_mount()) return;
    File dir = SD_MMC.open("/");
    if (!dir) return;
    File f = dir.openNextFile();
    while (f && file_count_ < MAX_FILES) {
        if (!f.isDirectory()) {
            const char* nm = f.name();
            const char* base = strrchr(nm, '/');
            base = base ? base + 1 : nm;
            // Chi liet ke file ghi am (rec_*.wav); nhac tai len (da doi sang .wav) thuoc app Nhac
            if (strlen(base) > 4 && strncasecmp(base, "rec_", 4) == 0 && strcasecmp(base + strlen(base) - 4, ".wav") == 0) {
                snprintf(files_[file_count_], sizeof(files_[file_count_]), "/%s", base);
                file_count_++;
            }
        }
        f = dir.openNextFile();
    }
    dir.close();
}

void RecorderApp::build_file_list_ui(lv_obj_t* parent) {
    if (!parent) return;
    lv_obj_clean(parent);
    if (file_count_ == 0) {
        lv_obj_t* l = lv_label_create(parent);
        lv_label_set_text(l, "Chưa có file ghi âm");
        lv_obj_set_style_text_color(l, lv_color_hex(0x8B949E), 0);
        return;
    }
    for (int i = 0; i < 64; i++) rows_[i] = nullptr;
    for (int i = 0; i < file_count_; i++) {
        lv_obj_t* row = lv_btn_create(parent);
        rows_[i] = row;
        lv_obj_set_size(row, screen_w() < screen_h() ? 222 : 294, 33);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_bg_color(row, i == current_file_idx_ && playing_ ? lv_color_hex(0x30363D) : lv_color_hex(0x161B22), 0);
        lv_obj_set_style_shadow_width(row, 0, 0);
        lv_obj_t* lbl = lv_label_create(row);
        const char* base = strrchr(files_[i], '/');
        lv_label_set_text(lbl, base ? base + 1 : files_[i]);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_set_user_data(row, (void*)(intptr_t)i);
        lv_obj_add_event_cb(row, on_file_click, LV_EVENT_CLICKED, this);
    }
}

void RecorderApp::play_file(int idx) {
    if (idx < 0 || idx >= file_count_) return;
    if (recording_) return;
    if (playing_) { stop_playback(); uint32_t t0 = millis(); while (play_task_ && millis() - t0 < 1500) delay(10); }
    paused_ = false;
    seek_req_ = -1;
    play_pos_ = 0;
    playing_ = true;
    play_done_ = false;
    current_file_idx_ = idx;
    if (btn_pause_) lv_label_set_text(lv_obj_get_child(btn_pause_, 0), LV_SYMBOL_PAUSE);
    for (int i = 0; i < file_count_; i++) if (rows_[i]) lv_obj_set_style_bg_color(rows_[i], lv_color_hex(i == idx ? 0x30363D : 0x161B22), 0);
    const char* base = strrchr(files_[idx], '/');
    if (status_) lv_label_set_text_fmt(status_, "Phát: %s", base ? base + 1 : files_[idx]);
    snprintf(play_path_, sizeof(play_path_), "%s", files_[idx]);
    AudioMgr::ampOff();
    if (!AudioMgr::outOpen(REC_SAMPLE_RATE)) { playing_ = false; play_done_ = true; return; }   // mo I2S + cau hinh codec (task chinh)
    xTaskCreatePinnedToCore(play_task, "play", 8192, this, 1, &play_task_, 0);
    delay(40);        // cho I2S/MCLK on dinh roi moi bat loa
    AudioMgr::ampOn();
}

void RecorderApp::play_task(void* pv) {
    RecorderApp* self = (RecorderApp*)pv;
    self->play_wav_file(self->play_path_);
    self->play_done_ = true;
    self->play_task_ = nullptr;
    vTaskDelete(NULL);
}

void RecorderApp::stop_playback() {
    playing_ = false;
    paused_ = false;
    if (status_) lv_label_set_text(status_, "Sẵn sàng ghi âm");
}

// ---------------- Events ----------------
void RecorderApp::on_file_click(lv_event_t* e) {
    RecorderApp* s = (RecorderApp*)lv_event_get_user_data(e);
    int i = (int)(intptr_t)lv_obj_get_user_data(lv_event_get_target(e));
    if (s && i >= 0) s->play_file(i);
}

// Nut cam: tam dung / tiep tuc phat; neu dang ghi thi dung ghi; neu rong thi phat lai file hien tai
void RecorderApp::on_pause(lv_event_t* e) {
    RecorderApp* s = (RecorderApp*)lv_event_get_user_data(e);
    if (!s) return;
    if (s->recording_) { s->stop_record(); return; }
    if (s->playing_) {
        s->paused_ = !s->paused_;
        lv_label_set_text(lv_obj_get_child(s->btn_pause_, 0), s->paused_ ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);
    } else if (s->current_file_idx_ >= 0) {
        s->play_file(s->current_file_idx_);
    } else if (s->file_count_ > 0) {
        s->play_file(0);
    }
}

// Keo thanh tien do de tua
void RecorderApp::on_slider(lv_event_t* e) {
    RecorderApp* s = (RecorderApp*)lv_event_get_user_data(e);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) s->seeking_ = true;
    else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        s->seeking_ = false;
        if (s->playing_) s->seek_req_ = lv_slider_get_value(s->slider_);
    }
}

void RecorderApp::on_rec(lv_event_t* e) {
    RecorderApp* s = (RecorderApp*)lv_event_get_user_data(e);
    if (!s) return;
    if (!s->recording_) s->start_record();
    else s->stop_record();
}

// ---------------- Timer ----------------
void RecorderApp::update_timer() {
    if (!timer_label_) return;
    char b[16];
    if (!recording_) strcpy(b, "00:00");
    else {
        uint32_t sec = (millis() - record_start_ms_) / 1000;
        snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
    }
    if (strcmp(lv_label_get_text(timer_label_), b) != 0) lv_label_set_text(timer_label_, b);   // khong ve lai ~200 lan/giay
}

void RecorderApp::onUpdate() {
    if (!screen_) return;
    if (play_done_) {
        play_done_ = false;
        playing_ = false;
        paused_ = false;
        AudioMgr::ampOff();
        if (status_) lv_label_set_text(status_, "Sẵn sàng ghi âm");
        if (btn_pause_) lv_label_set_text(lv_obj_get_child(btn_pause_, 0), LV_SYMBOL_PLAY);
        if (slider_) lv_slider_set_value(slider_, 0, LV_ANIM_OFF);
        if (time_lbl_) lv_label_set_text(time_lbl_, "--:--/--:--");
        for (int i = 0; i < file_count_; i++) if (rows_[i]) lv_obj_set_style_bg_color(rows_[i], lv_color_hex(0x161B22), 0);
    }
    update_timer();

    uint32_t now = millis();
    if (playing_ && now - last_ui_ms_ >= 300) {
        last_ui_ms_ = now;
        uint32_t bps = REC_SAMPLE_RATE * 2;
        uint32_t cur = play_pos_ / bps, dur = play_total_ / bps;
        if (!seeking_ && slider_) {
            if (dur > 0) lv_slider_set_range(slider_, 0, dur);
            lv_slider_set_value(slider_, cur, LV_ANIM_OFF);
        } else if (seeking_ && slider_) {
            cur = lv_slider_get_value(slider_);
        }
        if (time_lbl_) {
            char b[24];
            snprintf(b, sizeof(b), "%02u:%02u/%02u:%02u", (unsigned)(cur / 60), (unsigned)(cur % 60), (unsigned)(dur / 60), (unsigned)(dur % 60));
            lv_label_set_text(time_lbl_, b);
        }
    }
}