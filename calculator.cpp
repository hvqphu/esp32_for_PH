#include "calculator.h"
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include "display.h"
#include "vi_font.h"

// Chỉ khởi tạo biến toàn cục 1 lần duy nhất ở đây
CalculatorApp calculatorApp;

// ============================================================
// THỰC THI CÁC HÀM CỦA CLASS
// ============================================================

void CalculatorApp::onCreate() {
    // Không cần làm gì đặc biệt lúc mới tạo
}

void CalculatorApp::onDestroy() {
    // Giải phóng tài nguyên nếu cần
}

void CalculatorApp::onEnter() {
    expr_[0] = '\0';
    result_ = 0;
    create_ui();
}

void CalculatorApp::onExit() {
    if (screen_) {
        lv_obj_del(screen_);
        screen_ = nullptr;
    }
}

// ---------------- Bo tinh bieu thuc (uu tien * / truoc + -, ho tro dau am) ----------------
static const char* g_p;
static bool g_err;
static double parse_expr();
static double parse_number() {
    bool neg = false;
    while (*g_p == '-' || *g_p == '+') { if (*g_p == '-') neg = !neg; g_p++; }
    char* end = nullptr;
    double v = strtod(g_p, &end);
    if (end == g_p) { g_err = true; return 0; }
    g_p = end;
    return neg ? -v : v;
}
static double parse_term() {
    double v = parse_number();
    while (!g_err && (*g_p == '*' || *g_p == '/')) {
        char op = *g_p++;
        double r = parse_number();
        if (op == '*') v *= r;
        else { if (r == 0) { g_err = true; return 0; } v /= r; }
    }
    return v;
}
static double parse_expr() {
    double v = parse_term();
    while (!g_err && (*g_p == '+' || *g_p == '-')) {
        char op = *g_p++;
        double r = parse_term();
        v = (op == '+') ? v + r : v - r;
    }
    return v;
}
static bool eval_expr(const char* e, double* out) {
    g_p = e; g_err = false;
    if (!*e) { *out = 0; return true; }
    double v = parse_expr();
    if (g_err || *g_p != '\0') return false;
    *out = v;
    return true;
}

void CalculatorApp::create_ui() {
    screen_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_text_color(screen_, lv_color_hex(0xE6EDF3), 0); // chu sang, ke thua cho moi nhan
    lv_scr_load(screen_);

    // Back button
    lv_obj_t* btn_back = lv_btn_create(screen_);
    const bool PP = screen_h() > screen_w();         // man doc: nen nhet vua 320 px, khong cuon
    lv_obj_set_size(btn_back, 60, PP ? 28 : 32);
    lv_obj_align(btn_back, LV_ALIGN_TOP_LEFT, 8, PP ? 28 : 32);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* lbl = lv_label_create(btn_back);
    lv_label_set_text(lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_center(lbl);
    lv_obj_add_event_cb(btn_back, [](lv_event_t* e) {
        closeApp();
    }, LV_EVENT_CLICKED, NULL);

    const bool P = screen_h() > screen_w();          // man hinh doc 240x320
    // Display (ben phai nut Back; man doc: o rong ngay duoi nut Back, tu xuong dong)
    display_label_ = lv_label_create(screen_);
    if (P) {
        lv_obj_set_width(display_label_, 224);
        lv_label_set_long_mode(display_label_, LV_LABEL_LONG_CLIP);
        lv_obj_align(display_label_, LV_ALIGN_TOP_RIGHT, -8, 60);
        lv_obj_set_style_text_font(display_label_, &vi_font_24, 0);
    } else {
        lv_obj_set_width(display_label_, 240);
        lv_label_set_long_mode(display_label_, LV_LABEL_LONG_CLIP);
        lv_obj_align(display_label_, LV_ALIGN_TOP_RIGHT, -8, 38);
        lv_obj_set_style_text_font(display_label_, &vi_font_20, 0);
    }
    lv_obj_set_style_text_align(display_label_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_color(display_label_, lv_color_white(), 0);
    lv_label_set_text(display_label_, "0");

    // Ngang: 5 cot x 4 hang, nut "=" rong 2 cot (320x240). Doc: hang C < +/- o tren, roi luoi 4 cot x 4 hang (240x320)
    static const char* btns_l[] = {
        "7", "8", "9", "/", "C",
        "4", "5", "6", "*", "<",
        "1", "2", "3", "-", "+/-",
        "0", ".", "+", "="
    };
    static const char* btns_p[] = {
        "+/-", "<", "C",                       // C o goc tren phai
        "1", "2", "3", "+",
        "4", "5", "6", "-",
        "7", "8", "9", "*",
        "0", ".", "=", "/"                     // cot phai: + - * /
    };
    const char** btns = P ? btns_p : btns_l;
    const int cols = P ? 4 : 5, btn_w = 54, btn_h = P ? 40 : 36, gap_x = P ? 5 : 6, gap_y = P ? 5 : 4;
    const int start_x = (screen_w() - (cols * btn_w + (cols - 1) * gap_x)) / 2;
    const int start_y = P ? 134 : 78;               // doc: 134 + 4*40 + 3*5 = 309 <= 320

    for (int i = 0; i < 19; i++) {
        int col, row, bw = btn_w, x, y;
        if (P && i < 3) {                       // hang chuc nang tren cung: 3 nut chia deu chieu rong
            bw = (cols * btn_w + (cols - 1) * gap_x - 2 * gap_x) / 3;
            x = start_x + i * (bw + gap_x); y = 94;
        } else if (P) {
            col = (i - 3) % cols; row = (i - 3) / cols;
            x = start_x + col * (btn_w + gap_x); y = start_y + row * (btn_h + gap_y);
        } else {
            col = i % cols; row = i / cols;
            if (i == 18) bw = btn_w * 2 + gap_x;
            x = start_x + col * (btn_w + gap_x); y = start_y + row * (btn_h + gap_y);
        }
        bool is_eq = (btns[i][0] == '=' && btns[i][1] == '\0');

        lv_obj_t* btn = lv_btn_create(screen_);
        lv_obj_set_size(btn, bw, (P && i < 3) ? 34 : btn_h);
        lv_obj_set_pos(btn, x, y);
        lv_obj_set_style_pad_all(btn, 0, 0);

        if (is_eq) {
            lv_obj_set_style_bg_color(btn, lv_color_hex(0x238636), 0);
        } else if (strchr("/*-+", btns[i][0]) && btns[i][1] == '\0') {
            lv_obj_set_style_bg_color(btn, lv_color_hex(0x30363D), 0);
        } else if (btns[i][0] == 'C') {
            lv_obj_set_style_bg_color(btn, lv_color_hex(0xDA3633), 0);
        }

        lv_obj_t* label = lv_label_create(btn);
        lv_label_set_text(label, btns[i]);
        if (P) lv_obj_set_style_text_font(label, &vi_font_20, 0);
        lv_obj_center(label);

        lv_obj_set_user_data(btn, (void*)btns[i]);
        lv_obj_add_event_cb(btn, on_btn, LV_EVENT_CLICKED, this);
    }
}

void CalculatorApp::on_btn(lv_event_t* e) {
    CalculatorApp* self = (CalculatorApp*)lv_event_get_user_data(e);
    const char* txt = (const char*)lv_obj_get_user_data(lv_event_get_target(e));
    self->handle_input(txt);
}

void CalculatorApp::handle_input(const char* txt) {
    if (!display_label_) return;
    static bool show_result = false;   // true ngay sau khi bam "=" -> so tiep theo se bat dau phep tinh moi

    if (strcmp(txt, "C") == 0) {
        expr_[0] = '\0';
        result_ = 0;
        show_result = false;
        lv_label_set_text(display_label_, "0");
        return;
    }

    if (strcmp(txt, "<") == 0) {
        size_t n = strlen(expr_);
        if (n > 0) expr_[n - 1] = '\0';
        show_result = false;
        lv_label_set_text(display_label_, expr_[0] ? expr_ : "0");
        return;
    }

    if (strcmp(txt, "=") == 0) {
        double v;
        if (eval_expr(expr_, &v)) {
            result_ = v;
            char buf[32];
            snprintf(buf, sizeof(buf), "%.10g", v);
            strncpy(expr_, buf, sizeof(expr_) - 1);
            expr_[sizeof(expr_) - 1] = '\0';
            lv_label_set_text(display_label_, expr_);
            show_result = true;
        } else {
            expr_[0] = '\0';
            lv_label_set_text(display_label_, "Lỗi");
            show_result = false;
        }
        return;
    }

    if (strcmp(txt, "+/-") == 0) {
        // Doi dau so cuoi cung trong bieu thuc
        size_t n = strlen(expr_);
        size_t st = n;
        while (st > 0 && (isdigit((unsigned char)expr_[st - 1]) || expr_[st - 1] == '.')) st--;
        if (st > 0 && expr_[st - 1] == '-' && (st == 1 || strchr("+-*/", expr_[st - 2]))) {
            memmove(expr_ + st - 1, expr_ + st, n - st + 1);          // bo dau '-'
        } else if (n + 1 < sizeof(expr_)) {
            memmove(expr_ + st + 1, expr_ + st, n - st + 1);          // chen dau '-'
            expr_[st] = '-';
        }
        lv_label_set_text(display_label_, expr_);
        return;
    }

    bool is_op = (strlen(txt) == 1 && strchr("+-*/", txt[0]));
    if (show_result && !is_op) expr_[0] = '\0';   // go so moi sau "=" -> phep tinh moi
    show_result = false;

    if (strlen(expr_) < 24) {
        strcat(expr_, txt);
        lv_label_set_text(display_label_, expr_);
    }
}
