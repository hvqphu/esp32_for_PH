#include <string.h>
#include "audio_manager.h"
#include "audiofx.h"
#include "config.h"
#include "pins.h"
#include "codec.h"
#include <driver/i2s_std.h>
#include <math.h>
namespace AudioMgr {
static uint8_t current_vol = 70;
static uint8_t current_mic = 50;
#ifndef I2S_AMP_ACTIVE_HIGH
#define I2S_AMP_ACTIVE_HIGH 0
#endif
static bool amp_hi = I2S_AMP_ACTIVE_HIGH;
void setAmpActiveHigh(bool h) { amp_hi = h; digitalWrite(I2S_AMP_EN, amp_hi ? LOW : HIGH); }
bool getAmpActiveHigh() { return amp_hi; }
void init() { pinMode(I2S_AMP_EN, OUTPUT); digitalWrite(I2S_AMP_EN, amp_hi ? LOW : HIGH); Codec::begin(32); setVolume(g_settings.volume); setMicGain(g_settings.mic_gain); }
void setVolume(uint8_t p) { current_vol = constrain(p,0,100); g_settings.volume = current_vol; applyToOutput(); }
uint8_t getVolume() { return current_vol; }
void applyToOutput() { Codec::setVolume(current_vol); }
static bool tap_mode = false;                 // Audio FX: codec van phat nhung ampli loa tren bo TAT (lay tin hieu ra ampli ngoai)
void setTapMode(bool t) { tap_mode = t; if (t) digitalWrite(I2S_AMP_EN, amp_hi ? LOW : HIGH); }
bool getTapMode() { return tap_mode; }
void ampOn()  { Codec::mute(false); delay(15); if (!tap_mode) digitalWrite(I2S_AMP_EN, amp_hi ? HIGH : LOW); }
void ampOff() { digitalWrite(I2S_AMP_EN, amp_hi ? LOW : HIGH); Codec::mute(true); }
void setMicGain(uint8_t p) { current_mic = constrain(p,0,100); g_settings.mic_gain = current_mic; Codec::setMicGain(current_mic); }
uint8_t getMicGain() { return current_mic; }

static i2s_chan_handle_t s_tx = nullptr, s_rx = nullptr;

static bool i2s_open_try(uint32_t fs, bool want_rx, uint32_t desc, uint32_t frame) {
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = desc;
    cc.dma_frame_num = frame;
    cc.auto_clear = true;
    if (i2s_new_channel(&cc, &s_tx, want_rx ? &s_rx : NULL) != ESP_OK) { s_tx = s_rx = nullptr; return false; }
    i2s_std_config_t sc = {};
    sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(fs);
    sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    sc.gpio_cfg.mclk = (gpio_num_t)I2S_MCLK;
    sc.gpio_cfg.bclk = (gpio_num_t)I2S_BCLK;
    sc.gpio_cfg.ws   = (gpio_num_t)I2S_LRCK;
    sc.gpio_cfg.dout = (gpio_num_t)I2S_DOUT;
    sc.gpio_cfg.din  = (gpio_num_t)I2S_DIN;
    bool ok = i2s_channel_init_std_mode(s_tx, &sc) == ESP_OK;
    if (ok && want_rx) ok = i2s_channel_init_std_mode(s_rx, &sc) == ESP_OK;
    if (ok) ok = i2s_channel_enable(s_tx) == ESP_OK;
    if (ok && want_rx) ok = i2s_channel_enable(s_rx) == ESP_OK;
    if (!ok) {
        if (s_rx) { i2s_del_channel(s_rx); s_rx = nullptr; }
        i2s_del_channel(s_tx); s_tx = nullptr;
        return false;
    }
    return true;
}

// DMA I2S bat buoc nam trong RAM trong: 6x256 khung x 8 B = 12 KB / kenh. Thieu RAM (AI mode, BMS...) -> thu nho dan (do tre thap hon, de ngat tieng hon)
static bool i2s_open_common(uint32_t fs, bool want_rx) {
    static const uint16_t sz[][2] = { {6, 256}, {4, 128}, {3, 64} };
    for (auto& z : sz) if (i2s_open_try(fs, want_rx, z[0], z[1])) return true;
    return false;
}

// ---- Pho tan 16 dai (Goertzel) tinh tren tin hieu dang phat, cap nhat moi 1024 mau ----
#define SPEC_BANDS 16
#define SPEC_N     1024
static float    sp_c[SPEC_BANDS], sp_s1[SPEC_BANDS], sp_s2[SPEC_BANDS];
static int      sp_cnt = 0;
static volatile uint8_t sp_out[SPEC_BANDS];
static void spec_init(uint32_t fs) {
    float fmax = fs * 0.45f; if (fmax > 14000.f) fmax = 14000.f;
    for (int i = 0; i < SPEC_BANDS; i++) {
        float f = 70.f * powf(fmax / 70.f, (float)i / (SPEC_BANDS - 1));
        sp_c[i] = 2.f * cosf(2.f * (float)M_PI * f / (float)fs);
        sp_s1[i] = sp_s2[i] = 0;
        sp_out[i] = 0;
    }
    sp_cnt = 0;
}
static inline void spec_sample(float x) {
    for (int i = 0; i < SPEC_BANDS; i++) {
        float s0 = x + sp_c[i] * sp_s1[i] - sp_s2[i];
        sp_s2[i] = sp_s1[i]; sp_s1[i] = s0;
    }
    if (++sp_cnt >= SPEC_N) {
        for (int i = 0; i < SPEC_BANDS; i++) {
            float p = sp_s1[i] * sp_s1[i] + sp_s2[i] * sp_s2[i] - sp_c[i] * sp_s1[i] * sp_s2[i];
            if (p < 1e-6f) p = 1e-6f;
            float a = 2.f * sqrtf(p) / SPEC_N;                       // bien do uoc luong (don vi int16)
            float db = 20.f * log10f(a / 32768.f + 1e-9f) + 1.1f * i; // + do nghieng bu cho dai cao yeu hon
            float v = (db + 62.f) * (255.f / 50.f);                  // -62 dB..-12 dB -> 0..255
            sp_out[i] = v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v);
            sp_s1[i] = sp_s2[i] = 0;
        }
        sp_cnt = 0;
    }
}
void spectrum(uint8_t out[16]) { for (int i = 0; i < SPEC_BANDS; i++) out[i] = sp_out[i]; }

bool outOpen(uint32_t fs) {
    if (s_tx) outClose();
    if (!i2s_open_common(fs, false)) return false;
    delay(50);
    Codec::begin(32, true);          // clock da chay -> cau hinh codec
    spec_init(fs);
    AudioFx::prepare(fs);            // chuoi hieu ung (EQ/nen/delay/reverb): tinh he so theo tan so lay mau
    return true;
}
void outWriteMono16(const int16_t* s, int n) {
    if (!s_tx) return;
    static int32_t b[256 * 2];
    static int16_t fx[256];
    size_t w;
    const bool use_fx = AudioFx::active();
    while (n > 0) {
        int k = n > 256 ? 256 : n;
        const int16_t* src = s;
        if (use_fx) { memcpy(fx, s, k * sizeof(int16_t)); AudioFx::process(fx, k, 1); src = fx; }
        for (int i = 0; i < k; i++) { int32_t v = ((int32_t)src[i]) << 16; b[2*i] = v; b[2*i+1] = v; spec_sample((float)src[i]); }
        i2s_channel_write(s_tx, b, k * 8, &w, 1000);
        s += k; n -= k;
    }
}
void outWriteStereo16(const int16_t* lr, int frames) {
    if (!s_tx) return;
    static int32_t b[256 * 2];
    static int16_t fx[256 * 2];
    size_t w;
    const bool use_fx = AudioFx::active();
    while (frames > 0) {
        int k = frames > 256 ? 256 : frames;
        const int16_t* src = lr;
        if (use_fx) { memcpy(fx, lr, 2 * k * sizeof(int16_t)); AudioFx::process(fx, k, 2); src = fx; }
        for (int i = 0; i < 2 * k; i++) b[i] = ((int32_t)src[i]) << 16;
        for (int i = 0; i < k; i++) spec_sample(0.5f * (src[2*i] + src[2*i+1]));
        i2s_channel_write(s_tx, b, k * 8, &w, 1000);
        lr += 2 * k; frames -= k;
    }
}
void outClose() {
    if (!s_tx) return;
    i2s_channel_disable(s_tx); i2s_del_channel(s_tx); s_tx = nullptr;
}

bool micOpen(uint32_t fs) {
    if (s_tx || s_rx) micClose();
    if (!i2s_open_common(fs, true)) return false;
    delay(50);
    Codec::begin(32, true);
    return true;
}
int micRead(int16_t* dst, int frames, int timeout_ms) {
    if (!s_rx) return 0;
    static int32_t b[512 * 2];
    int got = 0;
    while (got < frames) {
        int k = frames - got; if (k > 512) k = 512;
        size_t r = 0;
        if (i2s_channel_read(s_rx, b, k * 8, &r, pdMS_TO_TICKS(timeout_ms)) != ESP_OK || r == 0) break;
        int fr = (int)(r / 8);
        for (int i = 0; i < fr; i++) dst[got + i] = (int16_t)(b[2*i] >> 16);
        got += fr;
        if (fr < k) break;
    }
    return got;
}
void micClose() {
    if (s_rx) { i2s_channel_disable(s_rx); i2s_del_channel(s_rx); s_rx = nullptr; }
    if (s_tx) { i2s_channel_disable(s_tx); i2s_del_channel(s_tx); s_tx = nullptr; }
}

void testTone(char* report, size_t n) {
    char scanbuf[64];
    bool ok = false;
    int r6 = 0, r7 = 0, r8 = 0, rc = 0;
    scanbuf[0] = 0;
    i2s_chan_handle_t tx = nullptr;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear = true;
    esp_err_t e1 = i2s_new_channel(&cc, &tx, NULL);
    esp_err_t e2 = ESP_FAIL, e3 = ESP_FAIL;
    if (e1 == ESP_OK) {
        i2s_std_config_t sc = {};
        sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000);
        sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
        sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
        sc.gpio_cfg.mclk = (gpio_num_t)I2S_MCLK;
        sc.gpio_cfg.bclk = (gpio_num_t)I2S_BCLK;
        sc.gpio_cfg.ws   = (gpio_num_t)I2S_LRCK;
        sc.gpio_cfg.dout = (gpio_num_t)I2S_DOUT;
        sc.gpio_cfg.din  = (gpio_num_t)I2S_DIN;
        e2 = i2s_channel_init_std_mode(tx, &sc);
        if (e2 == ESP_OK) e3 = i2s_channel_enable(tx);
    }
    if (e3 == ESP_OK) {          // clock chay LIEN TUC, roi moi cau hinh codec (giong sketch test)
        delay(50);
        ok = Codec::begin(32, true);
        Codec::scan(scanbuf, sizeof(scanbuf));
        r6 = Codec::readReg(0xFD); r7 = Codec::readReg(0xFE); r8 = Codec::readReg(0xFF); rc = Codec::readReg(0x01);
    }
    if (e3 == ESP_OK) {
        static int32_t buf[512], buf2[512];   // 256 mau stereo, 32 bit
        for (int i = 0; i < 256; i++) {
            int32_t v = ((int32_t)(12000.0f * sinf(2.0f * 3.14159265f * 1000.0f * i / 16000.0f))) << 16;
            buf[2*i] = v; buf[2*i+1] = v;
        }
        static const uint8_t lv[4] = {30, 50, 70, 100};
        size_t w;
        for (int k = 0; k < 4; k++) {          // 4 tieng bip, to dan: 30/50/70/100 %
            Codec::setVolume(lv[k]);
            ampOn();
            uint32_t t0 = millis();
            while (millis() - t0 < 700) i2s_channel_write(tx, buf, sizeof(buf), &w, 100);
            Codec::mute(true);
            memset(buf2, 0, sizeof(buf2));
            t0 = millis();
            while (millis() - t0 < 400) i2s_channel_write(tx, buf2, sizeof(buf2), &w, 100);
        }
        ampOff();
    }
    if (tx) { if (e3 == ESP_OK) i2s_channel_disable(tx); i2s_del_channel(tx); }
    applyToOutput();
    snprintf(report, n, "Loa kích %s\nES8311: %s addr 0x%02X\nI2C: %s\nChipID: %02X %02X %02X  R01=%02X\nI2S: new=%d init=%d en=%d\n%s",
             amp_hi ? "HIGH" : "LOW", ok ? "OK" : "LOI", Codec::addr(), scanbuf, r6 & 0xFF, r7 & 0xFF, r8 & 0xFF, rc & 0xFF,
             (int)e1, (int)e2, (int)e3, e3 == ESP_OK ? "Đã phát 4 bíp (30/50/70/100%)" : "Không phát được");
}
}