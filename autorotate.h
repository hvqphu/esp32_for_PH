#pragma once
#include "app_manager.h"
// Xoay man hinh theo MPU. Huong = lcd.setRotation: 1 ngang, 3 ngang lat 180 do, 0 / 2 doc.
// Moi app deu co huong doc, tru Anh va Video (chi ngang 1 / 3). Game tu ep ngang trong luc choi. App Hong ngoai chi chay doc (ngang thi ep ve doc).
// Che do (g_settings.rot_mode): 0 tu dong, 1 tu dong dao chieu, 2 ngang, 3 ngang lat, 4 doc, 5 doc lat.
void autorotate_init();                 // sau display/touch init: khoi tao MPU, ap dung huong theo cai dat
void autorotate_loop();                 // trong loop(): doc MPU ~4 lan/giay khi o che do tu dong
void autorotate_apply();                // ap dung lai theo cai dat (sau khi doi che do)
void autorotate_before_app(AppId id);   // AppManager goi truoc khi dung giao dien app moi
bool autorotate_is_auto();              // che do tu dong dang bat?
void autorotate_set_auto(bool on);      // nut tren bang cai dat nhanh: bat tu dong / khoa huong hien tai
bool autorotate_portrait_ok(AppId id);
void autorotate_note_built();           // AppManager goi sau khi app dung xong giao dien: ghi nho giao dien dang o huong ngang hay doc
void autorotate_force_land(bool on);   // ep ngang (Cai dat > Mat khau web); doi huong co the dung lai giao dien app hien tai
