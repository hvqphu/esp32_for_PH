#pragma once
#include <Arduino.h>

// "Che do AI": khoi dong lai vao 1 moi truong TOI GIAN (khong LVGL, khong web, khong GPS, khong cam bien, khong SD)
// de nhuong toi da RAM trong cho TLS + WebSocket + (sau nay) Opus. Giu nut BOOT de noi chuyen voi chatbot.
// Thoat: cham nut "Thoat" tren man hinh -> khoi dong lai vao giao dien binh thuong.
void ai_mode_request_restart();   // goi tu giao dien thuong: dat co + khoi dong lai
bool ai_mode_requested();         // goi dau setup(): true neu vua khoi dong lai de vao che do AI
void ai_mode_run();               // chay che do AI (khong bao gio tro ve; thoat bang restart)

String xz_uuid();                          // UUID thiet bi XiaoZhi (luu NVS)
String vn_ascii(const String& utf8);       // bo dau tieng Viet -> ASCII
