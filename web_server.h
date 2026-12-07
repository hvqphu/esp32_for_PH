#pragma once
#include <Arduino.h>
void web_server_init();
void web_server_loop();
void web_server_pause(bool p);   // true: dung han web server (giai phong RAM); false: cho phep chay lai

// ---- Che do "Tai len" (app Tai len): web chi truy cap day du khi dang o app nay ----
struct UploadStat {
    char     name[48];           // tep / thu muc dang nhan
    uint32_t bytes;              // so byte da nhan cua tep hien tai
    uint32_t total;              // tong kich thuoc tep hien tai (0 = khong biet)
    uint32_t files_done;         // so tep da nhan xong tu luc vao app
    uint32_t aborted;            // so tep/phan bi huy do mat ket noi hoac loi
    uint32_t kbps;               // toc do trung binh 1 giay gan nhat (KB/s)
    bool     active;             // dang co tep dang tai len
};
void web_server_set_upload_mode(bool on);   // true: bat web, WiFi toc do cao, dem ghi PSRAM; false: don dep + tat
bool web_server_upload_mode();
const UploadStat& web_server_upload_stat();
void web_server_sweep_partial();            // xoa *.tmp va thu muc phan video dang do (co file _wip)
