#pragma once
#include <lvgl.h>
#include "app_manager.h"
#include "sd_card.h"



class MusicApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Nhạc"; }
    const char* getIcon() override { return LV_SYMBOL_AUDIO; }
    bool ledActive() const { return playing_ && !paused_; }   // cot LED chi nhay khi dang phat

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* btn_play_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* slider_ = nullptr;
    lv_obj_t* time_cur_ = nullptr;
    lv_obj_t* time_dur_ = nullptr;
    lv_obj_t* btn_mute_ = nullptr;
    lv_obj_t* row_title_[20] = {nullptr};
    lv_obj_t* row_sub_[20] = {nullptr};
    lv_obj_t* now_cover_ = nullptr;
    lv_obj_t* now_letter_ = nullptr;
    lv_obj_t* now_title_ = nullptr;
    lv_obj_t* now_sub_ = nullptr;
    lv_obj_t* btn_rep_ = nullptr;
    lv_obj_t* btn_shuf_ = nullptr;
    int  repeat_ = 0;          // 0 tat, 1 lap lai tat ca, 2 lap lai 1 bai
    bool shuffle_ = false;
    void update_now();
    int  pick_next(bool forward);
    static void on_repeat(lv_event_t* e);
    static void on_shuffle(lv_event_t* e);
    lv_obj_t* rows_[20] = {nullptr};
    bool paused_ = false;
    bool muted_ = false;
    bool seeking_ = false;
    uint32_t last_ui_ms_ = 0;
    void highlight_row();
    static void on_prev(lv_event_t* e);
    static void on_next(lv_event_t* e);
    static void on_mute(lv_event_t* e);
    static void on_slider(lv_event_t* e);

    SemaphoreHandle_t mtx_ = nullptr;      // bao ve doi tuong Audio giua task nhac va LVGL
    volatile bool task_run_ = false;
    volatile bool task_done_ = true;
    uint32_t play_start_ms_ = 0;
    void stop_engine();

    bool playing_ = false;
    int current_idx_ = -1;
    int file_count_ = 0;
    char file_names_[20][96];

    void scan_files();
    void play_file(int idx);
    void stop_file();
    static void on_play(lv_event_t* e);
    static void on_file_click(lv_event_t* e);
};

extern MusicApp musicApp;