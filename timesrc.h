#pragma once
#include <TinyGPSPlus.h>
// Nguon gio he thong: WiFi (NTP, uu tien) -> GPS (khi khong co WiFi) ; trong app GPS thi GPS duoc uu tien.
// Gio luon luu trong dong ho he thong (time()); mui gio +7 (Viet Nam).
void timesrc_init();                          // dat mui gio +7 (goi sau khi khoi tao, truoc khi hien gio)
void timesrc_loop();                          // goi trong loop(): khi khong co WiFi va GPS dang bat -> doc gio tu GPS nen
bool timesrc_valid();                         // da co gio hop le (tu WiFi hoac GPS)?
void timesrc_from_gps(TinyGPSPlus& g);        // GpsApp / nen goi khi co cau RMC: dat dong ho tu GPS (tu han che tan suat)
void timesrc_resync_wifi();                   // dong bo lai NTP (sau khi roi app GPS)
const char* timesrc_source();                 // "wifi" / "gps" / "--" (nguon cap nhat gan nhat)
