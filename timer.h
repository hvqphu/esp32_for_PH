#pragma once
#include "app_manager.h"

// App "Dong ho": 4 trang - Dong ho / Bam gio / Dem nguoc / Bao thuc
class TimerApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Dong ho"; }
    const char* getIcon() override { return LV_SYMBOL_BELL; }
};

extern TimerApp timerApp;

// Goi trong loop() de bao thuc / dem nguoc keu ke ca khi dang o app khac
void timer_alarm_loop();
