#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H
#include <WiFi.h>
#include <Arduino.h>

class WifiMgr {
public:
    struct ScanResult { char ssid[33]; int32_t rssi; uint8_t encryptionType; bool encrypted; };
    struct WifiProfile { char ssid[33]; char pass[65]; };
    static const int MAX_PROFILES = 10;

    static void init();
    static void loop();
    static bool connect(const char* ssid, const char* password, uint32_t timeout_ms = 15000);
    static bool connectBest();
    static void disconnect();
    static void startAP();
    static bool isAPMode();
    static String getAPIP();
    static bool isConnected();
    static IPAddress localIP();
    static String getCurrentSsid();
    static int32_t getRssi();
    static void scan();
    static int getScanCount();
    static bool getScanResult(int index, ScanResult* out);
    static bool isScanComplete();
    static int  getProfileCount();
    static bool getProfile(int index, WifiProfile* out);
    static int  findProfile(const char* ssid);
    static bool addOrUpdateProfile(const char* ssid, const char* pass);
    static bool removeProfile(const char* ssid);
    static void clearAllProfiles();
    static void loadProfiles();
    static void suspend();   // tat radio tam thoi de nhuong RAM trong cho Music/Visualizer
    static void resume();    // bat lai va tu ket noi
    static void connectTemp(const char* ssid, const char* pass);   // ket noi 1 mang ma KHONG luu vao danh sach
    static void setDirectAP(bool on);   // app Tai len: ESP tu phat WiFi "smart display" (khong qua router), tat quan ly tu ket noi
    static bool isDirectAP();
    static void resetApPass();     // tao mat khau AP moi (chi khi khoi phuc cai dat goc)
    static const char* apPass();   // mat khau AP rieng tung may (ngau nhien, tao 1 lan, luu NVS)
private:
    static WifiProfile _profiles[MAX_PROFILES];
    static int _profile_count;
    static int _scan_count;
    static bool _is_ap_mode;
};
#endif