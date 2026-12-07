#include "baro.h"
#include <Wire.h>
#include <math.h>

namespace Baro {
static uint8_t s_addr = 0;
static uint16_t T1, P1; static int16_t T2, T3, P2, P3, P4, P5, P6, P7, P8, P9;

static bool rd(uint8_t reg, uint8_t* b, uint8_t n) {
    Wire.beginTransmission(s_addr); Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)s_addr, (int)n) < n) return false;
    for (uint8_t i = 0; i < n; i++) b[i] = Wire.read();
    return true;
}
static bool wr(uint8_t reg, uint8_t v) {
    Wire.beginTransmission(s_addr); Wire.write(reg); Wire.write(v);
    return Wire.endTransmission() == 0;
}

bool begin() {
    s_addr = 0;
    const uint8_t cand[2] = {0x76, 0x77};
    for (int i = 0; i < 2 && !s_addr; i++) {
        s_addr = cand[i];
        uint8_t id = 0;
        if (rd(0xD0, &id, 1) && (id == 0x58 || id == 0x56 || id == 0x57 || id == 0x60)) break;
        s_addr = 0;
    }
    if (!s_addr) { Serial.println("Baro: khong thay BMP280 (0x76/0x77)"); return false; }
    uint8_t c[24];
    if (!rd(0x88, c, 24)) { s_addr = 0; return false; }
    T1 = c[0] | (c[1] << 8); T2 = c[2] | (c[3] << 8); T3 = c[4] | (c[5] << 8);
    P1 = c[6] | (c[7] << 8); P2 = c[8] | (c[9] << 8); P3 = c[10] | (c[11] << 8);
    P4 = c[12] | (c[13] << 8); P5 = c[14] | (c[15] << 8); P6 = c[16] | (c[17] << 8);
    P7 = c[18] | (c[19] << 8); P8 = c[20] | (c[21] << 8); P9 = c[22] | (c[23] << 8);
    wr(0xF5, 0x10);   // loc IIR 4
    wr(0xF4, 0x57);   // T x2, P x16, normal mode
    Serial.printf("Baro: BMP280 @0x%02X OK\n", s_addr);
    return true;
}

bool ok() { return s_addr != 0; }

bool read(float* p_hpa, float* t_c) {
    if (!s_addr) return false;
    uint8_t d[6];
    if (!rd(0xF7, d, 6)) return false;
    int32_t adc_p = ((int32_t)d[0] << 12) | ((int32_t)d[1] << 4) | (d[2] >> 4);
    int32_t adc_t = ((int32_t)d[3] << 12) | ((int32_t)d[4] << 4) | (d[5] >> 4);
    if (adc_p == 0x80000 || adc_t == 0x80000) return false;
    double v1 = (adc_t / 16384.0 - T1 / 1024.0) * T2;
    double v2 = (adc_t / 131072.0 - T1 / 8192.0); v2 = v2 * v2 * T3;
    double tfine = v1 + v2;
    double temp = tfine / 5120.0;
    double a1 = tfine / 2.0 - 64000.0;
    double a2 = a1 * a1 * P6 / 32768.0; a2 += a1 * P5 * 2.0; a2 = a2 / 4.0 + P4 * 65536.0;
    a1 = (P3 * a1 * a1 / 524288.0 + P2 * a1) / 524288.0;
    a1 = (1.0 + a1 / 32768.0) * P1;
    if (a1 == 0) return false;
    double p = 1048576.0 - adc_p;
    p = (p - a2 / 4096.0) * 6250.0 / a1;
    a1 = P9 * p * p / 2147483648.0;
    a2 = p * P8 / 32768.0;
    p = p + (a1 + a2 + P7) / 16.0;
    if (p < 30000 || p > 110000) return false;
    if (p_hpa) *p_hpa = (float)(p / 100.0);
    if (t_c) *t_c = (float)temp;
    return true;
}

float altitude(float p, float slp) {
    if (slp < 800 || slp > 1100) slp = 1013.25f;
    return 44330.0f * (1.0f - powf(p / slp, 0.190295f));
}
}
