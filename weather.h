#pragma once
#include "app_manager.h"

class WeatherApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override;
    const char* getName() override { return "Thoi tiet"; }
    const char* getIcon() override { return LV_SYMBOL_HOME; }
};
extern WeatherApp weatherApp;