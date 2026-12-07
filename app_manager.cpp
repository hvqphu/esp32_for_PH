#include "app_manager.h"
#include "applog.h"
#include "wifi_manager.h"
#include "audio_manager.h"
#include "config.h"
#include "autorotate.h"
#include "bms_jk.h"
AppManager& AppManager::instance() { static AppManager inst; return inst; }
void AppManager::registerApp(AppId id, AppBase* app) { if (id < APP_COUNT) apps_[id] = app; }
void AppManager::openApp(AppId id) {
    if (id >= APP_COUNT || apps_[id] == nullptr) return;
    AppBase* prev = current_; AppBase* next = apps_[id]; if (prev == next) return;
    // Music/Visualizer/Audio FX/Ghi am/Video can nhieu RAM trong (I2S DMA + bo dem audio): tam tat WiFi khi vao, bat lai khi thoat
    auto heavy = [](AppId i){ return i == APP_MUSIC || i == APP_VISUALIZER || i == APP_AUDIOFX || i == APP_RECORDER || i == APP_VIDEO; };   // app am thanh/video khong dung mang
    if (heavy(id) && !heavy(current_id_)) WifiMgr::suspend();
    autorotate_before_app(id);      // dua man hinh ve huong hop voi app (app khong ho tro huong doc -> ngang) TRUOC khi dung giao dien
    current_ = next; current_id_ = id; next->onEnter(); if (prev) prev->onExit();
    autorotate_note_built();
    { uint32_t mx = ESP.getMaxAllocHeap(); applog_set("ram", mx >= 20480, "%s: lớn nhất %uKB, tổng %uKB%s", next->getName(), (unsigned)(mx/1024), (unsigned)(ESP.getFreeHeap()/1024), mx >= 20480 ? "" : " - THIẾU RAM trong"); }
    if (!heavy(id)) WifiMgr::resume();
}
// Anh / Video / Nhac / Ghi am la muc con cua Media: Back quay ve Media, cac app khac quay ve Home
void AppManager::closeCurrentApp() {
    bool media_child = (current_id_ == APP_PHOTO || current_id_ == APP_VIDEO || current_id_ == APP_MUSIC || current_id_ == APP_RECORDER || current_id_ == APP_AUDIOFX);
    openApp(media_child ? APP_MEDIA : APP_HOME);
}
void AppManager::update() { if (current_ != nullptr) current_->onUpdate(); }
AppId AppManager::getCurrentAppId() { return current_id_; }
// Dung lai giao dien app dang mo (sau khi doi do phan giai ngang <-> doc)
void AppManager::reenterCurrent() {
    if (!current_) return;
    // onExit() cua nhieu app xoa man hinh dang hien (lv_obj_del) -> LVGL con act_scr = NULL, lv_scr_load() ke tiep dung con tro rong (crash LoadProhibited).
    // Nen nap truoc 1 man hinh tam, xoa man hinh cu khi no khong con la man hinh dang hien (giong luc chuyen app), roi bo man hinh tam.
    lv_obj_t* tmp = lv_obj_create(NULL);
    lv_scr_load(tmp);
    current_->onExit();
    current_->onEnter();
    if (tmp && lv_scr_act() != tmp) lv_obj_del(tmp);
    autorotate_note_built();
}