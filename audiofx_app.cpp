#include "task_util.h"
#include "audiofx_app.h"
#include "audiofx.h"
#include "audio_manager.h"
#include "display.h"
#include "sd_card.h"
#include "codec.h"
#include "pcmfile.h"
#include <Arduino.h>
#include "vi_font.h"

AudioFxApp audioFxApp;

// ====== Bo phat WAV / MP3 qua PcmFile (MP3 ra mono) ======
static volatile bool fx_run = false, fx_done = false, fx_paused = false, fx_task_done = true;

static void fx_wav_task(void*) {
    while (fx_run) {
        if (fx_paused) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
        if (!PcmFile::pump()) { fx_done = true; break; }
    }
    fx_task_done = true;
    vTaskDelete(NULL);
}

static void fx_stop_engine() {
    fx_run = false;
    uint32_t t0 = millis();
    while (!fx_task_done && millis() - t0 < 1500) delay(5);
    PcmFile::close();
    AudioMgr::outClose();
}

// ====== Danh sach bai ======
#define FX_MAX_FILES 30
static char fx_names[FX_MAX_FILES][64];
static int  fx_count = 0, fx_idx = -1;
static bool fx_playing = false;

static void fx_scan() {
    fx_count = 0;
    if (!sd_mount()) return;
    File r = SD_MMC.open("/");
    if (!r) return;
    File f = r.openNextFile();
    while (f && fx_count < FX_MAX_FILES) {
        if (!f.isDirectory()) {
            String n = f.name(); n.toLowerCase();
            if (PcmFile::supported(n.c_str())) {
                const char* nm = f.name(); const char* base = strrchr(nm, '/'); base = base ? base + 1 : nm;
                if (strncasecmp(base, "rec_", 4) != 0 && strlen(base) < 62) {
                    snprintf(fx_names[fx_count], sizeof(fx_names[0]), "/%s", base);
                    fx_count++;
                }
            }
        }
        f = r.openNextFile();
    }
    r.close();
}

// ====== Giao dien ======
enum { C_PRE, C_HPF, C_EQ0, C_EQ1, C_EQ2, C_EQ3, C_EQ4, C_THR, C_RATIO, C_MK, C_DLYT, C_DLYMIX, C_REVMIX, C_REVSIZE, C_COUNT };
static lv_obj_t* s_screen = nullptr;
static lv_obj_t* s_val[C_COUNT];
static lv_obj_t* s_sl[C_COUNT];
static lv_obj_t* s_track = nullptr;
static lv_obj_t* s_play_lbl = nullptr;
static lv_obj_t* s_sw_on = nullptr, *s_sw_comp = nullptr, *s_sw_amp = nullptr, *s_dd = nullptr;

static int ctl_get(int id) {
    using namespace AudioFx;
    switch (id) {
        case C_PRE: return p.pre;      case C_HPF: return p.hpf;
        case C_EQ0: case C_EQ1: case C_EQ2: case C_EQ3: case C_EQ4: return p.eq[id - C_EQ0];
        case C_THR: return p.comp_thr; case C_RATIO: return p.comp_ratio; case C_MK: return p.comp_mk;
        case C_DLYT: return p.dly_t;   case C_DLYMIX: return p.dly_mix;
        case C_REVMIX: return p.rev_mix; default: return p.rev_size;
    }
}
static void ctl_set(int id, int v) {
    using namespace AudioFx;
    switch (id) {
        case C_PRE: p.pre = v; break;           case C_HPF: p.hpf = v; break;
        case C_EQ0: case C_EQ1: case C_EQ2: case C_EQ3: case C_EQ4: p.eq[id - C_EQ0] = v; break;
        case C_THR: p.comp_thr = v; break;      case C_RATIO: p.comp_ratio = v; break;   case C_MK: p.comp_mk = v; break;
        case C_DLYT: p.dly_t = v; break;        case C_DLYMIX: p.dly_mix = v; break;
        case C_REVMIX: p.rev_mix = v; break;    default: p.rev_size = v; break;
    }
}
static void ctl_text(int id, int v, char* o, size_t n) {
    static const char* HP[6] = { "Tắt", "40 Hz", "60 Hz", "80 Hz", "100 Hz", "150 Hz" };
    switch (id) {
        case C_HPF: snprintf(o, n, "%s", HP[v < 0 ? 0 : (v > 5 ? 5 : v)]); break;
        case C_RATIO: snprintf(o, n, "%d : 1", v); break;
        case C_DLYT: snprintf(o, n, "%d ms", v * 10); break;
        case C_DLYMIX: case C_REVMIX: snprintf(o, n, "%d %%", v); break;
        case C_REVSIZE: snprintf(o, n, "%d", v); break;
        default: snprintf(o, n, "%+d dB", v); break;
    }
}

// Thanh truot KHONG tu nhan cham nua (de vuot doc cuon danh sach khong bi doi gia tri nham).
// Chi khi ngon tay keo NGANG (>12 px va ngang hon doc) tren hang thi moi doi gia tri, theo do dich chuyen tuong doi.
static int  s_drag_id = -1, s_sx = 0, s_sy = 0, s_sv = 0;
static bool s_dragging = false;
static void apply_value(int id, int v) {
    int mn = lv_slider_get_min_value(s_sl[id]), mx = lv_slider_get_max_value(s_sl[id]);
    if (v < mn) v = mn;
    if (v > mx) v = mx;
    if (v == ctl_get(id)) return;
    ctl_set(id, v);
    lv_slider_set_value(s_sl[id], v, LV_ANIM_OFF);
    char t[16]; ctl_text(id, v, t, sizeof(t));
    if (s_val[id]) lv_label_set_text(s_val[id], t);
    AudioFx::changed();
}
static void row_cb(lv_event_t* e) {
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    lv_event_code_t c = lv_event_get_code(e);
    lv_indev_t* in = lv_indev_get_act();
    lv_point_t pt = {0, 0};
    if (in) lv_indev_get_point(in, &pt);
    if (c == LV_EVENT_PRESSED) {
        s_drag_id = id; s_sx = pt.x; s_sy = pt.y; s_sv = ctl_get(id); s_dragging = false;
    } else if (c == LV_EVENT_PRESSING && s_drag_id == id) {
        int dx = pt.x - s_sx, dy = pt.y - s_sy;
        if (!s_dragging && abs(dx) > 12 && abs(dx) > 2 * abs(dy)) {
            s_dragging = true;
            lv_obj_set_style_bg_color(s_sl[id], lv_color_white(), LV_PART_KNOB);
            lv_obj_set_style_pad_all(s_sl[id], 7, LV_PART_KNOB);
        }
        if (s_dragging) {
            int mn = lv_slider_get_min_value(s_sl[id]), mx = lv_slider_get_max_value(s_sl[id]);
            int w = lv_obj_get_width(s_sl[id]); if (w < 20) w = 20;
            apply_value(id, s_sv + (dx * (mx - mn)) / w);
        }
    } else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        if (s_dragging && s_drag_id == id) {
            AudioFx::save();
            lv_obj_set_style_pad_all(s_sl[id], 4, LV_PART_KNOB);
        }
        s_dragging = false; s_drag_id = -1;
    }
}

static void refresh_all() {
    for (int i = 0; i < C_COUNT; i++) {
        if (!s_sl[i]) continue;
        int v = ctl_get(i);
        lv_slider_set_value(s_sl[i], v, LV_ANIM_OFF);
        char t[16]; ctl_text(i, v, t, sizeof(t));
        if (s_val[i]) lv_label_set_text(s_val[i], t);
    }
    if (s_sw_on)   { if (AudioFx::p.on) lv_obj_add_state(s_sw_on, LV_STATE_CHECKED); else lv_obj_clear_state(s_sw_on, LV_STATE_CHECKED); }
    if (s_sw_comp) { if (AudioFx::p.comp_on) lv_obj_add_state(s_sw_comp, LV_STATE_CHECKED); else lv_obj_clear_state(s_sw_comp, LV_STATE_CHECKED); }
}

static void lbl_style(lv_obj_t* l) {                     // chu sang, dat truc tiep tren nhan
    lv_obj_set_style_text_color(l, lv_color_hex(0xE6EDF3), 0);
    lv_obj_set_style_text_opa(l, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(l, &vi_font_12, 0);
}
static lv_obj_t* add_row(lv_obj_t* list, int h) {
    lv_obj_t* r = lv_obj_create(list);
    lv_obj_set_size(r, lv_pct(100), h);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x21262D), 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_radius(r, 8, 0);
    lv_obj_set_style_text_color(r, lv_color_hex(0xE6EDF3), 0);      // theme mac dinh cho chu toi tren nen panel -> dat mau ro rang
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    return r;
}
static lv_obj_t* add_title(lv_obj_t* list, const char* t) {
    lv_obj_t* l = lv_label_create(list);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, &vi_font_12, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0x8B949E), 0);
    return l;
}
static void add_slider(lv_obj_t* list, int id, const char* name, int mn, int mx, uint32_t col) {
    lv_obj_t* r = add_row(list, 46);
    lv_obj_t* nm = lv_label_create(r);
    lv_label_set_text(nm, name);
    lbl_style(nm);
    lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 10, 5);
    s_val[id] = lv_label_create(r);
    lv_obj_set_style_text_font(s_val[id], &vi_font_12, 0);
    lv_obj_set_style_text_color(s_val[id], lv_color_hex(0x58A6FF), 0);
    lv_obj_align(s_val[id], LV_ALIGN_TOP_RIGHT, -10, 5);
    s_sl[id] = lv_slider_create(r);
    lv_slider_set_range(s_sl[id], mn, mx);
    lv_obj_set_size(s_sl[id], lv_pct(88), 8);
    lv_obj_align(s_sl[id], LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_clear_flag(s_sl[id], LV_OBJ_FLAG_CLICKABLE);      // chi hien thi; hang xu ly keo ngang
    lv_obj_set_style_bg_color(s_sl[id], lv_color_hex(0x30363D), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_sl[id], lv_color_hex(col), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_sl[id], lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(s_sl[id], 4, LV_PART_KNOB);
    lv_obj_add_event_cb(r, row_cb, LV_EVENT_ALL, (void*)(intptr_t)id);
}
static lv_obj_t* add_switch(lv_obj_t* list, const char* name, bool on, lv_event_cb_t cb) {
    lv_obj_t* r = add_row(list, 38);
    lv_obj_t* nm = lv_label_create(r);
    lv_label_set_text(nm, name);
    lbl_style(nm);
    lv_obj_align(nm, LV_ALIGN_LEFT_MID, 10, 0);
    lv_obj_t* sw = lv_switch_create(r);
    lv_obj_set_size(sw, 40, 22);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -10, 0);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return sw;
}

// ---- phat nhac ----
static void update_track_label() {
    if (!s_track) return;
    char b[96];
    if (fx_count == 0) snprintf(b, sizeof(b), "Chưa có file .wav / .mp3 trên thẻ nhớ");
    else if (fx_idx < 0) snprintf(b, sizeof(b), "%d bài - nhấn Play", fx_count);
    else snprintf(b, sizeof(b), "%d/%d  %s", fx_idx + 1, fx_count, fx_names[fx_idx] + 1);
    lv_label_set_text(s_track, b);
}
static void fx_play(int idx) {
    if (idx < 0 || idx >= fx_count) return;
    fx_stop_engine();
    AudioMgr::ampOff();
    fx_idx = idx;
    bool ok = false;
    if (PcmFile::open(fx_names[idx])) {
        ok = AudioMgr::outOpen(PcmFile::sampleRate());
        if (ok) {
            fx_paused = false; fx_done = false; fx_run = true; fx_task_done = false;
            static PsTask s_pt;
            if (!task_create_any(s_pt, fx_wav_task, "fxwav", PcmFile::taskStack(), NULL, 3, 0)) { fx_run = false; fx_task_done = true; AudioMgr::outClose(); PcmFile::close(); ok = false; }
            else AudioMgr::ampOn();                 // o che do "ampli tắt" chi mo codec, khong bat ampli loa
        } else PcmFile::close();
    }
    fx_playing = ok;
    if (s_play_lbl) lv_label_set_text(s_play_lbl, ok ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    update_track_label();
}
static void on_play(lv_event_t*) {
    if (!fx_playing) { fx_play(fx_idx >= 0 ? fx_idx : 0); return; }
    fx_paused = !fx_paused;
    if (s_play_lbl) lv_label_set_text(s_play_lbl, fx_paused ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);
}
static void on_next(lv_event_t*) { if (fx_count) fx_play((fx_idx + 1) % fx_count); }
static void on_prev(lv_event_t*) { if (fx_count) fx_play((fx_idx <= 0 ? fx_count : fx_idx) - 1); }

static void sw_on_cb(lv_event_t* e)   { AudioFx::p.on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); AudioFx::changed(); AudioFx::save(); }
static void sw_comp_cb(lv_event_t* e) { AudioFx::p.comp_on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); AudioFx::changed(); AudioFx::save(); }
static void sw_amp_cb(lv_event_t* e) {
    bool amp_on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    AudioMgr::setTapMode(!amp_on);            // tat cong tac = ampli tren bo tat (lay tin hieu ra ngoai)
    if (amp_on && fx_playing) AudioMgr::ampOn();
}
static void dd_cb(lv_event_t* e) {
    AudioFx::applyPreset(lv_dropdown_get_selected(lv_event_get_target(e)));
    refresh_all();
    AudioFx::save();
}
static void dd_open_cb(lv_event_t* e) {
    lv_obj_t* ddl = lv_dropdown_get_list(lv_event_get_target(e));
    if (!ddl) return;
    lv_obj_set_style_bg_color(ddl, lv_color_hex(0x21262D), 0);
    lv_obj_set_style_text_color(ddl, lv_color_hex(0xE6EDF3), 0);
    lv_obj_set_style_border_color(ddl, lv_color_hex(0x30363D), 0);
    lv_obj_set_style_bg_color(ddl, lv_color_hex(0x1F6FEB), LV_PART_SELECTED | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(ddl, lv_color_white(), LV_PART_SELECTED | LV_STATE_CHECKED);
}
static void reset_cb(lv_event_t*) {
    AudioFx::reset(); refresh_all();
    if (s_dd) lv_dropdown_set_selected(s_dd, 0);
    AudioFx::save();
}

static lv_obj_t* tbtn(lv_obj_t* parent, int w, const char* sym, lv_event_cb_t cb, lv_obj_t** lbl_out) {
    lv_obj_t* b = lv_btn_create(parent);
    lv_obj_set_size(b, w, 34);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x30363D), 0);
    lv_obj_set_style_radius(b, 17, 0);
    lv_obj_set_style_text_color(b, lv_color_hex(0xE6EDF3), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, sym);
    lv_obj_center(l);
    if (lbl_out) *lbl_out = l;
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

void AudioFxApp::onCreate() { AudioFx::load(); }
void AudioFxApp::onDestroy() {}

void AudioFxApp::onEnter() {
    const int W = screen_w(), H = screen_h();
    for (int i = 0; i < C_COUNT; i++) { s_val[i] = nullptr; s_sl[i] = nullptr; }
    AudioMgr::setTapMode(true);               // vao app: ampli loa tren bo tat
    AudioMgr::ampOff();
    AudioMgr::outClose(); AudioMgr::micClose();
    fx_run = false; fx_task_done = true; fx_paused = false; fx_done = false; fx_playing = false; fx_idx = -1;
    fx_scan();

    s_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_screen, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(s_screen, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(s_screen);

    lv_obj_t* btn = lv_btn_create(s_screen);
    lv_obj_set_size(btn, 60, 32);
    lv_obj_align(btn, LV_ALIGN_TOP_LEFT, 8, 32);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xE6EDF3), 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*) { closeApp(); }, LV_EVENT_CLICKED, NULL);
    lv_obj_t* title = lv_label_create(s_screen);
    lv_label_set_text(title, "Audio FX");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 20, 38);

    lv_obj_t* list = lv_obj_create(s_screen);
    lv_obj_set_size(list, W - 8, H - 70);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 68);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(list, lv_color_hex(0xE6EDF3), 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 2, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(list, 6, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);

    // --- Trinh phat ---
    lv_obj_t* pc = add_row(list, 84);
    s_track = lv_label_create(pc);
    lv_obj_set_width(s_track, lv_pct(92));
    lv_label_set_long_mode(s_track, LV_LABEL_LONG_DOT);
    lbl_style(s_track);
    lv_obj_align(s_track, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_t* br = lv_obj_create(pc);
    lv_obj_set_size(br, lv_pct(100), 40);
    lv_obj_align(br, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_set_style_bg_opa(br, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(br, 0, 0);
    lv_obj_set_style_pad_all(br, 0, 0);
    lv_obj_clear_flag(br, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(br, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(br, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(br, 10, 0);
    tbtn(br, 52, LV_SYMBOL_PREV, on_prev, nullptr);
    tbtn(br, 64, LV_SYMBOL_PLAY, on_play, &s_play_lbl);
    tbtn(br, 52, LV_SYMBOL_NEXT, on_next, nullptr);
    update_track_label();

    // --- Cong tac ---
    s_sw_on  = add_switch(list, "Bật hiệu ứng", AudioFx::p.on, sw_on_cb);
    s_sw_amp = add_switch(list, "Ampli loa trên bo", false, sw_amp_cb);

    // --- Preset ---
    lv_obj_t* pr = add_row(list, 42);
    lv_obj_t* pn = lv_label_create(pr);
    lv_label_set_text(pn, "Preset");
    lbl_style(pn);
    lv_obj_align(pn, LV_ALIGN_LEFT_MID, 10, 0);
    s_dd = lv_dropdown_create(pr);
    lv_dropdown_set_options(s_dd, AudioFx::PRESET_NAMES);
    lv_obj_set_width(s_dd, 110);
    lv_obj_set_style_text_font(s_dd, &vi_font_12, 0);
    lv_obj_align(s_dd, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_set_style_bg_color(s_dd, lv_color_hex(0x30363D), 0);
    lv_obj_set_style_text_color(s_dd, lv_color_hex(0xE6EDF3), 0);
    lv_obj_set_style_border_width(s_dd, 0, 0);
    lv_obj_add_event_cb(s_dd, dd_open_cb, LV_EVENT_READY, NULL);       // danh sach tha xuong chi ton tai khi mo -> to mau luc do
    lv_obj_add_event_cb(s_dd, dd_cb, LV_EVENT_VALUE_CHANGED, NULL);

    add_title(list, "Tiền xử lý  (kéo NGANG trên thanh để chỉnh)");
    add_slider(list, C_PRE, "Gain trước", -12, 12, 0xE3B341);
    add_slider(list, C_HPF, "Lọc thông cao (HPF)", 0, 5, 0x3FB950);
    add_title(list, "Cân bằng tần số (EQ)");
    static const char* EQN[5] = { "60 Hz (trầm)", "250 Hz", "1 kHz", "4 kHz", "10 kHz (cao)" };
    for (int i = 0; i < 5; i++) add_slider(list, C_EQ0 + i, EQN[i], -12, 12, 0x58A6FF);
    add_title(list, "Nén (compressor)");
    s_sw_comp = add_switch(list, "Bật nén", AudioFx::p.comp_on, sw_comp_cb);
    add_slider(list, C_THR, "Ngưỡng", -40, 0, 0xDA3633);
    add_slider(list, C_RATIO, "Tỷ lệ", 1, 8, 0xDA3633);
    add_slider(list, C_MK, "Bù gain", 0, 12, 0xDA3633);
    add_title(list, "Trễ (echo)");
    add_slider(list, C_DLYT, "Thời gian trễ", 0, 40, 0x8957E5);
    add_slider(list, C_DLYMIX, "Mức trễ", 0, 60, 0x8957E5);
    add_title(list, "Vang (reverb)");
    add_slider(list, C_REVMIX, "Mức vang", 0, 60, 0x1F6FEB);
    add_slider(list, C_REVSIZE, "Kích thước phòng", 0, 100, 0x1F6FEB);

    lv_obj_t* rb = lv_btn_create(list);
    lv_obj_set_size(rb, lv_pct(100), 36);
    lv_obj_set_style_bg_color(rb, lv_color_hex(0x8E1519), 0);
    lv_obj_set_style_text_color(rb, lv_color_white(), 0);
    lv_obj_set_style_radius(rb, 8, 0);
    lv_obj_t* rl = lv_label_create(rb);
    lv_label_set_text(rl, "Đặt lại (phẳng)");
    lv_obj_center(rl);
    lv_obj_add_event_cb(rb, reset_cb, LV_EVENT_CLICKED, NULL);
    refresh_all();
}

void AudioFxApp::onExit() {
    fx_stop_engine();
    fx_playing = false;
    AudioMgr::ampOff();
    AudioMgr::setTapMode(false);              // ra khoi app: cac app khac dung ampli binh thuong
    AudioFx::save();
    if (s_screen) { lv_obj_del(s_screen); s_screen = nullptr; }
    for (int i = 0; i < C_COUNT; i++) { s_val[i] = nullptr; s_sl[i] = nullptr; }
    s_track = s_play_lbl = s_sw_on = s_sw_comp = s_sw_amp = s_dd = nullptr;
}

void AudioFxApp::onUpdate() {
    if (fx_playing && fx_done && fx_count > 0) {     // het bai -> bai ke tiep
        fx_done = false;
        fx_play((fx_idx + 1) % fx_count);
    }
}
