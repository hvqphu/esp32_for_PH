#pragma once
// Giai ma khung "cell info" (loai 0x02, 300 byte) cua JK BMS qua BLE. Chi dung chuan C++ (kiem thu duoc tren may tinh).
// Bo cuc theo esphome-jk-bms (JK02_24S / JK02_32S). Tu nhan dang bo cuc bang kiem tra hop ly (xem jk_parse_cell).
#include <stdint.h>
#include <string.h>

struct JkData {
    bool valid;
    int layout;                 // 0 = JK02_24S, 1 = JK02_32S
    int ncell;                  // so cell co dien ap > 0 (den cell cuoi co dien ap)
    uint16_t cv[32];            // mV
    uint16_t cr[32];            // mOhm
    float vtot, cur;            // V, A (+ = dang sac, - = dang xa)
    float t1, t2, tmos;         // do C
    int soc;                    // %
    float cap_rem, cap_full, cyc_cap;   // Ah
    uint32_t cycles, runtime, err;
    float balcur;               // A
    uint8_t chg, dsg, bal;      // MOS sac, MOS xa, can bang (0 tat / 1 sac / 2 xa)
};

static inline uint16_t jk_u16(const uint8_t* b, int o) { return (uint16_t)(b[o] | (b[o + 1] << 8)); }
static inline uint32_t jk_u32(const uint8_t* b, int o) { return (uint32_t)b[o] | ((uint32_t)b[o + 1] << 8) | ((uint32_t)b[o + 2] << 16) | ((uint32_t)b[o + 3] << 24); }
static inline bool jk_crc_ok(const uint8_t* f, int n) { uint8_t s = 0; for (int i = 0; i < n - 1; i++) s += f[i]; return s == f[n - 1]; }
static inline bool jk_mv_ok(uint32_t v) { return v >= 5000 && v <= 200000; }

// f: du 300 byte, da kiem CRC. Tra false neu khong phai khung cell info hop le.
static inline bool jk_parse_cell(const uint8_t* f, JkData& d) {
    if (f[0] != 0x55 || f[1] != 0xAA || f[2] != 0xEB || f[3] != 0x90 || f[4] != 0x02) return false;
    int lay;                                                      // tong ap nam o 118 (24S) hoac 150 (32S); soc phai <= 100
    if (jk_mv_ok(jk_u32(f, 118)) && f[141] <= 100) lay = 0;
    else if (jk_mv_ok(jk_u32(f, 150)) && f[173] <= 100) lay = 1;
    else return false;
    const int o = lay ? 32 : 0, cells = lay ? 32 : 24;
    memset(&d, 0, sizeof(d));
    d.layout = lay;
    for (int i = 0; i < cells; i++) {
        d.cv[i] = jk_u16(f, 6 + 2 * i);
        d.cr[i] = jk_u16(f, 64 + 2 * i + (lay ? 16 : 0));
        if (d.cv[i]) d.ncell = i + 1;
    }
    d.vtot = jk_u32(f, 118 + o) * 0.001f;
    d.cur = (int32_t)jk_u32(f, 126 + o) * 0.001f;
    d.t1 = (int16_t)jk_u16(f, 130 + o) * 0.1f;
    d.t2 = (int16_t)jk_u16(f, 132 + o) * 0.1f;
    d.tmos = (int16_t)jk_u16(f, lay ? 112 : 134) * 0.1f;
    d.err = lay ? jk_u32(f, 134) : jk_u16(f, 136);
    d.balcur = (int16_t)jk_u16(f, 138 + o) * 0.001f;
    d.bal = f[140 + o];
    d.soc = f[141 + o];
    d.cap_rem = jk_u32(f, 142 + o) * 0.001f;
    d.cap_full = jk_u32(f, 146 + o) * 0.001f;
    d.cycles = jk_u32(f, 150 + o);
    d.cyc_cap = jk_u32(f, 154 + o) * 0.001f;
    d.runtime = jk_u32(f, 162 + o);
    d.chg = f[166 + o];
    d.dsg = f[167 + o];
    d.valid = true;
    return true;
}

// Khung lenh yeu cau 20 byte: AA 55 90 EB <cmd> 00 .. <crc>. cmd 0x96 = cell info, 0x97 = device info (chi DOC, khong ghi cau hinh).
static inline void jk_build_request(uint8_t cmd, uint8_t* out20) {
    memset(out20, 0, 20);
    out20[0] = 0xAA; out20[1] = 0x55; out20[2] = 0x90; out20[3] = 0xEB; out20[4] = cmd;
    uint8_t s = 0; for (int i = 0; i < 19; i++) s += out20[i];
    out20[19] = s;
}
