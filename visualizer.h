#pragma once
#include "app_manager.h"
class VisualizerApp : public AppBase {
public:
    void onCreate() override; void onDestroy() override; void onEnter() override; void onExit() override; void onUpdate() override;
    const char* getName() override { return "Visualizer"; } const char* getIcon() override { return LV_SYMBOL_CHARGE; }
};
extern VisualizerApp visualizerApp;