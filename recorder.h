#pragma once
#include <FS.h>
#include "app_manager.h"
#include <Arduino.h>

class RecorderApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Ghi am"; }
    const char* getIcon() override { return LV_SYMBOL_AUDIO; }

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* timer_label_ = nullptr;
    lv_obj_t* btn_rec_ = nullptr;
    bool recording_ = false;
    uint32_t record_start_ms_ = 0;
    lv_obj_t* file_list_ = nullptr;
    lv_obj_t* btn_pause_ = nullptr;
    lv_obj_t* slider_ = nullptr;
    lv_obj_t* time_lbl_ = nullptr;
    lv_obj_t* rows_[64] = {nullptr};
    volatile bool paused_ = false;
    volatile int32_t seek_req_ = -1;       // giay can tua toi (-1 = khong)
    volatile uint32_t play_pos_ = 0;       // byte da phat (khong tinh header)
    volatile uint32_t play_total_ = 0;     // tong byte du lieu
    bool seeking_ = false;
    uint32_t last_ui_ms_ = 0;
    static void on_slider(lv_event_t* e);
    volatile bool playing_ = false;
    volatile bool play_done_ = false;
    TaskHandle_t play_task_ = nullptr;
    char play_path_[96] = {0};
    static void play_task(void* pv);
    int current_file_idx_ = -1;
    static const int MAX_FILES = 64;
    char files_[MAX_FILES][96];
    int file_count_ = 0;

    // Ghi âm
    File rec_file_;
    TaskHandle_t rec_task_handle_ = nullptr;
    static void rec_task(void* pv);
    void start_record();
    void stop_record();

    void update_timer();
    static void on_rec(lv_event_t* e);
    void scan_recordings();
    void build_file_list_ui(lv_obj_t* parent);
    void play_file(int idx);
    void stop_playback();
    bool play_wav_file(const char* path);
    static void on_file_click(lv_event_t* e);
    static void on_pause(lv_event_t* e);
};

extern RecorderApp recorderApp;