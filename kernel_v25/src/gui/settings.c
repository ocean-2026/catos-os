/*
 * settings.c -- 外观设置组件（块子树，规格 §7 组件层）。
 *
 * 左栏分类（本版仅 Appearance）+ 右栏选项区；当前分类高亮。选项只有
 * Style 一组单选：App custom（各块按自身 style 值）/ Calm & soft（舒缓
 * 轻柔：连续曲率圆角、8pt 网格、双层柔和阴影）。
 *
 * 持久化：/etc/style 一行 `style=app|calm`；开机由 gui_style_load() 读取，
 * 运行期切换立即整树标脏重绘。不引入进程 / IPC / 显示服务。
 */
#include "gui/gui.h"
#include "cdeconf.h"
#include "cfg.h"
#include "palette.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "fs.h"
#include "ro_mode.h"
#include "gfx24.h"
#include "mouse.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"
#include "lang.h"       /* i18n 第一刀：标题/关闭按钮 trs 内联对（面板细分项留待下一刀） */

void st_refresh_options(void);
static void st_speed_label(int i);
static void st_mstyle_label(int i);

#define ST_PANEL_W   340
#define ST_PANEL_H   520
#define ST_TITLE_H   24
#define ST_PAD       8
#define ST_PATH      "/etc/style"

static int       st_active;
static block_id  st_root;
/* T-2026-12-06-05 探针：body(Row)/cat(左栏)/opts(右栏) 的几何导出用 */
static block_id  st_body, st_cat_pane, st_opts_pane;
static block_id  st_opt[2];
static char      st_opt_txt[2][24];
static block_id  st_title_blk;      /* B12: 标题文本块 */
static block_id  st_cat_blk;         /* B12: 分类文本块 */
/* v2.83 需求 8：圆角模式选择器（复用同一单选渲染，不另造控件） */
static block_id  st_shape[3];
static char      st_shape_txt[3][24];
#define ST_SHAPE_N 3
static uint32_t  st_inst_id;         /* I2: registry 登记句柄（0 = 未登记） */

/* I2: Accent 预设色板（4 档；自由拾色器不在本刀范围）。 */
#define ST_ACCENT_N 4
static const uint32_t st_accent_rgb[ST_ACCENT_N] = {
    0x4C8DFFu, 0x1E90FFu, 0x3B82F6u, 0xF85149u
};
static const char *const st_accent_hex[ST_ACCENT_N] = {
    "#4c8dff", "#1e90ff", "#3b82f6", "#f85149"
};
static block_id  st_acc[ST_ACCENT_N];

/* GM-2026-12-04-01: mouse group -- speed multiplier radios (1x/2x) and
 * cursor style radios (default outline / pure white).  Live state mirrors the
 * mouse driver cfg layer; clicks apply + persist immediately. */
#define ST_SPEED_N 2
static block_id  st_speed[ST_SPEED_N];
static char      st_speed_txt[ST_SPEED_N][24];
#define ST_MSTYLE_N 2
static block_id  st_mstyle[ST_MSTYLE_N];
static char      st_mstyle_txt[ST_MSTYLE_N][24];

/* B 个性化分组（见文件尾部 st_b_*）。usr 存分组号，z 存选项号。 */
#define ST_THEME_N 3
#define ST_FS_N 3
#define ST_WP_N 3
#define ST_TB_N 3
#define ST_ANIM_N 2
static block_id st_theme[ST_THEME_N];
static block_id st_fs[ST_FS_N];
static block_id st_wp[ST_WP_N];
static block_id st_tb[ST_TB_N];
static block_id st_anim[ST_ANIM_N];
static char st_theme_txt[ST_THEME_N][24];
static char st_fs_txt[ST_FS_N][24];
static char st_wp_txt[ST_WP_N][24];
static char st_tb_txt[ST_TB_N][24];
static char st_anim_txt[ST_ANIM_N][24];
enum ST_BGRP { BGRP_THEME = 0, BGRP_FS, BGRP_WP, BGRP_TB, BGRP_ANIM };

/* 前向声明（定义在文件后段，先被 load/refresh 引用） */
static int    *st_b_state(int grp);
static char   *st_b_txtbuf(int grp, int i);
static int     st_b_n(int grp);
static block_id *st_b_row_arr(int grp);
static void    st_b_label(int grp, int i);
static void    st_b_click(block_id id, int32_t lx, int32_t ly);
static enum gui_token st_theme_token(int t);

static void st_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

/* ---- 风格档位持久化 ------------------------------------------------------- */

static int       style_calm;      /* 0 = App custom，1 = Calm & soft */

static int st_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == 0 && *b == 0;
}

int gui_style_calm(void) { return style_calm; }

void gui_style_load(void) {
    char val[16];
    style_calm = 0;
    int rc = cfg_get(ST_PATH, "style", val, sizeof(val));
    if (rc == 1) {
        style_calm = st_eq(val, "calm");
    } else if (rc == 0) {
        /* 向后兼容：严格 key=value 出现之前的裸值文件，整行 trim 后比较。 */
        char buf[64];
        int n = fs_read_text(ST_PATH, buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[sizeof(buf) - 1] = 0;
            char *p = buf;
            while (*p == ' ' || *p == '\t' || *p == '\r') p++;
            int m = 0;
            char bare[16];
            while (p[m] && p[m] != '\n' && m < 15) { bare[m] = p[m]; m++; }
            bare[m] = 0;
            style_calm = st_eq(bare, "calm");
        }
    }
}

static void st_persist(void) {
    const char *v = style_calm ? "calm" : "app";
    if (cfg_set(ST_PATH, "style", v) != 0)
        ser_write("SETTINGS:style write-fail (session-only)\n");
}

void gui_style_set(int calm) {
    style_calm = calm ? 1 : 0;
    st_persist();
    /* 整树标脏重绘 + 重排（网格归整 / 角档 / 阴影都依赖档位）。 */
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
    layout_run();
    if (st_active) st_refresh_options();
}

/* ---- B: 个性化持久化状态（/etc/cde.conf 经 cfg 层；hive 优先由后端既有口径） ----
 * theme   0=dark 1=light 2=high-contrast（真实联动 gui 令牌）
 * fontsize 0=小 1=默认 2=大（持久化；字号运行期状态暂未联动，见 RESULT）
 * wallpaper 0=无 1=点阵 2=网格（持久化；壁纸暂未联动）
 * taskbar 0=底 1=左 2=右（持久化；任务栏位置暂未联动）
 * anim    1=开 0=关（联动 anim_reduced）
 */
#define ST_CDE_PATH "/etc/cde.conf"
static int g_theme;
static int g_fontsize;
static int g_wallpaper;
static int g_taskbar;
static int g_anim_on;

static int st_key_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static void st_b_load(void) {
    char v[16];
    g_theme = 1; g_fontsize = 1; g_wallpaper = 0; g_taskbar = 0; g_anim_on = 1;

    if (cfg_get(ST_CDE_PATH, "theme", v, sizeof(v)) == 1) {
        if (st_key_eq(v, "dark")) g_theme = 0;
        else if (st_key_eq(v, "light")) g_theme = 1;
        else if (st_key_eq(v, "hc") || st_key_eq(v, "high") || st_key_eq(v, "mono")) g_theme = 2;
    }
    if (cfg_get(ST_CDE_PATH, "fontsize", v, sizeof(v)) == 1) {
        g_fontsize = st_key_eq(v, "small") ? 0 : st_key_eq(v, "large") ? 2 : 1;
    }
    if (cfg_get(ST_CDE_PATH, "wallpaper", v, sizeof(v)) == 1) {
        g_wallpaper = st_key_eq(v, "dots") ? 1 : st_key_eq(v, "grid") ? 2 : 0;
    }
    if (cfg_get(ST_CDE_PATH, "taskbar", v, sizeof(v)) == 1) {
        g_taskbar = st_key_eq(v, "left") ? 1 : st_key_eq(v, "right") ? 2 : 0;
    }
    if (cfg_get(ST_CDE_PATH, "anim", v, sizeof(v)) == 1) {
        g_anim_on = st_key_eq(v, "off") ? 0 : 1;
    }
    /* 打开即按已持久化状态对齐动效开关。 */
    anim_reduced(g_anim_on ? 0 : 1);
    gui_theme_set(st_theme_token(g_theme));
}

static enum gui_token st_theme_token(int t) {
    return t == 0 ? TOK_DARK : t == 1 ? TOK_LIGHT : TOK_HIGH_CONTRAST;
}

static void st_b_apply_theme(void) {
    gui_theme_set(st_theme_token(g_theme));
    cfg_set(ST_CDE_PATH, "theme",
            g_theme == 0 ? "dark" : g_theme == 1 ? "light" : "hc");
}

static uint32_t st_pv_blk;
static char     st_pv_txt[128];

static void st_pv_copy(char *d, int cap, const char *src) {
    int i = 0;
    if (!d || cap < 1) return;
    while (src && src[i] && i < cap - 1) { d[i] = src[i]; i++; }
    d[i] = 0;
}
static void st_pv_cat(char *d, int cap, const char *src) {
    int i = 0, o = 0;
    if (!d || cap < 1) return;
    while (d[i]) i++;
    while (src && src[o] && i + o < cap - 1) { d[i + o] = src[o]; o++; }
    d[i + o] = 0;
}

static void st_pv_refresh(void) {
    if (!st_pv_blk) return;
    block *b = btable_get(st_pv_blk);
    if (!b) return;
    b->text = st_pv_txt;
    gui_mark_dirty(b->id);
}

static void st_b_save_simple(const char *key, const char *val) {
    /* preview mode: the row still responds (session-only), but nothing is
     * persisted and the panel says so. */
    if (ro_mode_active()) {
        ro_mode_block("修改设置 / change setting");
        st_pv_copy(st_pv_txt, (int)sizeof(st_pv_txt), ro_mode_banner());
        st_pv_cat(st_pv_txt, (int)sizeof(st_pv_txt),
                  trs(" (this session only)", "（仅本次会话生效）"));
        st_pv_refresh();
        return;
    }
    if (cfg_set(ST_CDE_PATH, key, val) != 0) {
        ser_write("SETTINGS:write-fail key=");
        ser_write(key ? key : "");
        ser_write("\n");
    }
}

/* ---- 面板规格 ------------------------------------------------------------- */

static blk_spec st_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer; s.z = 0;
    s.visible = 1; s.focusable = 0; s.inert = 0;
    s.role_fg = ROLE_FG; s.role_accent = ROLE_ACCENT;
    if (layer == LAYER_CHROME || layer == LAYER_OVERLAY) s.role_bg = ROLE_BAR;
    else s.role_bg = ROLE_PANEL;
    s.fg = INHERIT_COLOR; s.bg = INHERIT_COLOR; s.accent = INHERIT_COLOR;
    s.scale = 1; s.border_w = border;
    return s;
}

static void st_shape_label(int i) {
    const char *name = (i == 0) ? trs("Square", "直角")
                     : (i == 1) ? trs("Rounded", "圆润")
                                : trs("Smart snap", "智能吸附");
    int o = 0;
    while (*name && o < 23) st_shape_txt[i][o++] = *name++;
    st_shape_txt[i][o] = 0;
}

static void st_option_label(int i) {
    const char *name = (i == 0) ? trs("App custom", "应用自定义")
                                : trs("Calm & soft", "舒缓轻柔");
    int o = 0;
    while (*name && o < 23) st_opt_txt[i][o++] = *name++;
    st_opt_txt[i][o] = 0;
}

/* 08c：单选真图形——16×16 外环（border 色），选中时中心 8×8 内点（accent）。
 * usr 存选项序号；不再用 ASCII "( )"/"(*)" 占位。 */
static void st_radio_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    int idx = (int)(intptr_t)b->usr;
    int sel = (style_calm ? 1 : 0) == idx;
    int x = b->x, y = b->y, w = b->w, h = b->h;
    gui_draw_border(x, y, w, h, tok->border, 1);
    if (sel) {
        int dw = 8, dh = 8;
        int dx = x + (w - dw) / 2, dy = y + (h - dh) / 2;
        gui_fill_rect(dx, dy, dw, dh, tok->accent);
    }
}

void st_refresh_options(void) {
    for (int i = 0; i < ST_SHAPE_N; i++) {
        st_shape_label(i);
        block *sb = btable_get(st_shape[i]);
        if (sb) { sb->text = st_shape_txt[i]; gui_mark_dirty(sb->id); }
    }
    for (int i = 0; i < 2; i++) {
        st_option_label(i);
        block *b = btable_get(st_opt[i]);
        /* 文本变更：选项行固定 160×24 矩形容器，整行标脏（含其子文本叶子）。 */
        if (b) { b->text = st_opt_txt[i]; gui_mark_dirty(b->id); }
    }
    for (int i = 0; i < ST_SPEED_N; i++) {
        st_speed_label(i);
        block *b = btable_get(st_speed[i]);
        if (b) gui_mark_dirty(b->id);
    }
    for (int i = 0; i < ST_MSTYLE_N; i++) {
        st_mstyle_label(i);
        block *b = btable_get(st_mstyle[i]);
        if (b) gui_mark_dirty(b->id);
    }
    for (int g = BGRP_THEME; g <= BGRP_ANIM; g++) {
        for (int i = 0; i < st_b_n(g); i++) {
            st_b_label(g, i);
            block_id *rows = st_b_row_arr(g);
            if (rows[i]) gui_mark_dirty(rows[i]);
        }
    }
}

/* B12: 语言切换同步——标题/分类重解析，选项名复用 st_refresh_options()。 */
void st_lang_sync(void) {
    if (!st_active) return;
    block *t = btable_get(st_title_blk);
    if (t) { t->text = trs("Settings", "设置"); gui_mark_dirty(t->id); }
    block *c = btable_get(st_cat_blk);
    if (c) { c->text = trs("Appearance", "外观"); gui_mark_dirty(c->id); }
    st_refresh_options();
}

/* 圆角模式单选：选中 = gui_desk_shape_mode()；点击即应用 + 持久化 + 整树重绘。 */
static void st_shape_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    int idx = (int)(intptr_t)b->usr;
    int sel = (int)gui_desk_shape_mode() == idx;
    gui_draw_border(b->x, b->y, b->w, b->h, tok->border, 1);
    if (sel) {
        int dw = 8, dh = 8;
        gui_fill_rect(b->x + (b->w - dw) / 2, b->y + (b->h - dh) / 2,
                      dw, dh, tok->accent);
    }
}

static void st_shape_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    uint8_t mode = (uint8_t)b->z;
    gui_desk_set_shape(mode);
    cdeconf_save_shape(mode);
    for (int i = 0; i < ST_SHAPE_N; i++)
        if (st_shape[i]) gui_mark_dirty(st_shape[i]);
    /* 形状档随块创建时落盘，已建块要重解析：整树标脏重绘。 */
    gui_mark_dirty(gui_root_block()->id);
    ser_write("SETTINGS:shape="); st_dec(mode); ser_write("\n");
}

static void st_opt_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    gui_style_set(b->z);
}

/* ---- Accent 色板（I2 第二刀） ------------------------------------------- */

static void st_acc_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    int idx = (int)(intptr_t)b->usr;
    if (idx < 0 || idx >= ST_ACCENT_N) return;
    uint32_t rgb = st_accent_rgb[idx];
    gui_fill_rect(b->x, b->y, b->w, b->h, rgb);
    const struct style *tok = gui_active_style();
    uint32_t cur = 0;
    gui_token_accent(&cur);
    gui_draw_border(b->x, b->y, b->w, b->h,
                    cur == rgb ? tok->fg : tok->border, 1);
}

static void st_acc_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    int idx = (int)b->z;
    if (idx < 0 || idx >= ST_ACCENT_N) return;
    /* preview mode: the swatch still responds (session-only), but nothing is
     * persisted and the panel says so -- aligned with the row save helper. */
    if (ro_mode_active()) {
        ro_mode_block("修改设置 / change setting");
        return;
    }
    uint32_t rgb = st_accent_rgb[idx];
    pal_set_rgb(PAL_ACCENT, rgb);
    gui_token_set_accent(rgb);
    int rc = cdeconf_save_accent(st_accent_hex[idx]);
    for (int i = 0; i < ST_ACCENT_N; i++)
        if (st_acc[i]) gui_mark_dirty(st_acc[i]);
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
    ser_write("IB:cfg-set accent=");
    ser_write(st_accent_hex[idx]);
    ser_write(rc == 0 ? " via=settings-ui" : " via=settings-ui persist=FAILED");
    ser_write("\n");
    ser_write("SETTINGS:accent=");
    ser_write(st_accent_hex[idx]);
    ser_write(" rc=");
    char db[12]; int dm = 0, dv = rc;
    if (dv < 0) { ser_putc('-'); dv = -dv; }
    if (!dv) db[dm++] = '0';
    while (dv) { db[dm++] = (char)('0' + dv % 10); dv /= 10; }
    while (dm) ser_putc(db[--dm]);
    ser_write("\n");
}

/* ---- GM-2026-12-04-01: mouse group ------------------------------------- */

static void st_speed_label(int i) {
    const char *name = (i == 0) ? "1x" : "2x";
    int o = 0;
    while (*name && o < 23) st_speed_txt[i][o++] = *name++;
    st_speed_txt[i][o] = 0;
}

static void st_mstyle_label(int i) {
    const char *name = (i == 0) ? trs("Default", "默认")
                                : trs("Pure white", "纯白");
    int o = 0;
    while (*name && o < 23) st_mstyle_txt[i][o++] = *name++;
    st_mstyle_txt[i][o] = 0;
}

static void st_speed_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    int idx = (int)(intptr_t)b->usr;
    int sel = mouse_cfg_speed() == idx + 1;
    gui_draw_border(b->x, b->y, b->w, b->h, tok->border, 1);
    if (sel) {
        int dw = 8, dh = 8;
        gui_fill_rect(b->x + (b->w - dw) / 2, b->y + (b->h - dh) / 2,
                      dw, dh, tok->accent);
    }
}

static void st_mstyle_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    int idx = (int)(intptr_t)b->usr;
    int sel = mouse_cfg_style() == idx;
    gui_draw_border(b->x, b->y, b->w, b->h, tok->border, 1);
    if (sel) {
        int dw = 8, dh = 8;
        gui_fill_rect(b->x + (b->w - dw) / 2, b->y + (b->h - dh) / 2,
                      dw, dh, tok->accent);
    }
}

static void st_speed_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    int idx = (int)b->z;
    mouse_cfg_set_speed(idx + 1);
    for (int i = 0; i < ST_SPEED_N; i++)
        if (st_speed[i]) gui_mark_dirty(st_speed[i]);
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
}

static void st_mstyle_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    int idx = (int)b->z;
    mouse_cfg_set_style(idx);
    for (int i = 0; i < ST_MSTYLE_N; i++)
        if (st_mstyle[i]) gui_mark_dirty(st_mstyle[i]);
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
}

/* ---- B 个性化分组：通用单选（usr=分组号，z=选项号） ------------------------ */

static int *st_b_state(int grp) {
    switch (grp) {
        case BGRP_THEME: return &g_theme;
        case BGRP_FS:    return &g_fontsize;
        case BGRP_WP:    return &g_wallpaper;
        case BGRP_TB:    return &g_taskbar;
        case BGRP_ANIM:  return &g_anim_on;
    }
    return &g_theme;
}

static char *st_b_txtbuf(int grp, int i) {
    switch (grp) {
        case BGRP_THEME: return st_theme_txt[i];
        case BGRP_FS:    return st_fs_txt[i];
        case BGRP_WP:    return st_wp_txt[i];
        case BGRP_TB:    return st_tb_txt[i];
        case BGRP_ANIM:  return st_anim_txt[i];
    }
    return st_theme_txt[i];
}

static void st_b_label(int grp, int i) {
    const char *name = 0;
    switch (grp) {
        case BGRP_THEME:
            name = (i == 0) ? trs("Dark", "深色")
                 : (i == 1) ? trs("Light", "浅色")
                            : trs("High contrast", "高对比");
            break;
        case BGRP_FS:
            name = (i == 0) ? trs("Small", "小")
                 : (i == 1) ? trs("Default", "默认")
                            : trs("Large", "大");
            break;
        case BGRP_WP:
            name = (i == 0) ? trs("None", "无")
                 : (i == 1) ? trs("Dots", "点阵")
                            : trs("Grid", "网格");
            break;
        case BGRP_TB:
            name = (i == 0) ? trs("Bottom", "底部")
                 : (i == 1) ? trs("Left", "左侧")
                            : trs("Right", "右侧");
            break;
        case BGRP_ANIM:
            name = (i == 0) ? trs("Off", "关闭")
                            : trs("On", "开启");
            break;
    }
    char *out = st_b_txtbuf(grp, i);
    int o = 0;
    while (name && *name && o < 23) out[o++] = *name++;
    out[o] = 0;
}

static void st_b_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    int grp = (int)(intptr_t)b->usr;
    int idx = (int)b->z;
    int sel = *st_b_state(grp) == idx;
    gui_draw_border(b->x, b->y, b->w, b->h, tok->border, 1);
    if (sel) {
        int dw = 8, dh = 8;
        gui_fill_rect(b->x + (b->w - dw) / 2, b->y + (b->h - dh) / 2,
                      dw, dh, tok->accent);
    }
}

static block_id *st_b_row_arr(int grp) {
    switch (grp) {
        case BGRP_THEME: return st_theme;
        case BGRP_FS:    return st_fs;
        case BGRP_WP:    return st_wp;
        case BGRP_TB:    return st_tb;
        case BGRP_ANIM:  return st_anim;
    }
    return st_theme;
}

static int st_b_n(int grp) {
    switch (grp) {
        case BGRP_THEME: return ST_THEME_N;
        case BGRP_FS:    return ST_FS_N;
        case BGRP_WP:    return ST_WP_N;
        case BGRP_TB:    return ST_TB_N;
        case BGRP_ANIM:  return ST_ANIM_N;
    }
    return 2;
}

static void st_b_build_group(block_id parent, int grp,
                             const char *en, const char *zh) {
    blk_spec cat = st_panel(LAYER_WORK, 160, 16, 0);
    cat.role_fg = ROLE_ACCENT;
    b_text(parent, &cat, trs(en, zh));
    block_id *rows = st_b_row_arr(grp);
    int n = st_b_n(grp);
    for (int i = 0; i < n; i++) {
        st_b_label(grp, i);
        blk_spec row = st_panel(LAYER_WORK, 160, 20, 1);
        row.on_click = st_b_click;
        row.z = (int32_t)i;
        row.gap = ST_PAD;
        rows[i] = b_row(parent, &row);
        blk_spec rad = st_panel(LAYER_WORK, 16, 16, 0);
        rad.role_bg = ROLE_NONE; rad.bg = INHERIT_COLOR;
        rad.render = st_b_render;
        rad.usr = (void *)(intptr_t)grp;
        b_rect(rows[i], &rad);
        b_text(rows[i], 0, st_b_txtbuf(grp, i));
    }
}

static void st_b_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    int grp = (int)(intptr_t)b->usr;
    int i = (int)b->z;
    int *st = st_b_state(grp);
    *st = i;
    switch (grp) {
        case BGRP_THEME:
            st_b_apply_theme();
            break;
        case BGRP_FS:
            st_b_save_simple("fontsize", i == 0 ? "small" : i == 2 ? "large" : "default");
            break;
        case BGRP_WP:
            st_b_save_simple("wallpaper", i == 1 ? "dots" : i == 2 ? "grid" : "none");
            break;
        case BGRP_TB:
            st_b_save_simple("taskbar", i == 1 ? "left" : i == 2 ? "right" : "bottom");
            break;
        case BGRP_ANIM:
            anim_reduced(i == 0 ? 1 : 0);
            st_b_save_simple("anim", i == 1 ? "on" : "off");
            break;
    }
    block_id *rows = st_b_row_arr(grp);
    for (int k = 0; k < st_b_n(grp); k++)
        if (rows[k]) gui_mark_dirty(rows[k]);
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
}

/* 读回值探针：UI:theme=.. accent=.. font=.. round=.. anim=.. */
static const char *st_b_theme_name(int t) {
    return t == 0 ? "dark" : t == 1 ? "light" : "hc";
}

static void st_b_readback(void) {
    uint32_t acc = 0;
    gui_token_accent(&acc);
    ser_write("UI:theme=");
    ser_write(st_b_theme_name(g_theme));
    ser_write(" accent=");
    ser_write(pal_hex(PAL_ACCENT));
    ser_write(" font=");
    ser_write(g_fontsize == 0 ? "small" : g_fontsize == 2 ? "large" : "default");
    ser_write(" round=");
    st_dec(gui_desk_shape_mode());
    ser_write(" anim=");
    ser_write(g_anim_on ? "on" : "off");
    ser_write("\n");
}

/* 探针：无头打开设置，回贴当前个性化持久化值（不改动）。 */
void gui_probe_settings_ui(void) {
    gui_begin();
    gui_settings_open();
    layout_run();
    st_b_readback();
    gui_settings_close();
    gui_end();
}

/* 探针：无头打开设置，点击第 grp 组第 i 项，回贴读回值。 */
void gui_probe_settings_b(int grp, int i) {
    gui_begin();
    gui_settings_open();
    layout_run();
    block_id *rows = st_b_row_arr(grp);
    if (rows && rows[i]) {
        block *b = btable_get(rows[i]);
        if (b) {
            gui_inject_press(b->x + b->w / 2, b->y + b->h / 2);
            gui_inject_release();
        }
    }
    gui_frame();
    st_b_readback();
    gui_settings_close();
    gui_end();
}

/* 探针：无头打开 Settings，按需点击速度档 / 样式档，回贴鼠标 cfg 状态。 */
void gui_probe_settings_mouse(int speed, int style) {
    gui_begin();
    gui_settings_open();
    layout_run();
    if (speed >= 1 && speed <= ST_SPEED_N && st_speed[speed - 1]) {
        block *b = btable_get(st_speed[speed - 1]);
        if (b) gui_inject_press(b->x + b->w / 2, b->y + b->h / 2);
        gui_inject_release();
    }
    if (style >= 0 && style < ST_MSTYLE_N && st_mstyle[style]) {
        block *b = btable_get(st_mstyle[style]);
        if (b) gui_inject_press(b->x + b->w / 2, b->y + b->h / 2);
        gui_inject_release();
    }
    gui_frame();
    ser_write("SETTINGS:mouse-probe speed=");
    st_dec((uint32_t)mouse_cfg_speed());
    ser_write(" style=");
    ser_write(mouse_cfg_style() ? "white" : "default");
    ser_write("\n");
    gui_settings_close();
    gui_end();
}

/* 探针：无头打开 Settings，点击第 idx 个色板，回贴当前令牌 accent。 */
void gui_probe_settings_accent(int idx) {
    gui_begin();
    gui_settings_open();
    layout_run();
    if (idx >= 0 && idx < ST_ACCENT_N && st_acc[idx]) {
        block *b = btable_get(st_acc[idx]);
        if (b) {
            gui_inject_press(b->x + b->w / 2, b->y + b->h / 2);
            gui_inject_release();
        }
    }
    gui_frame();
    ser_write("SETTINGS:accent-probe idx=");
    char db[12]; int dm = 0, dv = idx < 0 ? 0 : idx;
    if (!dv) db[dm++] = '0';
    while (dv) { db[dm++] = (char)('0' + dv % 10); dv /= 10; }
    while (dm) ser_putc(db[--dm]);
    ser_write(" rgb=");
    ser_write(pal_hex(PAL_ACCENT));
    ser_write("\n");
    gui_settings_close();
    gui_end();
}

static void st_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    gui_settings_close();
}

/* 点击窗口：设置面板无键盘钩子，只 raise 置前并清掉前一组件钩子（不吞键，
 * 也不让背后已切走的组件继续收键）。 */
static void st_root_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (!st_active) return;
    gui_raise_to_front(st_root);
    gui_set_key_hook(0, 0);
    ser_write("FOCUS:kind=settings idx=0\n");
}

void gui_settings_close(void) {
    if (!st_active) return;
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(st_root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    if (st_inst_id) {
        inst_unregister(st_inst_id);
        st_inst_id = 0;
        ser_write("SETTINGS:inst=0\n");
    }
    if (st_root) { b_remove(st_root); st_root = 0; }
    st_opt[0] = st_opt[1] = 0;
    for (int i = 0; i < ST_ACCENT_N; i++) st_acc[i] = 0;
    for (int i = 0; i < ST_SPEED_N; i++) st_speed[i] = 0;
    for (int i = 0; i < ST_MSTYLE_N; i++) st_mstyle[i] = 0;
    for (int i = 0; i < ST_THEME_N; i++) st_theme[i] = 0;
    for (int i = 0; i < ST_FS_N; i++)    st_fs[i] = 0;
    for (int i = 0; i < ST_WP_N; i++)    st_wp[i] = 0;
    for (int i = 0; i < ST_TB_N; i++)    st_tb[i] = 0;
    for (int i = 0; i < ST_ANIM_N; i++)  st_anim[i] = 0;
    st_title_blk = st_cat_blk = 0;
    st_body = st_cat_pane = st_opts_pane = 0;
    st_active = 0;
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

void gui_settings_open(void) {
    gui_settings_close();
    st_b_load();

    block_id root_id = gui_root_block()->id;
    blk_spec root = st_panel(LAYER_WORK, ST_PANEL_W, ST_PANEL_H, 1);
    root.pad_l = ST_PAD; root.pad_r = ST_PAD;
    root.pad_t = ST_PAD; root.pad_b = ST_PAD;
    root.gap = ST_PAD;
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;   /* v2.83 需求 3：标题带拖动 */
    root.on_click = st_root_click;
    st_root = b_column(root_id, &root);
    block *pr = btable_get(st_root);
    gui_set_pos(pr, 140, 64);
    pr->st.corner_radius = 16;   /* §16.1 外框 r16 */

    /* 标题条：统一 helper。v2.83 T-2026-12-06-10：可缩放窗一律三键
     * （原先 with_min=0，settings 右上角只有两个按钮，与其它窗不一致）。 */
    blk_spec title = st_panel(LAYER_WORK, ST_PANEL_W - ST_PAD * 2, ST_TITLE_H, 0);
    gui_tbar_t tbar;
    gui_tbar_build(st_root, &title, trs("Settings", "设置"),
                   st_close_click, 0, 1, &tbar);
    st_title_blk = tbar.text;

    /* 主体：左栏分类 + 右栏选项。
     * v3 贴底第一层：body 在 root column 里 grow=1 吸收纵向剩余高度，横向 STRETCH
     * 跟随窗口宽度（窗口拉高/拉宽后主体跟着长，而不是停在打开时的尺寸）。 */
    blk_spec body = st_panel(LAYER_WORK, ST_PANEL_W - ST_PAD * 2,
                             ST_PANEL_H - ST_TITLE_H - ST_PAD * 2, 0);
    body.gap = ST_PAD;
    body.grow = 1;
    body.align_cross = XALN_STRETCH;
    block_id body_id = b_row(st_root, &body);
    st_body = body_id;

    blk_spec cat = st_panel(LAYER_WORK, 96, 0, 0);
    cat.role_bg = ROLE_BAR; cat.bg = INHERIT_COLOR;
    cat.pad_l = ST_PAD;    /* 08b：左内边距，首字母不被切 */
    cat.align_cross = XALN_STRETCH;   /* 第二层：body 交叉轴（高）跟随，左栏底色铺到底 */
    block_id cat_id = b_column(body_id, &cat);
    st_cat_pane = cat_id;
    blk_spec cat_row = st_panel(LAYER_WORK, 96, 24, 0);
    cat_row.role_fg = ROLE_ACCENT;
    st_cat_blk = b_text(cat_id, &cat_row, trs("Appearance", "外观"));

    blk_spec opts = st_panel(LAYER_WORK, 0, 0, 0);
    opts.gap = ST_PAD;
    opts.grow = 1;                     /* 右栏吃掉 body 横向剩余宽度 */
    opts.align_cross = XALN_STRETCH;   /* 与 cat 同高，交叉轴跟随 body */
    block_id opts_id = b_column(body_id, &opts);
    st_opts_pane = opts_id;
    for (int i = 0; i < 2; i++) {
        st_option_label(i);
        blk_spec row = st_panel(LAYER_WORK, 160, 24, 1);
        row.on_click = st_opt_click;
        row.z = (int32_t)i;
        row.gap = ST_PAD;
        st_opt[i] = b_row(opts_id, &row);

        blk_spec rad = st_panel(LAYER_WORK, 16, 16, 0);
        rad.role_bg = ROLE_NONE; rad.bg = INHERIT_COLOR;
        rad.render = st_radio_render;
        rad.usr = (void *)(intptr_t)i;
        b_rect(st_opt[i], &rad);

        b_text(st_opt[i], 0, st_opt_txt[i]);
    }

    /* v2.83 需求 8：圆角模式分组（同一单选控件，仅多一组）。 */
    blk_spec sh_cat = st_panel(LAYER_WORK, 160, 16, 0);
    sh_cat.role_fg = ROLE_ACCENT;
    b_text(opts_id, &sh_cat, trs("Corners", "圆角"));
    for (int i = 0; i < ST_SHAPE_N; i++) {
        st_shape_label(i);
        blk_spec row = st_panel(LAYER_WORK, 160, 20, 1);
        row.on_click = st_shape_click;
        row.z = (int32_t)i;
        row.gap = ST_PAD;
        st_shape[i] = b_row(opts_id, &row);
        blk_spec rad = st_panel(LAYER_WORK, 16, 16, 0);
        rad.role_bg = ROLE_NONE; rad.bg = INHERIT_COLOR;
        rad.render = st_shape_render;
        rad.usr = (void *)(intptr_t)i;
        b_rect(st_shape[i], &rad);
        b_text(st_shape[i], 0, st_shape_txt[i]);
    }

    /* I2: Accent 色板分组（4 预设；选中标记 = 前景色描边）。 */
    blk_spec acc_cat = st_panel(LAYER_WORK, 160, 16, 0);
    acc_cat.role_fg = ROLE_ACCENT;
    b_text(opts_id, &acc_cat, trs("Accent", "强调色"));
    blk_spec acc_row = st_panel(LAYER_WORK, 0, 24, 0);
    acc_row.gap = ST_PAD;
    block_id acc_row_id = b_row(opts_id, &acc_row);
    for (int i = 0; i < ST_ACCENT_N; i++) {
        blk_spec row = st_panel(LAYER_WORK, 24, 24, 1);
        row.on_click = st_acc_click;
        row.z = (int32_t)i;
        st_acc[i] = b_row(acc_row_id, &row);
        blk_spec sw = st_panel(LAYER_WORK, 24, 24, 0);
        sw.role_bg = ROLE_NONE; sw.bg = INHERIT_COLOR;
        sw.render = st_acc_render;
        sw.usr = (void *)(intptr_t)i;
        b_rect(st_acc[i], &sw);
    }

    /* GM-2026-12-04-01: Mouse group: speed multiplier + cursor style. */
    blk_spec ms_cat = st_panel(LAYER_WORK, 160, 16, 0);
    ms_cat.role_fg = ROLE_ACCENT;
    b_text(opts_id, &ms_cat, trs("Mouse", "鼠标"));
    for (int i = 0; i < ST_SPEED_N; i++) {
        st_speed_label(i);
        blk_spec row = st_panel(LAYER_WORK, 160, 20, 1);
        row.on_click = st_speed_click;
        row.z = (int32_t)i;
        row.gap = ST_PAD;
        st_speed[i] = b_row(opts_id, &row);
        blk_spec rad = st_panel(LAYER_WORK, 16, 16, 0);
        rad.role_bg = ROLE_NONE; rad.bg = INHERIT_COLOR;
        rad.render = st_speed_render;
        rad.usr = (void *)(intptr_t)i;
        b_rect(st_speed[i], &rad);
        b_text(st_speed[i], 0, st_speed_txt[i]);
    }
    for (int i = 0; i < ST_MSTYLE_N; i++) {
        st_mstyle_label(i);
        blk_spec row = st_panel(LAYER_WORK, 160, 20, 1);
        row.on_click = st_mstyle_click;
        row.z = (int32_t)i;
        row.gap = ST_PAD;
        /* 贴底第二层：opts column 内最后一组锚底（ANC_B），窗口拉高后
         * 选项区最后一行压在主体底边，与 body/cat 的 STRETCH 同时成立才贴底。 */
        if (i == ST_MSTYLE_N - 1) row.anchor = ANC_B;
        st_mstyle[i] = b_row(opts_id, &row);
        blk_spec rad = st_panel(LAYER_WORK, 16, 16, 0);
        rad.role_bg = ROLE_NONE; rad.bg = INHERIT_COLOR;
        rad.render = st_mstyle_render;
        rad.usr = (void *)(intptr_t)i;
        b_rect(st_mstyle[i], &rad);
        b_text(st_mstyle[i], 0, st_mstyle_txt[i]);
    }

    /* I2: register with the shared instance table so taskbar / focus routing /
     * probes can see Settings.  Modal panel: no taskbar slot, no key hook. */
    st_b_build_group(opts_id, BGRP_THEME, "Theme", "主题");
    st_b_build_group(opts_id, BGRP_FS, "Font size", "字号");
    st_b_build_group(opts_id, BGRP_WP, "Wallpaper", "壁纸");
    st_b_build_group(opts_id, BGRP_TB, "Taskbar", "任务栏");
    st_b_build_group(opts_id, BGRP_ANIM, "Animation", "动画");

    /* install-line: a persistent line in the panel that says the session
     * is read-only -- the visible half of "看得见、点得动、留不下". */
    if (ro_mode_active()) {
        blk_spec pv = st_panel(LAYER_CONTENT, 300, 20, 0);
        pv.role_bg = ROLE_NONE;
        pv.role_fg = ROLE_ACCENT;
        st_pv_copy(st_pv_txt, (int)sizeof(st_pv_txt), ro_mode_banner());
        st_pv_blk = b_text(opts_id, &pv, st_pv_txt);
        ser_write("SETTINGS:preview-banner=1\n");
    }

    st_inst_id = inst_register(INST_KIND_SET, st_root,
                               trs("Settings", "设置"), 0, 0);
    ser_write("SETTINGS:inst="); st_dec(st_inst_id);
    ser_write(" kind=settings\n");

    st_active = 1;
    layout_run();
    /* 2026-12-10：打开即聚焦。原实现只 raise 不激活——active/键盘钩子/标题高亮
     * 都留在上一个窗口，页面上看就是"设置窗开着，焦点却在别的窗"。 */
    gui_focus_set(st_inst_id);
}

/* 08d：上报根框(i=-1)与选项行(i=0/1) bbox，供行框两两不相交断言。 */
void st_layout_rects(int i, int *x, int *y, int *w, int *h) {
    block *b = (i < 0) ? btable_get(st_root) : btable_get(st_opt[i]);
    if (!b) { if (x) *x = 0; if (y) *y = 0; if (w) *w = 0; if (h) *h = 0; return; }
    if (x) *x = b->x; if (y) *y = b->y; if (w) *w = b->w; if (h) *h = b->h;
}

/* 探针：贴底判据用——最后一行（Mouse 组末项）的 y/h 与主体底边对照。
 * 只读导出，不改任何几何；i=0 取选项区末行，i=1 取左栏分类块。 */
void st_probe_rects(int i, int *x, int *y, int *w, int *h) {
    block *b = 0;
    if (i < 0) b = btable_get(st_root);             /* 2026-12-10：-1 = 窗口根（穿层探针用） */
    else if (i == 0) b = btable_get(st_mstyle[ST_MSTYLE_N - 1]);
    else if (i == 1) b = btable_get(st_opt[0]);
    else if (i == 2) b = btable_get(st_body);       /* T-06-05：body（ROW） */
    else if (i == 3) b = btable_get(st_cat_pane);   /* 左栏 column */
    else if (i == 4) b = btable_get(st_opts_pane);  /* 右栏 column */
    if (!b) { if (x) *x = 0; if (y) *y = 0; if (w) *w = 0; if (h) *h = 0; return; }
    if (x) *x = b->x; if (y) *y = b->y; if (w) *w = b->w; if (h) *h = b->h;
}

int gui_settings_active(void) { return st_active; }
