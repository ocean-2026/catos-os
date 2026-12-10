/*
 * calc.c -- 内置计算器（CatOS GUI 线，T-2026-12-10-22）。
 *
 * 复用现有 menu_app 桌面菜单（第 8 项）、现有块子树与现有 key hook 路径，
 * 不另建菜单 / 窗口 / 输入栈。四则运算 + 链式连续运算 + 连按等号；
 * 除零给明确提示且不崩；超长输入在显示区内截断，不撑破组件。
 *
 * 运算口径：定点整数（SCALE=1000，三位小数），纯 C 整数实现，不依赖软浮点
 * 运行时；左结合链式求值，重复 '=' 复用上一次运算符与右操作数。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "lang.h"
#include "gfx24.h"
#include "keyboard.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"

#define CALC_SCALE      1000
#define CALC_ENTRY_MAX 12
#define CALC_BTN_W      56
#define CALC_BTN_H      40
#define CALC_GAP        8
#define CALC_PAD        8
#define CALC_COLS       4

enum { OP_NONE = 0, OP_ADD = 1, OP_SUB = 2, OP_MUL = 3, OP_DIV = 4 };

/* 按键指令（存进块 usr，点击回调统一取出）。 */
enum {
    K_CMD_NONE = 0,
    K_CMD_DIGIT0 = 1,            /* 1..9 紧随其后：cmd = K_CMD_DIGIT0 + d */
    K_CMD_DOT = 11,
    K_CMD_ADD, K_CMD_SUB, K_CMD_MUL, K_CMD_DIV,
    K_CMD_EQ, K_CMD_CLEAR, K_CMD_BACK
};

static int        calc_active;
static block_id   calc_root, calc_disp_blk;

static int32_t    acc;                 /* 左操作数 / 累计结果（scaled） */
static char       entry[24];           /* 当前键入串 */
static int        pend_op;
static int32_t    last_op_operand;
static int        last_op;
static int        just_eq;
static int        entering;
static int        error;
static char       errmsg[20];

/* ---- Freestanding 小字符串助手 ------------------------------------------ */

static int xlen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
static void xcopy(char *d, int cap, const char *s) {
    int n = xlen(s); if (n > cap - 1) n = cap - 1;
    for (int i = 0; i < n; i++) { d[i] = s[i]; }
    d[n] = 0;
}
static void xcat(char *d, int cap, const char *s) {
    int o = xlen(d); int n = xlen(s);
    for (int i = 0; i < n && o < cap - 1; i++) { d[o++] = s[i]; }
    d[o] = 0;
}
static int entry_has_dot(void) {
    const char *p = entry;
    while (*p) { if (*p == '.') return 1; p++; }
    return 0;
}

/* ---- 定点运算 ------------------------------------------------------------- */

static int32_t entry_to_scaled(const char *e) {
    int32_t v = 0; int frac = 0; int fd = 0; int neg = 0; const char *p = e;
    if (*p == '-') { neg = 1; p++; }
    while (*p) {
        if (*p == '.') { frac = 1; p++; continue; }
        if (*p >= '0' && *p <= '9') {
            int d = *p - '0';
            if (!frac) { v = v * 10 + d; }
            else if (fd < 3) { v = v * 10 + d; fd++; }
        }
        p++;
    }
    while (fd < 3) { v *= 10; fd++; }
    if (v > 32000) v = 32000;
    if (v < -32000) v = -32000;
    return neg ? -v : v;
}

static void scaled_to_str(int32_t v, char *out, int cap) {
    int neg = v < 0; int32_t a = neg ? -v : v;
    int32_t whole = a / CALC_SCALE; int frac = (int)(a % CALC_SCALE);
    char wbuf[16]; int n = 0;
    if (whole == 0) wbuf[n++] = '0';
    else while (whole) { wbuf[n++] = (char)('0' + whole % 10); whole /= 10; }
    int o = 0;
    if (neg && o < cap - 1) out[o++] = '-';
    while (n && o < cap - 1) out[o++] = wbuf[--n];
    if (frac) {
        int f3 = frac;
        char fb[3] = { (char)('0' + (f3 / 100) % 10),
                       (char)('0' + (f3 / 10) % 10),
                       (char)('0' + f3 % 10) };
        int t = 2; while (t > 0 && fb[t] == '0') t--;
        if (o < cap - 1) out[o++] = '.';
        for (int i = 0; i <= t && o < cap - 1; i++) out[o++] = fb[i];
    }
    out[o] = 0;
}

static void calc_tag(const char *tag, int32_t v) {
    char b[24];
    ser_write(tag);
    scaled_to_str(v, b, sizeof(b));
    ser_write(b);
    ser_write("\n");
}

static int calc_apply(int32_t a, int op, int32_t b, int32_t *r) {
    switch (op) {
    case OP_ADD: *r = a + b; return 0;
    case OP_SUB: *r = a - b; return 0;
    case OP_MUL: *r = (a * b) / CALC_SCALE; return 0;
    case OP_DIV: if (b == 0) return -1; *r = (a * CALC_SCALE) / b; return 0;
    default: *r = a; return 0;
    }
}

/* ---- 状态动作 ------------------------------------------------------------- */

static void calc_reset(void) {
    acc = 0; entry[0] = '0'; entry[1] = 0;
    pend_op = OP_NONE; last_op = OP_NONE; last_op_operand = 0;
    just_eq = 0; entering = 0; error = 0; errmsg[0] = 0;
}

static void calc_err(void) {
    error = 1; xcopy(errmsg, sizeof(errmsg), "Error: div 0");
    ser_write("CALC:err=div0\n");
}

static void calc_digit(int d) {
    if (error) { calc_reset(); }
    if (just_eq) { acc = 0; pend_op = OP_NONE; just_eq = 0; entry[0] = '0'; entry[1] = 0; }
    entering = 1;
    if (entry[0] == '0' && entry[1] == 0) { entry[0] = (char)('0' + d); entry[1] = 0; }
    else if (xlen(entry) < CALC_ENTRY_MAX) { char one[2] = { (char)('0' + d), 0 }; xcat(entry, sizeof(entry), one); }
}

static void calc_dot_key(void) {
    if (error) { calc_reset(); }
    if (just_eq) { acc = 0; pend_op = OP_NONE; just_eq = 0; entry[0] = '0'; entry[1] = 0; }
    entering = 1;
    if (!entry_has_dot()) xcat(entry, sizeof(entry), ".");
}

static void calc_back(void) {
    if (error) { error = 0; return; }
    if (!entering) return;
    int l = xlen(entry);
    if (l <= 1) { entry[0] = '0'; entry[1] = 0; }
    else entry[l - 1] = 0;
}

static void calc_op(int op) {
    if (error) return;
    int32_t b = entry_to_scaled(entry);
    int32_t r;
    if (pend_op != OP_NONE && !just_eq) {
        if (calc_apply(acc, pend_op, b, &r)) { calc_err(); return; }
        acc = r;
    } else {
        acc = b;
    }
    pend_op = op; entering = 0; just_eq = 0; entry[0] = '0'; entry[1] = 0;
}

static void calc_eq(void) {
    if (error) return;
    int32_t b = entry_to_scaled(entry);
    int32_t r;
    if (pend_op != OP_NONE) {
        if (calc_apply(acc, pend_op, b, &r)) { calc_err(); return; }
        last_op = pend_op; last_op_operand = b; acc = r; pend_op = OP_NONE;
    } else if (last_op != OP_NONE) {
        if (calc_apply(acc, last_op, last_op_operand, &r)) { calc_err(); return; }
        acc = r;
    }
    entering = 0; just_eq = 1;
    calc_tag("CALC:result=", acc);
}

static void calc_invoke(int cmd) {
    switch (cmd) {
    case K_CMD_DIGIT0 + 0: case K_CMD_DIGIT0 + 1: case K_CMD_DIGIT0 + 2:
    case K_CMD_DIGIT0 + 3: case K_CMD_DIGIT0 + 4: case K_CMD_DIGIT0 + 5:
    case K_CMD_DIGIT0 + 6: case K_CMD_DIGIT0 + 7: case K_CMD_DIGIT0 + 8:
    case K_CMD_DIGIT0 + 9:
        calc_digit(cmd - K_CMD_DIGIT0); break;
    case K_CMD_DOT:  calc_dot_key(); break;
    case K_CMD_ADD:   calc_op(OP_ADD); break;
    case K_CMD_SUB:   calc_op(OP_SUB); break;
    case K_CMD_MUL:   calc_op(OP_MUL); break;
    case K_CMD_DIV:   calc_op(OP_DIV); break;
    case K_CMD_EQ:    calc_eq(); break;
    case K_CMD_CLEAR: calc_reset(); break;
    case K_CMD_BACK:  calc_back(); break;
    default: break;
    }
    if (calc_disp_blk) {
        block *b = btable_get(calc_disp_blk);
        if (b) gui_mark_dirty(b->id);
    }
}

/* ---- 自绘：显示区 ---------------------------------------------------------- */

static void calc_disp_text(char *out, int cap) {
    if (error) { xcopy(out, cap, errmsg); return; }
    if (entering) { xcopy(out, cap, entry); return; }
    scaled_to_str(acc, out, cap);
}

static void calc_disp_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    gui_fill_rect(b->x, b->y, b->w, b->h, tok->status_bg);
    int y = b->y + (b->h - 16) / 2;
    char raw[24]; char fit[24];
    calc_disp_text(raw, sizeof(raw));
    int maxw = b->w - 24; if (maxw < 40) maxw = 40;
    gui_text_trim(raw, maxw, 1, fit, sizeof(fit));
    int w = gui_text_width_utf8(fit);
    int x = b->x + b->w - 12 - w;
    if (x < b->x + 8) x = b->x + 8;
    gui_draw_text_utf8(x, y, fit, error ? tok->muted : tok->fg, 1);
}

/* ---- 交互 ------------------------------------------------------------------- */

static void calc_btn_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    calc_invoke((int)(uintptr_t)b->usr);
}

static void calc_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    gui_calc_close_all();
}

static int calc_key(int code, void *ud) {
    (void)ud;
    if (!calc_active) return 0;
    if (code == 27) { gui_calc_close_all(); return 1; }      /* Esc */
    if (code == 10) { calc_invoke(K_CMD_EQ); return 1; }     /* Enter = 求值 */
    if (code == 8 || code == KB_DEL) { calc_invoke(K_CMD_BACK); return 1; }
    if (code >= '0' && code <= '9') { calc_invoke(K_CMD_DIGIT0 + (code - '0')); return 1; }
    switch (code) {
    case '.': case ',': calc_invoke(K_CMD_DOT); return 1;
    case '+': calc_invoke(K_CMD_ADD); return 1;
    case '-': calc_invoke(K_CMD_SUB); return 1;
    case '*': calc_invoke(K_CMD_MUL); return 1;
    case '/': calc_invoke(K_CMD_DIV); return 1;
    case '=': calc_invoke(K_CMD_EQ); return 1;
    case 'c': case 'C': calc_invoke(K_CMD_CLEAR); return 1;
    }
    return 0;
}

/* ---- 面板规格 --------------------------------------------------------------- */

static blk_spec calc_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer; s.z = 0;
    s.visible = 1; s.focusable = 0; s.inert = 0;
    s.role_fg = ROLE_FG; s.role_bg = ROLE_PANEL; s.role_accent = ROLE_ACCENT;
    s.fg = INHERIT_COLOR; s.bg = INHERIT_COLOR; s.accent = INHERIT_COLOR;
    s.scale = 1; s.border_w = border;
    return s;
}

/* ---- 打开 / 关闭 ------------------------------------------------------------ */

void gui_calc_close_all(void) {
    if (calc_root) { b_remove(calc_root); calc_root = 0; }
    calc_active = 0; calc_disp_blk = 0;
    gui_set_key_hook(0, 0);
    acc = 0; entry[0] = '0'; entry[1] = 0;
    pend_op = OP_NONE; last_op = OP_NONE; last_op_operand = 0;
    just_eq = 0; entering = 0; error = 0; errmsg[0] = 0;
}

void gui_calc_open(void) {
    gui_calc_close_all();

    block_id root_id = gui_root_block()->id;
    int32_t root_w = CALC_PAD * 2 + CALC_COLS * CALC_BTN_W + (CALC_COLS - 1) * CALC_GAP;
    blk_spec root = calc_panel(LAYER_WORK, root_w, 0, 1);
    root.pad_l = CALC_PAD; root.pad_r = CALC_PAD;
    root.pad_t = CALC_PAD; root.pad_b = CALC_PAD; root.gap = CALC_GAP;
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;
    calc_root = b_column(root_id, &root);
    block *pr = btable_get(calc_root);
    gui_set_pos(pr, 120, 80);
    pr->st.corner_radius = 16;
    ui_z_front(pr);

    blk_spec title = calc_panel(LAYER_WORK, 0, 20, 0);
    title.align_cross = XALN_STRETCH;
    gui_tbar_t tbar;
    gui_tbar_build(calc_root, &title, trs("Calculator", "计算器"),
                   calc_close_click, 0, 1, &tbar);

    blk_spec disp = calc_panel(LAYER_WORK, 0, 56, 0);
    disp.align_cross = XALN_STRETCH;
    disp.render = calc_disp_render;
    disp.role_bg = ROLE_BAR;
    calc_disp_blk = b_rect(calc_root, &disp);

    /* 5 行 × 4 列按钮网格；usr 存按键指令，运算符按钮用强调色文字。 */
    static const struct { const char *lab; int cmd; int op; } keys[5][4] = {
        { { "C", K_CMD_CLEAR, 0 }, { "/", K_CMD_DIV, 1 }, { "*", K_CMD_MUL, 1 }, { "-", K_CMD_SUB, 1 } },
        { { "7", K_CMD_DIGIT0 + 7, 0 }, { "8", K_CMD_DIGIT0 + 8, 0 }, { "9", K_CMD_DIGIT0 + 9, 0 }, { "+", K_CMD_ADD, 1 } },
        { { "4", K_CMD_DIGIT0 + 4, 0 }, { "5", K_CMD_DIGIT0 + 5, 0 }, { "6", K_CMD_DIGIT0 + 6, 0 }, { "-", K_CMD_SUB, 1 } },
        { { "1", K_CMD_DIGIT0 + 1, 0 }, { "2", K_CMD_DIGIT0 + 2, 0 }, { "3", K_CMD_DIGIT0 + 3, 0 }, { "=", K_CMD_EQ, 0 } },
        { { "0", K_CMD_DIGIT0 + 0, 0 }, { ".", K_CMD_DOT, 0 }, { "Bk", K_CMD_BACK, 0 }, { "C", K_CMD_CLEAR, 0 } },
    };
    for (int r = 0; r < 5; r++) {
        blk_spec row = calc_panel(LAYER_WORK, 0, CALC_BTN_H, 0);
        row.gap = CALC_GAP; row.align_cross = XALN_STRETCH;
        block_id row_id = b_row(calc_root, &row);
        for (int c = 0; c < CALC_COLS; c++) {
            blk_spec btn = calc_panel(LAYER_WORK, CALC_BTN_W, CALC_BTN_H, 1);
            btn.on_click = calc_btn_click;
            btn.usr = (void *)(uintptr_t)keys[r][c].cmd;
            if (keys[r][c].op) btn.role_fg = ROLE_ACCENT;
            b_button(row_id, &btn, keys[r][c].lab);
        }
    }

    layout_run();
    calc_active = 1;
    gui_set_key_hook(calc_key, 0);
    gui_mark_dirty_union(pr, pr->x, pr->y, pr->w, pr->h);
}

int gui_calc_active(void) { return calc_active; }
