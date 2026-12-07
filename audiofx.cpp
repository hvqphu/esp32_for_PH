#include "audiofx.h"
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

namespace AudioFx {

Params p = { 1, 0, 0, {0,0,0,0,0}, 0, -18, 3, 4, 0, 0, 0, 40 };
const char* const PRESET_NAMES = "Phẳng\nPop\nRock\nJazz\nBass\nVocal\nClassic";

static volatile bool s_dirty = true;
static uint32_t s_fs = 44100;

void load() {
    Preferences pr;
    if (pr.begin("afx", true)) {
        if (pr.getBytesLength("p") == sizeof(Params)) pr.getBytes("p", &p, sizeof(Params));
        pr.end();
    }
    s_dirty = true;
}
void save() {
    Preferences pr;
    if (pr.begin("afx", false)) { pr.putBytes("p", &p, sizeof(Params)); pr.end(); }
}
void reset() { p = Params{ 1, 0, 0, {0,0,0,0,0}, 0, -18, 3, 4, 0, 0, 0, 40 }; s_dirty = true; }
void applyPreset(int idx) {
    static const int8_t E[7][5] = {
        {  0,  0,  0,  0,  0 },   // Phang
        {  2,  1,  1,  3,  2 },   // Pop
        {  4,  1, -2,  3,  4 },   // Rock
        {  2,  3,  0,  2,  1 },   // Jazz
        {  8,  4,  0, -1, -2 },   // Bass
        { -3, -1,  3,  4,  1 },   // Vocal
        {  1,  0, -1,  2,  3 },   // Classic
    };
    if (idx < 0 || idx > 6) return;
    for (int i = 0; i < 5; i++) p.eq[i] = E[idx][i];
    s_dirty = true;
}
void changed() { s_dirty = true; }

bool active() {
    if (!p.on) return false;
    if (p.pre != 0 || p.hpf != 0) return true;
    for (int i = 0; i < 5; i++) if (p.eq[i] != 0) return true;
    if (p.comp_on && p.comp_ratio > 1) return true;
    if (p.dly_t > 0 && p.dly_mix > 0) return true;
    if (p.rev_mix > 0) return true;
    return false;
}

// ---------------- Biquad (RBJ cookbook), float, 2 kenh ----------------
struct Bq {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1[2] = {0, 0}, z2[2] = {0, 0};
    bool used = false;
    inline float run(int c, float x) {           // dang transposed II
        float y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return y;
    }
};
static Bq s_hpf, s_eq[5];

static void set_peak(Bq& q, float f, float gdb, float Q, float fs) {
    float A = powf(10.0f, gdb / 40.0f), w = 2.0f * (float)M_PI * f / fs, al = sinf(w) / (2.0f * Q), c = cosf(w);
    float a0 = 1 + al / A;
    q.b0 = (1 + al * A) / a0; q.b1 = (-2 * c) / a0; q.b2 = (1 - al * A) / a0;
    q.a1 = (-2 * c) / a0;     q.a2 = (1 - al / A) / a0;
}
static void set_shelf(Bq& q, bool low, float f, float gdb, float fs) {
    float A = powf(10.0f, gdb / 40.0f), w = 2.0f * (float)M_PI * f / fs, c = cosf(w), s = sinf(w);
    float beta = 2.0f * sqrtf(A) * (s / 2.0f) * sqrtf(2.0f);          // S = 1
    float a0, b0, b1, b2, a1, a2;
    if (low) {
        b0 =      A * ((A + 1) - (A - 1) * c + beta);
        b1 =  2 * A * ((A - 1) - (A + 1) * c);
        b2 =      A * ((A + 1) - (A - 1) * c - beta);
        a0 =           (A + 1) + (A - 1) * c + beta;
        a1 =     -2 * ((A - 1) + (A + 1) * c);
        a2 =           (A + 1) + (A - 1) * c - beta;
    } else {
        b0 =      A * ((A + 1) + (A - 1) * c + beta);
        b1 = -2 * A * ((A - 1) + (A + 1) * c);
        b2 =      A * ((A + 1) + (A - 1) * c - beta);
        a0 =           (A + 1) - (A - 1) * c + beta;
        a1 =      2 * ((A - 1) - (A + 1) * c);
        a2 =           (A + 1) - (A - 1) * c - beta;
    }
    q.b0 = b0 / a0; q.b1 = b1 / a0; q.b2 = b2 / a0; q.a1 = a1 / a0; q.a2 = a2 / a0;
}
static void set_hpf(Bq& q, float f, float fs) {
    float w = 2.0f * (float)M_PI * f / fs, al = sinf(w) / (2.0f * 0.7071f), c = cosf(w);
    float a0 = 1 + al;
    q.b0 = ((1 + c) / 2) / a0; q.b1 = (-(1 + c)) / a0; q.b2 = ((1 + c) / 2) / a0;
    q.a1 = (-2 * c) / a0;      q.a2 = (1 - al) / a0;
}

// ---------------- Delay + Reverb (bo dem trong PSRAM) ----------------
static int16_t* s_dly = nullptr;      static int s_dly_len = 0, s_dly_pos = 0;     // xen ke 2 kenh
static const int DLY_MAX = 48000 * 400 / 1000;                                       // 400 ms o 48 kHz
struct Comb { int16_t* b = nullptr; int n = 0, i = 0; float lp = 0; };
struct Apf  { int16_t* b = nullptr; int n = 0, i = 0; };
static Comb s_comb[4]; static Apf s_ap[2];
static bool s_rev_ready = false;

static void ensure_buffers() {
    if (!s_dly) s_dly = (int16_t*)heap_caps_calloc(DLY_MAX * 2, sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!s_rev_ready) {
        static const int CL[4] = { 1116, 1188, 1277, 1356 }, AL[2] = { 556, 441 };
        bool ok = true;
        for (int i = 0; i < 4; i++) {
            int n = (int)((uint64_t)CL[i] * 48000 / 44100) + 8;
            s_comb[i].b = (int16_t*)heap_caps_calloc(n, sizeof(int16_t), MALLOC_CAP_SPIRAM); ok = ok && s_comb[i].b;
        }
        for (int i = 0; i < 2; i++) {
            int n = (int)((uint64_t)AL[i] * 48000 / 44100) + 8;
            s_ap[i].b = (int16_t*)heap_caps_calloc(n, sizeof(int16_t), MALLOC_CAP_SPIRAM); ok = ok && s_ap[i].b;
        }
        s_rev_ready = ok;
    }
}

// ---------------- Trang thai tinh toan ----------------
static float s_pre = 1.0f, s_mk = 1.0f, s_thr = -18.0f, s_slope = 0.0f, s_env = 0.0f, s_gain = 1.0f;
static float s_dly_mix = 0, s_rev_mix = 0, s_rev_fb = 0.8f;
static bool  s_use_hpf = false, s_use_comp = false;
static int   s_comb_n[4], s_ap_n[2];

void prepare(uint32_t fs) {
    s_fs = fs ? fs : 44100;
    s_dirty = true;
    ensure_buffers();
}

static void recalc() {
    float fs = (float)s_fs;
    s_pre = powf(10.0f, p.pre / 20.0f);
    static const float HP[6] = { 0, 40, 60, 80, 100, 150 };
    s_use_hpf = p.hpf > 0 && HP[p.hpf] < fs * 0.2f;
    if (s_use_hpf) set_hpf(s_hpf, HP[p.hpf], fs);
    static const float F[5] = { 60, 250, 1000, 4000, 10000 };
    for (int i = 0; i < 5; i++) {
        s_eq[i].used = p.eq[i] != 0 && F[i] < fs * 0.42f;
        if (!s_eq[i].used) continue;
        if (i == 0) set_shelf(s_eq[i], true, F[i], p.eq[i], fs);
        else if (i == 4) set_shelf(s_eq[i], false, F[i], p.eq[i], fs);
        else set_peak(s_eq[i], F[i], p.eq[i], 1.0f, fs);
    }
    s_use_comp = p.comp_on && p.comp_ratio > 1;
    s_thr = (float)p.comp_thr;
    s_slope = 1.0f - 1.0f / (float)(p.comp_ratio ? p.comp_ratio : 1);
    s_mk = powf(10.0f, p.comp_mk / 20.0f);
    s_dly_len = (int)((uint64_t)p.dly_t * 10 * s_fs / 1000);
    if (s_dly_len > DLY_MAX) s_dly_len = DLY_MAX;
    if (s_dly_len < 1) s_dly_len = 1;
    s_dly_mix = (p.dly_t > 0) ? p.dly_mix / 100.0f : 0.0f;
    s_rev_mix = p.rev_mix / 100.0f;
    s_rev_fb = 0.70f + 0.28f * (p.rev_size / 100.0f);
    static const int CL[4] = { 1116, 1188, 1277, 1356 }, AL[2] = { 556, 441 };
    for (int i = 0; i < 4; i++) s_comb_n[i] = (int)((uint64_t)CL[i] * s_fs / 44100);
    for (int i = 0; i < 2; i++) s_ap_n[i]   = (int)((uint64_t)AL[i] * s_fs / 44100);
    s_dirty = false;
}

static inline float clipf(float x) {              // gioi han mem: khong tran so nguyen
    if (x > 30000.0f)  return 30000.0f + 2767.0f * tanhf((x - 30000.0f) / 2767.0f);
    if (x < -30000.0f) return -30000.0f + 2767.0f * tanhf((x + 30000.0f) / 2767.0f);
    return x;
}

void process(int16_t* buf, int frames, int ch) {
    if (s_dirty) recalc();
    if (ch < 1 || ch > 2) return;
    const bool dly_on = s_dly && s_dly_mix > 0.001f;
    const bool rev_on = s_rev_ready && s_rev_mix > 0.001f;

    // ---- 1) Nen: tinh gain theo khoi ----
    float blk_gain = 1.0f;
    if (s_use_comp) {
        float pk = 0;
        for (int i = 0; i < frames * ch; i++) { float a = fabsf((float)buf[i]); if (a > pk) pk = a; }
        float db = 20.0f * log10f(pk / 32768.0f + 1e-6f);
        float coef = (db > s_env) ? 0.5f : 0.08f;       // attack nhanh, release cham (theo khoi ~11 ms)
        s_env += (db - s_env) * coef;
        float red = (s_env > s_thr) ? -(s_env - s_thr) * s_slope : 0.0f;
        blk_gain = powf(10.0f, red / 20.0f) * s_mk;
    }
    float g_from = s_gain, g_to = blk_gain;
    s_gain = g_to;

    for (int n = 0; n < frames; n++) {
        float v[2] = { 0, 0 };
        float gi = g_from + (g_to - g_from) * ((float)(n + 1) / (float)frames);
        for (int c = 0; c < ch; c++) {
            float x = (float)buf[n * ch + c] * s_pre;
            if (s_use_hpf) x = s_hpf.run(c, x);
            for (int b = 0; b < 5; b++) if (s_eq[b].used) x = s_eq[b].run(c, x);
            v[c] = x * (s_use_comp ? gi : 1.0f);
        }
        if (ch == 1) v[1] = v[0];

        if (dly_on) {                                  // echo: doc mau cu, ghi lai kem hoi tiep 35 %
            int rp = s_dly_pos - s_dly_len; if (rp < 0) rp += DLY_MAX;
            for (int c = 0; c < 2; c++) {
                float d = (float)s_dly[rp * 2 + c];
                s_dly[s_dly_pos * 2 + c] = (int16_t)clipf(v[c] + d * 0.35f);
                v[c] += d * s_dly_mix;
            }
            if (++s_dly_pos >= DLY_MAX) s_dly_pos = 0;
        }
        if (rev_on) {                                  // Freeverb rut gon: 4 comb + 2 allpass tren tin hieu don kenh
            float in = (v[0] + v[1]) * 0.5f * 0.25f, acc = 0;
            for (int i = 0; i < 4; i++) {
                Comb& cb = s_comb[i];
                float o = (float)cb.b[cb.i];
                cb.lp = o * 0.7f + cb.lp * 0.3f;       // tat dan phan cao
                cb.b[cb.i] = (int16_t)clipf(in + cb.lp * s_rev_fb);
                if (++cb.i >= s_comb_n[i]) cb.i = 0;
                acc += o;
            }
            for (int i = 0; i < 2; i++) {
                Apf& a = s_ap[i];
                float bo = (float)a.b[a.i];
                float y = -acc + bo;
                a.b[a.i] = (int16_t)clipf(acc + bo * 0.5f);
                acc = y;
                if (++a.i >= s_ap_n[i]) a.i = 0;
            }
            v[0] += acc * s_rev_mix; v[1] += acc * s_rev_mix;
        }
        for (int c = 0; c < ch; c++) buf[n * ch + c] = (int16_t)clipf(v[c]);
    }
}

}  // namespace AudioFx
