#pragma once
#include <Arduino.h>

// Man hinh khoi dong: logo + 2 dong chu (doi duoc tren web) + kiem tra toan bo he thong, ghi vao log.
// Hien khi vua cap dien hoac duoc danh thuc (sau khi tat nguon bang nut). Che do AI khong hien.
#define BOOT_LOGO_PATH "/boot_logo.bin"      // LittleFS: 'L','G',w,h + w*h*2 byte RGB565 (little-endian), w,h <= 112

void bootscreen_begin();                     // ve logo + chu ngay (goi sau display_init + do sang)
void bootscreen_checks(bool touch_ok);       // kiem tra he thong, ve tien do, ghi applog + /boot_log.txt
void bootscreen_end();                       // giu toi thieu ~2 s (toi da ~5 s tinh tu luc bat dau) roi thoat
void bootscreen_get_text(char* title, size_t tn, char* tag, size_t sn);
void bootscreen_set_text(const char* title, const char* tag);   // luu NVS (UTF-8 co dau, 20 / 36 ky tu)
