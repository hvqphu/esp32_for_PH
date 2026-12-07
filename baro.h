#pragma once
#include <Arduino.h>
// Cam bien ap suat BMP280/BME280 tren module GY-91 (I2C 0x76 / 0x77, dung chung bus voi MPU/touch)
namespace Baro {
    bool begin();                                   // goi 1 lan; tra ve true neu tim thay
    bool ok();
    bool read(float* p_hpa, float* t_c);            // ap suat (hPa), nhiet do (C)
    float altitude(float p_hpa, float sea_level_hpa);   // do cao (m) tu ap suat
}
