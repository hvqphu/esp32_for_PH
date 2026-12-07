#pragma once

// ============================================================
//  Pin definition for LCDWIKI ES3C28P / ES3N28P 2.8" ESP32-S3
//  (ST7789 / ILI9341 compatible + Capacitive Touch)
// ============================================================

// ---------- LCD SPI ----------
#define TFT_CS          10
#define TFT_DC          46
#define TFT_SCK         12
#define TFT_MOSI        11
#define TFT_MISO        13
#define TFT_RST         -1    // Shared with ESP32 reset (CHIP_PU)
#define TFT_BL          45

// ---------- Touch (I2C Capacitive - FT6336 / CST series) ----------
#define TOUCH_SDA       16
#define TOUCH_SCL       15
#define TOUCH_RST       18
#define TOUCH_INT       17

// ---------- MPU9250 (I2C) ----------
// ESP32-S3 KHONG co GPIO22 -> dung cong mo rong IO21 (SDA) va IO14 (SCL).
// GPS dung IO2/IO3 nen MPU9250 dung IO21/IO14. (Chan INT cua MPU de trong.)
#define MPU_SDA         16
#define MPU_SCL         15

// ---------- GPS (UART) ----------
// ES3C28P KHÔNG có chân UART riêng cho GPS.
// IO40/IO41 đã dùng cho SD card (SD_CMD, SD_D1), KHÔNG dùng được.
// Dùng cổng mở rộng: IO2, IO3, IO14, IO21.
// Ở đây chọn IO3 (RX) và IO2 (TX) - an toàn, không đụng SD/Touch/MPU.
// Nguon cam bien (GPS + MPU): module buck-boost TPS63020 (ban 3.3V), chan EN noi vao IO nay. HIGH = bat, LOW = tat.
// Dung IO trong cua cong mo rong (2, 3, 14, 21; tranh IO3 la chan strapping). Muon doi chan thi sua o day.
#define SENSOR_PWR_PIN     21
#define SENSOR_PWR_ON      HIGH
#define GPS_RX_PIN      44       // ESP32 nhận từ TX của GPS
#define GPS_TX_PIN      43       // ESP32 gửi xuống RX của GPS
#define GPS_BAUD_DEFAULT 9600

// ---------- SD Card (SDIO 4-bit) ----------
#define SD_CLK          38
#define SD_CMD          40
#define SD_D0           39
#define SD_D1           41
#define SD_D2           48
#define SD_D3           47

// ---------- Audio I2S (on-board codec / amplifier) ----------
#define I2S_AMP_EN      1       // Active LOW
#define I2S_MCLK        4
#define I2S_BCLK        5
#define I2S_DOUT        8       // To speaker
#define I2S_LRCK        7
#define I2S_DIN         6       // From mic

// ---------- Hong ngoai (app Hong ngoai) ----------
// Cong mo rong con trong: IO14, IO2, IO3. IO14 = phat (qua dien tro 1k vao base transistor NPN, LED hong ngoai 940nm o collector),
// IO2 = thu (chan OUT cua VS1838/TSOP38238, cap 3.3V). IO3 de du phong (chan strapping, tranh dung lam ngo vao).
#define IR_TX_PIN       14
#define IR_RX_PIN       2

// ---------- Other ----------
#define RGB_LED         42
#define BAT_ADC         9
#define BOOT_BTN        0

// ---------- Nut bam de noi chuyen voi AI (che do AI) ----------
// Mac dinh dung nut BOOT (GPIO0). Muon dung nut roi: doi AI_BTN_PIN thanh IO con trong (2, 3, 14 hoac 21),
// noi 1 chan nut vao IO do, chan con lai noi GND. Chan duoc bat dien tro keo len noi bo (INPUT_PULLUP) -> bam = muc THAP.
// Neu nut cua ban bam = muc CAO (module nut co chan tin hieu), doi AI_BTN_ACTIVE_LOW thanh 0 va bo dong pullup (xem ai_mode.cpp).
#define AI_BTN_PIN         0
#define AI_BTN_ACTIVE_LOW  1

// ---------- Screen size ----------
#define SCREEN_WIDTH    320
#define SCREEN_HEIGHT   240