#pragma once
// Vi tri dung cho thoi tiet va ap suat mat bien (thay cho viec chon thanh pho thu cong).
// Uu tien: (1) vi tri GPS luu gan nhat (<24 gio) -> (2) dinh vi theo dia chi IP (can WiFi, luu 6 gio) -> (3) GPS cu -> (4) thanh pho mac dinh.
struct LocInfo {
    float lat = 21.0285f, lon = 105.8542f;
    char  name[40] = "Hà Nội";     // ten hien thi (thanh pho gan nhat hoac toa do)
    char  src = 'C';               // 'G' = GPS, 'I' = IP, 'C' = mac dinh
};
void loc_report_gps(double lat, double lon);   // goi khi co fix GPS tot; tu luu vao NVS (han che tan suat ghi)
bool loc_resolve(LocInfo* out);                // CO THE goi mang (HTTP) - chi dung trong tac vu nen
void loc_peek(LocInfo* out);                   // khong goi mang: dung du lieu da luu
