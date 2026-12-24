/*
 * bootui.c -- v2.88 开机动画 + 登录界面（块树 + anim 内容动画）。
 *
 * 触发范围（见 docs/developer/93-设计规格/gui/开机动画与登录界面-v2.88.md）：
 *   - 仅无参 `gui` / `desktop`（chrome.c gui_shell_cmd 无参分支）走
 *     「开机动画 → 登录界面 → 桌面」；任何 `gui <probe>` 带参探针在上方分派，不经过这里。
 *   - 探针：`gui boot-anim run|<N>|reduced`、`gui login run|hold|hold-err|hold-typed`。
 *
 * 开机动画：84 帧（帧内 anim_tick=16ms，墙钟每帧 >= 1 tick），背景 48 条静态色带，
 * 舞台 7 个动画叶子（底片/字标/副标/旋转指示/进度条/百分比/描述行）走 anim 机
 * ENTER_A / ENTER_Y + stagger；进度为帧号函数 p(f)。reduced-motion（设置页「动画」
 * 开关 = off）直接落终态只提交 1 帧。
 *
 * 登录界面：常驻 key hook（可打印字符/退格/Enter/Tab/方向键；Esc 返回 0 交默认退出），
 * 空口令账户（root 默认）Enter 直通；有口令走 user_check_pw；失败 = 错误行 + 清空
 * 口令 + 卡片横向 shake（10 帧位移表）；成功 = gui_session_login() 切会话身份。
 */
#include "gui/gui.h"
#include "gui/tokens.h"
#include "gui_int.h"
#include "display.h"
#include "gfx24.h"
#include "render.h"
#include "render_be.h"
#include "rtc.h"
#include "task.h"
#include "keyboard.h"
#include "lang.h"
#include "user.h"
#include "initstate.h"
#include "cdeconf.h"
#include "cfg.h"
#include "serial_log.h"
#include "catos_version.h"
#include "kstring.h"
#include <stdint.h>
#include <stddef.h>

/* shell.c / settings.c 跨模块接口（v2.88 新增，声明在 gui_int.h） */
extern int gui_anim_pref_on(void);
extern int gui_session_uid(void);
extern int gui_session_login(const char *name);

/* ---- 品牌调色（开机/登录为固定深色品牌画面，强调色跟随活动 token） ---- */
/* v2.89 视觉精修：底色向桌面中性灰（TOK_DARK bg 0x1E1E26）靠拢，与桌面背景一致；
 * 不再使用深蓝黑渐变。 */
#define BU_BG_TOP   0x1E1E26u
#define BU_BG_BOT   0x1E1E26u
#define BU_BG_TRACK 0x27324Au
#define BU_CARD     0x1B2333u
#define BU_FIELD    0x111826u
#define BU_TEXT     0xF2F5FAu
#define BU_MUTED    0x8C97ADu
#define BU_DIM      0x7E8AA0u
#define BU_RED      0xFF6B6Bu
#define BU_WHITE    0xFFFFFFu

#define BU_BOOT_FRAMES 84
#define BU_MAX_ACCT    8
#define BU_SHAKE_N     10
static const int8_t bu_shake_tab[BU_SHAKE_N] = { -12, 10, -8, 6, -4, 3, -2, 1, 0, 0 };

/* ======================== 小工具 ======================== */

static int bu_streq(const char *a, const char *b) {
    if (!a || !b) return 0;
    int i = 0;
    for (; a[i] && b[i]; i++) if (a[i] != b[i]) return 0;
    return a[i] == b[i];
}

static void bu_copy(char *d, int cap, const char *s) {
    int i = 0;
    if (!d || cap <= 0) return;
    if (s) for (; s[i] && i < cap - 1; i++) d[i] = s[i];
    d[i] = 0;
}

static void bu_dec(uint32_t v) {
    char b[12]; int o = 0;
    if (v == 0) { ser_putc('0'); return; }
    while (v && o < 11) { b[o++] = (char)('0' + v % 10); v /= 10; }
    while (o > 0) ser_putc(b[--o]);
}

/* v2.92.7: 登录流程退出原因（串口 + 桌面入口屏幕提示）。 */
static char s_flow_reason[40];
static void flow_reason_set(const char *why) {
    int n = 0;
    if (!why) return;
    while (*why && n < (int)sizeof(s_flow_reason) - 1) s_flow_reason[n++] = *why++;
    s_flow_reason[n] = 0;
}
const char *gui_boot_flow_reason(void) {
    return s_flow_reason[0] ? s_flow_reason : "login flow exit";
}

static int bu_append_int(char *d, int o, int v, int pad) {
    char t[12]; int n = 0;
    if (v < 0) { d[o++] = '-'; v = -v; }
    if (v == 0) t[n++] = '0';
    while (v > 0 && n < 11) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n < pad) t[n++] = '0';
    while (n > 0) d[o++] = t[--n];
    return o;
}

static uint32_t bu_lerp_rgb(uint32_t a, uint32_t b, int t1000) {
    if (t1000 < 0) t1000 = 0;
    if (t1000 > 1000) t1000 = 1000;
    uint32_t r = ((a >> 16) & 255u) * (uint32_t)(1000 - t1000) / 1000u + ((b >> 16) & 255u) * (uint32_t)t1000 / 1000u;
    uint32_t g = ((a >> 8) & 255u) * (uint32_t)(1000 - t1000) / 1000u + ((b >> 8) & 255u) * (uint32_t)t1000 / 1000u;
    uint32_t bl = (a & 255u) * (uint32_t)(1000 - t1000) / 1000u + (b & 255u) * (uint32_t)t1000 / 1000u;
    return (r << 16) | (g << 8) | bl;
}

static uint32_t bu_accent(void) { return gui_active_style()->accent; }

static blk_spec bu_spec(uint16_t layer, int w, int h) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer;
    s.visible = 1;
    s.scale = 1;
    s.role_fg = ROLE_NONE; s.role_bg = ROLE_NONE; s.role_accent = ROLE_NONE;
    s.fg = 0; s.bg = 0; s.accent = 0;
    return s;
}

/* 固定深色品牌底 + 用户强调色（与桌面设置同一来源） */
static void bu_palette_init(void) {
    unsigned argb;
    gui_theme_set(TOK_DARK);
    if (cdeconf_accent_rgb(&argb) == 0) gui_token_set_accent((uint32_t)argb);
}

/* 全屏 48 条静态色带背景容器（无逐帧开销） */
static block_id bu_bg(block_id parent, int W, int H) {
    blk_spec s = bu_spec(LAYER_BG, W, H);
    s.anchor = ANC_L | ANC_T;
    s.px_x = 0; s.px_y = 0;
    block_id root = b_free(parent, &s);
    const int NB = 48;
    for (int i = 0; i < NB; i++) {
        int y0 = H * i / NB, y1 = H * (i + 1) / NB;
        int h = y1 - y0; if (h < 1) h = 1;
        blk_spec b = bu_spec(LAYER_BG, W, h);
        b.anchor = ANC_L | ANC_T;
        b.px_x = 0; b.px_y = (int16_t)y0;
        b.bg = bu_lerp_rgb(BU_BG_TOP, BU_BG_BOT, NB > 1 ? i * 1000 / (NB - 1) : 0);
        b_rect(root, &b);
    }
    return root;
}

/* ======================== 开机动画 ======================== */
/* v2.90 电影感开机动画：猫眼微光 → 像素猫头逐行点亮 + 扫描光束 → 柔光呼吸
 * → CatOS 逐字落位（O 青色）→ 副标 → 底部状态行 / 渐变进度条 / 四枚猫爪 →
 * 整屏淡出。整段 84 帧 × 50ms = 4.2s；reduced 直接落终态。所有元素由四个
 * 小矩形自绘块完成（各自脏矩形，避免整屏重绘）。 */
#define BU_CYAN     0x00E5FFu
#define BU_CYAN_LT  0xB8F7FFu
#define BU_F_BOOT   50       /* 每帧 50ms（PIT 100Hz → 5 ticks） */

static block_id s_boot_root, s_boot_stage;
static block_id s_blk_eye, s_blk_logo, s_blk_brand, s_blk_foot;
static int s_boot_frame, s_boot_pct_val, s_boot_logo_a, s_boot_reduced, s_boot_dim;

static const uint16_t bu_logo_rows[15] = {
    (uint16_t)((1u<<6)|(1u<<9)),
    (uint16_t)((3u<<5)|(3u<<9)),
    (uint16_t)(0xFFu<<4),
    (uint16_t)((1u<<3)|(0x3Fu<<5)|(1u<<12)),
    (uint16_t)((7u<<2)|(0xFu<<6)|(7u<<11)),
    (uint16_t)((0x1Fu<<1)|(0x1Fu<<10)),
    (uint16_t)(0x3Fu|(0x1FFu<<7)),
    (uint16_t)(0x3Fu|(0x1FFu<<7)),
    (uint16_t)((0x1Fu<<1)|(0x1Fu<<10)),
    (uint16_t)((7u<<2)|(0xFu<<6)|(7u<<11)),
    (uint16_t)((1u<<3)|(0x3Fu<<5)|(1u<<12)),
    (uint16_t)(0xFFu<<4),
    (uint16_t)(0x3Fu<<5),
    (uint16_t)(0xFu<<6),
    (uint16_t)(3u<<7)
};

static int bu_clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static int bu_ramp(int t, int t0, int dur) {
    if (t <= t0) return 0;
    if (t >= t0 + dur) return 1000;
    return (t - t0) * 1000 / dur;
}
static int bu_ease(int x) { return 1000 - (1000 - x) * (1000 - x) / 1000; }
static uint32_t bu_mix_bg(uint32_t c, int a1000) {
    a1000 = a1000 * s_boot_dim / 1000;
    return bu_lerp_rgb(BU_BG_TOP, c, bu_clamp(a1000, 0, 1000));
}
static void bu_blend_px(int x, int y, uint32_t rgb, int cov256) {
    if (cov256 <= 0) return;
    if (cov256 >= 256) { gfx24_putpx(x, y, rgb); return; }
    uint32_t u = gfx24_getpx(x, y);
    int ia = 256 - cov256;
    int r = ((int)((u >> 16) & 255u) * ia + (int)((rgb >> 16) & 255u) * cov256) >> 8;
    int g = ((int)((u >> 8) & 255u) * ia + (int)((rgb >> 8) & 255u) * cov256) >> 8;
    int b = ((int)(u & 255u) * ia + (int)(rgb & 255u) * cov256) >> 8;
    gfx24_putpx(x, y, ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b);
}
static void bu_text_a(int x, int y, const char *txt, uint32_t fg, int a1000, uint8_t scale) {
    gui_draw_text_utf8(x, y, txt, bu_mix_bg(fg, a1000), scale);
}
static int bu_sw(const char *s, int scale) {
    return gui_text_width_utf8(s) * (scale ? scale : 1);
}
/* 8x16 点阵字放大绘制（标题 CatOS 用，scale=2 → 16x32）。 */
static void bu_big_char(char ch, int x, int y, int sc, uint32_t color) {
    const unsigned char *g = render_font_glyph((unsigned char)ch);
    if (!g) return;
    for (int row = 0; row < 16; row++) {
        unsigned char bits = g[row];
        for (int col = 0; col < 8; col++) {
            if (!(bits & (0x80u >> col))) continue;
            gui_fill_rect(x + col * sc, y + row * sc, sc, sc, color);
        }
    }
}

/* ---- 0. 猫眼微光 ---- */
static void bu_eye_render(block_id id) {
    (void)id;
    int t = s_boot_frame * BU_F_BOOT;
    if (t < 80 || t >= 780) return;
    int cx = disp_w() / 2, cy = disp_h() / 2;
    int w, h = 1;
    if (t < 420) {
        int p = bu_ease(bu_ramp(t, 80, 340));
        w = 140 * p / 1000;
        if (p > 250) h = 3;
    } else if (t < 520) {
        int p = bu_ramp(t, 420, 100);
        w = 140 - 50 * p / 1000;
        h = 3 - 2 * p / 1000;
    } else {
        int p = bu_ramp(t, 520, 260);
        w = 90 - 66 * p / 1000;
        h = 1;
    }
    int a = t < 640 ? 1000 : (780 - t) * 1000 / 140;
    if (a > 1000) a = 1000;
    if (w < 1) w = 1;
    int x = cx - w / 2;
    for (int dy = -5; dy <= 5; dy++) {
        int ad = dy < 0 ? -dy : dy;
        int k = ad == 0 ? 1000 : (ad == 1 ? 420 : (ad == 2 ? 200 : (ad == 3 ? 100 : (ad == 4 ? 50 : 24))));
        uint32_t c = ad == 0 ? BU_WHITE : BU_CYAN;
        int ah = ad == 0 ? h : 1;
        for (int r = 0; r < ah; r++)
            gui_fill_rect(x, cy + dy - (ah > 1 ? (ah - 1) / 2 : 0) + r, w, 1, bu_mix_bg(c, a * k / 1000));
    }
}

/* ---- 1. 柔光背光 + 像素猫头 + 扫描光束 ---- */
static int bu_logo_geom(int *cell, int *topY, int *lw, int *lh) {
    int H = disp_h(), cy = H / 2;
    int c = H >= 900 ? 8 : 5;
    int w = 16 * c, h = 15 * c;
    *cell = c; *lw = w; *lh = h;
    *topY = cy - h / 2 - 110;
    return cy;
}
/* v2.91 需求2（卡顿优化）：柔光背光原来每帧 8 层大盘 gui_fill_round_rect（逐像素
 * SDF + 混合），是开机动画最大热点。改为构建期预计算一次"覆盖率图"（uint8，
 * 每像素=各环 permil 叠加），逐帧只按当前呼吸半径缩放采样 + 直接 putpx，
 * 几何/颜色口径与原 8 环一致，84 帧×50ms 契约不变。 */
#define BU_GLOW_RMAX 176
static uint8_t s_glow_cov[BU_GLOW_RMAX * 2 * BU_GLOW_RMAX * 2];
static int s_glow_rmax;

static void bu_glow_build(int cell) {
    static const int ring[8] = { 1000, 880, 760, 640, 520, 400, 280, 160 };
    static const int ra[8]   = { 10, 12, 14, 16, 18, 20, 22, 24 };
    int Rmax = (cell * 19 * 1100 + 999) / 1000;
    if (Rmax > BU_GLOW_RMAX - 2) Rmax = BU_GLOW_RMAX - 2;
    s_glow_rmax = Rmax;
    int stride = 2 * BU_GLOW_RMAX;
    int rr[8];
    for (int k = 0; k < 8; k++) {
        int r = Rmax * ring[k] / 1000;
        rr[k] = (r >= 2) ? r * r : -1;
    }
    for (int y = -Rmax; y <= Rmax; y++) {
        uint8_t *rowp = &s_glow_cov[(uint32_t)(y + BU_GLOW_RMAX) * stride + BU_GLOW_RMAX];
        for (int x = -Rmax; x <= Rmax; x++) {
            int d2 = x * x + y * y, cov = 0;
            for (int k = 0; k < 8; k++)
                if (rr[k] >= 0 && d2 <= rr[k]) cov += ra[k];
            if (cov > 255) cov = 255;
            rowp[x] = (uint8_t)cov;
        }
    }
}

static void bu_logo_render(block_id id) {
    (void)id;
    int t = s_boot_frame * BU_F_BOOT;
    int cell, topY, lw, lh;
    int cy = bu_logo_geom(&cell, &topY, &lw, &lh);
    int cx = disp_w() / 2;
    int x0 = cx - lw / 2;
    int cyLogo = topY + lh / 2;

    /* 柔光背光：入场 900ms，之后 1.8s 周期呼吸（v2.91 预计算覆盖率图采样） */
    if (t >= 900 && s_glow_rmax > 0) {
        int hi = bu_ease(bu_ramp(t, 900, 500));
        int ph = (t % 1800);
        int up = ph < 900 ? ph : 1800 - ph;
        int br = 500 + 450 * up / 900;                 /* 0.50 .. 0.95 */
        int R = cell * 19;
        R = R * (950 + 150 * up / 900) / 1000;
        if (R > s_glow_rmax) R = s_glow_rmax;
        int a1000 = hi * br / 1000;                    /* 0..1000 */
        int stride = 2 * BU_GLOW_RMAX;
        int step = (s_glow_rmax << 16) / (R > 0 ? R : 1);
        int off = s_glow_rmax << 16;
        for (int dy = -R; dy <= R; dy++) {
            int sy = (dy * step + off) >> 16;
            if (sy < 0 || sy >= 2 * BU_GLOW_RMAX) continue;
            const uint8_t *rowp = &s_glow_cov[(uint32_t)sy * stride];
            int Y = cyLogo + dy;
            for (int dx = -R; dx <= R; dx++) {
                int sx = (dx * step + off) >> 16;
                int cov = rowp[sx];
                if (!cov) continue;
                int a = a1000 * cov / 1000;
                if (a <= 0) continue;
                gfx24_putpx(cx + dx, Y, bu_mix_bg(BU_CYAN, a));
            }
        }
    }

    /* 弹入位移：8 → -2 → 0 */
    int dy = 0;
    if (t < 720) dy = 8 - 10 * bu_ease(bu_ramp(t, 420, 300)) / 1000;
    else if (t < 1100) dy = -2 + 2 * bu_ramp(t, 720, 380) / 1000;

    /* 逐行像素点亮：420ms 起每行 +55ms，单行 160ms */
    for (int row = 0; row < 15; row++) {
        int st = 420 + row * 55;
        int rr = bu_ramp(t, st, 160);
        if (rr <= 0) continue;
        int a = rr < 300 ? rr * 1000 / 300 : 1000;
        uint32_t col;
        if (rr < 550) col = bu_lerp_rgb(BU_CYAN, BU_CYAN_LT, rr * 1000 / 550);
        else          col = bu_lerp_rgb(BU_CYAN_LT, BU_WHITE, (rr - 550) * 1000 / 450);
        col = bu_mix_bg(col, a);
        uint16_t m = bu_logo_rows[row];
        int py = topY + dy + row * cell;
        for (int x = 0; x < 16; x++) {
            if (!(m & (1u << x))) continue;
            gui_fill_rect(x0 + x * cell, py, cell, cell, col);
        }
    }

    /* 扫描光束：420..1220ms 从 logo 顶扫到底，青白高光 */
    if (t >= 420 && t < 1220) {
        int p = bu_ramp(t, 420, 800);
        int by = topY + dy + 6 + (lh - 10) * p / 1000;
        int bx0 = x0 - 14, bx1 = x0 + lw + 14;
        for (int x = bx0; x < bx1; x++) {
            int q = (x - x0) * 1000 / (lw > 0 ? lw : 1);    /* 0..1000 */
            int c = q - 500; if (c < 0) c = -c;
            if (c >= 500) continue;
            int prof = 1000 - c * 2;                         /* 0..1000 */
            prof = prof * prof / 1000;
            uint32_t col = c < 110 ? BU_WHITE : BU_CYAN;
            int a = 900 * prof / 1000;
            if (t < 480) a = a * (t - 420) / 60;
            if (t > 1140) a = a * (1220 - t) / 80;
            int cov = a * s_boot_dim / 1000 * 256 / 1000;
            bu_blend_px(x, by, col, cov);
            bu_blend_px(x, by - 1, BU_CYAN, cov * 26 / 100);
            bu_blend_px(x, by + 1, BU_CYAN, cov * 26 / 100);
            bu_blend_px(x, by - 2, BU_CYAN, cov * 10 / 100);
            bu_blend_px(x, by + 2, BU_CYAN, cov * 10 / 100);
        }
    }
    (void)cy;
}

/* ---- 2. 品牌字标（逐字入场，O 青色）+ 副标 ---- */
static void bu_brand_render(block_id id) {
    (void)id;
    int t = s_boot_frame * BU_F_BOOT;
    int cell, topY, lw, lh;
    bu_logo_geom(&cell, &topY, &lw, &lh);
    int cx = disp_w() / 2;
    int sc = 2;
    int cw = 8 * sc, adv = cw + 4;
    int total = adv * 5 - 4;
    int tx = cx - total / 2;
    int ty = topY + lh + 24;
    static const char *letters = "CatOS";
    for (int i = 0; i < 5; i++) {
        int st = 1180 + i * 70;
        int p = bu_ease(bu_ramp(t, st, 450));
        if (p <= 0) continue;
        int a = p < 500 ? p * 2 : 1000;
        int dy = 8 - 8 * p / 1000;
        uint32_t col = (i == 3) ? BU_CYAN : BU_WHITE;
        bu_big_char(letters[i], tx + i * adv, ty + dy, sc, bu_mix_bg(col, a));
    }
    /* 副标 */
    const char *sub = "Self-Developed Operating System";
    int sp = bu_ramp(t, 1560, 550);
    if (sp > 0) {
        int sw = bu_sw(sub, 1);
        int dy = 5 - 5 * bu_ease(sp) / 1000;
        bu_text_a(cx - sw / 2, ty + 32 + 14 + dy, sub, BU_MUTED, sp, 1);
    }
}

/* ---- 3. 底部状态行 / 进度条 / 猫爪 / 光标 ---- */
static int bu_boot_pct_t(int t) {
    if (t < 1800) return 0;
    if (t < 2150) return 24 * bu_ramp(t, 1800, 250) / 1000;
    if (t < 2500) return 24 + 28 * bu_ramp(t, 2150, 250) / 1000;
    if (t < 2850) return 52 + 29 * bu_ramp(t, 2500, 250) / 1000;
    if (t < 3200) return 81 + 19 * bu_ramp(t, 2850, 250) / 1000;
    return 100;
}
static int bu_boot_pct(int f) {
    int t = f * BU_F_BOOT;
    if (t < 1800) return 0;
    if (t < 2150) return 24;
    if (t < 2500) return 52;
    if (t < 2850) return 81;
    return 100;
}
static void bu_footer_render(block_id id) {
    (void)id;
    int t = s_boot_frame * BU_F_BOOT;
    int W = disp_w(), H = disp_h(), cx = W / 2;
    int fw = W * 82 / 100; if (fw > 420) fw = 420;
    int fx = cx - fw / 2;
    int ylog = H - 112;
    int ytrk = H - 88;
    int ypaw = H - 68;

    int a = bu_ramp(t, 1680, 350);
    if (a <= 0) return;
    int pct = bu_boot_pct_t(t);

    /* 状态行 */
    const char *msg;
    if (t < 1800)      msg = "Loading CatOS kernel...";
    else if (t < 2150) msg = "Loading kernel modules...";
    else if (t < 2500) msg = "Initializing paw-drivers...";
    else if (t < 2850) msg = "Starting desktop environment...";
    else               msg = "CatOS ready.";
    bu_text_a(fx, ylog, msg, 0x8C97ADu, a * 1100 / 1000, 1);
    /* 右侧百分比 + 闪烁光标 */
    char pb[8]; int o = 0;
    if (pct >= 100) { pb[o++]='1'; pb[o++]='0'; pb[o++]='0'; }
    else if (pct >= 10) { pb[o++]=(char)('0'+pct/10); pb[o++]=(char)('0'+pct%10); }
    else pb[o++]=(char)('0'+pct);
    pb[o++]='%'; pb[o]=0;
    int pw = bu_sw(pb, 1);
    int px = fx + fw - pw - 12;
    bu_text_a(px, ylog, pb, BU_CYAN, a, 1);
    if (((t / 400) & 1) == 0) {
        int blink = 1000;
        gui_fill_rect(fx + fw - 6, ylog + 2, 6, 11, bu_mix_bg(BU_CYAN, a * blink / 1000));
    }

    /* 进度条：轨道 + 白→青渐变填充 + 亮头 */
    int ta = bu_ramp(t, 1680, 300);
    gui_fill_round_rect(fx, ytrk, fw, 2, 1, bu_mix_bg(BU_BG_TRACK, ta));
    int fillw = fw * pct / 100;
    if (fillw > 0) {
        if (fillw < 4) fillw = 4;
        uint32_t fc = bu_lerp_rgb(BU_WHITE, BU_CYAN, 700);
        gui_fill_round_rect(fx, ytrk, fillw, 2, 1, bu_mix_bg(fc, ta));
        if (fillw >= 6) {
            gui_fill_round_rect(fx + fillw - 4, ytrk, 4, 2, 1, bu_mix_bg(BU_WHITE, ta));
        }
    }

    /* 四枚猫爪：达到阶段即点亮 */
    static const int thr[4] = { 24, 52, 81, 100 };
    int gap = 14 + 8;
    int totalw = 4 * 8 + 3 * gap;
    int px0 = cx - totalw / 2;
    for (int i = 0; i < 4; i++) {
        int on = (t >= 1800 && thr[i] <= pct) ? 1 : 0;
        int d = on ? 10 : 8;
        int x = px0 + i * (8 + gap) + 4 - d / 2;
        int y = ypaw + 4 - d / 2;
        uint32_t c = on ? BU_CYAN : BU_WHITE;
        int aa = on ? 1000 : 180;
        gui_fill_round_rect(x, y, d, d, d / 2, bu_mix_bg(c, aa * a / 1000));
    }
}

static void bu_boot_build(void) {
    int W = disp_w(), H = disp_h();
    block *rb = gui_root_block();
    rb->pad_l = rb->pad_r = rb->pad_t = rb->pad_b = 0;
    rb->w = W; rb->h = H;

    s_boot_root = bu_bg(0, W, H);
    blk_spec st = bu_spec(LAYER_CONTENT, W, H);
    st.anchor = ANC_L | ANC_T;
    s_boot_stage = b_free(s_boot_root, &st);

    int cell, topY, lw, lh;
    bu_logo_geom(&cell, &topY, &lw, &lh);
    bu_glow_build(cell);
    int cx = W / 2, cy = H / 2;

    blk_spec e = bu_spec(LAYER_CONTENT, 340, 32);
    e.anchor = ANC_L | ANC_T; e.px_x = (int16_t)(cx - 170); e.px_y = (int16_t)(cy - 16);
    e.render = bu_eye_render;
    s_blk_eye = b_free(s_boot_stage, &e);

    int hw = cell * 22;
    blk_spec lg = bu_spec(LAYER_CONTENT, hw * 2, hw * 2);
    lg.anchor = ANC_L | ANC_T;
    lg.px_x = (int16_t)(cx - hw);
    lg.px_y = (int16_t)(topY + lh / 2 - hw);
    lg.render = bu_logo_render;
    s_blk_logo = b_free(s_boot_stage, &lg);

    blk_spec br = bu_spec(LAYER_CONTENT, 440, 120);
    br.anchor = ANC_L | ANC_T;
    br.px_x = (int16_t)(cx - 220);
    br.px_y = (int16_t)(topY + lh + 16);
    br.render = bu_brand_render;
    s_blk_brand = b_free(s_boot_stage, &br);

    blk_spec ft = bu_spec(LAYER_CONTENT, 440, 110);
    ft.anchor = ANC_L | ANC_T;
    ft.px_x = (int16_t)(cx - 220);
    ft.px_y = (int16_t)(H - 124);
    ft.render = bu_footer_render;
    s_blk_foot = b_free(s_boot_stage, &ft);

    (void)cy;
}

static void bu_boot_apply(int f) {
    s_boot_frame = f;
    s_boot_pct_val = bu_boot_pct(f);
    int a = f * 255 / 12;
    if (a > 255) a = 255;
    s_boot_logo_a = a;
    int ids[4] = { s_blk_eye, s_blk_logo, s_blk_brand, s_blk_foot };
    for (int i = 0; i < 4; i++) if (ids[i]) gui_mark_dirty(ids[i]);
}

static int bu_tile_alpha(void) {
    return s_boot_logo_a;
}

static void bu_boot_free(void) {
    block *r = btable_get(s_boot_root);
    if (r) tree_free_subtree(r);
    s_boot_root = s_boot_stage = 0;
    s_blk_eye = s_blk_logo = s_blk_brand = s_blk_foot = 0;
}

/* 返回 1=播完, -1=用户退出, 2=停帧（hold_f 已到，调用方自旋） */
static int bu_boot_play(int log_frames, int hold_f, int reduced) {
    int total = BU_BOOT_FRAMES;
    anim_reduced(reduced ? 1 : 0);
    s_boot_reduced = reduced ? 1 : 0;
    s_boot_dim = 1000;
    /* v2.91 需求2: 逐帧渲染耗时打点（gui_frame() 墙钟），聚合 avg/min/max 落到
     * perf 行，作为开机动画优化前后的实测对比。5 ticks/帧 的节奏契约不变。 */
    uint32_t perf_sum = 0, perf_n = 0, perf_min = ~0u, perf_max = 0;
    bu_boot_build();
    if (reduced) {
        bu_boot_apply(total - 1);
        gui_force_next_frame();
        gui_frame();
        int a = bu_tile_alpha();
        ser_write("GUI:bootanim reduced=1 f=0 ms=0 pct="); bu_dec((uint32_t)s_boot_pct_val);
        ser_write(" a="); bu_dec((uint32_t)a);
        ser_write(" busy="); bu_dec((uint32_t)anim_busy());
        ser_write("\n");
        if (hold_f >= 0) {
            ser_write("GUI:bootanim-hold f=0 pct="); bu_dec((uint32_t)s_boot_pct_val);
            ser_write(" a="); bu_dec((uint32_t)a);
            ser_write(" busy="); bu_dec((uint32_t)anim_busy());
            ser_write(" reduced=1\n");
            return 2;
        }
        ser_write("GUI:bootanim done frames=1 pct="); bu_dec((uint32_t)s_boot_pct_val);
        ser_write(" a="); bu_dec((uint32_t)a);
        ser_write(" busy="); bu_dec((uint32_t)anim_busy());
        ser_write(" reduced=1\n");
        return 1;
    }
    layout_run();
    ser_write("GUI:bootanim start frames="); bu_dec((uint32_t)total);
    ser_write(" reduced=0\n");
    for (int f = 0; f < total; f++) {
        task_sleep_ticks(5);                 /* 50ms / 帧 */
        int t = f * BU_F_BOOT;
        s_boot_dim = t > 3700 ? (4200 - t) * 1000 / 500 : 1000;
        if (s_boot_dim < 0) s_boot_dim = 0;
        if (s_boot_dim > 1000) s_boot_dim = 1000;
        bu_boot_apply(f);
        gui_pump_input();
        gui_force_next_frame();
        uint32_t t0 = task_uptime_ms();
        gui_frame();
        uint32_t dt = task_uptime_ms() - t0;
        perf_sum += dt; perf_n++;
        if (dt < perf_min) perf_min = dt;
        if (dt > perf_max) perf_max = dt;
        if (log_frames) {
            ser_write("GUI:bootanim f="); bu_dec((uint32_t)f);
            ser_write(" ms="); bu_dec((uint32_t)f * 50u);
            ser_write(" pct="); bu_dec((uint32_t)s_boot_pct_val);
            ser_write(" a="); bu_dec((uint32_t)bu_tile_alpha());
            ser_write(" busy="); bu_dec((uint32_t)anim_busy());
            ser_write("\n");
        }
        if (hold_f >= 0 && f >= hold_f) {
            ser_write("GUI:bootanim-hold f="); bu_dec((uint32_t)f);
            ser_write(" pct="); bu_dec((uint32_t)s_boot_pct_val);
            ser_write(" a="); bu_dec((uint32_t)bu_tile_alpha());
            ser_write(" busy="); bu_dec((uint32_t)anim_busy());
            ser_write("\n");
            return 2;
        }
        if (gui_should_exit()) return -1;
    }
    ser_write("GUI:bootanim done frames="); bu_dec((uint32_t)total);
    ser_write(" pct="); bu_dec((uint32_t)s_boot_pct_val);
    ser_write(" a="); bu_dec((uint32_t)bu_tile_alpha());
    ser_write(" busy="); bu_dec((uint32_t)anim_busy());
    ser_write(" reduced=0\n");
    if (perf_n) {
        ser_write("GUI:bootanim perf frames="); bu_dec((uint32_t)perf_n);
        ser_write(" avg="); bu_dec(perf_sum / perf_n);
        ser_write("ms min="); bu_dec(perf_min);
        ser_write(" max="); bu_dec(perf_max);
        ser_write(" total="); bu_dec(perf_sum);
        ser_write("ms\n");
    }
    return 1;
}

/* ======================== 登录界面 ======================== */

static int s_login_active;
static int s_login_commit;
static int s_login_status;         /* 0=等待 1=验证通过 */
static int s_login_reduced;
static block_id s_login_root, s_login_card, s_login_field, s_login_avatar;
static block_id s_login_user_txt, s_login_sub_txt, s_login_err_txt, s_login_btn;
static block_id s_login_clock_txt, s_login_date_txt;
static int s_login_card_x, s_login_card_y;
static char s_login_pw[64];
static int s_login_pwlen;
static int s_login_acct[BU_MAX_ACCT];
static int s_login_nacct;
static int s_login_sel;
static char s_login_name[24];
static char s_login_err_buf[96];
static char s_login_clock_buf[8];
static char s_login_date_buf[64];
static char s_login_ver_buf[16];
static int s_login_tries;
static int s_login_shake_t;
static int s_login_step_n;
static int s_login_cursor_ph;
static char s_login_last_ok[24];

static void bu_avatar_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    gui_fill_round_rect(b->x, b->y, b->w, b->h, b->h / 2, bu_accent());
    icon_glyph_run(b, 8, BU_WHITE, b->x + (b->w - 48) / 2, b->y + (b->h - 48) / 2, 3);
}

static void bu_brand_glyph_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    icon_glyph_run(b, 8, BU_WHITE, b->x, b->y, 2);
}

static void bu_field_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    uint32_t acc = bu_accent();
    int x = b->x, y = b->y, w = b->w, h = b->h;
    gui_fill_round_rect(x, y, w, h, 12, acc);
    gui_fill_round_rect(x + 2, y + 2, w - 4, h - 4, 10, BU_FIELD);
    /* v2.91: the field caret follows the global caret phase (50 tick half
     * cycle, gui_caret_visible()) instead of a per-frame local counter.  The
     * caret is painted while the login field is focused, on both empty and
     * non-empty buffer. */
    int caret_on = gui_caret_visible();
    if (s_login_pwlen == 0) {
        if (caret_on) gui_fill_rect(x + 16, y + (h - 18) / 2, 2, 18, acc);
        gui_draw_text_utf8(x + 28, y + (h - 16) / 2, trs("Enter password", "输入口令"), BU_MUTED, 1);
        return;
    }
    int step = 13;
    int maxw = w - 28;
    if (s_login_pwlen * step > maxw) step = maxw / s_login_pwlen;
    if (step < 4) step = 4;
    int dy = y + (h - 8) / 2;
    for (int i = 0; i < s_login_pwlen; i++)
        gui_fill_round_rect(x + 14 + i * step, dy, 8, 8, 4, BU_TEXT);
    if (caret_on) {
        int cxp = x + 14 + s_login_pwlen * step + 2;
        if (cxp > x + w - 10) cxp = x + w - 10;
        gui_fill_rect(cxp, y + (h - 18) / 2, 2, 18, acc);
    }
}

/* v2.91: repaint the login password field when the global caret phase flips. */
void bu_login_caret_mark(void) {
    if (s_login_active && s_login_field) gui_mark_dirty(s_login_field);
}

static void bu_login_scan_accounts(void) {
    s_login_nacct = 0;
    for (int i = 0; i < MAX_USERS && s_login_nacct < BU_MAX_ACCT; i++) {
        user_rec_t *u = user_at(i);
        /* v2.91: hidden accounts are not enumerated at the login screen.  A
         * privileged session could still resolve one by name; the visible
         * gate lives in user_visible_for(). */
        if (u && u->used &&
            user_visible_for(u, gui_session_uid(), gui_session_caps()))
            s_login_acct[s_login_nacct++] = i;
    }
    s_login_sel = 0;
    if (s_login_nacct <= 0) return;
    int uid = gui_session_uid();
    for (int i = 0; i < s_login_nacct; i++) {
        user_rec_t *u = user_at(s_login_acct[i]);
        if (u && (int)u->uid == uid) { s_login_sel = i; break; }
    }
}

static user_rec_t *bu_login_user(void) {
    if (s_login_nacct <= 0 || s_login_sel < 0 || s_login_sel >= s_login_nacct) return 0;
    return user_at(s_login_acct[s_login_sel]);
}

static void bu_login_refresh_user(void) {
    user_rec_t *u = bu_login_user();
    bu_copy(s_login_name, sizeof(s_login_name), u ? u->name : "?");
    block *b = btable_get(s_login_user_txt);
    if (b) {
        b->text = s_login_name;
        b->dirty_layout = 1;
        gui_mark_dirty(b->id);
    }
    int pwset = u && user_pw_is_set(u);
    b = btable_get(s_login_sub_txt);
    if (b) {
        b->text = pwset ? trs("Enter password to sign in", "输入口令以登录")
                        : trs("No password set - press Enter", "未设口令 - 按 Enter 直接登录");
        b->dirty_layout = 1;
        gui_mark_dirty(b->id);
    }
    if (s_login_field) gui_mark_dirty(s_login_field);
}

static void bu_login_set_err(const char *msg) {
    bu_copy(s_login_err_buf, sizeof(s_login_err_buf), msg ? msg : "");
    block *b = btable_get(s_login_err_txt);
    if (b) {
        b->text = s_login_err_buf;
        b->dirty_layout = 1;
        gui_mark_dirty(b->id);
    }
}

static int bu_wday(int y, int m, int d) {
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y -= 1;
    int idx = (m >= 1 && m <= 12) ? m - 1 : 0;
    int w = (y + y / 4 - y / 100 + y / 400 + t[idx] + d) % 7;
    if (w < 0) w += 7;
    return w;     /* 0 = Sunday */
}

static void bu_login_clock(int force) {
    rtc_time_t t;
    rtc_read(&t);
    char clk[8];
    clk[0] = (char)('0' + (t.hour / 10) % 10);
    clk[1] = (char)('0' + t.hour % 10);
    clk[2] = ':';
    clk[3] = (char)('0' + (t.minute / 10) % 10);
    clk[4] = (char)('0' + t.minute % 10);
    clk[5] = 0;
    if (force || !bu_streq(clk, s_login_clock_buf)) {
        bu_copy(s_login_clock_buf, sizeof(s_login_clock_buf), clk);
        block *b = btable_get(s_login_clock_txt);
        if (b) { b->text = s_login_clock_buf; gui_mark_dirty(b->id); }
    }
    static const char *const wd_en[7] = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
    static const char *const wd_zh[7] = {"星期日","星期一","星期二","星期三","星期四","星期五","星期六"};
    static const char *const mo_en[12] = {"January","February","March","April","May","June","July","August","September","October","November","December"};
    int wd = bu_wday(t.year, t.month, t.day) % 7;
    char db[64]; int o = 0;
    if (lang_get() == LANG_ZH) {
        o = bu_append_int(db, o, t.year, 0); db[o++] = (char)0xE5; db[o++] = (char)0xB9; db[o++] = (char)0xB4;   /* 年 */
        o = bu_append_int(db, o, t.month, 0); db[o++] = (char)0xE6; db[o++] = (char)0x9C; db[o++] = (char)0x88; /* 月 */
        o = bu_append_int(db, o, t.day, 0); db[o++] = (char)0xE6; db[o++] = (char)0x97; db[o++] = (char)0xA5;   /* 日 */
        db[o++] = ' ';
        const char *w = wd_zh[wd];
        for (int i = 0; w[i] && o < 60; i++) db[o++] = w[i];
    } else {
        const char *w = wd_en[wd];
        for (int i = 0; w[i] && o < 30; i++) db[o++] = w[i];
        db[o++] = ','; db[o++] = ' ';
        o = bu_append_int(db, o, t.day, 0); db[o++] = ' ';
        const char *mo = mo_en[(t.month >= 1 && t.month <= 12) ? t.month - 1 : 0];
        for (int i = 0; mo[i] && o < 56; i++) db[o++] = mo[i];
        db[o++] = ' ';
        o = bu_append_int(db, o, t.year, 0);
    }
    db[o] = 0;
    if (force || !bu_streq(db, s_login_date_buf)) {
        for (int i = 0; i <= o && i < (int)sizeof(s_login_date_buf); i++) s_login_date_buf[i] = db[i];
        block *b = btable_get(s_login_date_txt);
        if (b) { b->text = s_login_date_buf; b->dirty_layout = 1; gui_mark_dirty(b->id); }
    }
}

static void bu_login_restore_card(void) {
    block *c = btable_get(s_login_card);
    if (!c) return;
    if (c->x != s_login_card_x || c->y != s_login_card_y)
        gui_set_pos(c, s_login_card_x, s_login_card_y);
}

static void bu_login_submit(void);
static void bu_login_btn_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (!s_login_active) return;
    bu_login_submit();
}

static void bu_login_build(void) {
    int W = disp_w(), H = disp_h();
    uint32_t acc = bu_accent();
    block *rb = gui_root_block();
    rb->pad_l = rb->pad_r = rb->pad_t = rb->pad_b = 0;
    rb->w = W; rb->h = H;

    s_login_root = bu_bg(0, W, H);

    /* 左上品牌 */
    int by = H >= 700 ? 24 : 16;
    blk_spec gs = bu_spec(LAYER_CONTENT, 32, 32);
    gs.anchor = ANC_L | ANC_T; gs.px_x = 28; gs.px_y = (int16_t)by;
    gs.render = bu_brand_glyph_render;
    b_free(s_login_root, &gs);
    blk_spec bs = bu_spec(LAYER_CONTENT, 0, 0);
    bs.anchor = ANC_L | ANC_T; bs.px_x = 68; bs.px_y = (int16_t)(by + 2);
    bs.fg = BU_TEXT; bs.font_size = 3; bs.font_bold = 1;
    b_text(s_login_root, &bs, "CatOS");

    /* 右下版本 */
    bu_copy(s_login_ver_buf, sizeof(s_login_ver_buf), "v" CATOS_VERSION);
    blk_spec vs = bu_spec(LAYER_CONTENT, 0, 0);
    vs.anchor = ANC_R | ANC_B; vs.px_x = 28; vs.px_y = 20;
    vs.fg = BU_DIM; vs.font_size = 2;
    b_text(s_login_root, &vs, s_login_ver_buf);

    /* 顶部大时钟 + 日期 */
    int clockY = H >= 700 ? 96 : 60;
    blk_spec cs = bu_spec(LAYER_CONTENT, 0, 0);
    cs.anchor = ANC_HCENTER | ANC_T; cs.px_y = (int16_t)clockY;
    cs.fg = BU_TEXT; cs.font_size = 4; cs.font_bold = 1; cs.font_tabular = 1;
    s_login_clock_txt = b_text(s_login_root, &cs, "00:00");
    {
        blk_spec ds = bu_spec(LAYER_CONTENT, 0, 0);
        ds.anchor = ANC_HCENTER | ANC_T;
        ds.px_y = (int16_t)(clockY + txt_font_h(4, 1) + 4);
        ds.fg = BU_MUTED; ds.font_size = 2;
        s_login_date_txt = b_text(s_login_root, &ds, "");
    }

    /* 居中卡片 384x308（v2.89：高 320→308，收掉底部偏大留白；内部子块 y 不动） */
    int cardW = 384, cardH = 308;
    int cardX = (W - cardW) / 2;
    int cardY = H >= 700 ? 236 : 178;
    if (cardY + cardH > H - 32) cardY = H - 32 - cardH;
    if (cardY < clockY + 70) cardY = clockY + 70;
    s_login_card_x = cardX; s_login_card_y = cardY;
    blk_spec ks = bu_spec(LAYER_CONTENT, cardW, cardH);
    ks.anchor = ANC_L | ANC_T;
    ks.px_x = (int16_t)cardX; ks.px_y = (int16_t)cardY;
    ks.bg = BU_CARD; ks.border_w = 1; ks.elevation = 4;
    ks.corner_tl = ks.corner_tr = ks.corner_br = ks.corner_bl = 16;
    s_login_card = b_free(s_login_root, &ks);

    /* 头像 72x72 */
    blk_spec av = bu_spec(LAYER_CONTENT, 72, 72);
    av.anchor = ANC_HCENTER | ANC_T; av.px_y = 24;
    av.render = bu_avatar_render;
    s_login_avatar = b_free(s_login_card, &av);

    /* 用户名（24px 粗体，居中，自适应宽度） */
    blk_spec us = bu_spec(LAYER_CONTENT, 0, 0);
    us.anchor = ANC_HCENTER | ANC_T; us.px_y = 106;
    us.fg = BU_TEXT; us.font_size = 3; us.font_bold = 1;
    s_login_user_txt = b_text(s_login_card, &us, "root");

    /* 副标 */
    blk_spec ss = bu_spec(LAYER_CONTENT, 0, 0);
    ss.anchor = ANC_HCENTER | ANC_T; ss.px_y = 140;
    ss.fg = BU_MUTED; ss.font_size = 2;
    s_login_sub_txt = b_text(s_login_card, &ss, "");

    /* 口令框 304x38 */
    blk_spec fld = bu_spec(LAYER_CONTENT, 304, 38);
    fld.anchor = ANC_HCENTER | ANC_T; fld.px_y = 164;
    fld.render = bu_field_render;
    s_login_field = b_free(s_login_card, &fld);

    /* 错误行（保留高度，空串时不可见） */
    blk_spec es = bu_spec(LAYER_CONTENT, 0, 0);
    es.anchor = ANC_HCENTER | ANC_T; es.px_y = 208;
    es.fg = BU_RED; es.font_size = 2;
    s_login_err_txt = b_text(s_login_card, &es, "");

    /* 登录按钮 304x40 */
    blk_spec bt = bu_spec(LAYER_CONTENT, 304, 40);
    bt.anchor = ANC_HCENTER | ANC_T; bt.px_y = 238;
    bt.bg = acc;
    bt.fg = BU_WHITE; bt.font_size = 3; bt.font_bold = 1;
    bt.corner_tl = bt.corner_tr = bt.corner_br = bt.corner_bl = 12;
    bt.on_click = bu_login_btn_click;
    s_login_btn = b_button(s_login_card, &bt, trs("Sign in", "登录"));

    /* 卡片下方提示（放屏级，避免长串被卡片框裁切） */
    blk_spec hs = bu_spec(LAYER_CONTENT, 0, 0);
    hs.anchor = ANC_HCENTER | ANC_T; hs.px_y = (int16_t)(cardY + cardH + 14);
    hs.fg = BU_DIM; hs.font_size = 2;
    b_text(s_login_root, &hs,
           trs("Tab: switch user   /   Enter: sign in   /   Esc: console",
               "Tab 切换账户   /   Enter 登录   /   Esc 返回控制台"));
}


static void bu_login_cycle(int dir);
static void bu_login_submit(void);
static int  bu_login_key(int code, void *ud);

/* ---- 键盘接管：返回 1 = 已消费；Esc(27) 返回 0 交默认退出路径 ---- */
static int bu_login_key(int code, void *ud) {
    (void)ud;
    if (!s_login_active) return 0;
    if (code == 27) return 0;
    if (code == 10) { bu_login_submit(); return 1; }
    if (code == 9 || code == KB_TAB || code == KB_RIGHT || code == KB_DOWN) { bu_login_cycle(1); return 1; }
    if (code == KB_LEFT || code == KB_UP) { bu_login_cycle(-1); return 1; }
    if (code == 8) {
        if (s_login_pwlen > 0) { s_login_pwlen--; s_login_pw[s_login_pwlen] = 0; }
        if (s_login_err_buf[0]) bu_login_set_err("");
        gui_caret_poke();
        if (s_login_field) gui_mark_dirty(s_login_field);
        return 1;
    }
    if (code >= 0x20 && code <= 0x7E) {
        if (s_login_pwlen < (int)sizeof(s_login_pw) - 1) {
            s_login_pw[s_login_pwlen++] = (char)code;
            s_login_pw[s_login_pwlen] = 0;
            if (s_login_err_buf[0]) bu_login_set_err("");
            gui_caret_poke();
            if (s_login_field) gui_mark_dirty(s_login_field);
        }
        return 1;
    }
    return 0;
}

static void bu_login_cycle(int dir) {
    if (!s_login_active || s_login_nacct <= 1) return;
    s_login_sel = (s_login_sel + dir + s_login_nacct) % s_login_nacct;
    s_login_pwlen = 0; s_login_pw[0] = 0;
    s_login_shake_t = 0;
    bu_login_restore_card();
    bu_login_set_err("");
    bu_login_refresh_user();
    ser_write("GUI:login user="); ser_write(s_login_name); ser_write("\n");
}

static int bu_login_select_uid(int uid) {
    if (!s_login_active) return 0;
    for (int i = 0; i < s_login_nacct; i++) {
        user_rec_t *u = user_at(s_login_acct[i]);
        if (u && (int)u->uid == uid) {
            s_login_sel = i;
            s_login_pwlen = 0; s_login_pw[0] = 0;
            s_login_shake_t = 0;
            bu_login_restore_card();
            bu_login_set_err("");
            bu_login_refresh_user();
            return 1;
        }
    }
    return 0;
}

static void bu_login_submit(void) {
    user_rec_t *u = bu_login_user();
    if (!u) return;
    int need = user_pw_is_set(u);
    /* v2.91: an open account accepts only an empty input; a non-empty typed
     * password is rejected.  A protected account verifies the stored hash. */
    int ok = need ? (user_check_pw(u, s_login_pw) == 0)
                  : (s_login_pw[0] == 0);
    if (ok) {
        s_login_status = 1;
        bu_copy(s_login_last_ok, sizeof(s_login_last_ok), u->name);
        ser_write("GUI:login ok user="); ser_write(u->name);
        ser_write(" typed="); bu_dec(s_login_pwlen > 0 ? 1u : 0u);
        ser_write(" pwset="); bu_dec((uint32_t)need);
        ser_write("\n");
        bu_login_set_err("");
        if (s_login_commit) gui_session_login(u->name);
        return;
    }
    s_login_tries++;
    bu_login_set_err(trs("Incorrect password - try again", "口令错误，请重试"));
    s_login_pwlen = 0; s_login_pw[0] = 0;
    if (s_login_field) gui_mark_dirty(s_login_field);
    if (!s_login_reduced) {
        s_login_shake_t = BU_SHAKE_N;
        ser_write("GUI:login shake=1\n");
    }
    ser_write("GUI:login fail user="); ser_write(u->name);
    ser_write(" tries="); bu_dec((uint32_t)s_login_tries);
    ser_write(" reduced="); bu_dec((uint32_t)s_login_reduced);
    ser_write("\n");
}

static int bu_login_open(int commit, int reduced) {
    s_login_commit = commit;
    s_login_reduced = reduced;
    s_login_status = 0;
    s_login_pwlen = 0; s_login_pw[0] = 0;
    s_login_err_buf[0] = 0;
    s_login_tries = 0;
    s_login_shake_t = 0;
    s_login_step_n = 0;
    s_login_cursor_ph = 0;
    s_login_clock_buf[0] = 0;
    s_login_date_buf[0] = 0;
    s_login_last_ok[0] = 0;
    bu_login_scan_accounts();
    if (s_login_nacct <= 0) return 0;
    block *rb = gui_root_block();
    rb->w = disp_w(); rb->h = disp_h();
    bu_login_build();
    bu_login_refresh_user();
    bu_login_clock(1);
    bu_login_set_err("");
    layout_run();
    gui_force_next_frame();
    gui_frame();
    s_login_active = 1;
    gui_set_key_hook(bu_login_key, 0);
    user_rec_t *u = bu_login_user();
    ser_write("GUI:login ready user="); ser_write(s_login_name);
    ser_write(" users="); bu_dec((uint32_t)s_login_nacct);
    ser_write(" pwset="); bu_dec((uint32_t)((u && user_pw_is_set(u)) ? 1 : 0));
    ser_write(" reduced="); bu_dec((uint32_t)s_login_reduced);
    ser_write("\n");
    return 1;
}

static void bu_login_close(void) {
    gui_set_key_hook(0, 0);
    s_login_active = 0;
    block *r = btable_get(s_login_root);
    if (r) tree_free_subtree(r);
    s_login_root = 0;
    s_login_card = s_login_field = s_login_avatar = 0;
    s_login_user_txt = s_login_sub_txt = s_login_err_txt = s_login_btn = 0;
    s_login_clock_txt = s_login_date_txt = 0;
    s_login_status = 0;
    s_login_pwlen = 0; s_login_pw[0] = 0;
    s_login_shake_t = 0;
}

static void bu_login_step(void) {
    gui_pump_input();
    s_login_step_n++;
    if ((s_login_step_n & 3) == 0) bu_login_clock(0);
    int ph = (s_login_step_n / 5) & 1;
    if (ph != s_login_cursor_ph) {
        s_login_cursor_ph = ph;
        if (s_login_field) gui_mark_dirty(s_login_field);
    }
    if (s_login_shake_t > 0) {
        int idx = BU_SHAKE_N - s_login_shake_t;
        if (idx < 0) idx = 0;
        if (idx >= BU_SHAKE_N) idx = BU_SHAKE_N - 1;
        block *c = btable_get(s_login_card);
        if (c) gui_set_pos(c, s_login_card_x + (int)bu_shake_tab[idx], s_login_card_y);
        s_login_shake_t--;
        if (s_login_shake_t == 0) bu_login_restore_card();
    }
    gui_frame();
}

/* ---- 无参 gui/desktop 的主流程：开机动画 → 登录界面；1 = 继续进桌面，0 = 退出 ---- */
int gui_boot_login_flow(void) {
    int reduced = !gui_anim_pref_on();
    bu_palette_init();
    anim_reduced(reduced ? 1 : 0);
    /* v2.89：开机动画阶段隐藏鼠标指针；进登录界面前恢复（登录/桌面保留指针）。 */
    gfx24_pointer_suppress(1);
    int rc = bu_boot_play(0, -1, reduced);
    bu_boot_free();
    gfx24_pointer_suppress(0);
    /* v2.92.7: 开机动画阶段的退出请求（Esc 键 / 上一轮残留 exit_requested）
     * 只跳过动画、不打断进桌面：记录原因后 gui_input_reset() 清退出标志，继续
     * 走登录 → 桌面。桌面阶段 Esc 回文本 shell 的逻辑保持不变。 */
    if (rc < 0) {
        ser_write("GUI:login bootanim-skip rc=");
        bu_dec((uint32_t)(rc < 0 ? -rc : 0));
        ser_write("\n");
        gui_input_reset();
    } else if (gui_should_exit()) {
        ser_write("GUI:login bootanim-skip exit-flag\n");
        gui_input_reset();
    }
    /* v2.91: first-time setup is still pending.  Skip the login card: the
     * session auto-logs in as the built-in system account (no password) and
     * goes straight to the desktop.
     * v2.92.2: 用户要求「开机自动进 desktop，无需人工输入」。完成态（init
     * 已 commit）默认也自动登录 system 直入桌面；只有 /etc/cde.conf 显式写
     * `login=card` 时才回到登录卡片（交互自检/多用户场景可 opt-in）。 */
    int want_card = 0;
    if (!initstate_pending()) {
        char lv[16];
        if (cfg_get("/etc/cde.conf", "login", lv, sizeof(lv)) == 1 &&
            lv[0] == 'c' && lv[1] == 'a' && lv[2] == 'r' && lv[3] == 'd')
            want_card = 1;
    }
    if (!want_card) {
        ser_write(initstate_pending() ? "GUI:login auto system (init pending)\n"
                                      : "GUI:login auto system (autologin)\n");
        if (gui_session_login("system") == 0) {
            gui_force_next_frame();
            return 1;
        }
        /* v2.92.7: gui_session_login 内置兜底后此分支不可达；保留防御性留痕。 */
        ser_write("GUI:login auto system failed\n");
        flow_reason_set("autologin session failed");
        return 0;
    }
    if (!bu_login_open(1, reduced)) {
        ser_write("GUI:login no-account\n");
        flow_reason_set("login card unavailable");
        return 0;
    }
    while (!s_login_status) {
        if (gui_should_exit()) {
            bu_login_close();
            ser_write("GUI:login cancelled (esc)\n");
            flow_reason_set("login cancelled by esc");
            return 0;
        }
        bu_login_step();
        task_sleep_ticks(1);
    }
    char nm[24];
    bu_copy(nm, sizeof(nm), s_login_last_ok);
    bu_login_close();
    ser_write("GUI:login enter user="); ser_write(nm); ser_write("\n");
    gui_force_next_frame();
    return 1;
}

/* ======================== 探针 ======================== */

static int bu_probe_enter(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        con_set_gui_mode(0);
        return 0;
    }
    gui_begin();
    gui_root_block()->w = disp_w();
    gui_root_block()->h = disp_h();
    return 1;
}

static void bu_probe_leave(void) {
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

void gui_probe_bootanim(const char *mode) {
    if (!bu_probe_enter()) { ser_write("GUI:bootanim mode-fail\n"); return; }
    bu_palette_init();
    int reduced = 0, hold_f = -1;
    if (mode && mode[0]) {
        if (mode[0] == 'r' && mode[1] == 'e') reduced = 1;
        else if (mode[0] >= '0' && mode[0] <= '9') {
            const char *p = mode; hold_f = 0;
            while (*p >= '0' && *p <= '9') { hold_f = hold_f * 10 + (*p - '0'); p++; }
            if (hold_f >= BU_BOOT_FRAMES) hold_f = BU_BOOT_FRAMES - 1;
        }
    }
    int rc = 0;
    /* v2.89：探针停帧截图同样隐藏指针（hold 自旋期间保持隐藏）。 */
    gfx24_pointer_suppress(1);
    rc = bu_boot_play(1, hold_f, reduced);
    if (rc == 2) { for (;;) task_sleep_ticks(6); }
    bu_boot_free();
    gfx24_pointer_suppress(0);
    bu_probe_leave();
}

static void bu_inject_str(const char *s) {
    for (; s && *s; s++) gui_inject_key((unsigned char)*s);
}

static int bu_mk_temp_user(const char *name, int uid, const char *pw) {
    if (user_by_name(name)) user_del(name);
    if (user_add(name, uid, 0, "/", "/bin/shell.ce", 0) != 0) return 0;
    if (pw) user_set_pw(name, pw);
    return 1;
}

static void bu_pcase(const char *name, int ok) {
    ser_write("GUI:login-case "); ser_write(name); ser_write(ok ? " PASS" : " FAIL");
}

void gui_probe_login(const char *mode) {
    if (!bu_probe_enter()) { ser_write("GUI:login mode-fail\n"); return; }
    bu_palette_init();
    int reduced = !gui_anim_pref_on();
    anim_reduced(reduced ? 1 : 0);

    if (mode && mode[0] == 'h' && mode[1] == 'o') {
        int do_err = bu_streq(mode, "hold-err");
        int do_typed = bu_streq(mode, "hold-typed");
        if (do_err) {
            int made = bu_mk_temp_user("kitest", 95, "cat123");
            ser_write("GUI:login-hold setup="); bu_dec((uint32_t)made); ser_write("\n");
        }
        if (!bu_login_open(0, reduced)) {
            ser_write("GUI:login-hold fail open=0\n");
            bu_probe_leave();
            return;
        }
        if (do_err) {
            bu_login_select_uid(95);
            bu_inject_str("wrong");
            gui_inject_key(10);
            bu_login_step();
            bu_login_step();     /* 停在 shake 中段（错误行可见） */
        } else if (do_typed) {
            bu_inject_str("cat123");
            bu_login_step();
            bu_login_step();
        } else {
            bu_login_step();
        }
        ser_write("GUI:login-hold user="); ser_write(s_login_name);
        ser_write(" pwlen="); bu_dec((uint32_t)s_login_pwlen);
        ser_write(" err="); bu_dec((uint32_t)(s_login_err_buf[0] ? 1u : 0u));
        ser_write(" tries="); bu_dec((uint32_t)s_login_tries);
        ser_write(" shake="); bu_dec((uint32_t)s_login_shake_t);
        ser_write(" reduced="); bu_dec((uint32_t)reduced);
        ser_write("\n");
        /* v2.92.3 E10: hold 驻留期必须继续驱动 gui_frame()，否则全局 caret 相位
         * 永不翻转、帧缓冲停在首帧（上轮 screendump 6 帧全同的直接原因）。 */
        for (;;) {
            gui_frame();
            task_sleep_ticks(5);
        }
    }

    /* ---- run：登录交互自检 ---- */
    int all_ok = 1;
    int created_kitest = 0;

    /* v2.91: 种子账户只有内置 system（UID_SYSTEM，空口令，未隐藏）。case 1 用
     * system 验证空口令 Enter 直通；临时带口令账户 kitest 用于错/对口令路径。 */
    user_rec_t *sys = user_by_name("system");
    int c1_ok = 0, c1_pwset = -1, c1_uid = -1;
    if (sys && bu_login_open(1, reduced)) {
        bu_login_select_uid(UID_SYSTEM);
        gui_force_next_frame(); gui_frame();
        gui_inject_key(10);
        c1_ok = (s_login_status == 1 && gui_session_uid() == UID_SYSTEM);
        c1_uid = gui_session_uid();
        bu_login_close();
    }
    c1_pwset = sys ? (user_pw_is_set(sys) ? 1 : 0) : -1;
    bu_pcase("empty-enter", c1_ok);
    ser_write(" ok="); bu_dec((uint32_t)(c1_ok ? 1u : 0u));
    ser_write(" pwset="); bu_dec((uint32_t)(c1_pwset < 0 ? 9 : c1_pwset));
    ser_write(" uid="); bu_dec((uint32_t)(c1_uid < 0 ? 0 : c1_uid));
    ser_write("\n");
    if (!c1_ok) all_ok = 0;

    /* case 2/3: 临时带口令账户 kitest 错口令 → shake → 正确口令 → 会话切换 */
    int made = bu_mk_temp_user("kitest", 95, "cat123");
    if (made) created_kitest = 1;
    int c2_ok = 0, c3_ok = 0, cshake_ok = 0;
    int c2_tries = 0, c2_err = 0, c2_clear = 0, c2_shake = 0, c2_status = 0;
    int c3_uid = -1, c3_status = 0;
    if (made && bu_login_open(1, reduced)) {
        bu_login_select_uid(95);
        gui_force_next_frame(); gui_frame();
        bu_inject_str("wrong");
        gui_inject_key(10);
        c2_status = s_login_status;
        c2_tries = s_login_tries;
        c2_err = s_login_err_buf[0] ? 1 : 0;
        c2_clear = (s_login_pwlen == 0) ? 1 : 0;
        c2_shake = s_login_shake_t;
        c2_ok = (c2_status == 0 && c2_tries == 1 && c2_err == 1 && c2_clear == 1 &&
                 (reduced ? (c2_shake == 0) : (c2_shake == BU_SHAKE_N)));
        bu_pcase("wrong-pw", c2_ok);
        ser_write(" status="); bu_dec((uint32_t)c2_status);
        ser_write(" tries="); bu_dec((uint32_t)c2_tries);
        ser_write(" err="); bu_dec((uint32_t)c2_err);
        ser_write(" cleared="); bu_dec((uint32_t)c2_clear);
        ser_write(" shake="); bu_dec((uint32_t)c2_shake);
        ser_write(" reduced="); bu_dec((uint32_t)reduced);
        ser_write("\n");

        /* shake 收敛：泵步进直到 shake 结束，卡片回正位 */
        int guard = 0;
        while (s_login_shake_t > 0 && guard < 80) {
            bu_login_step();
            task_sleep_ticks(1);
            guard++;
        }
        block *cb = btable_get(s_login_card);
        int settled = (cb && cb->x == s_login_card_x && cb->y == s_login_card_y);
        cshake_ok = (s_login_shake_t == 0 && settled && s_login_status == 0);
        bu_pcase("shake-settle", cshake_ok);
        ser_write(" steps="); bu_dec((uint32_t)guard);
        ser_write(" back="); bu_dec((uint32_t)(settled ? 1u : 0u));
        ser_write(" status="); bu_dec((uint32_t)s_login_status);
        ser_write("\n");

        /* 继续输入应清错误行（清错） */
        bu_inject_str("cat123");
        int err_cleared_on_edit = (s_login_err_buf[0] == 0) ? 1 : 0;
        gui_inject_key(10);
        c3_status = s_login_status;
        c3_uid = gui_session_uid();
        c3_ok = (err_cleared_on_edit == 1 && c3_status == 1 && c3_uid == 95);
        bu_pcase("right-pw", c3_ok);
        ser_write(" ok="); bu_dec((uint32_t)c3_status);
        ser_write(" uid="); bu_dec((uint32_t)(c3_uid < 0 ? 0 : c3_uid));
        ser_write(" edit-clear="); bu_dec((uint32_t)err_cleared_on_edit);
        ser_write("\n");
        bu_login_close();
    } else {
        bu_pcase("wrong-pw", 0); ser_write(" setup=0\n");
        bu_pcase("shake-settle", 0); ser_write("\n");
        bu_pcase("right-pw", 0); ser_write(" setup=0\n");
    }
    if (!c2_ok || !cshake_ok || !c3_ok) all_ok = 0;

    /* case 4: Tab 切换账户往返 */
    int c4_ok = 0, c4_changed = 0, c4_back = 0, c4_users = 0;
    if (bu_login_open(0, reduced)) {
        c4_users = s_login_nacct;
        bu_login_select_uid(UID_SYSTEM);
        char before[24]; bu_copy(before, sizeof(before), s_login_name);
        gui_inject_key(KB_TAB);
        c4_changed = !bu_streq(before, s_login_name);
        for (int i = 1; i < s_login_nacct; i++) gui_inject_key(KB_TAB);
        c4_back = bu_streq(before, s_login_name);
        c4_ok = (c4_users >= 2 && c4_changed && c4_back);
        bu_login_close();
    }
    bu_pcase("tab-switch", c4_ok);
    ser_write(" users="); bu_dec((uint32_t)c4_users);
    ser_write(" changed="); bu_dec((uint32_t)c4_changed);
    ser_write(" roundtrip="); bu_dec((uint32_t)c4_back);
    ser_write("\n");
    if (!c4_ok) all_ok = 0;

    /* 清理：删临时账户，会话回内置 system */
    if (created_kitest) {
        user_del("kitest");
        user_save();
    }
    gui_session_login("system");
    int cok = (gui_session_uid() == UID_SYSTEM);
    bu_pcase("cleanup", cok);
    ser_write(" uid="); bu_dec((uint32_t)gui_session_uid());
    ser_write("\n");

    ser_write("GUI:login probe "); ser_write(all_ok ? "PASS" : "FAIL");
    ser_write(" reduced="); bu_dec((uint32_t)reduced);
    ser_write("\n");
    bu_probe_leave();
}
