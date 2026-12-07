#include "autorotate.h"
#include <Arduino.h>
#include <lvgl.h>
#include "config.h"
#include "display.h"
#include "mpu9250.h"
#include "applog.h"
#include "status_bar.h"
#include "screen_sleep.h"

static bool s_mpu_ok = false;
static bool s_tried = false;
static int  s_cand = 1;              // huong ung vien tu gia toc (0..3)
static uint32_t s_cand_since = 0;
static uint32_t s_last_poll = 0;
static int  s_built_rot = -1;        // huong luc giao dien app hien tai duoc dung (de phat hien giao dien lech huong man hinh)
static int  s_last_land = 1;         // huong ngang gan nhat (1 hoac 3): dung khi app khong ho tro huong doc

void autorotate_note_built() { s_built_rot = display_rotation(); }

bool autorotate_portrait_ok(AppId id) { return id != APP_PHOTO && id != APP_VIDEO; }   // anh / video chi xem ngang; app khac deu co bo cuc doc
bool autorotate_is_auto() { return g_settings.rot_mode <= 1; }

// Huong thuc su ap dung cho app dang mo, tu huong "muon" (0..3)
static bool s_force_land = false;   // trang nhap mat khau (Cai dat) chi dung ngang; tu tat khi vao app khac
static int resolve(int want, AppId app) {
    if (s_force_land && !(want & 1)) return s_last_land;
    if ((app == APP_IR || app == APP_CAMSCAN || app == APP_WALL || app == APP_BMS) && (want & 1)) return want == 3 ? 2 : 0;       // app Hong ngoai chi dung doc
    bool portrait = !(want & 1);
    if (portrait && !autorotate_portrait_ok(app)) return s_last_land;
    return want;
}

static int fixed_want() {
    switch (g_settings.rot_mode) {
        case 3: return 3;
        case 4: return 0;
        case 5: return 2;
        default: return 1;
    }
}

static int wanted_now() { return autorotate_is_auto() ? s_cand : fixed_want(); }

// Doi huong. rebuild = dung lai giao dien app dang mo khi do phan giai doi (app dang chay)
static void set_rotation(int r, bool rebuild) {
    int old = display_rotation();
    if (r == old) return;
    Serial.printf("[ROT] %d -> %d (dung lai giao dien: %d)\n", old, r, (int)rebuild);
    display_set_rotation(r);
    if (r & 1) s_last_land = r;
    status_bar_relayout();                          // thanh trang thai + bang cai dat nhanh theo chieu rong moi
    if (!lv_is_initialized()) return;
    if (((r ^ old) & 1) && rebuild) {
        AppManager::instance().reenterCurrent();    // ngang <-> doc: dung lai giao dien cho vua man hinh
    }
    lv_obj_invalidate(lv_scr_act());
    lv_obj_invalidate(lv_layer_top());
    lv_obj_invalidate(lv_layer_sys());
}

void autorotate_before_app(AppId id) {
    s_force_land = false;
    int r = resolve(wanted_now(), id);
    if (r & 1) s_last_land = r;
    set_rotation(r, false);                         // app moi se dung giao dien ngay sau do, khong can dung lai
}

void autorotate_apply() {
    s_cand = autorotate_is_auto() ? display_rotation() : fixed_want();
    s_cand_since = millis();
    set_rotation(resolve(wanted_now(), AppManager::instance().getCurrentAppId()), true);
}

void autorotate_init() {
    if (autorotate_is_auto() && !s_tried) {
        s_tried = true;
        s_mpu_ok = mpu.begin();
        if (!s_mpu_ok) Serial.println("Autorotate: khong thay MPU, giu huong ngang");
    }
    s_cand = autorotate_is_auto() ? display_rotation() : fixed_want();
    if (s_cand & 1) s_last_land = s_cand;
    s_cand_since = millis();
    set_rotation(resolve(wanted_now(), AppManager::instance().getCurrentAppId()), true);
}

void autorotate_set_auto(bool on) {
    if (on) g_settings.rot_mode = 0;
    else {                                          // khoa o huong dang hien
        int r = display_rotation();
        g_settings.rot_mode = (r == 1) ? 2 : (r == 3) ? 3 : (r == 0) ? 4 : 5;
    }
    config_save_to_nvs();
    autorotate_init();
}

void autorotate_loop() {
    uint32_t now = millis();
    if (now - s_last_poll < 250) return;
    s_last_poll = now;
    AppId app = AppManager::instance().getCurrentAppId();
    if (autorotate_is_auto() && !screen_sleeping()) {
        if (!s_mpu_ok) { if (!s_tried) { s_tried = true; s_mpu_ok = mpu.begin(); } }
        else {
            MpuData d;
            if (mpu.read(&d) && d.valid) {
                float ax = d.accel_x, ay = d.accel_y;
                if (g_settings.rot_mode == 1) { ax = -ax; ay = -ay; }
                // Tu video do MPU: truc X huong len = ngang (rot 1), Y huong len = rot 2, -X = rot 3, -Y = rot 0
                int want = s_cand;
                if (ax > 0.7f && fabsf(ay) < 0.6f) want = 1;
                else if (ax < -0.7f && fabsf(ay) < 0.6f) want = 3;
                else if (ay > 0.7f && fabsf(ax) < 0.6f) want = 2;
                else if (ay < -0.7f && fabsf(ax) < 0.6f) want = 0;
                else { s_cand_since = now; }      // nam ngang / cheo: giu nguyen (tranh nhay lung tung)
                if (want != s_cand) { s_cand = want; s_cand_since = now; }
            }
        }
    }
    // Luoi an toan: do phan giai LVGL va giao dien app phai luon khop huong man hinh hien tai (du huong doi bang duong nao)
    if (lv_is_initialized()) {
        if (lv_disp_get_hor_res(NULL) != screen_w()) {
            Serial.printf("[ROT] LVGL %d != man hinh %d: cap nhat do phan giai\n", (int)lv_disp_get_hor_res(NULL), screen_w());
            lvgl_set_resolution(screen_w(), screen_h());
            lv_obj_invalidate(lv_scr_act());
        }
        if (s_built_rot >= 0 && ((s_built_rot ^ display_rotation()) & 1)) {
            Serial.printf("[ROT] giao dien dung o huong %d nhung man hinh dang %d: dung lai\n", s_built_rot, display_rotation());
            AppManager::instance().reenterCurrent();
            s_built_rot = display_rotation();
        }
    }
    int target = resolve(wanted_now(), app);
    if (target != display_rotation() && (!autorotate_is_auto() || now - s_cand_since > 700)) set_rotation(target, true);
}

void autorotate_force_land(bool on) { s_force_land = on; autorotate_apply(); }
