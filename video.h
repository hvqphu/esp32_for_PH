#pragma once
#include "app_manager.h"
#include <Arduino.h>

class VideoApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Video"; }
    const char* getIcon() override { return LV_SYMBOL_PLAY; }

private:
    static const int MAX_GROUPS = 24, MAX_PARTS = 16;

    lv_obj_t* screen_ = nullptr;
    bool start_pending_ = false;
    int  sel_group_ = 0;
    lv_obj_t* list_ = nullptr;

    // Moi video (nhom) = 1 hoac nhieu phan: video_G_1, video_G_2, ... (hoac video_G cu)
    int file_count_ = 0;
    int group_id_[MAX_GROUPS];
    int group_parts_[MAX_GROUPS];
    int part_no_[MAX_GROUPS][MAX_PARTS];

    void scan_videos();
    void build_list();
    static void on_row_click(lv_event_t* e);
    void part_dir(int gi, int pi, char* out, size_t n);
    void run_player(int first_group);       // man hinh phat toan man hinh (chan cho den khi bam Back)
};

extern VideoApp videoApp;