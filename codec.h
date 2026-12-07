#pragma once
#include <Arduino.h>

// Driver toi gian cho codec ES8311 tren board ES3C28P (I2C chung bus voi touch: SDA16/SCL15).
// ES8311 chay o che do SLAVE, MCLK = 256 x sample rate do ESP32 cap tren IO4.
// Chi goi tu task chinh (loop/onEnter/onUpdate) vi dung chung Wire voi touch.
namespace Codec {
    bool begin(int bits = 16, bool clk_running = false);   // bits = do dai khe I2S: 32 cho app 16 kHz, 16 cho nhac (44.1/48 kHz)                    // reset + cau hinh codec (an toan khi goi nhieu lan)
    bool ready();
    uint8_t addr();
    int readReg(uint8_t reg);
    void scan(char* out, size_t n);
    void setVolume(uint8_t percent); // 0-100 -> DAC volume
    void setMicGain(uint8_t percent);// 0-100 -> PGA gain
    void mute(bool m);               // mute/unmute DAC (chong tieng "bup" khi bat/tat loa)
}
