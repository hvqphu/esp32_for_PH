#pragma once
#include <Arduino.h>

// "Ngu" man hinh: chi tat den nen, moi dich vu nen (WiFi, GPS, nhac, bao thuc...) van chay.
// Tu ngu khong ap dung trong app GPS / Nhay theo nhac / Thoi tiet / AI chat.
// Vao ngu: cham 2 lan len nen Home, hoac khong cham trong g_settings.sleep_s giay (0 = khong tu ngu).
// Danh thuc: cham 2 lan len man hinh (cham dung de danh thuc khong bi tinh la bam vao app).
void screen_sleep_loop();               // goi moi vong loop()
void screen_sleep_now();                // ngu ngay
void screen_sleep_wake();               // danh thuc (vd. khi bao thuc keu)
bool screen_sleeping();
bool screen_sleep_swallow(bool pressed);// cho driver cam ung: true = bo qua cham nay (dang ngu / vua danh thuc)
void screen_sleep_activity();           // co thao tac -> dat lai dong ho
