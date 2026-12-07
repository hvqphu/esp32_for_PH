#pragma once
#include <Arduino.h>
#include <TinyGPSPlus.h>

// Ghi log hanh trinh GPS ra the SD: /gpslog/YYYYMMDD_HHMMSS.csv (gio UTC+0)
//   dong dau: #... ghi chu, dong 2: tieu de cot, sau do moi dong 1 diem:
//   2026-11-19T06:12:03.2Z,16.463700,107.590900,12.3,45.6,270
//   (thoi gian UTC, vi do, kinh do, do cao m, toc do km/h, huong do)
// Tong dung luong toi da GPSLOG_CAP_BYTES; vuot thi tu xoa file cu nhat.
#define GPSLOG_CAP_BYTES (5ULL * 1024ULL * 1024ULL * 1024ULL)

void gpslog_feed(TinyGPSPlus& g);     // goi lien tuc khi dang o app GPS / Ban do (sau khi encode)
void gpslog_stop();                   // dong file (roi app)
void gpslog_flush();                  // day du lieu dang dem xuong the (web goi truoc khi liet ke/tai)
bool gpslog_active();                 // dang ghi
bool gpslog_enabled();
void gpslog_set_enabled(bool on);
const char* gpslog_current();         // ten file dang ghi ("" neu khong)
uint64_t gpslog_total_bytes();        // tong dung luong thu muc /gpslog
void gpslog_enforce_cap();            // xoa file cu nhat cho toi khi < GPSLOG_CAP_BYTES

// Log ghi co dinh 3 diem/giay: khi dang o phien (app GPS/Ban do) va bat log, tan suat GPS duoc giu 3 Hz
#define GPSLOG_HZ 3
void gpslog_session(bool on);         // goi true khi vao app GPS/Ban do, false khi roi (truoc khi tra GPS ve 1 Hz)
int  gpslog_fixed_hz();               // GPSLOG_HZ neu dang ghi, 0 neu khong
