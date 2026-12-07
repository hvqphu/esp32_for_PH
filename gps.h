#pragma once
#include "app_manager.h"
#include <TinyGPSPlus.h>

// Dieu khien nguon mem cua module GPS (module van duoc cap dien, chi cho vao/ra che do ngu)
void gps_sleep();   // gui lenh ngu (thu 9600/115200/38400 baud) roi dong UART
void gps_wake();    // danh thuc module (de ung dung GPS dung)

class GpsApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "GPS"; }
    const char* getIcon() override { return LV_SYMBOL_GPS; }
    void reset_stats();   // dat lai Trip/AVG/MAX (Total khong bi xoa)

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* info_ = nullptr;
    lv_obj_t* rate_label_ = nullptr;
    lv_obj_t* quality_label_ = nullptr;
    lv_obj_t* slp_label_ = nullptr;  // (khong hien thi nua, giu de tuong thich)

    // ---- Giao dien moi: toc do lon + toa do + thuc thi do nghieng ----
    lv_obj_t* speed_lbl_  = nullptr;
    lv_obj_t* status_lbl_ = nullptr;
    lv_obj_t* dt_lbl_ = nullptr;          // ngay gio dd/mm/yy hh:mm (UTC+7) trong khung toc do
    void update_datetime();
    lv_obj_t* lat_val_    = nullptr;
    lv_obj_t* lon_val_    = nullptr;
    lv_obj_t* total_lbl_  = nullptr;
    lv_obj_t* trip_lbl_   = nullptr;
    lv_obj_t* avg_lbl_    = nullptr;
    lv_obj_t* max_lbl_    = nullptr;
    lv_obj_t* alt_lbl_    = nullptr;
    lv_obj_t* marker_     = nullptr;

    // ---- Thong ke chuyen di ----
    double   total_m_    = 0;      // tong quang duong (m) - luu NVS, chi xoa khi khoi phuc cai dat goc
    double   trip_m_     = 0;      // quang duong chuyen di - dat lai moi lan vao app
    double   saved_total_m_ = 0;   // gia tri total da ghi NVS lan cuoi
    uint32_t last_save_ms_ = 0;
    void total_load();
    void total_save(bool force);
    double   max_kmh_    = 0;
    uint32_t moving_ms_  = 0;      // thoi gian dang di chuyen
    double   last_lat_   = 0, last_lon_ = 0;
    bool     have_last_  = false;
    uint32_t last_stat_ms_ = 0;
    uint32_t last_tilt_ms_ = 0;
    float    tilt_x_ = 0, tilt_y_ = 0;
    bool     mpu_ok_ = false;
    void update_stats();
    void update_sky();     // doc cau GSV -> bang ve tinh

    lv_obj_t* seg_[3][7] = {};
    bool seg_ready_ = false;
    void set_speed_text(const char* t);   // "--" hoac so nguyen 0..999
    bool off_ = false;   // GPS dang tat trong Cai dat
    TinyGPSPlus gps_;
    // ---- Ban do bau troi: ve tinh tu cau GPGSV (moi cau 4 ve tinh: PRN, goc ngang, phuong vi, SNR) ----
    TinyGPSCustom gsv_tot_{gps_, "GPGSV", 1}, gsv_msg_{gps_, "GPGSV", 2};
    TinyGPSCustom g0p_{gps_, "GPGSV", 4},  g0e_{gps_, "GPGSV", 5},  g0a_{gps_, "GPGSV", 6},  g0s_{gps_, "GPGSV", 7};
    TinyGPSCustom g1p_{gps_, "GPGSV", 8},  g1e_{gps_, "GPGSV", 9},  g1a_{gps_, "GPGSV", 10}, g1s_{gps_, "GPGSV", 11};
    TinyGPSCustom g2p_{gps_, "GPGSV", 12}, g2e_{gps_, "GPGSV", 13}, g2a_{gps_, "GPGSV", 14}, g2s_{gps_, "GPGSV", 15};
    TinyGPSCustom g3p_{gps_, "GPGSV", 16}, g3e_{gps_, "GPGSV", 17}, g3a_{gps_, "GPGSV", 18}, g3s_{gps_, "GPGSV", 19};
    struct Sat { uint8_t prn; int16_t az; int8_t el; int8_t snr; };   // snr -1 = chua bam
    Sat sat_[24], tmp_[24];
    int n_sat_ = 0, n_tmp_ = 0;
    lv_obj_t* sky_dot_[20] = {};
    lv_obj_t* sky_plot_ = nullptr;
    int sky_r_ = 0;
    uint32_t last_update_ms_ = 0;

    // ---- Điều khiển tần số thích ứng ----
    static constexpr int RATE_MAX_HZ = 5;
    static constexpr int RATE_MIN_HZ = 1;
    int current_hz_ = RATE_MIN_HZ;      // luon khoi dong o 1 Hz
    int max_hz_     = RATE_MAX_HZ;      // tran thuc te, tu ha xuong 2 neu module khong len duoc baud cao
    uint32_t last_rate_change_ms_ = 0;
    uint32_t good_signal_ms_ = 0;
    uint32_t bad_signal_ms_  = 0;
    float last_hdop_ = 99.9f;
    int last_sats_ = 0;

    // ---- Quản lý áp suất mực nước biển ----
    uint32_t last_slp_fetch_ms_ = 0;
    static constexpr uint32_t SLP_FETCH_INTERVAL_MS = 25UL * 60UL * 1000UL; // 25 phút

    void create_ui();
    void apply_gps_rate(int hz);
    void evaluate_signal_quality();
    void update_display();
    bool gps_has_data(uint32_t timeout_ms);
    void negotiate_baud();
    bool     found_ = false;      // da thay du lieu NMEA
    uint8_t  rescans_ = 0;
    uint32_t scan_ms_ = 0;
    void send_nmea(const char* body);   // body khong co '$' va '*'

    // Áp suất mực nước biển
    void fetch_sea_level_pressure();          // Lấy trực tuyến từ Open-Meteo
    float estimate_sea_level_pressure();      // Ước tính cục bộ từ dữ liệu GPS
};extern GpsApp gpsApp;