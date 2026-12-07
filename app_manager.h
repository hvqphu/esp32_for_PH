#ifndef APP_MANAGER_H
#define APP_MANAGER_H
#include <lvgl.h>
enum AppId { APP_HOME=0, APP_CALCULATOR, APP_TIMER, APP_SETTINGS, APP_PHOTO, APP_MUSIC, APP_VISUALIZER, APP_RECORDER, APP_GPS, APP_WEATHER, APP_COMPASS, APP_AI_CHAT, APP_VIDEO, APP_MEDIA, APP_GAMES, APP_UPLOAD, APP_AUDIOFX, APP_RADIO, APP_MAP, APP_IR, APP_CAMSCAN, APP_WALL, APP_BMS, APP_COUNT };
class AppBase {
public:
    virtual ~AppBase() {} virtual void onCreate()=0; virtual void onDestroy()=0; virtual void onEnter()=0; virtual void onExit()=0; virtual void onUpdate(){}
    virtual const char* getName()=0; virtual const char* getIcon()=0;
};
class AppManager {
public:
    static AppManager& instance(); void registerApp(AppId id, AppBase* app); void openApp(AppId id); void closeCurrentApp(); void update(); AppId getCurrentAppId(); void reenterCurrent();
private:
    AppManager() {} AppBase* apps_[APP_COUNT]={nullptr}; AppBase* current_=nullptr; AppId current_id_=APP_HOME;
};
inline void openApp(AppId id) { AppManager::instance().openApp(id); } inline void closeApp() { AppManager::instance().closeCurrentApp(); }
#endif