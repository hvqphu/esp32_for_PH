#include "aichat.h"
#include "config.h"
#include "gps.h"
#include "web_server.h"
#include "status_bar.h"
#include "wifi_manager.h"
#include "applog.h"
#include "ai_mode.h"
#include "display.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "tls_psram.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_system.h>
#include "vi_font.h"

AiChatApp aichatApp;

// TLS (mbedTLS) can khoang 40-50 KB RAM trong LIEN TUC
#define TLS_NEED_MAX_BLOCK   44000
#define TLS_NEED_TOTAL_FREE  70000

void AiChatApp::onCreate()  {}
void AiChatApp::onDestroy() {}

// Tat het cac tinh nang nen khong can cho AI Chat
void AiChatApp::shutdown_extras() {
    free_before_ = ESP.getFreeHeap();
    max_before_  = ESP.getMaxAllocHeap();
    web_server_pause(true);                    // web server
    gps_was_on_ = g_settings.gps_enabled;
    if (gps_was_on_) gps_sleep();              // GPS ngu + dong UART2
    status_bar_release_panel();                // bang cai dat nhanh (LVGL)
}

void AiChatApp::restore_extras() {
    web_server_pause(false);
    if (gps_was_on_ && g_settings.gps_enabled) gps_wake();
}

void AiChatApp::onEnter() {
    shutdown_extras();
    probe_pending_ = false; chat_pending_ = false;
    create_ui();
    last_ms_ = 0;
    refresh_ram();
    {   // da kich hoat va lan truoc ket noi duoc -> vao thang che do AI (khong qua man hinh nay)
        Preferences p; p.begin("xz", false);
        bool has = p.getString("ws_url", "").length() > 0, need = p.getBool("need_act", false);
        if (need) p.putBool("need_act", false);
        p.end();
        if (has && !need) { chat_pending_ = true; set_status("Đang vào chế độ AI...", 0xE3B341); }
    }
    applog_set("ai", true, "chế độ AI: RAM %uKB", (unsigned)(ESP.getFreeHeap() / 1024));
}

void AiChatApp::onExit() {
    restore_extras();
    if (screen_) { lv_obj_del(screen_); screen_ = nullptr; }
    ram_lbl_ = res_lbl_ = nullptr; btn_ota_ = btn_chat_ = nullptr;
    probe_pending_ = chat_pending_ = false;
}

void AiChatApp::set_status(const char* s, uint32_t color) {
    if (!res_lbl_) return;
    lv_label_set_text(res_lbl_, s);
    lv_obj_set_style_text_color(res_lbl_, lv_color_hex(color), 0);
}

void AiChatApp::enter_ai_mode() {
    set_status("Đang chuyển sang chế độ AI (khởi động lại)...", 0xE3B341);
    lv_refr_now(NULL);
    ai_mode_request_restart();
}

void AiChatApp::create_ui() {
    const bool P = screen_h() > screen_w();          // man hinh doc 240x320: 2 nut xuong hang rieng
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xE6EDF3), 0);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_scr_load(screen_);

    lv_obj_t* btn = lv_btn_create(screen_);
    lv_obj_set_size(btn, 60, 28);
    lv_obj_align(btn, LV_ALIGN_TOP_LEFT, 8, 30);
    lv_obj_t* lbl = lv_label_create(btn);
    lv_label_set_text(lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_center(lbl);
    lv_obj_add_event_cb(btn, [](lv_event_t*) { closeApp(); }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* title = lv_label_create(screen_);
    lv_label_set_text(title, "AI Chat");
    lv_obj_set_style_text_font(title, &vi_font_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 80, 34);

    btn_ota_ = lv_btn_create(screen_);
    lv_obj_set_size(btn_ota_, P ? 108 : 100, 28);
    if (P) lv_obj_align(btn_ota_, LV_ALIGN_TOP_LEFT, 8, 66); else lv_obj_align(btn_ota_, LV_ALIGN_TOP_RIGHT, -112, 30);
    lv_obj_set_style_bg_color(btn_ota_, lv_color_hex(0x30363D), 0);
    lv_obj_t* l1 = lv_label_create(btn_ota_);
    lv_label_set_text(l1, "Kích hoạt");
    lv_obj_set_style_text_font(l1, &vi_font_12, 0);
    lv_obj_center(l1);
    lv_obj_add_event_cb(btn_ota_, on_ota_click, LV_EVENT_CLICKED, this);

    btn_chat_ = lv_btn_create(screen_);
    lv_obj_set_size(btn_chat_, P ? 108 : 100, 28);
    lv_obj_align(btn_chat_, LV_ALIGN_TOP_RIGHT, -8, P ? 66 : 30);
    lv_obj_set_style_bg_color(btn_chat_, lv_color_hex(0x238636), 0);
    lv_obj_t* l2 = lv_label_create(btn_chat_);
    lv_label_set_text(l2, "Chế độ AI");
    lv_obj_set_style_text_font(l2, &vi_font_12, 0);
    lv_obj_center(l2);
    lv_obj_add_event_cb(btn_chat_, on_chat_click, LV_EVENT_CLICKED, this);

    res_lbl_ = lv_label_create(screen_);
    lv_obj_set_width(res_lbl_, screen_w() - 16);
    lv_label_set_long_mode(res_lbl_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(res_lbl_, &vi_font_12, 0);
    lv_obj_set_style_text_color(res_lbl_, lv_color_hex(0xE3B341), 0);
    lv_label_set_text(res_lbl_, "1) Kích hoạt: lấy mã / lưu kết nối.  2) Chế độ AI: khởi động lại vào môi trường tối giản, giữ nút BOOT để nói.");
    lv_obj_align(res_lbl_, LV_ALIGN_TOP_LEFT, 8, P ? 106 : 64);

    ram_lbl_ = lv_label_create(screen_);
    lv_obj_set_width(ram_lbl_, screen_w() - 16);
    lv_obj_set_style_text_font(ram_lbl_, &vi_font_12, 0);
    lv_obj_set_height(ram_lbl_, 28);
    lv_obj_align(ram_lbl_, LV_ALIGN_TOP_LEFT, 8, P ? 250 : 150);
}

void AiChatApp::on_ota_click(lv_event_t* e)  { ((AiChatApp*)lv_event_get_user_data(e))->probe_pending_ = true; }
void AiChatApp::on_chat_click(lv_event_t* e) { ((AiChatApp*)lv_event_get_user_data(e))->chat_pending_ = true; }

// BUOC 2: OTA XiaoZhi (HTTPS): thu TLS, lay ma kich hoat hoac URL/token WebSocket (luu NVS)
void AiChatApp::do_probe() {
    if (!WifiMgr::isConnected()) { set_status("Chưa có WiFi", 0xFF7B72); applog_set("ai-ota", false, "chưa có WiFi"); return; }
    set_status("Đang kết nối XiaoZhi (OTA)...", 0xE3B341);
    lv_refr_now(NULL);

    String mac = WiFi.macAddress(); mac.toLowerCase();
    String uuid = xz_uuid();
    const char* URL = "https://api.tenclass.net/xiaozhi/ota/";

    String body;
    {
        JsonDocument d;
        d["version"] = 1;
        d["language"] = "vi-VN";
        d["mac_address"] = mac;
        d["uuid"] = uuid;
        d["application"]["name"] = "xiaozhi";
        d["application"]["version"] = "1.0.0";
        d["board"]["type"] = "smart-display-s3";
        d["board"]["name"] = "smart-display-s3";
        d["board"]["ip"] = WiFi.localIP().toString();
        d["board"]["mac"] = mac;
        serializeJson(d, body);
    }

    int code = -99;
    String payload;
    {
        tls_psram_hook();
        WiFiClientSecure sec;
        sec.setInsecure();
        HTTPClient http;
        http.setTimeout(10000);
        http.setConnectTimeout(8000);
        http.setReuse(false);
        if (http.begin(sec, URL)) {
            http.addHeader("Content-Type", "application/json");
            http.addHeader("Device-Id", mac);
            http.addHeader("Client-Id", uuid);
            http.addHeader("Activation-Version", "1");
            http.addHeader("User-Agent", "smart-display-s3/1.0.0");
            http.addHeader("Accept-Language", "vi-VN");
            code = http.POST(body);
            Serial.printf("[AI] OTA HTTP=%d heap=%u max=%u min=%u\n", code, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getMinFreeHeap());
            if (code > 0) payload = http.getString();
            http.end();
        }
    }
    Serial.printf("[AI] OTA response (%u bytes): %s\n", (unsigned)payload.length(), payload.c_str());

    char out[256];
    uint32_t col = 0xFF7B72;
    if (code <= 0) {
        snprintf(out, sizeof(out), "Lỗi TLS/mạng: %d (%s)\nRAM lớn nhất %uKB", code, HTTPClient::errorToString(code).c_str(), (unsigned)(ESP.getMaxAllocHeap() / 1024));
        applog_set("ai-ota", false, "lỗi %d: %s", code, HTTPClient::errorToString(code).c_str());
    } else if (code != 200) {
        snprintf(out, sizeof(out), "Server trả về HTTP %d", code);
        applog_set("ai-ota", false, "HTTP %d", code);
    } else {
        JsonDocument r;
        DeserializationError er = deserializeJson(r, payload);
        if (er) {
            snprintf(out, sizeof(out), "TLS OK nhưng JSON lỗi: %s", er.c_str());
            applog_set("ai-ota", false, "JSON: %s", er.c_str());
        } else {
            // luu WebSocket neu co
            const char* ws = r["websocket"]["url"] | "";
            const char* tk = r["websocket"]["token"] | "";
            if (ws[0]) { Preferences p; p.begin("xz", false); p.putString("ws_url", ws); p.putString("ws_tok", tk); p.end(); }
            if (!r["activation"].isNull()) {
                const char* ac = r["activation"]["code"] | "?";
                snprintf(out, sizeof(out), "MÃ KÍCH HOẠT: %s\nNhập mã tại xiaozhi.me (thêm thiết bị), rồi bấm lại", ac);
                col = 0x3FB950;
                applog_set("ai-ota", true, "mã kích hoạt %s", ac);
            } else if (ws[0]) {
                snprintf(out, sizeof(out), "Đã kích hoạt. Đã lưu WebSocket:\n%.70s", ws);
                col = 0x3FB950;
                applog_set("ai-ota", true, "đã kích hoạt");
            } else {
                snprintf(out, sizeof(out), "TLS OK (200) nhưng không có activation/websocket - xem Serial");
                col = 0xE3B341;
                applog_set("ai-ota", true, "200, không có ws");
            }
        }
    }
    set_status(out, col);
}

void AiChatApp::refresh_ram() {
    if (!ram_lbl_) return;
    // Khoi lon nhat dao dong theo phan manh bo nho (WiFi/lwip cap phat va tra lien tuc) -> hien KHOANG trong 8 lan do gan nhat
    // va danh gia theo gia tri THAP NHAT, 3 muc: DU / SAT / THIEU (khong nhay qua lai quanh 1 nguong)
    static uint32_t hist[8]; static int hn = 0, hi = 0;
    uint32_t fr = ESP.getFreeHeap(), mx = ESP.getMaxAllocHeap();
    hist[hi] = mx; hi = (hi + 1) & 7; if (hn < 8) hn++;
    uint32_t lo = hist[0], hiv = hist[0];
    for (int i = 1; i < hn; i++) { if (hist[i] < lo) lo = hist[i]; if (hist[i] > hiv) hiv = hist[i]; }
    const char* st; uint32_t col;
    if (lo >= TLS_NEED_MAX_BLOCK && fr >= TLS_NEED_TOTAL_FREE) { st = "TLS: ĐỦ"; col = 0x3FB950; }
    else if (lo >= TLS_NEED_MAX_BLOCK - 6000 && fr >= TLS_NEED_TOTAL_FREE - 15000) { st = "TLS: SÁT (thử bằng nút)"; col = 0xE3B341; }
    else { st = "TLS: THIẾU"; col = 0xFF7B72; }
    static char buf[110];                                  // buffer tinh: khong cap phat them moi giay
    snprintf(buf, sizeof(buf), "RAM %uK, khối lớn nhất %u-%uK, min %uK  %s",
             (unsigned)(fr / 1024), (unsigned)(lo / 1024), (unsigned)(hiv / 1024), (unsigned)(ESP.getMinFreeHeap() / 1024), st);
    lv_label_set_text_static(ram_lbl_, buf);
    lv_obj_set_style_text_color(ram_lbl_, lv_color_hex(col), 0);
}

void AiChatApp::onUpdate() {
    if (probe_pending_) { probe_pending_ = false; do_probe(); last_ms_ = 0; }
    if (chat_pending_)  { chat_pending_ = false;  enter_ai_mode(); }
    uint32_t now = millis();
    if (now - last_ms_ < 1000) return;
    last_ms_ = now;
    refresh_ram();
}
