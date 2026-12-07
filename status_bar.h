#pragma once
#include <lvgl.h>

void status_bar_init();
void status_bar_update();
void status_bar_relayout();         // sau khi doi huong man hinh
void status_bar_release_panel();   // xoa bang cai dat nhanh de nhuong RAM (tu dung lai khi vuot xuong)