#include "visualizer.h"
#include "config.h"
#include "pins.h"
#include "display.h"
#include "codec.h"
#include "audio_manager.h"
#include <Arduino.h>
#include <driver/i2s_std.h>
#include <arduinoFFT.h>
#include <cmath>
#include <esp_heap_caps.h>
#include "vi_font.h"

VisualizerApp visualizerApp;
#define SAMPLE_RATE 32000   // Nyquist 16 kHz -> du cho cac dai den 12.5 kHz (truoc: 16 kHz bi hut dai cao, chia 0)
#define FFT_SIZE 512
#define NUM_BARS 16

static lv_obj_t* screen_=nullptr;
static lv_obj_t* bars_obj_=nullptr;          // 1 doi tuong ve tat ca cot (cot gom cac "đèn LED")
static lv_obj_t* bg_canvas_=nullptr;
static lv_color_t* bg_buf_=nullptr;
static float bar_heights_[NUM_BARS]={0};
static float peak_[NUM_BARS]={0};
static int s_bw = 14, s_bgp = 4, s_segh = 6;     // doi theo huong man hinh (ngang / doc)
#define SEG_G   2
static int s_segs = 15;                           // ngang 15 doan (120 px), doc 24 doan
static float vReal[FFT_SIZE];
static float vImag[FFT_SIZE];
static ArduinoFFT<float> FFT(vReal, vImag, FFT_SIZE, SAMPLE_RATE);
static const float FREQ_EDGES_HZ[NUM_BARS+1]={60,100,160,250,400,630,1000,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500};

static bool viz_open = false;
static bool i2s_mic_init() { viz_open = AudioMgr::micOpen(SAMPLE_RATE); return viz_open; }

static void i2s_mic_read(int16_t* dst, int n) {
    int got = AudioMgr::micRead(dst, n, 100);
    if (got < n) memset(dst + got, 0, (n - got) * sizeof(int16_t));
}

// Do lon 1 dai (dB so voi full-scale), co bu do doc pho nhac (giam ~3 dB/octave)
static float band_db(int b) {
    int lo = (int)(FREQ_EDGES_HZ[b]   * FFT_SIZE / SAMPLE_RATE);
    int hi = (int)(FREQ_EDGES_HZ[b+1] * FFT_SIZE / SAMPLE_RATE);
    if (lo < 1) lo = 1;
    if (hi <= lo) hi = lo + 1;
    if (hi > FFT_SIZE / 2) hi = FFT_SIZE / 2;
    if (lo >= hi) lo = hi - 1;
    float peak = 0;
    for (int k = lo; k < hi; k++) if (vReal[k] > peak) peak = vReal[k];   // complexToMagnitude() da ghi vao vReal
    // Cua so Hann: bien do sin = |X| / (N/4)
    float amp = peak / (FFT_SIZE / 4.0f);
    float db = 20.0f * log10f(amp / 32768.0f + 1e-9f);
    float fc = sqrtf(FREQ_EDGES_HZ[b] * FREQ_EDGES_HZ[b+1]);
    float tilt = 3.0f * log2f((fc < 100.0f ? 100.0f : fc) / 100.0f);
    return db + tilt;
}

// Dinh dang tan so: 800 -> "800", 1600 -> "1.6k", 2000 -> "2k"
static void fmt_freq(float f, char* out, size_t n) {
    if (f < 1000.0f) snprintf(out, n, "%d", (int)(f + 0.5f));
    else {
        float k = f / 1000.0f;
        if (fabsf(k - roundf(k)) < 0.01f) snprintf(out, n, "%dk", (int)roundf(k));
        else snprintf(out, n, "%.1fk", k);
    }
}

// Mau cot: tim -> xanh duong -> cyan -> xanh la (trai -> phai)
static lv_color_t bar_color(int i) {
    static const uint32_t stops[4] = {0xC24BFF, 0x4C8DFF, 0x34E0D2, 0x8BF06A};
    float t = (NUM_BARS > 1) ? (float)i / (NUM_BARS - 1) * 3.0f : 0;
    int k = (int)t; if (k > 2) k = 2;
    float f = t - k;
    return lv_color_mix(lv_color_hex(stops[k + 1]), lv_color_hex(stops[k]), (uint8_t)(f * 255));
}

static void bars_draw_cb(lv_event_t* e) {
    lv_obj_t* o = lv_event_get_target(e);
    lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
    lv_area_t co; lv_obj_get_coords(o, &co);
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.radius = 1; d.border_width = 0; d.bg_opa = LV_OPA_COVER;
    for (int i = 0; i < NUM_BARS; i++) {
        int n = (int)(bar_heights_[i] / 100.0f * s_segs + 0.5f);
        lv_color_t col = bar_color(i);
        int x1 = co.x1 + i * (s_bw + s_bgp);
        for (int s = 0; s < n && s < s_segs; s++) {
            lv_area_t a; a.x1 = x1; a.x2 = x1 + s_bw - 1;
            a.y2 = co.y2 - s * (s_segh + SEG_G); a.y1 = a.y2 - s_segh + 1;
            d.bg_color = col;
            lv_draw_rect(ctx, &d, &a);
        }
        int ps = (int)(peak_[i] / 100.0f * s_segs + 0.5f) - 1;          // diem dinh roi cham
        if (ps >= n && ps < s_segs) {
            lv_area_t a; a.x1 = x1; a.x2 = x1 + s_bw - 1;
            a.y2 = co.y2 - ps * (s_segh + SEG_G); a.y1 = a.y2 - s_segh + 1;
            d.bg_color = lv_color_mix(lv_color_white(), col, 150);
            lv_draw_rect(ctx, &d, &a);
        }
    }
}

// Ve nen 1 lan vao canvas (PSRAM): troi tim dam, mat troi/mandala vang, nui luoi tim (trai) / xanh ngoc (phai), mat dat luoi phoi canh
static void paint_background(lv_obj_t* cv) {
    // troi: gradient doc theo dai 4 px
    lv_draw_rect_dsc_t rd; lv_draw_rect_dsc_init(&rd); rd.border_width = 0; rd.radius = 0;
    for (int y = 0; y < 240; y += 4) {
        float t = y / 240.0f;
        lv_color_t c1 = lv_color_mix(lv_color_hex(0x1C0B3F), lv_color_hex(0x0A0420), (uint8_t)(t * 2 * 255 > 255 ? 255 : t * 2 * 255));
        rd.bg_color = (t < 0.62f) ? c1 : lv_color_mix(lv_color_hex(0x03010C), lv_color_hex(0x140A30), (uint8_t)((t - 0.62f) / 0.38f * 255));
        lv_canvas_draw_rect(cv, 0, y, 320, 4, &rd);
    }
    const int HZ = 150, CX = 160;       // duong chan troi / tam mandala
    // mandala vang
    lv_draw_arc_dsc_t ad; lv_draw_arc_dsc_init(&ad);
    ad.color = lv_color_hex(0xD9B25A); ad.opa = LV_OPA_50; ad.width = 1;
    for (int r = 36; r <= 104; r += 17) lv_canvas_draw_arc(cv, CX, HZ, r, 180, 360, &ad);
    lv_draw_line_dsc_t ld; lv_draw_line_dsc_init(&ld);
    ld.color = lv_color_hex(0xD9B25A); ld.opa = LV_OPA_30; ld.width = 1;
    for (int k = 0; k <= 24; k++) {
        float an = M_PI + M_PI * k / 24.0f;
        lv_point_t p[2] = {{(lv_coord_t)(CX + 36 * cosf(an)), (lv_coord_t)(HZ + 36 * sinf(an))},
                           {(lv_coord_t)(CX + 104 * cosf(an)), (lv_coord_t)(HZ + 104 * sinf(an))}};
        lv_canvas_draw_line(cv, p, 2, &ld);
    }
    // nui: duong so + soc doc (tim ben trai, xanh ngoc ben phai)
    for (int side = 0; side < 2; side++) {
        ld.color = lv_color_hex(side == 0 ? 0xB44CFF : 0x2DE0C0); ld.opa = LV_OPA_70; ld.width = 1;
        int x0 = side == 0 ? 0 : 175, x1 = side == 0 ? 150 : 320;
        float peak = side == 0 ? 52 : 40;
        int prevx = x0, prevy = HZ;
        for (int x = x0; x <= x1; x += 5) {
            float u = (float)(x - x0) / (x1 - x0);
            float yy = HZ - peak * (sinf(M_PI * u) * (0.75f + 0.25f * sinf(u * 17.0f)));
            lv_point_t p[2] = {{(lv_coord_t)prevx, (lv_coord_t)prevy}, {(lv_coord_t)x, (lv_coord_t)yy}};
            if (x > x0) lv_canvas_draw_line(cv, p, 2, &ld);
            if ((x / 5) % 2 == 0) { lv_point_t v[2] = {{(lv_coord_t)x, (lv_coord_t)yy}, {(lv_coord_t)x, HZ}}; ld.opa = LV_OPA_30; lv_canvas_draw_line(cv, v, 2, &ld); ld.opa = LV_OPA_70; }
            prevx = x; prevy = (int)yy;
        }
    }
    // mat dat luoi phoi canh
    for (int side = 0; side < 2; side++) {
        ld.color = lv_color_hex(side == 0 ? 0x9B3FE0 : 0x23B89C); ld.opa = LV_OPA_50; ld.width = 1;
        for (int i = 1; i <= 8; i++) {                      // ngang
            int y = HZ + (int)(90.0f * (i / 8.0f) * (i / 8.0f));
            lv_point_t p[2] = {{(lv_coord_t)(side == 0 ? 0 : CX), (lv_coord_t)y}, {(lv_coord_t)(side == 0 ? CX : 319), (lv_coord_t)y}};
            lv_canvas_draw_line(cv, p, 2, &ld);
        }
        for (int k = 0; k <= 8; k++) {                      // doc huong ve diem bien mat
            int xb = side == 0 ? -120 + k * 35 : CX + k * 35 + 5;
            lv_point_t p[2] = {{CX, HZ}, {(lv_coord_t)xb, 239}};
            lv_canvas_draw_line(cv, p, 2, &ld);
        }
    }
}

void VisualizerApp::onCreate() {}
void VisualizerApp::onDestroy() {}

void VisualizerApp::onEnter() {
    AudioMgr::ampOff();     // chi nghe mic, khong phat ra loa
    if (!i2s_mic_init()) Serial.println("Visualizer: I2S mic init failed");

    const bool P = screen_h() > screen_w();          // man hinh doc 240x320: cot hep hon nhung cao hon
    s_bw = P ? 10 : 14; s_bgp = 4; s_segh = P ? 7 : 6; s_segs = P ? 24 : 15;
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0A0420), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    // nen ve san (canvas trong PSRAM)
    bg_buf_ = (lv_color_t*)heap_caps_malloc(320 * 240 * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
    if (bg_buf_) {
        bg_canvas_ = lv_canvas_create(screen_);
        lv_canvas_set_buffer(bg_canvas_, bg_buf_, 320, 240, LV_IMG_CF_TRUE_COLOR);
        lv_obj_set_pos(bg_canvas_, (screen_w() - 320) / 2, (screen_h() - 240) / 2);   // man doc: nen giu nguyen kich thuoc, can giua (khong xoay)
        paint_background(bg_canvas_);
    }

    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 64, 28);
    lv_obj_align(btn, LV_ALIGN_TOP_LEFT, 6, 30);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x1B1F3A), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_60, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(0x5A6BA8), 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, LV_SYMBOL_LEFT " Back");
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, [](lv_event_t*){ closeApp(); }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* title = lv_label_create(screen_);
    lv_label_set_text(title, "Visualizer (Mic)");
    lv_obj_set_style_text_color(title, lv_color_hex(0x7FD8FF), 0);
    lv_obj_set_style_text_font(title, &vi_font_12, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);

    const int w = s_bw, g = s_bgp, l = (screen_w() - (NUM_BARS * (s_bw + s_bgp) - s_bgp)) / 2, t = P ? 64 : 70, h = s_segs * (s_segh + SEG_G);   // cot ha thap, chua cho cho nhan tan so
    for (int i = 0; i < NUM_BARS; i++) { bar_heights_[i] = 0; peak_[i] = 0; }
    bars_obj_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(bars_obj_);
    lv_obj_set_size(bars_obj_, NUM_BARS * (w + g) - g, h);
    lv_obj_set_pos(bars_obj_, l, t);
    lv_obj_clear_flag(bars_obj_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(bars_obj_, bars_draw_cb, LV_EVENT_DRAW_MAIN, NULL);

    for (int i = 0; i < NUM_BARS; i++) {
        // Nhan duoi moi cot: tan so dau dai (Hz). Xen ke 2 hang de cac so khong dinh nhau.
        char txt[10];
        fmt_freq(FREQ_EDGES_HZ[i], txt, sizeof(txt));
        lv_obj_t* lb = lv_label_create(screen_);
        lv_label_set_text(lb, txt);
        lv_obj_set_width(lb, 36);
        lv_label_set_long_mode(lb, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(lb, LV_TEXT_ALIGN_CENTER, 0);
#if defined(LV_FONT_MONTSERRAT_10) && LV_FONT_MONTSERRAT_10
        lv_obj_set_style_text_font(lb, &vi_font_10, 0);   // chu nho
#else
        lv_obj_set_style_text_font(lb, &vi_font_12, 0);   // lv_conf chua bat font 10
#endif
        lv_obj_set_style_text_color(lb, lv_color_hex(0xC9C3E6), 0);
        lv_obj_set_pos(lb, l + i * (w + g) + w / 2 - 18, t + h + 4 + (i % 2) * 12);
    }
    lv_obj_t* unit = lv_label_create(screen_);
    lv_label_set_text(unit, "Hz");
    lv_obj_set_style_text_font(unit, &vi_font_12, 0);
    lv_obj_set_style_text_color(unit, lv_color_hex(0x7FD8FF), 0);
    lv_obj_align(unit, LV_ALIGN_TOP_RIGHT, -6, 36);
}

void VisualizerApp::onExit() {
    if (viz_open) { AudioMgr::micClose(); viz_open = false; }
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    bars_obj_ = nullptr; bg_canvas_ = nullptr;
    if (bg_buf_) { heap_caps_free(bg_buf_); bg_buf_ = nullptr; }
}

void VisualizerApp::onUpdate() {
    if (!screen_ || !viz_open) return;
    static uint32_t last = 0;
    if (millis() - last < 33) return;
    last = millis();

    static int16_t s[FFT_SIZE];
    i2s_mic_read(s, FFT_SIZE);
    float mean = 0;
    for (int i = 0; i < FFT_SIZE; i++) mean += s[i];
    mean /= FFT_SIZE;                                   // bo thanh phan DC
    for (int i = 0; i < FFT_SIZE; i++) { vReal[i] = (float)s[i] - mean; vImag[i] = 0; }
    FFT.windowing(FFT_WIN_TYP_HANN, FFT_FORWARD);
    FFT.compute(FFT_FORWARD);
    FFT.complexToMagnitude();

    for (int b = 0; b < NUM_BARS; b++) {
        float db = band_db(b);
        float v = (db + 70.0f) / 45.0f * 100.0f;        // -70 dBFS -> 0%, -25 dBFS -> 100%
        v = constrain(v, 0, 100);
        if (v > bar_heights_[b]) bar_heights_[b] = v;
        else bar_heights_[b] = bar_heights_[b] * 0.7f + v * 0.3f;
        if (bar_heights_[b] > peak_[b]) peak_[b] = bar_heights_[b];
        else { peak_[b] -= 1.2f; if (peak_[b] < 0) peak_[b] = 0; }
    }
    if (bars_obj_) lv_obj_invalidate(bars_obj_);
}