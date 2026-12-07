#pragma once
#include "app_manager.h"

class SettingsApp : public AppBase {
public:
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;
    void onUpdate() override {}
    const char* getName() override { return "Cai dat"; }
    const char* getIcon() override { return LV_SYMBOL_SETTINGS; }

private:
    lv_obj_t* screen_ = nullptr;
    void create_ui();
};extern SettingsApp settingsApp;