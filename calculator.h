#ifndef CALCULATOR_H
#define CALCULATOR_H

#include <lvgl.h>
#include "app_manager.h"

class CalculatorApp : public AppBase {
public:
    // Các hàm bắt buộc
    void onCreate() override;
    void onDestroy() override;
    void onEnter() override;
    void onExit() override;

    // Tên và icon
    const char* getName() override { return "May tinh"; }
    const char* getIcon() override { return LV_SYMBOL_EDIT; }

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* display_label_ = nullptr;
    char expr_[64] = {0};
    double result_ = 0;

    void create_ui();
    static void on_btn(lv_event_t* e);
    void handle_input(const char* txt);
};
extern CalculatorApp calculatorApp;
#endif