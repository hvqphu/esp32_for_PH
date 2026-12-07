#pragma once
#include <Arduino.h>
namespace AudioMgr {
    void init();
    void setVolume(uint8_t percent);
    uint8_t getVolume();
    void applyToOutput();
    void ampOn();    // bo mute codec + bat loa (chi goi tu task chinh)
    void ampOff();   // tat loa + mute codec
    void setMicGain(uint8_t percent);
    uint8_t getMicGain();
    void setTapMode(bool t);   // true: ampli loa tren bo luon tat (Audio FX: lay tin hieu tu ngo vao ampli)
    bool getTapMode();
    void setAmpActiveHigh(bool h);
    bool getAmpActiveHigh();
    // I2S dung chung: mo I2S TRUOC (clock chay), roi moi cau hinh codec (chi goi tu task chinh).
    bool outOpen(uint32_t fs);                                   // phat: stereo, du lieu 32 bit
    void outWriteMono16(const int16_t* s, int n);                // n mau mono 16 bit -> 2 kenh 32 bit
    void outWriteStereo16(const int16_t* lr, int frames);       // frames mau stereo 16 bit xen ke
    void outClose();
    void spectrum(uint8_t out[16]);                              // 16 cot pho (0..255) cua am thanh DANG PHAT (khong dung mic)
    bool micOpen(uint32_t fs);                                   // thu: duplex (TX im lang + RX)
    int  micRead(int16_t* dst, int frames, int timeout_ms);      // tra ve so mau doc duoc (kenh trai)
    void micClose();
    void testTone(char* report, size_t n);  // phat 1kHz ~2s, ghi bao cao chan doan
}