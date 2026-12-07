#pragma once
#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>

// Thẻ SD của board ES3C28P nối kiểu SDIO (SD_MMC), KHÔNG phải SPI.
// sd_mount() thử nhiều chế độ/tần số để đọc được cả thẻ chậm, thẻ cũ.
//   - Chỉ cần gọi khi cần dùng thẻ; gọi lại nhiều lần vẫn an toàn.
//   - Không bao giờ tự format thẻ.
bool        sd_mount();          // true nếu thẻ đã sẵn sàng
bool        sd_mounted();
void        sd_unmount();
const char* sd_error();          // lý do mount thất bại (tiếng Việt không dấu)
const char* sd_status_text();    // "OK 4-bit 20MHz", "Chua gan", ...

struct SdBench { bool ok; float w_kbs; float r_kbs; char mode[24]; };
// Do toc do ghi/doc tuan tu (file tam /_bench.tmp, tu xoa). kb = dung luong thu (KB).
bool sd_benchmark(SdBench* r, uint32_t kb = 2048);
