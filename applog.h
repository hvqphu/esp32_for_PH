#pragma once
#include <stdbool.h>

// Nhat ky trang thai / loi cua he thong (hien trong Cai dat > Chan doan > Log).
// Moi thanh phan (tag) co 1 dong: "gps ... khong tim thay", "mpu ... ok".
// Cac dong LOI duoc luu vao LittleFS (/applog.txt) de con sau khi khoi dong lai.
void applog_init();                                              // nap loi da luu (goi sau LittleFS.begin)
void applog_set(const char* tag, bool ok, const char* fmt, ...); // cap nhat / them 1 dong
int  applog_count();
bool applog_get(int i, const char** tag, const char** msg, bool* ok);
int  applog_error_count();
void applog_clear_all();                                         // xoa TAT CA muc (ca ok lan loi)
void applog_clear_errors();                                      // xoa cac dong loi (giu dong ok)
void applog_poll();                                              // goi trong loop(): ghi loi het RAM + luu file
