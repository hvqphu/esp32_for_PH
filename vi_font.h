#pragma once
#include "lvgl.h"
#ifdef __cplusplus
extern "C" {
#endif
extern const lv_font_t vi_font_10;
extern const lv_font_t vi_font_12;
extern const lv_font_t vi_font_14;
extern const lv_font_t vi_font_16;
extern const lv_font_t vi_font_20;
extern const lv_font_t vi_font_24;
#ifdef __cplusplus
}
// Ten thanh pho (khoa luu trong cai dat la ASCII) -> ten hien thi co dau
#include <string.h>
static inline const char* vi_city(const char* c) {
    if (!strcmp(c, "Ho Chi Minh")) return "Hồ Chí Minh";
    if (!strcmp(c, "Da Nang")) return "Đà Nẵng";
    if (!strcmp(c, "Can Tho")) return "Cần Thơ";
    if (!strcmp(c, "Hanoi")) return "Hà Nội";
    if (!strcmp(c, "Hue")) return "Huế";
    return c;
}
#endif
