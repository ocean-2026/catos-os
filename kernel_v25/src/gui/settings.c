/*
 * settings.c -- 设置组件（块子树，规格 §7 组件层）。
 *
 * WinUI NavigationView 与 macOS 系统设置原型融合后的结构：
 *   - 标题条 32px：左侧三枚品牌圆点 + 居中标题；右侧关闭钮。
 *   - 主体 = 左侧导航栏（220：搜索框 + 用户卡 + 四个页面条目）+ 右侧内容视口
 *     （OVF_SCROLL，卡片式分组；内容超高走内核标准滚动条）。
 *   - 五个页面：通用 / 个性化 / 通知 / 隐私 / 关于。
 *     v2.92：个性化页提供三套主题包（原本 / 小清新 / 上游），点击即应用并持久化
 *     到 /etc/desk.cfg 的 skin= 键；明暗模式与强调色微调仅对「原本的主题」生效。
 *
 * 持久化沿用既有 cfg 层（/etc/style 与 /etc/cde.conf），不另造配置系统；
 * 只读（preview）会话降级为内存态 + 提示，不崩、不假成功。
 * 不引入进程 / IPC / 显示服务；没有窗口系统，只有块树。
 */
#include "gui/gui.h"
#include "gui/tokens.h"
#include "gui_int.h"
#include "cdeconf.h"
#include "cfg.h"
#include "palette.h"
#include "fs.h"
#include "ro_mode.h"
#include "user.h"
#include "gfx24.h"
#include "mouse.h"
#include "serial_log.h"
#include "lang.h"
#include "keyboard.h"
#include "display.h"
#include "catos_version.h"
#include "kstring.h"
#include "kvheap.h"
#include <stdint.h>
#include <stddef.h>

/* ---- 几何常量（原型 800×600） --------------------------------------------- */
#define ST_WIN_W     800
#define ST_WIN_H     600
#define ST_TITLE_H   32
#define ST_BODY_H    (ST_WIN_H - ST_TITLE_H)
#define ST_SIDE_W    220
#define ST_CONTENT_W (ST_WIN_W - ST_SIDE_W)
#define ST_PATH      "/etc/style"
#define ST_CDE_PATH  "/etc/cde.conf"

enum { PAGE_GENERAL = 0, PAGE_PERSONAL, PAGE_NOTIF, PAGE_PRIVACY, PAGE_ABOUT, PAGE_N };
#define ST_NAV_N 5

/* ---- 前向声明 --------------------------------------------------------------- */
static void st_toggle_click(block_id id, int32_t lx, int32_t ly);
static void st_combo_click(block_id id, int32_t lx, int32_t ly);
static void st_nav_click(block_id id, int32_t lx, int32_t ly);
static void st_adv_toggle(block_id id, int32_t lx, int32_t ly);
static void st_reset_click(block_id id, int32_t lx, int32_t ly);
static void st_notif_master_click(block_id id, int32_t lx, int32_t ly);
static void st_policy_click(block_id id, int32_t lx, int32_t ly);
static void st_viewer_close(block_id id, int32_t lx, int32_t ly);
static void st_acc_click(block_id id, int32_t lx, int32_t ly);
static void st_close_click(block_id id, int32_t lx, int32_t ly);
static void st_root_click(block_id id, int32_t lx, int32_t ly);
static void st_glass_toggle_click(block_id id, int32_t lx, int32_t ly);
static void st_rebuild_content(void);
static int  st_key(int code, void *ud);
static void st_search_change(block_id id, const char *text);
static void st_dot_render(block_id id);
static void st_user_icon_render(block_id id);
static void st_skin_click(block_id id, int32_t lx, int32_t ly);
static void st_skin_prev_render(block_id id);
static void st_nav_style(block *n, int sel);

/* ---- 持久化状态 ------------------------------------------------------------- */
static int       st_active;
static block_id  st_root;
static block_id  st_body;
static block_id  st_side;
static block_id  st_view;          /* 内容 OVF_SCROLL 视口 */
static block_id  st_title_blk;
static block_id  st_inst_id;
static block_id  st_viewer;
static block_id  st_pv_blk;
static block_id  st_search_input;
static block_id  st_banner_row, st_sound_row;
static block_id  st_nav[ST_NAV_N];

static int       st_page;
static int       skin_sel;         /* v2.92 个性化：当前主题包 0=classic 1=fresh 2=upstream */
static int       st_glass_on;      /* v2.92.5 液态玻璃设置页（默认开；/etc/style glass=on/off） */
static int       st_pending_skin;  /* 切主题后下一帧重开窗口（点击派发中不能直接 close） */
static int       st_open_page;     /* 重开时恢复的页（用后清零） */
static char      st_search[32];
static char      st_pv_txt[128];
static char      st_viewer_kind[16];
static int       st_advanced_open;

/* T-2026-12-12-07：设置窗路径打点状态（open/close/resize/scroll）。 */
static int32_t   st_last_w, st_last_h, st_last_sy;
static int       st_open_probe;

static void st_dec(uint32_t v);   /* 定义在下方工具区，先声明供打点使用 */

/* 一行路径打点：w/h + surface 池 + 内核堆，同时写崩溃环（tag 首字母）。 */
static void st_path_probe(const char *what) {
    block *r = btable_get(st_root);
    if (!r) return;
    ser_write("ST:path="); ser_write(what);
    ser_write(" w="); st_dec((uint32_t)r->w);
    ser_write(" h="); st_dec((uint32_t)r->h);
    ser_write(" pool="); st_dec(surf_pool_bytes());
    ser_write(" heap="); st_dec(kvheap_inuse_bytes());
    ser_write("\n");
    crash_note(what[0] == 'o' ? 'O' : what[0] == 'c' ? 'C'
             : what[0] == 'r' ? 'R' : 'S',
               r->w, r->h, (int32_t)surf_pool_bytes());
}

/* 每帧：首次布局后打 open；几何变化打 resize；视口滚动打 scroll；
 * 并把窗口上下文（id/几何/池/堆）喂给崩溃环，异常入口直接可读。 */
void gui_settings_frame_tick(void) {
    if (!st_active) return;
    if (st_pending_skin) {
        /* v2.92：主题包切换后整窗按新令牌/新窗控样式重建（下帧再开，避免在
         * 输入派发栈里释放正在被引用的块）。 */
        st_pending_skin = 0;
        st_open_page = st_page;
        gui_settings_close();
        gui_settings_open();
        return;
    }
    block *r = btable_get(st_root);
    if (!r) return;
    if (st_open_probe && r->w > 0 && r->h > 0) {
        st_open_probe = 0;
        st_last_w = r->w; st_last_h = r->h;
        st_path_probe("open");
    } else if (!st_open_probe &&
               (r->w != st_last_w || r->h != st_last_h)) {
        st_last_w = r->w; st_last_h = r->h;
        st_path_probe("resize");
    }
    block *v = btable_get(st_view);
    if (v && v->scroll_y != st_last_sy) {
        st_last_sy = v->scroll_y;
        st_path_probe("scroll");
    }
    crash_set_win(st_root, (uint32_t)r->w, (uint32_t)r->h,
                  surf_pool_bytes(), kvheap_inuse_bytes());
}

/* 外观 / 个性化。 */
static int       style_calm;       /* /etc/style style: app/calm */
static int       theme_mode;       /* 0=跟随系统 1=浅色 2=深色 */
static int       iconsize;         /* 0=小 1=中 2=大（/etc/style iconsize） */
static int       tint_on;          /* 允许在墙纸中染色（/etc/style tint） */
static int       g_fontsize;       /* 0=小 1=默认 2=大 */
static int       g_anim_on;        /* 1=开 0=关 */
static int       lang_pref;        /* 0=en 1=zh */

/* 通知 / 隐私。 */
static int       notif_on, banner_on, sound_on;
static int       telemetry, personalize;

/* 高级项。 */
static int       experimental, devmode, startlog;

static int       accent_idx;

static const char *st_nav_en[ST_NAV_N] = { "General", "Personalization", "Notifications", "Privacy", "About" };
static const char *st_nav_zh[ST_NAV_N] = { "通用", "个性化", "通知", "隐私", "关于" };

/* ---- 小工具 ----------------------------------------------------------------- */

static void st_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

static void st_copy(char *d, int cap, const char *src) {
    int i = 0;
    if (!d || cap < 1) return;
    while (src && src[i] && i < cap - 1) { d[i] = src[i]; i++; }
    d[i] = 0;
}

static void st_cat(char *d, int cap, const char *src) {
    int i = 0, o = 0;
    if (!d || cap < 1) return;
    while (d[i]) i++;
    while (src && src[o] && i + o < cap - 1) { d[i + o] = src[o]; o++; }
    d[i + o] = 0;
}

static int st_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == 0 && *b == 0;
}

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

/* 落盘：只读会话拦截，内存态保留并提示；失败打串口不假成功。 */
static void st_save_kv(const char *path, const char *key, const char *val) {
    if (ro_mode_active()) {
        ro_mode_block("修改设置 / change setting");
        st_copy(st_pv_txt, (int)sizeof(st_pv_txt), ro_mode_banner());
        st_cat(st_pv_txt, (int)sizeof(st_pv_txt),
               trs(" (this session only)", "（仅本次会话生效）"));
        if (st_pv_blk) {
            block *pb = btable_get(st_pv_blk);
            if (pb) { pb->text = st_pv_txt; gui_mark_dirty(pb->id); }
        }
        return;
    }
    if (cfg_set(path, key, val) != 0) {
        ser_write("SETTINGS:write-fail key=");
        ser_write(key ? key : "");
        ser_write("\n");
    }
}

int gui_style_calm(void) { return style_calm; }

/* ---- 装载 ------------------------------------------------------------------- */

void gui_style_load(void) {
    char val[16];
    style_calm = 0;
    if (cfg_get(ST_PATH, "style", val, sizeof(val)) == 1)
        style_calm = st_eq(val, "calm");
}

/* v2.88：动画偏好（设置页「动画」开关，落 /etc/cde.conf 的 anim=on|off）。
 * 开机动画/登录界面在 gui_demo_build 之前就要判 reduced-motion，故单独暴露
 * 只读入口；缺省（无键）视为开启。 */
/* v2.91.1: 图标大小 / 字号偏好导出给桌面与文本排版层消费（此前是 file-static 摆设）。 */
int gui_pref_iconsize(void) { return iconsize; }
int gui_pref_fontsize(void) { return g_fontsize; }

/* v2.92.3 E1 实测入口：运行时切换字号/图标档位（与设置页 combo 点击同一状态与重建路径，
 * 不落盘，供 headless 探针前后对比像素）。font/icon 传 -1 表示不改。 */
void gui_probe_pref_set(int font, int icon) {
    if (font >= 0 && font <= 2) g_fontsize = font;
    if (icon >= 0 && icon <= 2) iconsize = icon;
    gui_desktop_icons_rebuild();
    gui_repaint_all();
    gui_force_next_frame();
    ser_write("E1:set font="); st_dec((uint32_t)g_fontsize);
    ser_write(" icon="); st_dec((uint32_t)iconsize);
    ser_write("\n");
}

int gui_anim_pref_on(void) {
    char v[16];
    if (cfg_get(ST_CDE_PATH, "anim", v, sizeof(v)) == 1)
        return !st_key_eq(v, "off");
    return 1;
}

void gui_style_set(int calm) {
    style_calm = calm ? 1 : 0;
    st_save_kv(ST_PATH, "style", style_calm ? "calm" : "app");
    gui_mark_dirty(gui_root_block()->id);
    gui_repaint_all();
}

static void st_load(void) {
    char v[16];
    theme_mode = 0; iconsize = 1; tint_on = 1;
    g_fontsize = 1; g_anim_on = 1;
    notif_on = 1; banner_on = 1; sound_on = 1;
    telemetry = 0; personalize = 0;
    experimental = 0; devmode = 0; startlog = 0;

    lang_pref = lang_get() == LANG_ZH ? 1 : 0;

    if (cfg_get(ST_PATH, "iconsize", v, sizeof(v)) == 1)
        iconsize = st_key_eq(v, "small") ? 0 : st_key_eq(v, "large") ? 2 : 1;
    if (cfg_get(ST_PATH, "tint", v, sizeof(v)) == 1)
        tint_on = !st_key_eq(v, "off");
    /* v2.92.5 液态玻璃设置页：默认开；/etc/style glass=off 切回普通面板样式。 */
    st_glass_on = 1;
    if (cfg_get(ST_PATH, "glass", v, sizeof(v)) == 1)
        st_glass_on = !st_key_eq(v, "off");

    if (cfg_get(ST_CDE_PATH, "theme", v, sizeof(v)) == 1) {
        if (st_key_eq(v, "light")) theme_mode = 1;
        else if (st_key_eq(v, "dark")) theme_mode = 2;
        else theme_mode = 0;
    }
    if (cfg_get(ST_CDE_PATH, "fontsize", v, sizeof(v)) == 1)
        g_fontsize = st_key_eq(v, "small") ? 0 : st_key_eq(v, "large") ? 2 : 1;
    if (cfg_get(ST_CDE_PATH, "anim", v, sizeof(v)) == 1)
        g_anim_on = !st_key_eq(v, "off");

    if (cfg_get(ST_CDE_PATH, "notif", v, sizeof(v)) == 1)
        notif_on = !st_key_eq(v, "off");
    if (cfg_get(ST_CDE_PATH, "banner", v, sizeof(v)) == 1)
        banner_on = !st_key_eq(v, "off");
    if (cfg_get(ST_CDE_PATH, "sound", v, sizeof(v)) == 1)
        sound_on = !st_key_eq(v, "off");
    if (cfg_get(ST_CDE_PATH, "telemetry", v, sizeof(v)) == 1)
        telemetry = !st_key_eq(v, "off");
    if (cfg_get(ST_CDE_PATH, "personalize", v, sizeof(v)) == 1)
        personalize = !st_key_eq(v, "off");
    if (cfg_get(ST_CDE_PATH, "experimental", v, sizeof(v)) == 1)
        experimental = !st_key_eq(v, "off");
    if (cfg_get(ST_CDE_PATH, "devmode", v, sizeof(v)) == 1)
        devmode = !st_key_eq(v, "off");
    if (cfg_get(ST_CDE_PATH, "startlog", v, sizeof(v)) == 1)
        startlog = !st_key_eq(v, "off");

    /* v2.92 主题包：探针覆盖优先，其次 /etc/desk.cfg skin=；小清新/上游为固定配色，
     * 明暗模式只在「原本的主题」下参与选令牌。 */
    skin_sel = (gui_probe_skin_override >= 0) ? gui_probe_skin_override : cdeconf_skin();
    if (skin_sel < 0 || skin_sel >= FLAVOR_N) skin_sel = FLAVOR_CLASSIC;
    enum gui_token tok = skin_sel != FLAVOR_CLASSIC
                       ? gui_flavor_token(skin_sel, theme_mode == 1)
                       : (theme_mode == 1 ? TOK_LIGHT : TOK_DARK);
    gui_theme_set(tok);
    anim_reduced(g_anim_on ? 0 : 1);
}

/* ---- 主题 / 强调色 / 语言 应用 ---------------------------------------------- */

static enum gui_token st_theme_token(int mode) {
    return mode == 1 ? TOK_LIGHT : TOK_DARK;
}

static void st_apply_theme(void) {
    const char *k = theme_mode == 1 ? "light" : theme_mode == 2 ? "dark" : "auto";
    st_save_kv(ST_CDE_PATH, "theme", k);
    /* v2.92：小清新 / 上游主题为固定配色，明暗偏好只回写、不改当前风格令牌。 */
    if (skin_sel != FLAVOR_CLASSIC) return;
    gui_theme_set(st_theme_token(theme_mode));
}

#define ST_ACCENT_N 4
static const uint32_t st_accent_rgb[ST_ACCENT_N] = {
    0x4C8DFFu, 0x1E90FFu, 0x3B82F6u, 0xF85149u
};
static const char *const st_accent_hex[ST_ACCENT_N] = {
    "#4c8dff", "#1e90ff", "#3b82f6", "#f85149"
};

static void st_apply_accent(int idx) {
    if (idx < 0 || idx >= ST_ACCENT_N) return;
    if (skin_sel != FLAVOR_CLASSIC) return;   /* v2.92：个性化主题自带固定强调色 */
    accent_idx = idx;
    if (ro_mode_active()) { ro_mode_block("修改设置 / change setting"); return; }
    pal_set_rgb(PAL_ACCENT, st_accent_rgb[idx]);
    gui_token_set_accent(st_accent_rgb[idx]);
    cdeconf_save_accent(st_accent_hex[idx]);
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
}

/* ---- 规格助手 ----------------------------------------------------------------- */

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

/* v2.91：文本叶子绝不铺底——st_panel 默认带 role_bg=ROLE_PANEL，若直接交给
 * b_text 会视为"显式声明底色"，在卡片/标题条上切出深色矩形（用户截图黑底块）。
 * 统一走 st_txt：清掉 bg/role_bg，文字只画字形、透明叠加。 */
static block_id st_txt(block_id parent, blk_spec *s, const char *txt) {
    if (s) { s->bg = 0; s->role_bg = ROLE_NONE; }
    return b_text(parent, s, txt);
}

/* 行内右对齐弹性间隔。 */
static void st_push(block_id row) {
    block_id sid = b_space(row, 0, 0);
    block *b = btable_get(sid);
    if (b) b->grow = 1;
}

/* ---- 渲染回调 ----------------------------------------------------------------- */

/* 开关槽位：状态指针 + 落盘键（只读会话由 st_save_kv 拦截降级）。 */
typedef struct {
    int *ptr;
    const char *path, *key, *onv, *offv;
} tg_slot_t;
static tg_slot_t tg_slots[24];
static int       tg_n;

/* 胶囊/圆头填充：独立于主题 flat_geom 直角降级，保证三主题开关形态一致。
 * freestanding 无 libm：短边 ≤ 22，半径 ≤ 11，行半宽用圆弧小表查（无 sqrt）。 */
static void st_pill(int x, int y, int w, int h, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    int r = h < w ? h : w;
    r /= 2;
    static const uint8_t cap[12] = { 11, 11, 10, 10, 9, 8, 8, 7, 6, 5, 4, 3 };
    for (int row = 0; row < h; row++) {
        int dy = row - (h - 1) / 2;
        int idx = dy < 0 ? -dy : dy;
        int c = 0;
        if (r > 0 && idx < 12) c = cap[idx] > (uint8_t)r ? r : cap[idx];
        int l = c, rr = w - c;
        if (rr <= l) {
            gui_fill_rect(x, y + row, w, 1, color);
        } else {
            gui_fill_rect(x, y + row, l, 1, color);
            gui_fill_rect(x + l, y + row, rr - l, 1, color);
            gui_fill_rect(x + rr, y + row, w - rr, 1, color);
        }
    }
}

/* 胶囊开关：38×22，开=accent 轨道 + 白点靠右；禁用=整体灰化。
 * v2.92.6 P1-2：上游 flat_geom 会把 round-rect 压成直角（方块复选式），这里对
 * 上游改走 st_pill 自绘胶囊，与 classic/fresh 的胶囊滑块为同一控件形态。 */
static void tg_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    tg_slot_t *sl = (tg_slot_t *)b->usr;
    int on = sl && sl->ptr ? *sl->ptr : 0;
    int disabled = b->inert;
    uint32_t track = on ? tok->accent : tok->line;
    if (disabled) track = tok->line;
    if (tok->flat_geom) {
        st_pill(b->x, b->y, b->w, b->h, track);
    } else {
        gui_fill_round_rect(b->x, b->y, b->w, b->h, b->h / 2, track);
    }
    int knob = b->h - 4;
    int kx = on ? b->x + b->w - knob - 2 : b->x + 2;
    uint32_t kc = disabled ? tok->border : 0xFFFFFFu;
    if (tok->flat_geom) {
        st_pill(kx, b->y + 2, knob, knob, kc);
    } else {
        gui_fill_round_rect(kx, b->y + 2, knob, knob, knob / 2, kc);
    }
}

/* 下拉：边框 + 文字 + 右缘小三角。 */
static void cb_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    /* v2.92.3 P2-1: inert 控件灰化（边框/文字/箭头均降为 line/muted）。 */
    uint32_t bc = b->inert ? tok->line : tok->border;
    uint32_t fc = b->inert ? tok->muted : tok->fg;
    gui_draw_border(b->x, b->y, b->w, b->h, bc, 1);
    gui_draw_text_utf8(b->x + 8, b->y + (b->h - 16) / 2, b->text, fc, 1);
    int vx = b->x + b->w - 12, vy = b->y + b->h / 2 - 2;
    gui_fill_rect(vx, vy, 2, 2, fc);
    gui_fill_rect(vx + 3, vy + 2, 2, 2, fc);
}

/* 强调色板块：选中态 fg 描边。 */
static void sw_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    int idx = (int)(intptr_t)b->usr;
    if (idx < 0 || idx >= ST_ACCENT_N) return;
    const struct style *tok = gui_active_style();
    uint32_t rgb = st_accent_rgb[idx];
    /* v2.92.3 P2-3: 非 classic 主题下色板置灰（与面板做半混），不再以经典三蓝一红
     * 的可操作态干扰当前主题；点击同时被 inert 拦截。 */
    if (b->inert) rgb = ((rgb & 0xFEFEFEu) >> 1) + ((tok->panel & 0xFEFEFEu) >> 1);
    gui_fill_rect(b->x, b->y, b->w, b->h, rgb);
    uint32_t cur = 0;
    gui_token_accent(&cur);
    gui_draw_border(b->x, b->y, b->w, b->h,
                    b->inert ? tok->line : (cur == st_accent_rgb[idx] ? tok->fg : tok->border), 1);
}

static void st_dot_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    uint32_t c = (uint32_t)(intptr_t)b->usr;
    gui_fill_round_rect(b->x, b->y, b->w, b->h, b->w / 2, c);
}

static void st_user_icon_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    uint32_t c = 0x5E5CE6u;
    if (tok->flavor == FLAVOR_FRESH)         c = 0xFF9E8Au;
    else if (tok->flavor == FLAVOR_UPSTREAM) c = tok->accent;
    gui_fill_round_rect(b->x, b->y, b->w, b->h, b->w / 2, c);
}

/* v2.92.6 液态玻璃卡片：磨砂面色 + 顶部 2–3px 渐变高光窄带 + 底部加深内阴影 +
 * 主题感知描边。窗口级背景模糊 / 折射 / 边缘高光由既有 glass.c 流水线负责；这里只
 * 在设置页卡片上叠一层玻璃质感。8px 位图字直接画在磨砂面之上，不做逐像素半透明混合，
 * 保证字形不糊、对比度不降级。低内存 / 全局玻璃关闭时只留磨砂面与细边。
 * v2.92.6 整改：classic/fresh 卡面与窗口底(panel)明度差拉开；fresh 描边加深一档
 * teal；upstream 保直角黑边白纸面。 */
static void st_glass_card_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    int up = tok->flavor == FLAVOR_UPSTREAM;
    int fresh = tok->flavor == FLAVOR_FRESH;
    /* 卡面：classic 向白提亮一档与深底拉开；fresh 略提亮到纸面之上；upstream 白纸面。 */
    uint32_t body;
    if (up)        body = gui_mix_rgb(tok->panel, tok->border, 24);
    else if (fresh) body = gui_mix_rgb(tok->panel, 0xFFFFFFu, 12);
    else           body = gui_mix_rgb(tok->panel, 0xFFFFFFu, 28);
    int rad = b->st.corner_radius ? b->st.corner_radius : (up ? 0 : 8);
    if (rad > b->w / 2) rad = b->w / 2;
    if (rad > b->h / 2) rad = b->h / 2;
    gui_fill_round_rect(b->x, b->y, b->w, b->h, rad, body);
    if (glass_enabled() && !up) {
        int hl = rad > 0 ? rad : 0;
        int x0 = b->x + hl, ww = b->w - 2 * hl;
        /* 顶缘 2px 由亮到暗的镜面高光窄带。 */
        uint32_t hi0 = gui_mix_rgb(body, 0xFFFFFFu, 62);
        uint32_t hi1 = gui_mix_rgb(body, 0xFFFFFFu, 28);
        gui_fill_rect(x0, b->y + 1, ww, 1, hi0);
        gui_fill_rect(x0, b->y + 2, ww, 1, hi1);
        /* 底缘 2px 内阴影加深一档（贴底最深、上一行回落到卡面）。 */
        uint32_t sh0 = gui_mix_rgb(body, 0x000000u, 34);
        uint32_t sh1 = gui_mix_rgb(body, 0x000000u, 16);
        gui_fill_rect(x0, b->y + b->h - 2, ww, 1, sh0);
        gui_fill_rect(x0, b->y + b->h - 3, ww, 1, sh1);
    }
    /* 描边：fresh 加深一档 teal 解决白底边界消失；classic 向 border 靠拢；upstream 黑边。 */
    uint32_t brd;
    if (up) brd = tok->border;
    else if (fresh) brd = 0x63A99Bu;
    else brd = gui_mix_rgb(body, tok->border, 70);
    gui_draw_border(b->x, b->y, b->w, b->h, brd, 1);
}

/* 侧栏玻璃高光：仅在 bar 顶缘压一条细亮线，保持上游主题 3D 钢蓝底不变。 */
static void st_glass_side_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    if (tok->flavor == FLAVOR_UPSTREAM) return;
    if (!glass_enabled()) return;
    uint32_t hi = gui_mix_rgb(tok->bar, 0xFFFFFFu, 30);
    gui_fill_rect(b->x, b->y, b->w, 1, hi);
}

/* ---- 卡片 / 行构建 -------------------------------------------------------------- */

static block_id st_card(block_id parent, int w) {
    blk_spec c = st_panel(LAYER_WORK, w, 0, 1);
    c.pad_l = 16; c.pad_r = 16; c.pad_t = 12; c.pad_b = 12;
    c.gap = 10;
    c.role_bg = ROLE_PANEL;
    /* v2.87 内容动画：卡片入场淡入（逐张延迟由 st_rebuild_content 的
     * anim_stagger 编排）。只动 alpha 不动几何——设置窗几何探针
     * （st-grow 的 stgeom 读块 y/w）不受动画帧值影响。
     * 关「动画」开关 / reduced motion 时 anim_kick 不建档 = 直接终态。 */
    c.anim_ms = 144; c.anim_ease = 3;      /* out 缓动 */
    c.anim_mask = 16;                       /* bit4 = alpha */
    c.anim_flags = 2;                       /* ENTER_A：从透明淡入 */
    c.anim_a0 = 0;
    block_id id = b_column(parent, &c);
    block *b = btable_get(id);
    if (b) {
        const struct style *tok = gui_active_style();
        b->st.corner_radius = tok->flavor == FLAVOR_FRESH ? 16 :
                              tok->flavor == FLAVOR_UPSTREAM ? 0 : 8;
        if (st_glass_on) b->render = st_glass_card_render;
    }
    return id;
}

static void st_card_title(block_id card, const char *en, const char *zh) {
    blk_spec t = st_panel(LAYER_WORK, 0, 16, 0);
    t.role_fg = ROLE_ACCENT;
    t.font_size = 0;
    st_txt(card, &t, trs(en, zh));
}

static block_id st_row(block_id card, const char *title_en, const char *title_zh,
                       const char *sub_en, const char *sub_zh) {
    blk_spec r = st_panel(LAYER_WORK, 0, 44, 0);
    /* 行在卡片列内水平拉伸满宽（交叉轴=水平）；行内子块的纵向居中由子块自身对齐控制。 */
    r.align_cross = XALN_STRETCH;
    r.gap = 12;
    /* v2.92.6 P1-1：行条不再铺 panel 底色——经典深灰下行条 (42,42,52) 比卡面
     * (65,65,74) 还深，层级倒置（托板比托板上的卡片还深）。行条透明，透出卡面。 */
    r.role_bg = ROLE_NONE;
    r.bg = 0;
    block_id row = b_row(card, &r);

    blk_spec lcol = st_panel(LAYER_WORK, 0, 0, 0);
    lcol.gap = 2;
    lcol.align_cross = XALN_START;
    block_id lc = b_column(row, &lcol);
    blk_spec t = st_panel(LAYER_WORK, 0, 16, 0);
    t.font_size = 0;
    st_txt(lc, &t, trs(title_en, title_zh));
    if (sub_en || sub_zh) {
        blk_spec s = st_panel(LAYER_WORK, 0, 8, 0);
        s.font_size = 1;
        /* v2.92.6 P1-3：classic 说明行原 line/muted 在卡面对比 ~4.0 未达 AA 4.5，
         * 显式提亮一档到 0xADAFBC（实测 4.63）；fresh/upstream 沿用 line 角色。 */
        const struct style *tok = gui_active_style();
        if (tok->flavor == FLAVOR_CLASSIC) {
            s.role_fg = ROLE_NONE;
            s.fg = 0xADAFBCu;
        } else {
            s.role_fg = ROLE_LINE;
        }
        st_txt(lc, &s, trs(sub_en, sub_zh));
    }
    return row;
}

static block_id st_toggle(block_id row, int *ptr, int disabled,
                          const char *path, const char *key) {
    blk_spec t = st_panel(LAYER_WORK, 38, 22, 0);
    t.role_bg = ROLE_NONE; t.bg = INHERIT_COLOR;
    t.render = tg_render;
    t.inert = (uint8_t)disabled;
    t.on_click = st_toggle_click;
    block_id id = b_rect(row, &t);
    block *b = btable_get(id);
    if (b && tg_n < 24) {
        tg_slots[tg_n].ptr = ptr;
        tg_slots[tg_n].path = path;
        tg_slots[tg_n].key = key;
        tg_slots[tg_n].onv = "on";
        tg_slots[tg_n].offv = "off";
        b->usr = (void *)&tg_slots[tg_n];
        tg_n++;
    }
    return id;
}

/* ---- 组合下拉定义 --------------------------------------------------------------- */

struct combo_def {
    int *ptr;
    int n;
    const char **en;
    const char **zh;
    const char *path;
    const char *key;
    const char *const *vals;
    char label[24];   /* 当前选项文案持久缓冲（b->text 为裸指针，不拷串） */
};

static const char *theme_en[] = { "Auto", "Light", "Dark" };
static const char *theme_zh[] = { "跟随系统", "浅色", "深色" };
static const char *theme_val[] = { "auto", "light", "dark" };
static const char *fs_en[] = { "Small", "Default", "Large" };
static const char *fs_zh[] = { "小", "默认", "大" };
static const char *fs_val[] = { "small", "default", "large" };
static const char *lang_en[] = { "English", "中文" };
static const char *lang_zh[] = { "English", "中文" };
static const char *lang_val[] = { "en", "zh" };
static const char *size_en[] = { "Small", "Medium", "Large" };
static const char *size_zh[] = { "小", "中", "大" };
static const char *size_val[] = { "small", "medium", "large" };

static struct combo_def def_theme = { &theme_mode, 3, theme_en, theme_zh, ST_CDE_PATH, "theme", theme_val };
static struct combo_def def_fs    = { &g_fontsize, 3, fs_en, fs_zh, ST_CDE_PATH, "fontsize", fs_val };
static struct combo_def def_lang  = { &lang_pref, 2, lang_en, lang_zh, 0, "lang", lang_val };
static struct combo_def def_size  = { &iconsize, 3, size_en, size_zh, ST_PATH, "iconsize", size_val };

static void st_combo_set(block_id id, struct combo_def *d) {
    block *b = btable_get(id);
    if (!b || !d) return;
    int i = *d->ptr;
    st_copy(d->label, sizeof(d->label), trs(d->en[i], d->zh[i]));
    b->text = d->label;
    if (d->path && d->key) st_save_kv(d->path, d->key, d->vals[i]);
    gui_mark_dirty(id);
}

static void st_combo_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b || b->inert) return;
    struct combo_def *d = (struct combo_def *)b->usr;
    if (!d) return;
    *d->ptr = (*d->ptr + 1) % d->n;
    if (st_key_eq(d->key, "lang")) {
        /* v2.91: 语言可点——切完立刻同步全 UI 文案（GUI 树+各窗+任务栏）并持久化。 */
        lang_set(*d->ptr ? LANG_ZH : LANG_EN);
        st_combo_set(id, d);
        gui_lang_sync();
        return;
    } else {
        st_combo_set(id, d);
        if (st_key_eq(d->key, "theme")) st_apply_theme();
        if (st_key_eq(d->key, "anim")) anim_reduced(*d->ptr ? 0 : 1);
        if (st_key_eq(d->key, "iconsize")) gui_desktop_icons_rebuild();
        if (st_key_eq(d->key, "fontsize")) gui_repaint_all();
    }
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
}

static block_id st_combo(block_id row, struct combo_def *d) {
    blk_spec c = st_panel(LAYER_WORK, 96, 24, 1);
    c.role_bg = ROLE_NONE;
    c.render = cb_render;
    c.on_click = st_combo_click;
    c.usr = d;
    block_id id = b_rect(row, &c);
    st_combo_set(id, d);
    return id;
}

/* ---- 点击回调 -------------------------------------------------------------------- */

static void st_toggle_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b || b->inert) return;
    tg_slot_t *sl = (tg_slot_t *)b->usr;
    if (!sl || !sl->ptr) return;
    *sl->ptr = *sl->ptr ? 0 : 1;
    if (sl->path && sl->key)
        st_save_kv(sl->path, sl->key, *sl->ptr ? sl->onv : sl->offv);
    /* v2.87：设置页「动画」开关直接接 reduced motion——关=在途动画立刻落终态、
     * 后续 kick 不建档（此前只有开机 st_load 与已死的 combo 分支接过）。 */
    if (sl->ptr == &g_anim_on) anim_reduced(*sl->ptr ? 0 : 1);
    gui_mark_dirty(id);
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
}

/* v2.92.5 液态玻璃开关：翻转 → 落盘 → 重建当前页（卡片/侧栏重新挂玻璃 render）。 */
static void st_glass_toggle_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b || b->inert) return;
    st_glass_on = st_glass_on ? 0 : 1;
    st_save_kv(ST_PATH, "glass", st_glass_on ? "on" : "off");
    st_rebuild_content();
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
}

static block_id st_glass_toggle(block_id row) {
    blk_spec t = st_panel(LAYER_WORK, 38, 22, 0);
    t.role_bg = ROLE_NONE; t.bg = INHERIT_COLOR;
    t.render = tg_render;
    t.on_click = st_glass_toggle_click;
    block_id id = b_rect(row, &t);
    block *b = btable_get(id);
    if (b && tg_n < 24) {
        tg_slots[tg_n].ptr = &st_glass_on;
        tg_slots[tg_n].path = ST_PATH;
        tg_slots[tg_n].key = "glass";
        tg_slots[tg_n].onv = "on";
        tg_slots[tg_n].offv = "off";
        b->usr = (void *)&tg_slots[tg_n];
        tg_n++;
    }
    return id;
}

static void st_acc_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b || b->inert) return;
    st_apply_accent((int)(intptr_t)b->usr);
}

/* ---- 页面构建 --------------------------------------------------------------------- */

static void st_build_general(block_id vp) {
    int cw = ST_CONTENT_W - 48;

    /* 外观卡 */
    block_id card = st_card(vp, cw);
    st_card_title(card, "Appearance", "外观");

    /* v2.92：主题（明暗/强调色）移入「个性化」页；此处保留布局相关项。 */
    block_id r4 = st_row(card, "Sidebar icon size", "侧边栏图标大小", "Small / Medium / Large", "小 / 中 / 大");
    st_push(r4);
    st_combo(r4, &def_size);


    /* 语言与区域卡 */
    block_id card2 = st_card(vp, cw);
    st_card_title(card2, "Language & Region", "语言与区域");
    block_id r3 = st_row(card2, "Display language", "显示语言", "Interface language", "界面语言");
    st_push(r3);
    st_combo(r3, &def_lang);

    /* 高级 Expander（≥3 项才出现：实验 / 开发 / 启动日志 / 动画 / 字号 / 重置） */
    block_id adv = st_card(vp, cw);
    blk_spec hd = st_panel(LAYER_WORK, 0, 28, 0);
    hd.on_click = st_adv_toggle;
    hd.role_fg = ROLE_ACCENT;
    st_txt(adv, &hd, st_advanced_open ? trs("Advanced  -", "高级  -")
                                      : trs("Advanced  +", "高级  +"));
    if (st_advanced_open) {
        block_id a4 = st_row(adv, "Animation", "动画", "Interface motion", "界面动效");
        st_push(a4); st_toggle(a4, &g_anim_on, 0, ST_CDE_PATH, "anim");
        block_id a5 = st_row(adv, "Font size", "字号", "Interface text size", "界面文字大小");
        st_push(a5); st_combo(a5, &def_fs);
        block_id a6 = st_row(adv, "Reset all settings", "重置所有设置", "Restore defaults", "恢复默认值");
        st_push(a6);
        blk_spec bn = st_panel(LAYER_WORK, 96, 24, 1);
        bn.on_click = st_reset_click;
        b_button(a6, &bn, trs("Reset", "重置"));
    }
}

static void st_build_notif(block_id vp) {
    int cw = ST_CONTENT_W - 48;
    block_id card = st_card(vp, cw);
    st_card_title(card, "Notifications", "通知");
    blk_spec tx = st_panel(LAYER_WORK, 0, 28, 0);
    tx.role_fg = ROLE_FG;
    st_txt(card, &tx, trs("This build has no notification center yet. Nothing to configure here.",
                          "本版本尚未提供通知中心，此处没有可配置项。"));
}

/* ---- 个性化页（v2.92：三套主题包） ----------------------------------------------- */

static const char *skin_en[FLAVOR_N]   = { "Original", "Fresh", "Upstream" };
static const char *skin_zh[FLAVOR_N]   = { "原本的主题", "小清新", "上游主题" };
static const char *skin_desc_en[FLAVOR_N] = {
    "Classic dark UI, as before",
    "Mint palette, rounded, patterned",
    "Upstream grey-blue classic"
};
static const char *skin_desc_zh[FLAVOR_N] = {
    "经典深色界面，保持原有观感",
    "薄荷奶油配色、圆角与波点壁纸",
    "复刻上游灰蓝经典窗与开始菜单"
};

static void st_vgrad(int x, int y, int w, int h, uint32_t a, uint32_t b, int bands) {
    for (int k = 0; k < bands; k++) {
        int y0 = y + h * k / bands, y1 = y + h * (k + 1) / bands;
        int t = (bands > 1) ? k * 256 / (bands - 1) : 0;
        gui_fill_rect(x, y0, w, y1 - y0, gui_mix_rgb(a, b, t));
    }
}

/* 三套主题的迷你预览：按各自配色手绘「壁纸 + 窗口 + 任务栏」。 */
static void st_skin_prev_render(block_id id) {
    block *b = btable_get(id);
    if (!b || b->w < 60 || b->h < 40) return;
    int i = (int)(intptr_t)b->usr;
    int x = b->x, y = b->y, w = b->w, h = b->h;
    uint32_t dtop, dbot, face, frame, content, ta, tb, tfg, ba, bb, accent, txt;
    uint32_t dc[3];
    int rad, tb_h;
    if (i == FLAVOR_FRESH) {
        dtop = 0xDDF4ECu; dbot = 0xC4EAF4u; face = 0xFAFDFBu; frame = 0x9BD2C3u;
        content = 0xFFFDF4u; ta = 0xB9E9DBu; tb = 0x98DCC8u; tfg = 0x18483Eu;
        ba = 0xC9ECDFu; bb = 0xA6DFCEu; accent = 0x3DB89Du; txt = 0x27473Fu;
        dc[0] = 0xFF8F8Fu; dc[1] = 0xF7C663u; dc[2] = 0x7AD6A2u;
        rad = 10; tb_h = 12;
    } else if (i == FLAVOR_UPSTREAM) {
        dtop = 0x14318Cu; dbot = 0x08142Bu; face = 0x9CA3AFu; frame = 0xFFFFFFu;
        content = 0xFFFFFFu; ta = 0x496F9Fu; tb = 0x3B6295u; tfg = 0xFFFFFFu;
        ba = 0x476DA2u; bb = 0x304F7Cu; accent = 0x5A93D5u; txt = 0x1F2937u;
        dc[0] = dc[1] = dc[2] = 0xD1D5DBu;
        rad = 0; tb_h = 9;
    } else if (theme_mode == 1) {           /* 原本 · 浅色 */
        dtop = 0xECECF1u; dbot = 0xE4E4ECu; face = 0xF7F7FBu; frame = 0xC8C8D6u;
        content = 0xF7F7FBu; ta = 0xD0D0DEu; tb = 0xC4C4D2u; tfg = 0x181820u;
        ba = 0xE4E4ECu; bb = 0xD6D6E2u; accent = 0x2563D8u; txt = 0x181820u;
        dc[0] = 0xFF5F57u; dc[1] = 0xFEBC2Eu; dc[2] = 0x28C840u;
        rad = 8; tb_h = 10;
    } else {                                /* 原本 · 深色（默认） */
        dtop = 0x1E1E26u; dbot = 0x1E1E26u; face = 0x2A2A34u; frame = 0x3A3A48u;
        content = 0x2A2A34u; ta = 0x4C8DFFu; tb = 0x4C8DFFu; tfg = 0xE8E8ECu;
        ba = 0x3A3A48u; bb = 0x3A3A48u; accent = 0x4C8DFFu; txt = 0xE8E8ECu;
        dc[0] = 0xFF5F57u; dc[1] = 0xFEBC2Eu; dc[2] = 0x28C840u;
        rad = 8; tb_h = 10;
    }

    /* 壁纸 */
    if (rad > 0) {
        gui_fill_round_rect(x, y, w, h, rad, gui_mix_rgb(dtop, dbot, 128));
        st_vgrad(x + 1, y + 1, w - 2, h - 2, dtop, dbot, 8);
    } else {
        st_vgrad(x, y, w, h, dtop, dbot, 8);
    }
    if (i == FLAVOR_FRESH) {
        /* 波点 + 云朵 + 小太阳 */
        for (int py = y + 6, rowi = 0; py < y + h - tb_h - 2; py += 10, rowi++) {
            int off = (rowi & 1) ? 5 : 0;
            for (int px = x + 5 + off; px < x + w - 3; px += 10) {
                int inside = 1;
                if (rad > 0) {
                    int dx = (px < x + rad) ? (x + rad - px) : (px > x + w - 2 - rad) ? (px - (x + w - 2 - rad)) : 0;
                    int dy = (py < y + rad) ? (y + rad - py) : (py > y + h - 2 - rad) ? (py - (y + h - 2 - rad)) : 0;
                    if (dx * dx + dy * dy > rad * rad) inside = 0;
                }
                if (inside) gui_fill_rect(px, py, 2, 2, 0xF4FCF9u);
            }
        }
        gui_fill_round_rect(x + w - 26, y + 5, 11, 11, 5, 0xFDE68Au);
        gui_fill_round_rect(x + 10, y + 3, 30, 8, 4, 0xF8FEFCu);
        gui_fill_round_rect(x + 16, y - 1, 12, 9, 4, 0xF8FEFCu);
        gui_fill_round_rect(x + 25, y, 10, 8, 4, 0xF8FEFCu);
    }

    /* 迷你窗口 */
    int wx = x + 12, wy = y + 18, ww = w - 24;
    int wbot = y + h - tb_h - 4;
    int wh = wbot - wy;
    if (wh > 36) {
        if (i == FLAVOR_UPSTREAM) {
            gui_fill_rect(wx - 1, wy - 1, ww + 2, wh + 2, 0x000000u);
            gui_fill_rect(wx, wy, ww, wh, 0xFFFFFFu);
            st_vgrad(wx + 1, wy + 1, ww - 2, tb_h, ta, tb, 4);
            gui_fill_rect(wx + 4, wy + 4, ww / 2, 2, tfg);
            for (int k = 0; k < 3; k++) {
                int bx = wx + ww - 5 - (3 - k) * 8;
                gui_fill_rect(bx, wy + 3, 7, 6, 0x000000u);
                gui_fill_rect(bx + 1, wy + 4, 5, 4, 0xD1D5DBu);
            }
            int my = wy + 1 + tb_h;
            gui_fill_rect(wx + 1, my, ww - 2, 7, face);
            gui_fill_rect(wx + 4, my + 3, 8, 1, 0x111827u);
            gui_fill_rect(wx + 15, my + 3, 8, 1, 0x111827u);
            gui_fill_rect(wx + 26, my + 3, 8, 1, 0x111827u);
            gui_draw_border(wx + 1, my, ww - 2, 7, 0x4B5563u, 1);
            int cy2 = my + 12;
            if (cy2 + 14 < wy + wh - 2) {
                gui_fill_rect(wx + 6, cy2, ww - 34, 2, 0x9CA3AFu);
                gui_fill_rect(wx + 6, cy2 + 6, ww - 48, 2, 0xC7CDD5u);
                gui_fill_rect(wx + 6, cy2 + 12, ww - 26, 2, 0xC7CDD5u);
            }
            gui_draw_border(wx, wy, ww, wh, 0xFFFFFFu, 1);
        } else {
            int wr = (i == FLAVOR_FRESH) ? 5 : 4;
            gui_fill_round_rect(wx, wy, ww, wh, wr, frame);
            gui_fill_round_rect(wx + 1, wy + 1, ww - 2, wh - 2, wr - 1, content);
            gui_fill_round_rect(wx + 1, wy + 1, ww - 2, tb_h, wr - 1, ta);
            gui_fill_rect(wx + 1, wy + 1 + tb_h / 2, ww - 2, tb_h - tb_h / 2, ta);
            gui_fill_round_rect(wx + 4, wy + tb_h / 2 - 1, ww / 2, 2, 1, tfg);
            for (int k = 0; k < 3; k++)
                gui_fill_round_rect(wx + ww - 7 - (3 - k) * 6, wy + tb_h / 2 - 1, 4, 4, 2, dc[k]);
            gui_fill_round_rect(wx + 6, wy + tb_h + 6, ww - 24, 2, 1, txt);
            gui_fill_round_rect(wx + 6, wy + tb_h + 12, ww - 42, 2, 1, frame);
            gui_fill_round_rect(wx + 6, wy + wh - 13, 22, 8, (i == FLAVOR_FRESH) ? 4 : 2, accent);
            gui_fill_round_rect(wx + 10, wy + wh - 10, 14, 2, 1, 0xFFFFFFu);
        }
    }

    /* 迷你任务栏 */
    int ty = y + h - tb_h;
    st_vgrad(x, ty, w, tb_h, ba, bb, 4);
    if (i == FLAVOR_UPSTREAM) {
        gui_fill_rect(x, ty, w, 1, 0xA9C1E2u);
        gui_fill_rect(x + 4, ty + 2, 27, tb_h - 4, 0x5A93D5u);
        gui_draw_border(x + 4, ty + 2, 27, tb_h - 4, 0x1E3A5Fu, 1);
        gui_fill_rect(x + 7, ty + 4, 2, 2, 0xE5484Du);
        gui_fill_rect(x + 10, ty + 4, 2, 2, 0x30B34Cu);
        gui_fill_rect(x + 7, ty + 7, 2, 2, 0x3B82F6u);
        gui_fill_rect(x + 10, ty + 7, 2, 2, 0xF5B400u);
        gui_fill_rect(x + 16, ty + 4, 10, 2, 0xFFFFFFu);
        gui_fill_rect(x + 35, ty + 2, 24, tb_h - 4, 0x5A93D5u);
        gui_draw_border(x + 35, ty + 2, 24, tb_h - 4, 0x1E3A5Fu, 1);
        gui_fill_rect(x + 39, ty + 4, 14, 2, 0xFFFFFFu);
        gui_fill_rect(x + w - 14, ty + 4, 8, 2, 0xFFFFFFu);
    } else {
        int sh2 = tb_h - 4;
        gui_fill_round_rect(x + 4, ty + 2, 24, sh2, (i == FLAVOR_FRESH) ? sh2 / 2 : 3, accent);
        gui_fill_round_rect(x + 8, ty + 2 + sh2 / 2 - 1, 12, 2, 1, 0xFFFFFFu);
        gui_fill_round_rect(x + 32, ty + 2, 24, sh2, 3, accent);
        gui_fill_round_rect(x + 36, ty + 2 + sh2 / 2 - 1, 14, 2, 1, 0xFFFFFFu);
        gui_fill_round_rect(x + w - 14, ty + 2 + sh2 / 2 - 1, 8, 2, 1, tfg);
    }

    /* 选中徽标（右上角圆徽：accent 外环 + 白心） */
    if (skin_sel == i && rad == 0) {
        gui_draw_border(x, y, w, h, gui_active_style()->accent, 2);
    }
    if (skin_sel == i) {
        int cx = x + w - 11, cy = y + 11;
        uint32_t ring = gui_active_style()->accent;
        gui_fill_round_rect(cx - 8, cy - 8, 16, 16, 8, ring);
        gui_fill_round_rect(cx - 3, cy - 3, 6, 6, 3, 0xFFFFFFu);
    }
}

static void st_accent_swatches(block_id row) {
    blk_spec ar = st_panel(LAYER_WORK, 0, 24, 0); ar.gap = 12;
    block_id arid = b_row(row, &ar);
    for (int i = 0; i < ST_ACCENT_N; i++) {
        blk_spec sw = st_panel(LAYER_WORK, 24, 24, 1);
        sw.role_bg = ROLE_NONE; sw.bg = INHERIT_COLOR;
        sw.render = sw_render; sw.usr = (void *)(intptr_t)i;
        sw.on_click = st_acc_click;
        b_rect(arid, &sw);
    }
}

/* 主题切换（点击卡片）：写 /etc/desk.cfg skin= 并立刻生效；设置窗由
 * gui_settings_frame_tick 下一帧重开（窗控/圆角/配色随档位重建）。 */
static void st_skin_apply_ui(int f) {
    if (f < 0 || f >= FLAVOR_N || f == skin_sel) return;
    if (ro_mode_active()) {
        ro_mode_block("修改设置 / change setting");
        skin_sel = f;
        ser_write("SETTINGS:skin="); ser_write(gui_flavor_name(f)); ser_write("\n");
        gui_skin_apply(f, 0);          /* 仅本次会话预览，不落盘 */
        return;
    }
    skin_sel = f;
    ser_write("SETTINGS:skin="); ser_write(gui_flavor_name(f)); ser_write("\n");
    gui_skin_apply(f, 1);
}

static void st_skin_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    st_skin_apply_ui((int)(intptr_t)b->usr);
}

void gui_settings_on_skin_change(int skin) {
    skin_sel = (skin >= 0 && skin < FLAVOR_N) ? skin : 0;
    if (st_active) st_pending_skin = 1;
}

/* v2.92.3 P2-1: 递归置 inert（容器行 + 下拉/色板全部子块，命中与绘制同步灰化）。 */
static void st_row_set_inert(block_id id, int inert) {
    block *b = btable_get(id);
    if (!b) return;
    b->inert = inert ? 1 : 0;
    for (block *c = b->first_child; c; c = c->next_sibling)
        st_row_set_inert(c->id, inert);
}

static void st_build_personal(block_id vp) {
    int cw = ST_CONTENT_W - 48;
    block_id card = st_card(vp, cw);
    st_card_title(card, "Theme style", "主题风格");
    blk_spec sub = st_panel(LAYER_WORK, 0, 16, 0);
    sub.font_size = 1; sub.role_fg = ROLE_LINE;
    st_txt(card, &sub, trs("Pick a personalization theme. Click to apply instantly; saved to /etc/desk.cfg.",
                           "选择个性化主题：点击即刻生效，并保存到 /etc/desk.cfg。"));

    blk_spec row = st_panel(LAYER_WORK, 0, 0, 0);
    row.gap = 12; row.align_cross = XALN_START;
    block_id rid = b_row(card, &row);
    for (int i = 0; i < FLAVOR_N; i++) {
        blk_spec tc = st_panel(LAYER_WORK, 158, 0, 0);
        tc.gap = 4; tc.align_cross = XALN_STRETCH;
        tc.on_click = st_skin_click;
        tc.usr = (void *)(intptr_t)i;
        block_id tcid = b_column(rid, &tc);
        blk_spec pv = st_panel(LAYER_WORK, 158, 100, 0);
        pv.role_bg = ROLE_NONE; pv.bg = INHERIT_COLOR;
        pv.render = st_skin_prev_render; pv.usr = (void *)(intptr_t)i;
        b_rect(tcid, &pv);
        blk_spec tl = st_panel(LAYER_WORK, 0, 16, 0);
        tl.font_size = 0;
        if (skin_sel == i) tl.role_fg = ROLE_ACCENT;
        block_id tlid = st_txt(tcid, &tl, trs(skin_en[i], skin_zh[i]));
        if (skin_sel == i) {
            block *tb = btable_get(tlid);
            if (tb) tb->font_bold = 1;
        }
        blk_spec ds = st_panel(LAYER_WORK, 0, 8, 0);
        ds.font_size = 1; ds.role_fg = ROLE_MUTED;   /* v2.92.1 审美 P1-2: 描述行改 muted 档(AA≥4.5) */
        st_txt(tcid, &ds, trs(skin_desc_en[i], skin_desc_zh[i]));
    }

    /* 外观微调：明暗模式 / 强调色 —— 仅「原本的主题」生效 */
    block_id card2 = st_card(vp, cw);
    st_card_title(card2, "Fine tuning", "外观微调");
    block_id r1 = st_row(card2, "Theme mode", "明暗模式",
                         "Auto / Light / Dark (Original only)",
                         "跟随系统 / 浅色 / 深色（仅原本主题）");
    st_push(r1);
    st_combo(r1, &def_theme);
    block_id r2 = st_row(card2, "Accent color", "强调色",
                         "Preset palette (Original only)",
                         "预设色板（仅原本主题）");
    st_push(r2);
    st_accent_swatches(r2);
    /* v2.92.5 液态玻璃开关：设置页磨砂玻璃质感，可切回普通面板样式。 */
    block_id rg = st_row(card2, "Liquid glass", "液态玻璃",
                         "Frosted panels on this settings page",
                         "本设置页磨砂玻璃质感");
    st_push(rg);
    st_glass_toggle(rg);
    /* v2.92.3 P2-1/P2-3: 小清新/上游主题自带固定配色，明暗模式与强调色不生效：
     * 两行整体置 inert（灰化 + 禁止点击），不再呈现可操作态。 */
    if (skin_sel != FLAVOR_CLASSIC) {
        st_row_set_inert(r1, 1);
        st_row_set_inert(r2, 1);
    }
}

static void st_build_privacy(block_id vp) {
    int cw = ST_CONTENT_W - 48;
    block_id card = st_card(vp, cw);
    st_card_title(card, "Privacy", "隐私");
    blk_spec tx = st_panel(LAYER_WORK, 0, 28, 0);
    tx.role_fg = ROLE_FG;
    st_txt(card, &tx, trs("This build collects no diagnostics and offers no personalised feeds.",
                          "本版本不采集任何诊断数据，也不提供个性化推荐。"));
}

static void st_build_about(block_id vp) {
    int cw = ST_CONTENT_W - 48;
    static char ver[48];
    st_copy(ver, sizeof(ver), "CatOS v");
    st_cat(ver, sizeof(ver), CATOS_VERSION);

    block_id card = st_card(vp, cw);
    st_card_title(card, "About", "关于");
    st_row(card, ver, ver, "32-bit IA32 kernel", "32 位 IA32 内核");

    block_id card2 = st_card(vp, cw);
    st_card_title(card2, "Legal", "法律信息");
    block_id p1 = st_row(card2, "Privacy policy", "隐私政策", "Built-in viewer", "内置查看器");
    { block *b = btable_get(p1); if (b) { b->usr = (void *)"policy"; b->on_click = st_policy_click; } }
    block_id p2 = st_row(card2, "Terms of service", "服务条款", "Built-in viewer", "内置查看器");
    { block *b = btable_get(p2); if (b) { b->usr = (void *)"terms"; b->on_click = st_policy_click; } }
}

/* 内容视口重建（切页）。 */
static void st_rebuild_content(void) {
    /* v2.92.6 R3：重建内容前复位开关槽位计数。此前 tg_n 只在 gui_settings_open 清零，
     * 会话内反复重建（玻璃开关翻转 / 切页）会累积占用 24 槽，超出后新开关不再绑定 usr。 */
    tg_n = 0;
    if (st_view) {
        block *v = btable_get(st_view);
        if (v) {
            block *c = v->first_child;
            while (c) {
                block *nxt = c->next_sibling;
                tree_free_subtree(c);
                c = nxt;
            }
        }
    }
    switch (st_page) {
        case PAGE_NOTIF:   st_build_notif(st_view);   break;
        case PAGE_PRIVACY: st_build_privacy(st_view); break;
        case PAGE_PERSONAL: st_build_personal(st_view); break;
        case PAGE_ABOUT:   st_build_about(st_view);  break;
        case PAGE_GENERAL:
        default:           st_build_general(st_view); break;
    }
    layout_run();
    /* v2.87 内容动画：内容视口声明逐卡 stagger（32ms/张），提交后整树编排
     * 一次，卡片由透明依次淡入；无动画开关下 walk 内直接跳过（零开销）。 */
    {
        block *v = btable_get(st_view);
        if (v) {
            v->anim_stagger = 2;
            anim_kick_walk(v);
        }
    }
    gui_mark_dirty(st_view);
}

/* ---- 侧栏 -------------------------------------------------------------------------- */

/* 导航条目配色：选中=accent（上游取钢蓝菜单右栏色 + 白字），未选=侧栏底色。 */
static void st_nav_style(block *n, int sel) {
    if (!n) return;
    const struct style *tok = gui_active_style();
    n->st.bg = 0;
    if (sel && tok->flavor == FLAVOR_UPSTREAM) {
        n->st.role_bg = ROLE_NONE;
        n->st.bg = tok->menu_rail_bg;
        n->st.fg = tok->menu_rail_fg;
        n->st.role_fg = 0;
    } else if (sel) {
        n->st.role_bg = ROLE_ACCENT;
        n->st.fg = (tok->flavor == FLAVOR_FRESH) ? 0xFFFFFFu : 0;
        n->st.role_fg = 0;
    } else {
        n->st.role_bg = ROLE_BAR;
        n->st.fg = 0;
        n->st.role_fg = 0;
    }
}

static void st_nav_select(int page) {
    st_page = page;
    for (int i = 0; i < ST_NAV_N; i++) {
        block *n = btable_get(st_nav[i]);
        if (!n) continue;
        st_nav_style(n, i == page);
        gui_mark_dirty(n->id);
    }
    st_rebuild_content();
}

static void st_nav_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    st_nav_select((int)(intptr_t)b->usr);
}

static int st_search_match(int page) {
    if (!st_search[0]) return 1;
    const char *hay[2] = { st_nav_en[page], st_nav_zh[page] };
    char q[32]; int qi = 0;
    for (const char *p = st_search; *p && qi < 31; p++) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        q[qi++] = c;
    }
    q[qi] = 0;
    for (int h = 0; h < 2; h++) {
        const char *s = hay[h];
        for (int i = 0; s[i]; i++) {
            int j = 0;
            while (q[j] && s[i + j]) {
                char sc = s[i + j];
                if (sc >= 'A' && sc <= 'Z') sc = (char)(sc + 32);
                if (q[j] != sc) break;
                j++;
            }
            if (!q[j]) return 1;
        }
    }
    return 0;
}

static void st_apply_filter(void) {
    for (int i = 0; i < ST_NAV_N; i++) {
        block *n = btable_get(st_nav[i]);
        if (!n) continue;
        n->visible = st_search_match(i) ? 1 : 0;
        gui_mark_dirty(n->id);
    }
    if (!st_search_match(st_page)) {
        for (int i = 0; i < ST_NAV_N; i++)
            if (st_search_match(i)) { st_nav_select(i); break; }
    }
}

static void st_search_change(block_id id, const char *text) {
    (void)id;
    st_copy(st_search, sizeof(st_search), text ? text : "");
    st_apply_filter();
}

static void st_build_sidebar(void) {
    blk_spec side = st_panel(LAYER_WORK, ST_SIDE_W, 0, 0);
    side.role_bg = ROLE_BAR; side.bg = INHERIT_COLOR;
    side.pad_l = 12; side.pad_r = 12; side.pad_t = 10; side.pad_b = 10;
    side.gap = 2;
    side.align_cross = XALN_STRETCH;
    st_side = b_column(st_body, &side);
    if (st_glass_on) {
        block *sb = btable_get(st_side);
        if (sb) sb->render = st_glass_side_render;
    }

    /* 搜索框 */
    blk_spec si = st_panel(LAYER_WORK, 0, 26, 1);
    si.focusable = 1;
    st_search_input = b_input(st_side, &si, 0);
    ib_set_change(st_search_change);
    ib_set_placeholder(trs("Search settings", "搜索设置"));

    /* 用户卡 */
    blk_spec uc = st_panel(LAYER_WORK, 0, 44, 0);
    uc.gap = 8; uc.align_cross = XALN_STRETCH;
    block_id ucid = b_row(st_side, &uc);
    blk_spec ic = st_panel(LAYER_WORK, 28, 28, 0);
    ic.role_bg = ROLE_NONE; ic.bg = INHERIT_COLOR;
    {
        block *icb = btable_get(b_rect(ucid, &ic));
        if (icb) icb->render = st_user_icon_render;
    }
    blk_spec ucol = st_panel(LAYER_WORK, 0, 0, 0); ucol.gap = 2;
    block_id ucl = b_column(ucid, &ucol);
    blk_spec un = st_panel(LAYER_WORK, 0, 16, 0);
    {
        /* v2.91：用户卡显示当前登录用户名（system / 新用户），未登录回落 "User"。 */
        const char *uname = trs("User", "用户");
        user_rec_t *cu = user_by_uid(gui_session_uid());
        if (!cu) cu = user_by_uid(UID_SYSTEM);   /* 探针/未登录会话回落内置 system */
        if (cu && cu->name[0]) uname = cu->name;
        st_txt(ucl, &un, uname);
    }
    blk_spec us = st_panel(LAYER_WORK, 0, 8, 0); us.font_size = 1; us.role_fg = ROLE_LINE;
    st_txt(ucl, &us, "CatOS");

    blk_spec dv = st_panel(LAYER_WORK, 0, 1, 0); dv.role_bg = ROLE_LINE;
    b_divider(st_side, &dv);

    for (int i = 0; i < ST_NAV_N; i++) {
        if (i == 3) {
            blk_spec d2 = st_panel(LAYER_WORK, 0, 1, 0); d2.role_bg = ROLE_LINE;
            b_divider(st_side, &d2);
        }
        blk_spec nr = st_panel(LAYER_WORK, 0, 28, 0);
        nr.gap = 10; nr.pad_l = 8; nr.pad_r = 8;
        nr.align_cross = XALN_STRETCH;
        nr.on_click = st_nav_click;
        nr.usr = (void *)(intptr_t)i;
        nr.role_bg = ROLE_BAR;
        st_nav[i] = b_row(st_side, &nr);
        {
            block *nb = btable_get(st_nav[i]);
            if (nb) st_nav_style(nb, i == st_page);
        }
        blk_spec ni = st_panel(LAYER_WORK, 18, 18, 0);
        ni.role_bg = ROLE_NONE; ni.bg = INHERIT_COLOR;
        b_rect(st_nav[i], &ni);
        blk_spec nl = st_panel(LAYER_WORK, 0, 16, 0);
        nl.role_fg = 0;            /* 继承导航行前景色（上游选中行=白字） */
        st_txt(st_nav[i], &nl, trs(st_nav_en[i], st_nav_zh[i]));
    }
}

/* ---- 关于页占位查看器 -------------------------------------------------------------- */

static void st_free_viewer(void) {
    if (st_viewer) {
        block *v = btable_get(st_viewer);
        if (v) tree_free_subtree(v);
        st_viewer = 0;
    }
}

static void st_viewer_close(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    st_free_viewer();
    gui_mark_dirty(gui_root_block()->id);
}

static void st_policy_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    const char *which = "policy";
    if (b && b->usr) which = (const char *)b->usr;
    st_copy(st_viewer_kind, sizeof(st_viewer_kind), which);
    ser_write("SETTINGS:about-card="); ser_write(which); ser_write("\n");

    st_free_viewer();
    blk_spec ov = st_panel(LAYER_OVERLAY, 420, 260, 1);
    ov.pad_l = 16; ov.pad_r = 16; ov.pad_t = 16; ov.pad_b = 16;
    ov.gap = 12;
    st_viewer = b_column(st_root, &ov);
    {
        block *vb = btable_get(st_viewer);
        if (vb) vb->st.corner_radius = 8;
    }
    gui_set_pos(btable_get(st_viewer),
                (disp_w() - 420) / 2, (disp_h() - 260) / 2);

    int is_policy = st_key_eq(which, "policy");
    blk_spec t = st_panel(LAYER_OVERLAY, 0, 24, 0); t.font_size = 3;
    st_txt(st_viewer, &t, is_policy ? trs("Privacy Policy", "隐私政策")
                                   : trs("Terms of Service", "服务条款"));
    blk_spec l1 = st_panel(LAYER_OVERLAY, 0, 16, 0);
    st_txt(st_viewer, &l1, is_policy
        ? trs("CatOS runs entirely on this machine. It collects no personal data, sends no telemetry and uploads nothing.",
              "CatOS 完全在本机运行：不收集个人数据、不上报遥测、不上传任何内容。")
        : trs("CatOS is provided as-is, without warranty of any kind. You are free to install, use and modify it on your own machine.",
              "CatOS 按“现状”提供，不附带任何明示或默示担保；你可自由在本机安装、使用与修改。"));
    blk_spec l2 = st_panel(LAYER_OVERLAY, 0, 32, 1); l2.font_size = 1; l2.role_fg = ROLE_LINE;
    st_txt(st_viewer, &l2, is_policy
        ? trs("Settings, documents and accounts are stored only on the local disk.", "设置、文档与账户仅保存在本机磁盘。")
        : trs("Full text is bundled with the system image under /etc.", "完整文本随系统镜像提供于 /etc。"));
    blk_spec bn = st_panel(LAYER_OVERLAY, 96, 24, 1);
    bn.on_click = st_viewer_close;
    st_txt(st_viewer, &bn, trs("Close", "关闭"));
    layout_run();
}

/* ---- 高级 / 重置 / 通知主开关 回调 -------------------------------------------------- */

static void st_adv_toggle(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    st_advanced_open = !st_advanced_open;
    st_rebuild_content();
}

static void st_reset_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    ser_write("SETTINGS:reset-all\n");
    theme_mode = 0; iconsize = 1; tint_on = 1; g_fontsize = 1; g_anim_on = 1;
    notif_on = 1; banner_on = 1; sound_on = 1;
    telemetry = 0; personalize = 0;
    experimental = 0; devmode = 0; startlog = 0;
    /* v2.91.1: 重置要把全部持久化键都写回默认值，并重新应用主题（旧版只回写 theme/anim，
     * 其余键留在盘上，重启后又"复活"）。 */
    st_save_kv(ST_CDE_PATH, "theme", "auto");
    st_save_kv(ST_CDE_PATH, "anim", "on");
    st_save_kv(ST_CDE_PATH, "fontsize", "default");
    st_save_kv(ST_PATH, "iconsize", "medium");
    /* v2.91.1 R-6: 已下线的摆设项（experimental/devmode/startlog/notif/banner/sound/
     * telemetry/personalize/tint）不再回写默认值，避免重置又把废弃键写回 cde.conf/style。 */
    if (skin_sel != FLAVOR_CLASSIC) {
        /* v2.92：重置 = 主题包回到「原本的主题」；只读会话不落盘、仅本次会话生效。 */
        skin_sel = FLAVOR_CLASSIC;
        if (!ro_mode_active()) cdeconf_save_skin(FLAVOR_CLASSIC);
        gui_skin_apply(FLAVOR_CLASSIC, 0);
    }
    st_apply_theme();
    anim_reduced(0);                        /* 重置 = 动画开回 */
    gui_desktop_icons_rebuild();
    gui_repaint_all();
    st_rebuild_content();
}

static void st_notif_master_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    notif_on = notif_on ? 0 : 1;
    st_save_kv(ST_CDE_PATH, "notif", notif_on ? "on" : "off");

    block *rows[2] = { btable_get(st_banner_row), btable_get(st_sound_row) };
    for (int r = 0; r < 2; r++) {
        block *row = rows[r];
        if (!row) continue;
        row->inert = !notif_on;
        gui_mark_dirty(row->id);
        for (block *c = row->first_child; c; c = c->next_sibling) {
            if (c->kind == BLK_RECT) c->inert = !notif_on;
            gui_mark_dirty(c->id);
        }
    }
    gui_mark_dirty(gui_root_block()->id);
    gui_force_next_frame();
}

/* ---- 关闭 / 根点击 ------------------------------------------------------------------ */

static void st_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    gui_settings_close();
}

/* 键盘上下键：在侧栏导航条目间循环切换（搜索框聚焦时由 ib_key 接管，本钩子返回 0 放行）。 */
static int st_key(int code, void *ud) {
    (void)ud;
    if (!st_active) return 0;
    if (code == KB_DOWN) {
        st_nav_select((st_page + 1) % PAGE_N);
        return 1;
    }
    if (code == KB_UP) {
        st_nav_select((st_page + PAGE_N - 1) % PAGE_N);
        return 1;
    }
    return 0;
}

static void st_root_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (!st_active) return;
    gui_raise_to_front(st_root);
    /* 输入框失焦后 input.c 会把钩子清成 0；点回设置窗重新挂回导航钩子。 */
    gui_set_key_hook(st_key, 0);
    ser_write("FOCUS:kind=settings idx=0\n");
}

/* ---- 语言同步（外部钩子） ------------------------------------------------------------ */

void st_refresh_options(void) {
    if (!st_active) return;
    st_rebuild_content();
}

void st_lang_sync(void) {
    if (!st_active) return;
    block *t = btable_get(st_title_blk);
    if (t) { t->text = trs("Settings", "设置"); gui_mark_dirty(t->id); }
    st_refresh_options();
}

/* ---- 打开 / 关闭 ---------------------------------------------------------------------- */

void gui_settings_close(void) {
    if (!st_active) return;
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(st_root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    st_path_probe("close");
    crash_set_win(0, 0, 0, surf_pool_bytes(), kvheap_inuse_bytes());
    st_open_probe = 0;
    sb_trace_set(0);
    gui_set_key_hook(0, 0);
    if (st_inst_id) { inst_unregister(st_inst_id); st_inst_id = 0; }
    st_free_viewer();
    if (st_root)   { b_remove(st_root); st_root = 0; }
    st_body = st_side = st_view = 0;
    st_title_blk = 0; st_pv_blk = 0; st_search_input = 0;
    st_banner_row = st_sound_row = 0;
    for (int i = 0; i < ST_NAV_N; i++) st_nav[i] = 0;
    st_active = 0;
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

void gui_settings_open(void) {
    gui_settings_close();
    tg_n = 0;
    st_load();
    st_open_probe = 1;              /* 首帧布局完成后由 frame_tick 打 ST:path=open */
    st_last_w = st_last_h = 0;
    st_last_sy = 0;

    int pg = st_open_page;
    st_open_page = PAGE_GENERAL;
    if (pg < 0 || pg >= PAGE_N) pg = PAGE_GENERAL;

    const struct style *tok = gui_active_style();
    /* 上游风味：1px 黑内线 + 白衬边的窗框需要 3px 留边，窗口随之略放大。 */
    int up_skin = (tok->flavor == FLAVOR_UPSTREAM);
    int fpad = up_skin ? 2 : 0;
    int win_w = ST_WIN_W + 2 * fpad, win_h = ST_WIN_H + 2 * fpad;

    block_id root_id = gui_root_block()->id;
    blk_spec root = st_panel(LAYER_WORK, win_w, win_h, 1);
    root.pad_l = fpad; root.pad_r = fpad; root.pad_t = fpad; root.pad_b = fpad;
    root.gap = 0;
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;
    root.on_click = st_root_click;
    st_title_blk = 0;
    st_root = b_column(root_id, &root);
    block *pr = btable_get(st_root);
    if (pr) {
        int x = (disp_w() - win_w) / 2;
        int y = 16 - fpad;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        gui_set_pos(pr, x, y);
        pr->st.corner_radius = tok->flavor == FLAVOR_FRESH ? 14 :
                              tok->flavor == FLAVOR_UPSTREAM ? 0 : 8;
    }

    /* 标题条 */
    blk_spec title = st_panel(LAYER_WORK, ST_WIN_W, ST_TITLE_H, 0);
    title.role_bg = ROLE_TITLE; title.bg = INHERIT_COLOR;
    title.pad_l = 12; title.pad_r = 10; title.gap = 8;
    title.align_cross = XALN_CENTER;
    block_id tbar = b_row(st_root, &title);
    /* T-2026-12-13-07：旧序是 [3圆][grow][居中标题][关闭圆]——圆点跑到左缘、
     * 标题被居中挤位；改为 Windows 口径 [标题左置][grow][圆点组贴右]，
     * 与 gui_tbar_dots 的「组内三圆 + 组贴右」保持同一视觉。 */
    blk_spec tt = st_panel(LAYER_WORK, 0, 16, 0);
    tt.align_main = ALN_START; tt.font_size = 0;
    tt.role_fg = ROLE_TITLE_FG; tt.role_bg = ROLE_NONE;
    st_title_blk = st_txt(tbar, &tt, trs("Settings", "设置"));
    if (tok->bold_title) {
        block *tb = btable_get(st_title_blk);
        if (tb) tb->font_bold = 1;
    }

    {
        block_id sp = b_space(tbar, 0, 0);
        block *spb = btable_get(sp);
        if (spb) spb->grow = 1;
    }

    if (up_skin) {
        /* 上游：右侧三枚 3D 方块窗控钮（最小化 / 最大化 / 关闭）。 */
        blk_spec cg = st_panel(LAYER_WORK, 52, 16, 0);
        cg.gap = 2; cg.role_bg = ROLE_NONE; cg.bg = INHERIT_COLOR;
        cg.align_main = ALN_END; cg.align_cross = XALN_CENTER;
        block_id cgid = b_row(tbar, &cg);
        gui_tbar_classic_button(cgid, LAYER_WORK, 1, 0);
        gui_tbar_classic_button(cgid, LAYER_WORK, 2, 0);
        gui_tbar_classic_button(cgid, LAYER_WORK, 0, st_close_click);
    } else {
        blk_spec dots = st_panel(LAYER_WORK, 52, 12, 0);
        dots.gap = 8; dots.role_bg = ROLE_NONE; dots.bg = INHERIT_COLOR;
        dots.align_main = ALN_END;
        block_id dotsid = b_row(tbar, &dots);
        uint32_t dotc[3] = { tok->dot_min, tok->dot_full, tok->dot_close };
        for (int i = 0; i < 3; i++) {
            blk_spec d = st_panel(LAYER_WORK, 12, 12, 0);
            d.role_bg = ROLE_NONE; d.bg = INHERIT_COLOR;
            block *db = btable_get(b_rect(dotsid, &d));
            if (db) {
                db->render = st_dot_render;
                db->usr = (void *)(intptr_t)dotc[i];
                if (i == 2) db->on_click = st_close_click;   /* 最右红圆 = 关闭 */
            }
        }
    }

    /* 主体 */
    blk_spec body = st_panel(LAYER_WORK, ST_WIN_W, ST_BODY_H, 0);
    body.gap = 8; body.grow = 1; body.align_cross = XALN_STRETCH;
    st_body = b_row(st_root, &body);

    st_build_sidebar();

    /* 内容视口：OVF_SCROLL，超高走内核滚动条。 */
    blk_spec vp = st_panel(LAYER_WORK, ST_CONTENT_W, 0, 0);
    vp.pad_l = 24; vp.pad_r = 24; vp.pad_t = 16; vp.pad_b = 16;
    vp.gap = 16;
    vp.grow = 1; vp.align_cross = XALN_STRETCH;
    vp.overflow = OVF_SCROLL;
    vp.scroll_axis = 0;
    vp.scrollbar = 0;
    st_view = b_column(st_body, &vp);

    if (ro_mode_active()) {
        blk_spec pv = st_panel(LAYER_CONTENT, 0, 16, 0);
        pv.role_bg = ROLE_NONE; pv.role_fg = ROLE_ACCENT;
        st_copy(st_pv_txt, (int)sizeof(st_pv_txt), ro_mode_banner());
        st_pv_blk = st_txt(st_view, &pv, st_pv_txt);
    }

    st_nav_select(pg);
    gui_set_key_hook(st_key, 0);

    st_inst_id = inst_register(INST_KIND_SET, st_root,
                                trs("Settings", "设置"), 0, 0);
    sb_trace_set(1);
    ser_write("SETTINGS:inst="); st_dec(st_inst_id);
    ser_write(" kind=settings\n");

    st_active = 1;
    layout_run();
    gui_focus_set(st_inst_id);
}

/* ---- 几何探针（门禁 / 调试） ------------------------------------------------------------ */

void st_layout_rects(int i, int *x, int *y, int *w, int *h) {
    block *b = (i < 0) ? btable_get(st_root) : 0;
    if (!b) {
        if (x) *x = 0; if (y) *y = 0; if (w) *w = 0; if (h) *h = 0;
        return;
    }
    if (x) *x = b->x;
    if (y) *y = b->y;
    if (w) *w = b->w;
    if (h) *h = b->h;
}

void st_probe_rects(int i, int *x, int *y, int *w, int *h) {
    block *b = 0;
    if (i < 0)       b = btable_get(st_root);
    else if (i == 2) b = btable_get(st_body);
    else if (i == 3) b = btable_get(st_side);
    else if (i == 4) b = btable_get(st_view);
    else if (i == 0) {
        block *v = btable_get(st_view);
        if (v) {
            block *c = v->first_child;
            while (c && c->next_sibling) c = c->next_sibling;
            b = c;
        }
    }
    if (!b) {
        if (x) *x = 0; if (y) *y = 0; if (w) *w = 0; if (h) *h = 0;
        return;
    }
    if (x) *x = b->x;
    if (y) *y = b->y;
    if (w) *w = b->w;
    if (h) *h = b->h;
}

/* v2.87 内容动画探针：设置页视口内卡片（st_view 直接子块）数量与 alpha。 */
int st_anim_cards(void) {
    block *v = btable_get(st_view);
    int n = 0;
    for (block *c = v ? v->first_child : 0; c; c = c->next_sibling) n++;
    return n;
}

int st_anim_card_alpha(int i) {
    block *v = btable_get(st_view);
    block *c = v ? v->first_child : 0;
    while (c && i-- > 0) c = c->next_sibling;
    return c ? (int)c->alpha : -1;
}

/* ---- 无头探针（既有契约保留） ----------------------------------------------------------- */

static const char *st_theme_name(int m) {
    return m == 1 ? "light" : m == 2 ? "dark" : "auto";
}

static void st_b_readback(void) {
    uint32_t acc = 0;
    gui_token_accent(&acc);
    ser_write("UI:theme=");
    ser_write(st_theme_name(theme_mode));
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

void gui_probe_settings_ui(void) {
    gui_begin();
    gui_settings_open();
    layout_run();
    st_b_readback();
    gui_settings_close();
    gui_end();
}

void gui_probe_settings_b(int grp, int i) {
    gui_begin();
    gui_settings_open();
    layout_run();
    switch (grp) {
        case 0: theme_mode = i; st_apply_theme(); break;
        case 1: g_fontsize = i;
                st_save_kv(ST_CDE_PATH, "fontsize",
                           i == 0 ? "small" : i == 2 ? "large" : "default");
                break;
        case 4: g_anim_on = i ? 1 : 0; anim_reduced(g_anim_on ? 0 : 1);
                st_save_kv(ST_CDE_PATH, "anim", g_anim_on ? "on" : "off");
                break;
        default: break;
    }
    gui_frame();
    st_b_readback();
    gui_settings_close();
    gui_end();
}

void gui_probe_settings_mouse(int speed, int style) {
    gui_begin();
    gui_settings_open();
    layout_run();
    if (speed >= 1) mouse_cfg_set_speed(speed);
    mouse_cfg_set_style(style);
    gui_frame();
    ser_write("SETTINGS:mouse-probe speed=");
    st_dec((uint32_t)mouse_cfg_speed());
    ser_write(" style=");
    ser_write(mouse_cfg_style() ? "white" : "default");
    ser_write("\n");
    gui_settings_close();
    gui_end();
}

void gui_probe_settings_accent(int idx) {
    gui_begin();
    gui_settings_open();
    layout_run();
    st_apply_accent(idx);
    gui_frame();
    ser_write("SETTINGS:accent-probe idx=");
    st_dec((uint32_t)(idx < 0 ? 0 : idx));
    ser_write(" rgb=");
    ser_write(pal_hex(PAL_ACCENT));
    ser_write("\n");
    gui_settings_close();
    gui_end();
}

int gui_settings_active(void) { return st_active; }

/* 取证探针：开窗并切到指定页（n=0..3）；expand=1 展开高级组。 */
void gui_probe_settings_page(int n, int expand) {
    gui_begin();
    gui_settings_open();
    layout_run();
    if (n >= 0 && n < PAGE_N) st_nav_select(n);
    if (expand) { st_advanced_open = 1; st_rebuild_content(); }
    gui_frame();
    gui_end();
}

/* 取证：在通用页（展开高级、有溢出）视口上走滚轮 + 拖 thumb，回读 scroll_y 三段。 */
void gui_probe_settings_scroll(void) {
    gui_begin();
    gui_settings_open();
    st_advanced_open = 1;
    st_nav_select(PAGE_GENERAL);
    layout_run();
    block *v = btable_get(st_view);
    if (!v) { gui_end(); return; }
    int sy0 = v->scroll_y;
    sb_wheel(v, 1); sb_wheel(v, 1);
    int syw = v->scroll_y;
    int tx = v->x + v->w - 3;
    sb_mouse(v, tx, v->y + 16, 0);
    sb_mouse(v, tx, v->y + v->h - 10, 1);
    sb_mouse(v, tx, v->y + v->h - 10, 2);
    int syd = v->scroll_y;
    ser_write("ST:sb-move before="); st_dec((uint32_t)sy0);
    ser_write(" wheel="); st_dec((uint32_t)syw);
    ser_write(" drag="); st_dec((uint32_t)syd);
    ser_write("\n");
    gui_frame();
    gui_end();
}

/* 持久桌面内：在已开窗上切到指定页（供 shell 截图链路调用，不走 headless begin/end）。 */
void gui_settings_select_page(int n, int expand) {    if (!st_active) return;
    if (expand) st_advanced_open = 1;
    if (n >= 0 && n < PAGE_N) st_nav_select(n);
    layout_run();
    gui_frame();
}

/* 取证探针：开窗并按关键字过滤侧栏（验证搜索过滤态）。 */
void gui_probe_settings_search(const char *q) {
    gui_begin();
    gui_settings_open();
    layout_run();
    st_copy(st_search, sizeof(st_search), q ? q : "");
    st_apply_filter();
    gui_frame();
    gui_end();
}
