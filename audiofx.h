#pragma once
#include <Arduino.h>

// Chuoi xu ly am thanh (DSP) chen vao AudioMgr::outWrite*: gain -> HPF -> EQ 5 bang -> nen (compressor) -> delay -> reverb -> gioi han.
// Tat ca thong so deu nho (int8/uint8), luu NVS, doi duoc luc dang phat (tinh lai he so trong task audio).
namespace AudioFx {
    struct Params {
        uint8_t on;            // bat hieu ung
        int8_t  pre;           // gain truoc, dB (-12..+12)
        uint8_t hpf;           // loc thong cao: 0 tat, 1..5 = 40/60/80/100/150 Hz
        int8_t  eq[5];         // 60 Hz (shelf), 250, 1k, 4k, 10 kHz (shelf): -12..+12 dB
        uint8_t comp_on;       // nen
        int8_t  comp_thr;      // nguong dB (-40..0)
        uint8_t comp_ratio;    // 1..8 (1 = khong nen)
        uint8_t comp_mk;       // bu gain 0..12 dB
        uint8_t dly_t;         // tre: don vi 10 ms (0..40 -> 0..400 ms)
        uint8_t dly_mix;       // 0..60 %
        uint8_t rev_mix;       // vang 0..60 %
        uint8_t rev_size;      // 0..100
    };
    extern Params p;
    void load();               // doc NVS (namespace "afx")
    void save();
    void reset();              // ve mac dinh (phang)
    void applyPreset(int idx); // 0 Phang, 1 Pop, 2 Rock, 3 Jazz, 4 Bass, 5 Vocal, 6 Classic
    extern const char* const PRESET_NAMES;   // "Phang\nPop\n..." cho dropdown
    void changed();            // goi sau khi doi thong so: task audio tinh lai he so
    bool active();             // co can xu ly khong (tat / tat ca trung tinh -> bo qua, khong ton CPU)
    void prepare(uint32_t fs); // goi khi mo I2S (outOpen)
    void process(int16_t* buf, int frames, int ch);   // xu ly tai cho; buf xen ke neu ch = 2
}
