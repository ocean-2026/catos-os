/*
 * filemgr.c -- 资源管理器（GUI，Finder 形态；2026-12-09 UI-G2 重构）。
 *
 * 结构（720×480，8px 栅格，token 语义色，四角各保各）：
 *   标题栏 32  ：gui_tbar_build（标题 Files N + 三色圆点，圆点色走 token）
 *   工具栏 48  ：<-/-> 历史、路径面包屑（可点）、图标/列表视图切换、搜索框
 *   主体   grow：左侧边栏 176（可折叠 40）/ 内容区（图标 96 网格或四列列表）/
 *                右侧预览栏 176（选中时显示属性）
 *   状态栏 24  ：项数 / 已选 / 可用空间 / 排序 / 视图
 *
 * 交互：单击选中（Space 多选，Ctrl+A 全选）、双击打开（目录/文本/lnk）、
 * 右键上下文菜单（打开/重命名/删除/新建文件夹/属性）、滚轮、↑↓/Enter/
 * Backspace、搜索（/ 或点搜索框）、空目录空态、长名省略号。
 *
 * 多实例池 FM_MAX、registry 登记、ui_cascade_place、POS:fm 串口行等既有
 * 口径全部保留（回归红线，见 artifacts/nightshift/20261209-跨夜UI.md）。
 * 颜色一律取 gui_active_style() 语义 token；本文件不允许出现 RGB 字面量。
 */
#include "gui/gui.h"
#include "gui/lnk.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "fs.h"
#include "fat.h"
#include "gfx24.h"
#include "display.h"
#include "keyboard.h"
#include "serial_log.h"
#include "kvheap.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"
#include "lang.h"
#include "ro_mode.h"

/* ---- 几何（8px 栅格；除 1px 分隔线与 16px 图标外均为 8 的倍数） ---- */
#define FM_W            720
#define FM_H            480
#define FM_RADIUS       12
#define FM_PAD          12
#define FM_GAP          8
#define FM_TITLE_H      32
#define FM_TOOLBAR_H    48
#define FM_STATUS_H     24
#define FM_SIDEBAR_W    176
#define FM_SIDEBAR_MIN  40
#define FM_SB_PAD       8
#define FM_SB_ICON      16
#define FM_SB_TEXT      40
#define FM_PREVIEW_W    184
#define FM_ROW_H        32
#define FM_HEAD_H       32
#define FM_HEAD_GAP     8
#define FM_GRID_W       96
#define FM_GRID_H       104
#define FM_GRID_GAP     8
/* 图标单元纵向真分配：图标区 64 + 间距 8 + 名称行 18 + 类型行 14 = 104。 */
#define FM_GRID_ICON_ZONE 64
#define FM_GRID_NAME_ROW  18
#define FM_GRID_TYPE_ROW  14
#define FM_CARD_R       8
#define FM_BTN_W        32
#define FM_BTN_H        28
#define FM_SEARCH_W     160
#define FM_VIEWBTN_W    40
#define FM_MENU_W       176
#define FM_MENU_ROW_H   32

#define FM_MAX_ENT      96
#define FM_MAX          3
#define FM_HIST_MAX     16
#define FM_NAME_LEN     FS_NAME_MAX

/* D5-c：窗口默认尺寸随屏幕分辨率派生。死守：模式尺寸不可靠（<320/240）或
 * 算出宽度过小一律回退 720×480，避免负宽/退化布局。 */
static void fm_win_size(int sw, int sh, int *w, int *h) {
    if (sw < 320 || sh < 240) { *w = 720; *h = 480; return; }
    if (sw >= 1200) { *w = 1000; *h = 700; }
    else            { *w = 720;  *h = 480; }
    if (*w > sw - 16) *w = sw - 16;
    if (*h > sh - 16) *h = sh - 16;
    if (*w < 320) { *w = 720; *h = 480; }
}

#define FM_VIEW_ICON    0
#define FM_VIEW_LIST    1
#define FM_SORT_NAME    0
#define FM_SORT_SIZE    1
#define FM_SORT_TIME    2

#define FM_EDIT_NONE    0
#define FM_EDIT_NEWDIR  1
#define FM_EDIT_RENAME  2

#define FM_MENU_OPEN    0
#define FM_MENU_RENAME  1
#define FM_MENU_DELETE  2
#define FM_MENU_NEWDIR  3
#define FM_MENU_PROPS   4

typedef struct fm_inst {
    int       in_use;
    int       slot;
    uint32_t  inst_id;
    block_id  root, title_blk, toolbar, sidebar, content, preview, status_blk;
    char      cwd[FS_PATH_MAX];

    int       n;                              /* 真实条目数 */
    char      names[FM_MAX_ENT][FM_NAME_LEN]; /* 去掉尾部 '/' 的显示名 */
    struct fs_raw_ent raw[FM_MAX_ENT];
    int       order[FM_MAX_ENT];              /* 可见条目（过滤+排序后）→ raw 下标 */
    int       dn;                             /* 可见条目数 */

    uint8_t   sel_map[FM_MAX_ENT];
    int       sel;                            /* 主选中（order 下标） */
    int       scroll;                         /* 首个可见行 */

    uint8_t   view;                           /* FM_VIEW_* */
    uint8_t   sort_key, sort_asc;
    uint8_t   sidebar_min;                    /* 折叠态 */
    uint8_t   preview_on;
    uint8_t   search_mode, edit_mode, info_mode;
    char      filter[40];
    char      edit_buf[FM_NAME_LEN];

    char      status[160];
    char      notice[72];                     /* 状态栏可见提示（ASCII，见 fm_status_render） */
    char      title_buf[40];
    char      hist[FM_HIST_MAX][FS_PATH_MAX];
    int       hn, hi;

    block_id  menu;
    int       menu_n;
    int       menu_x, menu_y;

    char      crumbs[6][FM_NAME_LEN];
    int       ncrumb;
} fm_inst_t;

static fm_inst_t *pool[FM_MAX] = { 0 };

static void fm_refresh(fm_inst_t *f);
static void fm_repaint(fm_inst_t *f);
static void fm_open_entry(fm_inst_t *f, int d);
static void fm_open_parent(fm_inst_t *f);
static void fm_crumbs(fm_inst_t *f);
static void fm_focus(int slot);
static fm_inst_t *fm_slot_inst(int slot);
static int  fm_key(int code, void *ud);
static int  fm_wheel(int dz, void *ud);

/* ---- 小工具 --------------------------------------------------------------- */

static int xlen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
static void xcopy(char *d, int cap, const char *s) {
    int n = xlen(s); if (n > cap - 1) n = cap - 1;
    for (int i = 0; i < n; i++) d[i] = s[i];
    d[n] = 0;
}
static void xcat(char *d, int cap, const char *s) {
    int o = xlen(d); int n = xlen(s);
    for (int i = 0; i < n && o < cap - 1; i++) d[o++] = s[i];
    d[o] = 0;
}
static void fm_dec_cat(char *d, int cap, uint32_t v) {
    /* T-2026-12-10-15 源头兜底：本函数按"写新值"口径先把目标缓冲清成空串，
     * 避免调用方漏清时未初始化的栈字节被 xlen 读到、解码成缺字 '?' 前缀。
     * 根因是未初始化缓冲 + 追加式格式化，不是格式串/缺字表问题。 */
    d[0] = 0;
    char b[12]; int n = 0;
    if (!v) b[n++] = '0';
    while (v) { b[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) { char one[2] = { b[--n], 0 }; xcat(d, cap, one); }
}
static void fm_ser_dec(uint32_t v) {
    char buf[12]; int n = 0;
    if (v == 0) { ser_putc('0'); return; }
    while (v) { buf[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) ser_putc(buf[--n]);
}
static int fm_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int fm_streq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == 0 && *b == 0;
}
static int fm_namecmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = fm_lower(*a), cb = fm_lower(*b);
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return fm_lower(*a) - fm_lower(*b);
}

/* UTF-8 解码：返回字节数；宽字符（>=0x1100）按 16px 计。 */
static int fm_u8(const char *s, uint32_t *cp) {
    unsigned char c = (unsigned char)s[0];
    if (!c) { *cp = 0; return 0; }
    if (c < 0x80) { *cp = c; return 1; }
    if ((c & 0xE0) == 0xC0 && s[1]) { *cp = ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F); return 2; }
    if ((c & 0xF0) == 0xE0 && s[1] && s[2]) {
        *cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (uint32_t)(s[2] & 0x3F);
        return 3;
    }
    *cp = '?'; return 1;
}
static int fm_cpw(uint32_t cp) { return cp >= 0x1100u ? 16 : 8; }

/* 超宽 → 截断 + "..."；maxw 是可用像素宽。 */
static void fm_ell(const char *s, int maxw, char *out, int cap) {
    int w = 0, n = 0;
    out[0] = 0;
    if (maxw <= 24 || cap < 6) return;
    const char *p = s;
    while (p && *p) {
        uint32_t cp; int len = fm_u8(p, &cp);
        if (!len) break;
        if (w + fm_cpw(cp) > maxw - 24 || n + len >= cap - 4) break;
        for (int k = 0; k < len; k++) out[n++] = p[k];
        w += fm_cpw(cp);
        p += len;
    }
    if (p && *p) { out[n++] = '.'; out[n++] = '.'; out[n++] = '.'; }
    out[n] = 0;
}

static void fm_draw(const char *s, int x, int y, uint32_t color) {
    gui_draw_text_utf8(x, y, s, color, 1);
}

static const struct style *fm_tok(void) { return gui_active_style(); }

/* 块内自绘的圆角底（原语 gui_fill_round_rect 由 paint.c 提供）。 */
static void fm_card(int x, int y, int w, int h, int r, uint32_t rgb) {
    int lim = (w < h ? w : h) / 2;
    if (r > lim) r = lim;
    gui_fill_round_rect(x, y, w, h, r, rgb);
}

/* ---- 实例/焦点 ------------------------------------------------------------ */

static fm_inst_t *fm_reg_active_inst(void) {
    const inst_rec_t *a = inst_active();
    if (a && a->kind == INST_KIND_FM) return (fm_inst_t *)a->focus_ud;
    return 0;
}

static fm_inst_t *fm_slot_inst(int slot) {
    if (slot < 0 || slot >= FM_MAX || !pool[slot] || !pool[slot]->in_use) return 0;
    return pool[slot];
}

static void fm_focus(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    if (!f || !f->inst_id) return;
    gui_focus_set(f->inst_id);
    ser_write("FM:focus idx="); fm_ser_dec((uint32_t)slot); ser_write("\n");
    ser_write("FOCUS:kind=files idx="); fm_ser_dec((uint32_t)slot); ser_write("\n");
}

/* ---- 类型/大小/时间 ------------------------------------------------------- */

static int fm_is_dir(const fm_inst_t *f, int i) {
    return (f->raw[i].attr & FAT_ATTR_DIR) != 0;
}

static const char *fm_type_label(const char *name, int is_dir) {
    if (is_dir) return trs("Folder", "文件夹");
    const char *dot = 0;
    for (const char *p = name; p && *p; p++) if (*p == '.') dot = p;
    if (dot && dot[1]) {
        const char *e = dot + 1;
        struct { const char *ext; const char *en; const char *zh; } tab[] = {
            { "txt", "Text", "文本" }, { "md", "Text", "文本" },
            { "log", "Text", "文本" }, { "cfg", "Text", "文本" },
            { "bmp", "Image", "图片" }, { "ppm", "Image", "图片" },
            { "png", "Image", "图片" }, { "jpg", "Image", "图片" },
            { "ce",  "App",   "应用" }, { "lnk", "Shortcut", "快捷方式" },
        };
        for (unsigned i = 0; i < sizeof(tab) / sizeof(tab[0]); i++) {
            int k = 0, ok = 1;
            for (; tab[i].ext[k]; k++) {
                if (fm_lower(e[k]) != tab[i].ext[k]) { ok = 0; break; }
            }
            if (ok && e[k] == 0) return trs(tab[i].en, tab[i].zh);
        }
    }
    return trs("File", "文件");
}

static uint32_t fm_icon_color(const fm_inst_t *f, int i) {
    const struct style *tok = fm_tok();
    if (fm_is_dir(f, i)) return tok->icon_dir;
    const char *dot = 0;
    for (const char *p = f->names[i]; p && *p; p++) if (*p == '.') dot = p;
    if (dot) {
        const char *e = dot + 1;
        if ((fm_lower(e[0]) == 'b' && fm_lower(e[1]) == 'm' && fm_lower(e[2]) == 'p') ||
            (fm_lower(e[0]) == 'p' && (fm_lower(e[1]) == 'p' || fm_lower(e[1]) == 'n')) ||
            (fm_lower(e[0]) == 'j' && fm_lower(e[1]) == 'p'))
            return tok->icon_image;
    }
    return tok->icon_file;
}

static void fm_fmt_size(uint32_t v, char *out, int cap) {
    if (v < 1024u) { xcopy(out, cap, ""); fm_dec_cat(out, cap, v); xcat(out, cap, " B"); return; }
    if (v < 1024u * 1024u) {
        uint32_t k = v / 1024u;
        xcopy(out, cap, ""); fm_dec_cat(out, cap, k); xcat(out, cap, " KB");
        return;
    }
    uint32_t whole = v / (1024u * 1024u), frac = (v % (1024u * 1024u)) * 10u / (1024u * 1024u);
    xcopy(out, cap, ""); fm_dec_cat(out, cap, whole); xcat(out, cap, ".");
    { char d[2] = { (char)('0' + frac), 0 }; xcat(out, cap, d); }
    xcat(out, cap, " MB");
}

/* FAT 写入时间 → "MM-DD HH:MM"；无记录时 "--"。 */
static void fm_fmt_time(const fm_inst_t *f, int i, char *out, int cap) {
    uint16_t d = f->raw[i].wdate, t = f->raw[i].wtime;
    if (!d) { xcopy(out, cap, "--"); return; }
    int m = (d >> 5) & 0x0F, day = d & 0x1F;
    int hh = (t >> 11) & 0x1F, mm = (t >> 5) & 0x3F;
    char b[20]; int n = 0;
    b[n++] = (char)('0' + (m / 10) % 10); b[n++] = (char)('0' + m % 10);
    b[n++] = '-';
    b[n++] = (char)('0' + (day / 10) % 10); b[n++] = (char)('0' + day % 10);
    b[n++] = ' ';
    b[n++] = (char)('0' + (hh / 10) % 10); b[n++] = (char)('0' + hh % 10);
    b[n++] = ':';
    b[n++] = (char)('0' + (mm / 10) % 10); b[n++] = (char)('0' + mm % 10);
    b[n] = 0;
    xcopy(out, cap, b);
}

static uint32_t fm_free_bytes(void) {
    uint32_t clusters = fat_free_clusters();
    uint32_t csize = fat_cluster_size();
    if (!clusters || !csize) return 0;
    return clusters * csize;
}

/* ---- 排序 / 过滤 ---------------------------------------------------------- */

static int fm_match_filter(const fm_inst_t *f, int i) {
    if (f->filter[0] == 0) return 1;
    const char *s = f->names[i];
    for (const char *p = s; *p; p++) {
        int k = 0, ok = 1;
        for (; f->filter[k]; k++) {
            if (!p[k] || fm_lower(p[k]) != fm_lower(f->filter[k])) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

static int fm_cmp(const fm_inst_t *f, int ia, int ib) {
    int da = fm_is_dir(f, ia), db = fm_is_dir(f, ib);
    if (da != db) return da ? -1 : 1;
    int r = 0;
    if (f->sort_key == FM_SORT_SIZE) {
        uint32_t sa = fm_is_dir(f, ia) ? 0 : f->raw[ia].size;
        uint32_t sb = fm_is_dir(f, ib) ? 0 : f->raw[ib].size;
        r = (sa < sb) ? -1 : (sa > sb) ? 1 : 0;
    } else if (f->sort_key == FM_SORT_TIME) {
        uint32_t ta = ((uint32_t)f->raw[ia].wdate << 16) | f->raw[ia].wtime;
        uint32_t tb = ((uint32_t)f->raw[ib].wdate << 16) | f->raw[ib].wtime;
        r = (ta < tb) ? -1 : (ta > tb) ? 1 : 0;
    }
    if (r == 0) r = fm_namecmp(f->names[ia], f->names[ib]);
    return f->sort_asc ? r : -r;
}

static void fm_rebuild_disp(fm_inst_t *f) {
    f->dn = 0;
    for (int i = 0; i < f->n; i++) {
        if (!fm_match_filter(f, i)) continue;
        f->order[f->dn++] = i;
    }
    for (int i = 1; i < f->dn; i++) {
        int v = f->order[i], j = i - 1;
        while (j >= 0 && fm_cmp(f, v, f->order[j]) < 0) {
            f->order[j + 1] = f->order[j]; j--;
        }
        f->order[j + 1] = v;
    }
    for (int i = 0; i < FM_MAX_ENT; i++) f->sel_map[i] = 0;
    if (f->sel >= f->dn) f->sel = f->dn ? f->dn - 1 : -1;
    if (f->sel < 0 && f->dn) f->sel = 0;
    if (f->sel >= 0) f->sel_map[f->sel] = 1;
    f->scroll = 0;
}

/* ---- 可见行/网格几何 ------------------------------------------------------ */

static int fm_cols(const fm_inst_t *f) {
    block *c = btable_get(f->content);
    if (!c) return 1;
    int inner = c->w - FM_GRID_GAP * 2;      /* 左右各 8 */
    int cols = (inner + FM_GRID_GAP) / (FM_GRID_W + FM_GRID_GAP);
    return cols < 1 ? 1 : cols;
}

static int fm_visible_rows(const fm_inst_t *f) {
    block *c = btable_get(f->content);
    if (!c) return 1;
    if (f->view == FM_VIEW_LIST) return (c->h - FM_HEAD_H - FM_HEAD_GAP) / FM_ROW_H;
    int rows = (c->h - FM_GRID_GAP * 2) / (FM_GRID_H + FM_GRID_GAP);
    return rows < 1 ? 1 : rows;
}

static void fm_clamp_scroll(fm_inst_t *f) {
    int maxs = f->dn - fm_visible_rows(f);
    if (f->view == FM_VIEW_ICON) {
        int rows = (f->dn + fm_cols(f) - 1) / fm_cols(f);
        maxs = rows - fm_visible_rows(f);
    }
    if (maxs < 0) maxs = 0;
    if (f->scroll > maxs) f->scroll = maxs;
    if (f->scroll < 0) f->scroll = 0;
}

/* ---- 状态行 -------------------------------------------------------------- */

static void fm_update_status(fm_inst_t *f) {
    xcopy(f->status, sizeof(f->status), "");
    fm_dec_cat(f->status, sizeof(f->status), (uint32_t)f->dn);
    xcat(f->status, sizeof(f->status), trs(" items", " 项"));
    if (f->filter[0]) { xcat(f->status, sizeof(f->status), trs(" · filter ", " · 过滤 ")); xcat(f->status, sizeof(f->status), f->filter); }
    block *st = btable_get(f->status_blk);
    if (st) gui_mark_dirty(st->id);
}

static int fm_sel_count(fm_inst_t *f) {
    int n = 0;
    for (int i = 0; i < f->dn; i++) if (f->sel_map[i]) n++;
    return n;
}

static void fm_repaint(fm_inst_t *f) {
    if (!f) return;
    block *b;
    if ((b = btable_get(f->content))) gui_mark_dirty(b->id);
    if ((b = btable_get(f->sidebar))) gui_mark_dirty(b->id);
    if ((b = btable_get(f->toolbar))) gui_mark_dirty(b->id);
    if ((b = btable_get(f->preview))) gui_mark_dirty(b->id);
    if ((b = btable_get(f->status_blk)))  gui_mark_dirty(b->id);
}

/* ---- 刷新（枚举 + 排序 + 重绘） ------------------------------------------- */

static void fm_refresh(fm_inst_t *f) {
    if (!f || !f->content) return;
    int hidden = 0;
    f->n = fs_enum_entries_raw(f->cwd, f->raw, FM_MAX_ENT, &hidden);
    if (f->n < 0) f->n = 0;
    char names[FM_MAX_ENT][FM_NAME_LEN];
    int nn = fs_enum_entries(f->cwd, names, FM_MAX_ENT);
    for (int i = 0; i < f->n; i++) {
        xcopy(f->names[i], FM_NAME_LEN, (i < nn) ? names[i] : f->raw[i].name);
        int l = xlen(f->names[i]);
        if (l && f->names[i][l - 1] == '/') f->names[i][l - 1] = 0;
    }
    fm_rebuild_disp(f);
    fm_update_status(f);
    fm_clamp_scroll(f);
    if (f->dn == 0) {
        ser_write("FM:empty path="); ser_write(f->cwd); ser_write("\n");
    }
    ser_write("FM:view ");
    ser_write(f->view == FM_VIEW_LIST ? "list" : "icon");
    ser_write(" items="); fm_ser_dec((uint32_t)f->dn);
    ser_write(" sel="); fm_ser_dec((uint32_t)(f->sel < 0 ? 0 : f->sel));
    ser_write("\n");
    fm_repaint(f);
}

/* ---- 导航 ---------------------------------------------------------------- */

static void fm_hist_push(fm_inst_t *f, const char *path) {
    if (f->hi + 1 < FM_HIST_MAX) {
        f->hi++;
        xcopy(f->hist[f->hi], FS_PATH_MAX, path);
        f->hn = f->hi + 1;
    } else {
        for (int i = 1; i < FM_HIST_MAX; i++) xcopy(f->hist[i - 1], FS_PATH_MAX, f->hist[i]);
        xcopy(f->hist[FM_HIST_MAX - 1], FS_PATH_MAX, path);
        f->hi = FM_HIST_MAX - 1;
        f->hn = FM_HIST_MAX;
    }
}

static void fm_nav_to(fm_inst_t *f, const char *path) {
    if (!path || !path[0] || fm_streq(path, f->cwd)) return;
    f->notice[0] = 0;
    char old[FS_PATH_MAX];
    xcopy(old, sizeof(old), f->cwd);
    xcopy(f->cwd, sizeof(f->cwd), path);
    fm_hist_push(f, old);
    f->sel = -1;
    fm_crumbs(f);
    fm_refresh(f);
    ser_write("FM:nav path="); ser_write(f->cwd);
    ser_write(" hist="); fm_ser_dec((uint32_t)f->hi);
    ser_write("\n");
}

static void fm_open_parent(fm_inst_t *f) {
    if (!f || xlen(f->cwd) <= 1) return;
    char p[FS_PATH_MAX];
    xcopy(p, sizeof(p), f->cwd);
    int o = xlen(p);
    while (o > 1 && p[o - 1] == '/') p[--o] = 0;
    int slash = o;
    while (slash > 0 && p[slash - 1] != '/') slash--;
    if (slash <= 1) { p[0] = '/'; p[1] = 0; }
    else p[slash] = 0;
    fm_nav_to(f, p);
}

static void fm_go_back(fm_inst_t *f) {
    if (f->hi <= 0) return;
    f->hi--;
    xcopy(f->cwd, sizeof(f->cwd), f->hist[f->hi]);
    f->sel = -1;
    fm_crumbs(f);
    fm_refresh(f);
    ser_write("FM:nav back path="); ser_write(f->cwd); ser_write("\n");
}

static void fm_go_fwd(fm_inst_t *f) {
    if (f->hi + 1 >= f->hn) return;
    f->hi++;
    xcopy(f->cwd, sizeof(f->cwd), f->hist[f->hi]);
    f->sel = -1;
    fm_crumbs(f);
    fm_refresh(f);
    ser_write("FM:nav fwd path="); ser_write(f->cwd); ser_write("\n");
}

static void fm_crumbs(fm_inst_t *f) {
    xcopy(f->crumbs[0], FM_NAME_LEN, "/");
    f->ncrumb = 1;
    const char *p = f->cwd;
    while (*p == '/') p++;
    while (*p && f->ncrumb < 6) {
        int n = 0;
        while (p[n] && p[n] != '/') n++;
        if (n >= FM_NAME_LEN) n = FM_NAME_LEN - 1;
        for (int i = 0; i < n; i++) f->crumbs[f->ncrumb][i] = p[i];
        f->crumbs[f->ncrumb][n] = 0;
        f->ncrumb++;
        p += n;
        while (*p == '/') p++;
    }
}

static void fm_crumb_path(const fm_inst_t *f, int idx, char *out, int cap) {
    xcopy(out, cap, "/");
    for (int i = 1; i <= idx && i < f->ncrumb; i++) {
        if (xlen(out) > 1) xcat(out, cap, "/");
        xcat(out, cap, f->crumbs[i]);
    }
}

/* ---- 打开条目 ------------------------------------------------------------ */

static void fm_join(const char *dir, const char *name, char *out, int cap) {
    xcopy(out, cap, dir);
    int o = xlen(out);
    if (o == 0 || out[o - 1] != '/') { if (o < cap - 1) { out[o] = '/'; out[o + 1] = 0; } }
    xcat(out, cap, name);
}

static void fm_open_entry(fm_inst_t *f, int d) {
    if (!f || d < 0 || d >= f->dn) return;
    int i = f->order[d];
    char path[FS_PATH_MAX];
    fm_join(f->cwd, f->names[i], path, sizeof(path));
    if (fm_is_dir(f, i)) {
        ser_write("FM:open-entry name="); ser_write(f->names[i]); ser_write(" type=dir\n");
        fm_nav_to(f, path);
        return;
    }
    int dot = -1;
    for (int k = 0; k < xlen(f->names[i]); k++) if (f->names[i][k] == '.') dot = k;
    int is_txt = 0;
    if (dot >= 0) {
        const char *e = f->names[i] + dot + 1;
        if ((e[0] == 't' || e[0] == 'T') && (e[1] == 'x' || e[1] == 'X') &&
            (e[2] == 't' || e[2] == 'T') && e[3] == 0) is_txt = 1;
    }
    ser_write("FM:open-entry name="); ser_write(f->names[i]); ser_write(" type=file\n");
    if (lnk_is_path(f->names[i])) {
        char tgt[FS_PATH_MAX]; int dep = 0;
        int rc = lnk_resolve(path, tgt, sizeof(tgt), &dep);
        if (rc == LNK_OK) {
            /* 指向安装器的快捷方式：ro_mode_notice_install() 只写控制台，
             * 而 GUI 起来后控制台不可见 —— 必须同时落到状态栏，否则用户
             * 看到的还是"点了没反应"（本轮截图复核发现的）。
             * 注意不能走 fm_repaint()：它会调 fm_update_status() 把 N items
             * 写回去，刚设的说明立刻被覆盖。参照 .catpkg 分支只标脏。 */
            if (lnk_is_installer(tgt)) {
                xcopy(f->notice, sizeof(f->notice),
                      ro_mode_active()
                          ? "Installer needs reboot: pick \"Install CatOS\""
                          : "Installer runs from the install boot entry");
                block *stb = btable_get(f->status_blk);
                if (stb) gui_mark_dirty(stb->id);
                ser_write("FM:romode-note kind=install name=");
                ser_write(f->names[i]); ser_write("\n");
                lnk_dispatch(tgt);
                return;
            }
            lnk_dispatch(tgt);
        }
        fm_repaint(f);
        return;
    }
    /* .catpkg：预览态给"只在硬盘安装态可用"的专用文案，落到状态栏；
     * lnk_dispatch 侧还会打一条 ROMODE:note（同一交汇点，避免两处口径漂移）。 */
    {
        /* 注意：FAT 8.3 会把 `bc.catpkg` 截成 `bc.cat`（扩展名只留 3 字符），
         * 所以 filemgr 列表里看到的是 `.cat`。两种都认；真正的 .catpkg 长名
         * 要在 LFN 读取路径补齐后才可能在列表里出现。 */
        int nl = xlen(f->names[i]);
        int m = 0;
        if (nl >= 4) {
            const char *e4 = f->names[i] + nl - 4;
            if (e4[0] == '.' && (e4[1] == 'c' || e4[1] == 'C') &&
                (e4[2] == 'a' || e4[2] == 'A') && (e4[3] == 't' || e4[3] == 'T')) m = 1;
        }
        if (nl >= 7) {
            static const char k_pkg[] = ".catpkg";
            int m2 = 1;
            for (int k2 = 0; k2 < 7; k2++)
                if (f->names[i][nl - 7 + k2] != k_pkg[k2]) { m2 = 0; break; }
            if (m2) m = 1;
        }
        if (m && ro_mode_active()) {
            /* 状态栏只画 f->notice（ASCII），不画 f->status —— 之前只写 status，
             * 用户点了应用包界面毫无变化。中文在 8px 字模下会回落成 '?'。 */
            xcopy(f->notice, sizeof(f->notice),
                  "Package install needs the installed system");
            xcopy(f->status, sizeof(f->status),
                  trs("Preview: package is read-only; installing needs the installed system",
                      "预览模式：应用包只读，安装只在硬盘安装态可用"));
            block *stb = btable_get(f->status_blk);
            if (stb) gui_mark_dirty(stb->id);
            ser_write("FM:romode-note kind=catpkg name="); ser_write(f->names[i]); ser_write("\n");
            return;
        }
    }
    if (is_txt) gui_notepad_open(path);
    else {
        xcopy(f->notice, sizeof(f->notice), "Cannot open this file type");
        xcopy(f->status, sizeof(f->status), trs("Unsupported type", "不支持的类型"));
        block *st = btable_get(f->status_blk);
        if (st) gui_mark_dirty(st->id);
        ser_write("FM:open-unsupported name="); ser_write(f->names[i]); ser_write("\n");
    }
}

/* ---- 右键菜单 ------------------------------------------------------------ */

static void fm_menu_close(fm_inst_t *f) {
    if (!f || !f->menu) return;
    block *m = btable_get(f->menu);
    if (m) b_remove(m->id);
    f->menu = 0; f->menu_n = 0;
    if (f->root) gui_mark_dirty(f->root);
}

/* 预览模式（只读）下会写盘的菜单项：重命名 / 删除 / 新建文件夹。
 * 灰显 + 点击不开对话框，直接 ro_mode_block()，避免"弹了框、按回车才发现不落盘"。 */
static int fm_menu_row_is_write(int act) {
    return act == FM_MENU_RENAME || act == FM_MENU_DELETE || act == FM_MENU_NEWDIR;
}

static void fm_menu_item(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    fm_inst_t *f = (fm_inst_t *)b->usr;
    if (!f || !f->in_use) return;
    int act = (int)b->z;
    fm_menu_close(f);
    if (fm_menu_row_is_write(act) && ro_mode_active()) {
        ro_mode_block("文件管理写入 / filemgr write");
        xcopy(f->status, sizeof(f->status),
              trs("Preview mode: read-only, nothing is saved",
                  "预览模式：只读，改动不会保存"));
        block *st = btable_get(f->status_blk);
        if (st) gui_mark_dirty(st->id);
        ser_write("FM:romode-block act="); fm_ser_dec((uint32_t)act); ser_write("\n");
        return;
    }
    switch (act) {
    case FM_MENU_OPEN:
        if (f->sel >= 0 && f->sel < f->dn) fm_open_entry(f, f->sel);
        break;
    case FM_MENU_NEWDIR:
        f->edit_mode = FM_EDIT_NEWDIR;
        f->edit_buf[0] = 0;
        f->search_mode = 0;
        f->info_mode = 0;
        fm_repaint(f);
        ser_write("FM:dialog newdir\n");
        break;
    case FM_MENU_RENAME:
        if (f->sel >= 0 && f->sel < f->dn) {
            f->edit_mode = FM_EDIT_RENAME;
            xcopy(f->edit_buf, sizeof(f->edit_buf), f->names[f->order[f->sel]]);
            f->info_mode = 0;
            fm_repaint(f);
            ser_write("FM:dialog rename name="); ser_write(f->edit_buf); ser_write("\n");
        }
        break;
    case FM_MENU_DELETE: {
        if (f->sel < 0 || f->sel >= f->dn) break;
        int i = f->order[f->sel];
        char path[FS_PATH_MAX];
        fm_join(f->cwd, f->names[i], path, sizeof(path));
        int rc2 = fm_is_dir(f, i) ? -1 : fs_delete(path);
        if (rc2 == 0) {
            xcopy(f->status, sizeof(f->status), trs("Deleted", "已删除"));
            fm_refresh(f);
        } else {
            xcopy(f->status, sizeof(f->status),
                  trs("Delete failed (folder delete unsupported)", "删除失败（暂不支持删目录）"));
            block *st = btable_get(f->status_blk);
            if (st) gui_mark_dirty(st->id);
        }
        ser_write("FM:delete rc="); fm_ser_dec((uint32_t)(rc2 == 0 ? 0 : 1));
        ser_write(" path="); ser_write(path); ser_write("\n");
        break;
    }
    case FM_MENU_PROPS:
        f->info_mode = 1;
        fm_repaint(f);
        ser_write("FM:dialog props\n");
        break;
    default: break;
    }
}

static void fm_menu_row_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = fm_tok();
    int off = fm_menu_row_is_write((int)b->z) && ro_mode_active();
    if (!off && gui_hover_target() == b) fm_card(b->x, b->y, b->w, b->h, 6, tok->hover_bg);
    fm_draw(b->text, b->x + 8, b->y + 8, off ? tok->muted : tok->fg);
}

static void fm_menu_open(fm_inst_t *f, int sx, int sy) {
    fm_menu_close(f);
    if (!f || !f->root) return;
    blk_spec m;
    memset(&m, 0, sizeof(m));
    m.req_w = FM_MENU_W;
    m.req_h = 5 * FM_MENU_ROW_H + 8;
    m.layer = LAYER_OVERLAY;
    m.visible = 1;
    m.role_bg = ROLE_BAR;
    m.bg = INHERIT_COLOR;
    m.fg = INHERIT_COLOR;
    m.accent = INHERIT_COLOR;
    m.pad_t = 4; m.pad_b = 4; m.pad_l = 4; m.pad_r = 4;
    m.gap = 0;
    m.border_w = 1;
    m.corner_tl = FM_CARD_R; m.corner_tr = FM_CARD_R;
    m.corner_br = FM_CARD_R; m.corner_bl = FM_CARD_R;
    m.elevation = 3;
    m.z = 100;
    block_id menu = b_column(f->root, &m);
    if (!menu) return;
    f->menu = menu;
    f->menu_n = 5;
    static const char *labels[5][2] = {
        { "Open", "打开" }, { "Rename", "重命名" }, { "Delete", "删除" },
        { "New folder", "新建文件夹" }, { "Properties", "属性" },
    };
    for (int i = 0; i < 5; i++) {
        blk_spec it;
        memset(&it, 0, sizeof(it));
        it.req_w = FM_MENU_W - 8;
        it.req_h = FM_MENU_ROW_H;
        it.layer = LAYER_OVERLAY;
        it.visible = 1;
        it.bg = NO_FILL_COLOR;
        it.role_bg = ROLE_NONE;
        it.fg = INHERIT_COLOR;
        it.accent = INHERIT_COLOR;
        it.pad_l = 8; it.pad_r = 8;
        it.corner_tl = 6; it.corner_tr = 6; it.corner_br = 6; it.corner_bl = 6;
        it.on_click = fm_menu_item;
        it.render = fm_menu_row_render;
        it.usr = f;
        it.z = i;
        block_id row = b_rect(menu, &it);
        block *rb = btable_get(row);
        if (rb) rb->text = trs(labels[i][0], labels[i][1]);
    }
    int mh = 5 * FM_MENU_ROW_H + 8;
    if (sx + FM_MENU_W > disp_w() - 8) sx = disp_w() - 8 - FM_MENU_W;
    if (sy + mh > disp_h() - 8) sy = disp_h() - 8 - mh;
    if (sx < 8) sx = 8;
    if (sy < 8) sy = 8;
    f->menu_x = sx; f->menu_y = sy;
    gui_set_pos(btable_get(menu), sx, sy);
    { block *dbg = btable_get(menu);
      if (dbg) { ser_write("FM:menu set posx="); fm_ser_dec((uint32_t)dbg->pos_x);
                 ser_write(" posy="); fm_ser_dec((uint32_t)dbg->pos_y);
                 ser_write(" moved="); fm_ser_dec((uint32_t)dbg->moved);
                 block *rt = btable_get(f->root);
                 ser_write(" pkind="); fm_ser_dec((uint32_t)(rt ? rt->kind : 99));
                 ser_write(" px="); fm_ser_dec((uint32_t)(rt ? rt->x : 0));
                 ser_write(" pw="); fm_ser_dec((uint32_t)(rt ? rt->w : 0)); ser_write("\n"); } }
    ui_z_front(btable_get(menu));
    layout_run();
    gui_mark_dirty(menu);
    ser_write("FM:menu open=1 x="); fm_ser_dec((uint32_t)sx);
    ser_write(" y="); fm_ser_dec((uint32_t)sy);
    /* 落位自证：布局后的真实几何必须等于请求值（滞后一帧则这里先暴露） */
    { block *mb = btable_get(menu);
      if (mb) { ser_write(" placed_x="); fm_ser_dec((uint32_t)mb->x);
                ser_write(" placed_y="); fm_ser_dec((uint32_t)mb->y); } }
    ser_write("\n");
}

/* ---- 自绘：工具栏 -------------------------------------------------------- */

static void fm_toolbar_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    fm_inst_t *f = (fm_inst_t *)b->usr;
    if (!f) return;
    const struct style *tok = fm_tok();
    gui_fill_rect(b->x, b->y, b->w, b->h, tok->toolbar_bg);

    int by = b->y + (FM_TOOLBAR_H - FM_BTN_H) / 2;
    int back_on = f->hi > 0, fwd_on = f->hi + 1 < f->hn;
    fm_card(b->x + 8, by, FM_BTN_W, FM_BTN_H, 6, back_on ? tok->panel : tok->bar);
    gui_fill_rect(b->x + 9, by + FM_BTN_H - 1, FM_BTN_W - 2, 1, tok->line);
    icon_glyph_run(b, 10, back_on ? tok->fg : tok->muted,
                   b->x + 8 + (FM_BTN_W - 16) / 2, by + (FM_BTN_H - 16) / 2, 1);
    fm_card(b->x + 48, by, FM_BTN_W, FM_BTN_H, 6, fwd_on ? tok->panel : tok->bar);
    gui_fill_rect(b->x + 49, by + FM_BTN_H - 1, FM_BTN_W - 2, 1, tok->line);
    icon_glyph_run(b, 11, fwd_on ? tok->fg : tok->muted,
                   b->x + 48 + (FM_BTN_W - 16) / 2, by + (FM_BTN_H - 16) / 2, 1);

    int sx = b->w - 8 - FM_SEARCH_W;
    int vx2 = sx - 8 - FM_VIEWBTN_W;
    int vx1 = vx2 - 4 - FM_VIEWBTN_W;
    int sy = (FM_TOOLBAR_H - FM_BTN_H) / 2;
    fm_card(b->x + sx, b->y + sy, FM_SEARCH_W, FM_BTN_H, 8,
            f->search_mode ? tok->panel : tok->status_bg);
    icon_glyph_run(b, 1, tok->muted, b->x + sx + 8, b->y + sy + 6, 1);
    {
        char ph[48];
        if (f->filter[0]) xcopy(ph, sizeof(ph), f->filter);
        else xcopy(ph, sizeof(ph), trs("Search", "搜索"));
        fm_ell(ph, FM_SEARCH_W - 48, ph, sizeof(ph));
        fm_draw(ph, b->x + sx + 32, b->y + sy + 6, f->filter[0] ? tok->fg : tok->muted);
        if (f->search_mode && gui_caret_visible()) {
            int cw = gui_text_width_utf8(ph);
            gui_fill_rect(b->x + sx + 32 + cw, b->y + sy + 6, 1, 16, tok->fg);
        }
    }
    fm_card(b->x + vx1, b->y + sy, FM_VIEWBTN_W, FM_BTN_H, 6,
            f->view == FM_VIEW_ICON ? tok->sel_bg : tok->panel);
    icon_glyph_run(b, 9, f->view == FM_VIEW_ICON ? tok->sel_fg : tok->fg,
                   b->x + vx1 + 12, b->y + sy + 6, 1);
    fm_card(b->x + vx2, b->y + sy, FM_VIEWBTN_W, FM_BTN_H, 6,
            f->view == FM_VIEW_LIST ? tok->sel_bg : tok->panel);
    icon_glyph_run(b, 0, f->view == FM_VIEW_LIST ? tok->sel_fg : tok->fg,
                   b->x + vx2 + 12, b->y + sy + 6, 1);

    int cx = b->x + 96;
    int cend = b->x + vx1 - 8;
    int total = 0;
    for (int i = 0; i < f->ncrumb; i++) total += gui_text_width_utf8(f->crumbs[i]) + 16;
    if (total > cend - cx) { cx = cend - total; if (cx < b->x + 88) cx = b->x + 88; }
    for (int i = 0; i < f->ncrumb && cx < cend; i++) {
        char lab[FM_NAME_LEN];
        fm_ell(f->crumbs[i], 56, lab, sizeof(lab));
        int tw = gui_text_width_utf8(lab);
        uint32_t color = (i == f->ncrumb - 1) ? tok->fg : tok->muted;
        fm_draw(lab, cx, b->y + (FM_TOOLBAR_H - 16) / 2, color);
        cx += tw;
        if (i + 1 < f->ncrumb) {
            fm_draw("/", cx + 4, b->y + (FM_TOOLBAR_H - 16) / 2, tok->muted);
            cx += 16;
        }
    }
    gui_fill_rect(b->x, b->y + b->h - 1, b->w, 1, tok->line);
}

static void fm_toolbar_click(block_id id, int32_t lx, int32_t ly) {
    (void)ly;
    block *b = btable_get(id);
    fm_inst_t *f = b ? (fm_inst_t *)b->usr : 0;
    if (!f || !f->in_use) return;
    fm_focus(f->slot);
    fm_menu_close(f);
    if (lx >= 8 && lx < 8 + FM_BTN_W) { fm_go_back(f); return; }
    if (lx >= 48 && lx < 48 + FM_BTN_W) { fm_go_fwd(f); return; }
    int sx = b->w - 8 - FM_SEARCH_W;
    int vx2 = sx - 8 - FM_VIEWBTN_W;
    int vx1 = vx2 - 4 - FM_VIEWBTN_W;
    if (lx >= sx && lx < sx + FM_SEARCH_W) {
        f->search_mode = 1; f->edit_mode = FM_EDIT_NONE; f->info_mode = 0;
        fm_repaint(f);
        ser_write("FM:search mode=1\n");
        return;
    }
    if (lx >= vx1 && lx < vx1 + FM_VIEWBTN_W) {
        f->view = FM_VIEW_ICON; f->scroll = 0; fm_clamp_scroll(f); fm_repaint(f);
        ser_write("FM:viewmode icon\n");
        return;
    }
    if (lx >= vx2 && lx < vx2 + FM_VIEWBTN_W) {
        f->view = FM_VIEW_LIST; f->scroll = 0; fm_clamp_scroll(f); fm_repaint(f);
        ser_write("FM:viewmode list\n");
        return;
    }
    if (lx >= 96 && lx < vx1 - 8) {
        int cx = 96;
        int total = 0;
        for (int i = 0; i < f->ncrumb; i++) total += gui_text_width_utf8(f->crumbs[i]) + 16;
        int cend = vx1 - 8;
        if (total > cend - cx) { cx = cend - total; if (cx < 88) cx = 88; }
        for (int i = 0; i < f->ncrumb; i++) {
            int tw = gui_text_width_utf8(f->crumbs[i]);
            if (lx >= cx && lx < cx + tw) {
                char p[FS_PATH_MAX];
                fm_crumb_path(f, i, p, sizeof(p));
                fm_nav_to(f, p);
                return;
            }
            cx += tw + 16;
        }
    }
}

/* ---- 自绘：侧边栏 -------------------------------------------------------- */

typedef struct { const char *path; const char *en; const char *zh; } fm_place_t;
static const fm_place_t FM_PLACES[] = {
    { "/",        "Root",     "根目录" },
    { "/bin",     "Programs", "程序" },
    { "/etc",     "Config",   "配置" },
    { "/samples", "Samples",  "示例" },
    { "/home",    "Home",     "用户" },
    { "/Wtest",   "Wtest",    "Wtest" },
};

static int fm_place_visible(const char *path) {
    if (fm_streq(path, "/")) return 1;
    return fs_is_dir(path) ? 1 : 0;
}

static void fm_sidebar_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    fm_inst_t *f = (fm_inst_t *)b->usr;
    if (!f) return;
    const struct style *tok = fm_tok();
    gui_fill_rect(b->x, b->y, b->w, b->h, tok->sidebar_bg);
    gui_fill_rect(b->x + b->w - 1, b->y, 1, b->h, tok->line);

    if (f->sidebar_min) {
        fm_card(b->x + 4, b->y + 4, 32, 32, 6, tok->panel);
        fm_draw(">", b->x + 18, b->y + 12, tok->fg);
        return;
    }
    fm_card(b->x + FM_SB_PAD, b->y + 8, 32, 32, 6, tok->panel);
    fm_draw("<", b->x + 22, b->y + 16, tok->fg);
    fm_draw(trs("Places", "位置"), b->x + FM_SB_TEXT, b->y + 16, tok->muted);

    int y = b->y + 48;
    for (unsigned i = 0; i < sizeof(FM_PLACES) / sizeof(FM_PLACES[0]); i++) {
        if (!fm_place_visible(FM_PLACES[i].path)) continue;
        int active = fm_streq(f->cwd, FM_PLACES[i].path);
        if (active) fm_card(b->x + FM_SB_PAD, y, b->w - 2 * FM_SB_PAD, 32, 6, tok->sel_bg);
        icon_glyph_run(b, 4, active ? tok->sel_fg : tok->icon_dir, b->x + FM_SB_ICON, y + 8, 1);
        fm_draw(trs(FM_PLACES[i].en, FM_PLACES[i].zh), b->x + FM_SB_TEXT, y + 8,
                active ? tok->sel_fg : tok->fg);
        y += 32;
    }
    {
        char p[FS_PATH_MAX];
        fm_ell(f->cwd, b->w - 16, p, sizeof(p));
        fm_draw(p, b->x + 8, b->y + b->h - 24, tok->muted);
    }
}

static void fm_sidebar_click(block_id id, int32_t lx, int32_t ly) {
    block *b = btable_get(id);
    fm_inst_t *f = b ? (fm_inst_t *)b->usr : 0;
    if (!f || !f->in_use) return;
    fm_focus(f->slot);
    fm_menu_close(f);
    if (f->sidebar_min) {
        if (lx < 40) {
            f->sidebar_min = 0;
            gui_set_geom(btable_get(f->sidebar), FM_SIDEBAR_W, 0);
            layout_run();
            fm_repaint(f);
            ser_write("FM:sidebar open=1\n");
        }
        return;
    }
    if (ly < 48) {
        if (lx < 48) {
            f->sidebar_min = 1;
            gui_set_geom(btable_get(f->sidebar), FM_SIDEBAR_MIN, 0);
            layout_run();
            fm_repaint(f);
            ser_write("FM:sidebar open=0\n");
        }
        return;
    }
    if (lx >= 8) {
        int idx = (ly - 48) / 32;
        int seen = 0;
        for (unsigned i = 0; i < sizeof(FM_PLACES) / sizeof(FM_PLACES[0]); i++) {
            if (!fm_place_visible(FM_PLACES[i].path)) continue;
            if (seen == idx) { fm_nav_to(f, FM_PLACES[i].path); return; }
            seen++;
        }
    }
}

/* ---- 自绘：内容区（图标网格 / 四列列表） -------------------------------- */

static int fm_hit_index(fm_inst_t *f, block *c, int lx, int ly) {
    if (f->view == FM_VIEW_ICON) {
        int cols = fm_cols(f);
        int x0 = 8, y0 = 8;
        if (lx < x0 || ly < y0) return -1;
        int col = (lx - x0) / (FM_GRID_W + FM_GRID_GAP);
        int row = (ly - y0) / (FM_GRID_H + FM_GRID_GAP);
        if (col >= cols) return -1;
        int gx = x0 + col * (FM_GRID_W + FM_GRID_GAP);
        int gy = y0 + row * (FM_GRID_H + FM_GRID_GAP);
        if (lx >= gx + FM_GRID_W || ly >= gy + FM_GRID_H) return -1;
        int d = (f->scroll + row) * cols + col;
        return (d >= 0 && d < f->dn) ? d : -1;
    }
    if (ly < FM_HEAD_H + FM_HEAD_GAP) return -1;
    int row = (ly - FM_HEAD_H - FM_HEAD_GAP) / FM_ROW_H;
    int d = f->scroll + row;
    return (d >= 0 && d < f->dn) ? d : -1;
}

static void fm_content_render(block_id id) {
    block *c = btable_get(id);
    if (!c) return;
    fm_inst_t *f = (fm_inst_t *)c->usr;
    if (!f) return;
    const struct style *tok = fm_tok();
    gui_fill_rect(c->x, c->y, c->w, c->h, tok->panel);

    int mx = -1, my = -1;
    gui_cursor_get(&mx, &my);

    if (f->dn == 0) {
        int cx = c->x + c->w / 2, cy = c->y + c->h / 2;
        icon_glyph_run(c, 4, tok->muted, cx - 24, cy - 56, 3);
        char msg[48];
        xcopy(msg, sizeof(msg), trs("This folder is empty", "此文件夹为空"));
        int w = gui_text_width_utf8(msg);
        fm_draw(msg, cx - w / 2, cy + 8, tok->fg);
        xcopy(msg, sizeof(msg), trs("Right-click to create a folder", "右键可新建文件夹"));
        w = gui_text_width_utf8(msg);
        fm_draw(msg, cx - w / 2, cy + 32, tok->muted);
    } else if (f->view == FM_VIEW_ICON) {
        int cols = fm_cols(f);
        int rows = fm_visible_rows(f);
        for (int r = 0; r < rows; r++) {
            for (int col = 0; col < cols; col++) {
                int d = (f->scroll + r) * cols + col;
                if (d >= f->dn) break;
                int i = f->order[d];
                int gx = c->x + 8 + col * (FM_GRID_W + FM_GRID_GAP);
                int gy = c->y + 8 + r * (FM_GRID_H + FM_GRID_GAP);
                int icon_y = gy + (FM_GRID_ICON_ZONE - 32) / 2;
                int name_y = gy + FM_GRID_ICON_ZONE + 8;
                int type_y = name_y + FM_GRID_NAME_ROW;
#ifdef CATOS_FM_PROBE
                if (r == 0 && col == 0) {
                    ser_write("FM:cell y0="); fm_ser_dec((uint32_t)gy);
                    ser_write(" icon_y="); fm_ser_dec((uint32_t)icon_y);
                    ser_write(" name_y="); fm_ser_dec((uint32_t)name_y);
                    ser_write(" type_y="); fm_ser_dec((uint32_t)type_y); ser_write("\n");
                }
#endif
                int hot = (mx >= gx && mx < gx + FM_GRID_W && my >= gy && my < gy + FM_GRID_H);
                if (f->sel_map[d]) fm_card(gx, gy, FM_GRID_W, FM_GRID_H, FM_CARD_R, tok->sel_bg);
                else if (hot)      fm_card(gx, gy, FM_GRID_W, FM_GRID_H, FM_CARD_R, tok->hover_bg);
                icon_glyph_run(c, icon_for_entry(f->names[i], fm_is_dir(f, i)),
                               fm_icon_color(f, i), gx + (FM_GRID_W - 32) / 2, icon_y, 2);
                char lab[FM_NAME_LEN];
                fm_ell(f->names[i], FM_GRID_W - 16, lab, sizeof(lab));
                int lw = gui_text_width_utf8(lab);
                fm_draw(lab, gx + (FM_GRID_W - lw) / 2, name_y,
                        f->sel_map[d] ? tok->sel_fg : tok->fg);
                char ty[24];
                xcopy(ty, sizeof(ty), fm_type_label(f->names[i], fm_is_dir(f, i)));
                fm_ell(ty, FM_GRID_W - 16, ty, sizeof(ty));
                lw = gui_text_width_utf8(ty);
                fm_draw(ty, gx + (FM_GRID_W - lw) / 2, type_y,
                        f->sel_map[d] ? tok->sel_fg : tok->muted);
            }
        }
    } else {
        int colx[4];
        int inner = c->w - 16;
        colx[0] = 8;
        colx[1] = 8 + inner * 42 / 100;
        colx[2] = 8 + inner * 64 / 100;
        colx[3] = 8 + inner * 82 / 100;
        int cw[4];
        cw[0] = colx[1] - colx[0] - 8;
        cw[1] = colx[2] - colx[1] - 8;
        cw[2] = colx[3] - colx[2] - 8;
        cw[3] = c->w - 8 - colx[3];
        const char *heads[4] = { trs("Name", "名称"), trs("Size", "大小"),
                                 trs("Type", "类型"), trs("Modified", "修改时间") };
        gui_fill_rect(c->x, c->y, c->w, FM_HEAD_H, tok->status_bg);
        for (int k = 0; k < 4; k++)
            fm_draw(heads[k], c->x + colx[k], c->y + 8, tok->muted);
        gui_fill_rect(c->x, c->y + FM_HEAD_H - 1, c->w, 1, tok->line);

        int rows = fm_visible_rows(f);
        for (int r = 0; r < rows; r++) {
            int d = f->scroll + r;
            if (d >= f->dn) break;
            int i = f->order[d];
            int ry = c->y + FM_HEAD_H + FM_HEAD_GAP + r * FM_ROW_H;
            int hot = (my >= ry && my < ry + FM_ROW_H && mx >= c->x && mx < c->x + c->w);
            if (f->sel_map[d]) fm_card(c->x + 4, ry + 2, c->w - 8, FM_ROW_H - 4, 4, tok->sel_bg);
            else if (hot)      fm_card(c->x + 4, ry + 2, c->w - 8, FM_ROW_H - 4, 4, tok->hover_bg);
            uint32_t fg = f->sel_map[d] ? tok->sel_fg : tok->fg;
            icon_glyph_run(c, icon_for_entry(f->names[i], fm_is_dir(f, i)),
                           f->sel_map[d] ? tok->sel_fg : fm_icon_color(f, i),
                           c->x + colx[0], ry + 8, 1);
            char nm[FM_NAME_LEN];
            fm_ell(f->names[i], cw[0] - 24, nm, sizeof(nm));
            fm_draw(nm, c->x + colx[0] + 24, ry + 8, fg);
            char sz[20];
            if (fm_is_dir(f, i)) xcopy(sz, sizeof(sz), "-");
            else fm_fmt_size(f->raw[i].size, sz, sizeof(sz));
            fm_draw(sz, c->x + colx[1], ry + 8, f->sel_map[d] ? tok->sel_fg : tok->muted);
            char ty[24];
            xcopy(ty, sizeof(ty), fm_type_label(f->names[i], fm_is_dir(f, i)));
            fm_draw(ty, c->x + colx[2], ry + 8, f->sel_map[d] ? tok->sel_fg : tok->muted);
            char tm[20];
            fm_fmt_time(f, i, tm, sizeof(tm));
            fm_draw(tm, c->x + colx[3], ry + 8, f->sel_map[d] ? tok->sel_fg : tok->muted);
            gui_fill_rect(c->x + 8, ry + FM_ROW_H - 1, c->w - 16, 1, tok->line);
        }
    }

    /* 滚动条：轨道 + thumb */
    {
        int rows = fm_visible_rows(f);
        int total_rows = (f->view == FM_VIEW_ICON)
                         ? (f->dn + fm_cols(f) - 1) / fm_cols(f) : f->dn;
        if (total_rows > rows && rows > 0) {
            int tx = c->x + c->w - 6, ty = c->y + 8;
            int th = c->h - 16;
            gui_fill_rect(tx, ty, 3, th, tok->bar);
            int bh = th * rows / total_rows;
            if (bh < 24) bh = 24;
            int by = ty + (th - bh) * f->scroll / (total_rows - rows);
            fm_card(tx, by, 3, bh, 2, tok->accent);
        }
    }

    /* 内联名称编辑 / 属性面板 */
    if (f->edit_mode != FM_EDIT_NONE) {
        int w = 360, h = 96;
        int x = c->x + (c->w - w) / 2, y = c->y + 24;
        if (x < c->x + 8) x = c->x + 8;
        fm_card(x, y, w, h, 8, tok->status_bg);
        fm_draw(f->edit_mode == FM_EDIT_NEWDIR ? trs("New folder", "新建文件夹")
                                                : trs("Rename", "重命名"),
                x + 16, y + 12, tok->fg);
        fm_card(x + 16, y + 40, w - 32, 28, 6, tok->panel);
        fm_draw(f->edit_buf, x + 24, y + 46, tok->fg);
        if (gui_caret_visible())
            gui_fill_rect(x + 24 + gui_text_width_utf8(f->edit_buf), y + 46, 1, 16, tok->fg);
        fm_draw(trs("Enter to confirm · Esc to cancel", "回车确认 · Esc 取消"),
                x + 16, y + h - 24, tok->muted);
    }
    if (f->info_mode) {
        int i = (f->sel >= 0 && f->sel < f->dn) ? f->order[f->sel] : -1;
        int maxw = c->w - 32;
        int w = 360; if (w > maxw) w = maxw;
        int h = 208;
        int x = c->x + (c->w - w) / 2, y = c->y + 32;
        if (x < c->x + 8) x = c->x + 8;
        /* 不透明面板底，画在列表行之后：防止条目文字从卡底透出叠字。 */
        gui_fill_rect(x, y, w, h, tok->panel);
        fm_card(x, y, w, h, 8, tok->panel);
        fm_draw(trs("Properties", "属性"), x + 16, y + 12, tok->fg);
        gui_fill_rect(x + 16, y + 34, w - 32, 1, tok->line);
        int textw = w - 32;
        if (i >= 0) {
            char line[FS_PATH_MAX + 40];
            int ry = y + 50;
            xcopy(line, sizeof(line), trs("Name: ", "名称：")); xcat(line, sizeof(line), f->names[i]);
            fm_ell(line, textw, line, sizeof(line));
            fm_draw(line, x + 16, ry, tok->fg);
            ry += 26;
            xcopy(line, sizeof(line), trs("Type: ", "类型："));
            xcat(line, sizeof(line), fm_type_label(f->names[i], fm_is_dir(f, i)));
            fm_ell(line, textw, line, sizeof(line));
            fm_draw(line, x + 16, ry, tok->fg);
            ry += 26;
            if (!fm_is_dir(f, i)) {
                char sz[24];
                fm_fmt_size(f->raw[i].size, sz, sizeof(sz));
                xcopy(line, sizeof(line), trs("Size: ", "大小：")); xcat(line, sizeof(line), sz);
                fm_ell(line, textw, line, sizeof(line));
                fm_draw(line, x + 16, ry, tok->fg);
                ry += 26;
            }
            char tm[20];
            fm_fmt_time(f, i, tm, sizeof(tm));
            xcopy(line, sizeof(line), trs("Modified: ", "修改时间：")); xcat(line, sizeof(line), tm);
            fm_ell(line, textw, line, sizeof(line));
            fm_draw(line, x + 16, ry, tok->fg);
            ry += 26;
            char pth[FS_PATH_MAX + 8];
            fm_join(f->cwd, f->names[i], pth, sizeof(pth));
            fm_ell(pth, textw, pth, sizeof(pth));
            fm_draw(pth, x + 16, ry, tok->muted);
        }
        char foot[64];
        xcopy(foot, sizeof(foot), trs("Click or Esc to close", "点击或 Esc 关闭"));
        fm_ell(foot, textw, foot, sizeof(foot));
        fm_draw(foot, x + 16, y + h - 22, tok->muted);
    }
}

static void fm_content_click(block_id id, int32_t lx, int32_t ly) {
    block *c = btable_get(id);
    fm_inst_t *f = c ? (fm_inst_t *)c->usr : 0;
    if (!f || !f->in_use) return;
    fm_focus(f->slot);
    if (f->info_mode) { f->info_mode = 0; fm_repaint(f); return; }
    if (f->edit_mode != FM_EDIT_NONE) return;
    fm_menu_close(f);
    int d = fm_hit_index(f, c, lx, ly);
    if (d >= 0) {
        f->sel = d;
        for (int i = 0; i < f->dn; i++) f->sel_map[i] = 0;
        f->sel_map[d] = 1;
        fm_repaint(f);
    } else if (f->view == FM_VIEW_LIST && ly < FM_HEAD_H) {
        int inner = c->w - 16;
        int col = 0;
        if (lx >= 8 + inner * 42 / 100) col = 1;
        if (lx >= 8 + inner * 64 / 100) col = 2;
        if (lx >= 8 + inner * 82 / 100) col = 3;
        uint8_t key = (col == 1) ? FM_SORT_SIZE : (col == 3) ? FM_SORT_TIME : FM_SORT_NAME;
        if (f->sort_key == key) f->sort_asc = !f->sort_asc;
        else { f->sort_key = key; f->sort_asc = 1; }
        fm_rebuild_disp(f);
        fm_clamp_scroll(f);
        fm_repaint(f);
        ser_write("FM:sort key=");
        ser_write(key == FM_SORT_SIZE ? "size" : key == FM_SORT_TIME ? "time" : "name");
        ser_write(" asc="); fm_ser_dec(f->sort_asc ? 1 : 0); ser_write("\n");
    }
}

static void fm_content_dbl(block_id id, int32_t lx, int32_t ly) {
    block *c = btable_get(id);
    fm_inst_t *f = c ? (fm_inst_t *)c->usr : 0;
    if (!f || !f->in_use) return;
    int d = fm_hit_index(f, c, lx, ly);
    if (d >= 0) { f->sel = d; fm_open_entry(f, d); }
}

static void fm_content_rclick(block_id id, int32_t lx, int32_t ly) {
    block *c = btable_get(id);
    fm_inst_t *f = c ? (fm_inst_t *)c->usr : 0;
    if (!f || !f->in_use) return;
    fm_focus(f->slot);
    int d = fm_hit_index(f, c, lx, ly);
    if (d >= 0) {
        f->sel = d;
        for (int i = 0; i < f->dn; i++) f->sel_map[i] = 0;
        f->sel_map[d] = 1;
        fm_repaint(f);
    }
    fm_menu_open(f, c->x + lx, c->y + ly);
}

/* ---- 自绘：预览栏 -------------------------------------------------------- */

static void fm_preview_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    fm_inst_t *f = (fm_inst_t *)b->usr;
    if (!f) return;
    const struct style *tok = fm_tok();
    gui_fill_rect(b->x, b->y, b->w, b->h, tok->preview_bg);
    gui_fill_rect(b->x, b->y, 1, b->h, tok->line);
    if (f->sel < 0 || f->sel >= f->dn || !f->preview_on) {
        fm_draw(trs("No selection", "未选中"), b->x + 16, b->y + b->h / 2 - 8, tok->muted);
        return;
    }
    int i = f->order[f->sel];
    icon_glyph_run(b, icon_for_entry(f->names[i], fm_is_dir(f, i)),
                   fm_icon_color(f, i), b->x + (b->w - 64) / 2, b->y + 24, 4);
    char nm[FM_NAME_LEN];
    fm_ell(f->names[i], b->w - 32, nm, sizeof(nm));
    int w = gui_text_width_utf8(nm);
    fm_draw(nm, b->x + (b->w - w) / 2, b->y + 104, tok->fg);
    char ty[24];
    xcopy(ty, sizeof(ty), fm_type_label(f->names[i], fm_is_dir(f, i)));
    w = gui_text_width_utf8(ty);
    fm_draw(ty, b->x + (b->w - w) / 2, b->y + 128, tok->muted);
    int y = b->y + 168;
    char line[FS_PATH_MAX + 24];
    if (!fm_is_dir(f, i)) {
        char sz[20];
        fm_fmt_size(f->raw[i].size, sz, sizeof(sz));
        xcopy(line, sizeof(line), trs("Size ", "大小 ")); xcat(line, sizeof(line), sz);
        fm_draw(line, b->x + 16, y, tok->fg);
        y += 24;
    }
    char tm[20];
    fm_fmt_time(f, i, tm, sizeof(tm));
    xcopy(line, sizeof(line), trs("Modified ", "修改 ")); xcat(line, sizeof(line), tm);
    fm_draw(line, b->x + 16, y, tok->fg);
    y += 24;
    fm_join(f->cwd, f->names[i], line, sizeof(line));
    fm_ell(line, b->w - 32, line, sizeof(line));
    fm_draw(line, b->x + 16, y, tok->muted);
}

/* ---- 自绘：状态栏 -------------------------------------------------------- */

static void fm_status_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    fm_inst_t *f = (fm_inst_t *)b->usr;
    if (!f) return;
    const struct style *tok = fm_tok();
    gui_fill_rect(b->x, b->y, b->w, b->h, tok->status_bg);
    gui_fill_rect(b->x, b->y, b->w, 1, tok->line);
    int y = b->y + (FM_STATUS_H - 16) / 2;
    char s[160];

    /* v2.92.3 P2-4: 状态栏文案走 i18n（fm_draw 已是 UTF-8 路径）；各段按实测宽度
     * 依次排布，超宽时省略排序段/提示段，避免右侧视图标签被挤出或中英混排截断。
     * 首段必须先清空 s（历史 D4 残字根因）。 */
    int x = b->x + 12;
    int rightx = b->x + b->w - 12;

    xcopy(s, sizeof(s), trs("Icon view", "图标视图"));
    if (f->view != FM_VIEW_ICON) xcopy(s, sizeof(s), trs("List view", "列表视图"));
    int vw = gui_text_width_utf8(s);
    int vx = rightx - vw;
    if (vx < x) vx = x;
    fm_draw(s, vx, y, tok->muted);

    xcopy(s, sizeof(s), "");
    fm_dec_cat(s, sizeof(s), (uint32_t)f->dn);
    xcat(s, sizeof(s), trs(" items", " 项"));
    fm_draw(s, x, y, tok->muted);
    x += gui_text_width_utf8(s) + 8;

    gui_fill_rect(x, y - 2, 1, 20, tok->line);
    x += 8;

    int nsel = fm_sel_count(f);
    xcopy(s, sizeof(s), "");
    fm_dec_cat(s, sizeof(s), (uint32_t)nsel);
    xcat(s, sizeof(s), trs(" selected", " 已选"));
    fm_draw(s, x, y, nsel ? tok->fg : tok->muted);
    x += gui_text_width_utf8(s) + 8;

    if (f->notice[0]) {
        if (x < vx - 12) {
            gui_fill_rect(x, y - 2, 1, 20, tok->line);
            int nw = gui_text_width_utf8(f->notice);
            if (x + 8 + nw > vx - 12) nw = vx - 12 - (x + 8);
            if (nw > 0) {
                char cut[72];
                int o = 0;
                for (const char *p = f->notice; *p && o < (int)sizeof(cut) - 1; p++) {
                    if (o + 1 > nw / 8) break;
                    cut[o++] = *p;
                }
                cut[o] = 0;
                fm_draw(cut, x + 8, y, tok->fg);
            }
        }
        return;
    }

    if (x < vx - 12) {
        gui_fill_rect(x, y - 2, 1, 20, tok->line);
        x += 8;
        uint32_t fb = fm_free_bytes();
        xcopy(s, sizeof(s), trs("Free ", "可用 "));
        if (fb) fm_fmt_size(fb, s + xlen(s), (int)sizeof(s) - xlen(s));
        else xcat(s, sizeof(s), "-");
        fm_draw(s, x, y, tok->muted);
        x += gui_text_width_utf8(s) + 12;

        xcopy(s, sizeof(s), f->sort_key == FM_SORT_SIZE ? trs("Size", "大小")
                             : f->sort_key == FM_SORT_TIME ? trs("Modified", "修改时间")
                                                           : trs("Name", "名称"));
        xcat(s, sizeof(s), f->sort_asc ? "  ^" : "  v");
        if (x + gui_text_width_utf8(s) <= vx - 8)
            fm_draw(s, x, y, tok->muted);
    }
}

/* ---- 关闭 / 键盘 -------------------------------------------------------- */

static void fm_close_inst(int slot, int report) {
    if (slot < 0 || slot >= FM_MAX) return;
    fm_inst_t *f = pool[slot];
    if (!f || !f->in_use) return;
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(f->root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    uint32_t iid = f->inst_id;
    fm_menu_close(f);
    if (f->root) { b_remove(f->root); f->root = 0; }
    f->title_blk = f->toolbar = f->sidebar = f->content = f->preview = f->status_blk = 0;
    f->in_use = 0;
    f->inst_id = 0;
    kvmfree(f);
    pool[slot] = 0;
    if (report) { ser_write("FM:close idx="); fm_ser_dec((uint32_t)slot); ser_write("\n"); }
    if (iid) inst_unregister(iid);
    gui_focus_set(inst_focus_topmost());
    gui_mark_dirty_union(0, rx, ry, rw, rh);
    gui_mark_dirty(gui_root_block()->id);
}

static void fm_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    while (b && b->parent && b->parent->kind != BLK_ROOT) b = b->parent;
    if (!b) return;
    for (int i = 0; i < FM_MAX; i++)
        if (pool[i] && pool[i]->in_use && pool[i]->root == b->id) { fm_close_inst(i, 1); return; }
}

static void fm_edit_commit(fm_inst_t *f) {
    if (!f->edit_buf[0]) { f->edit_mode = FM_EDIT_NONE; fm_repaint(f); return; }
    char path[FS_PATH_MAX];
    fm_join(f->cwd, f->edit_buf, path, sizeof(path));
    int rc2 = -1;
    if (f->edit_mode == FM_EDIT_NEWDIR) {
        rc2 = fs_mkdir(path);
    } else if (f->edit_mode == FM_EDIT_RENAME && f->sel >= 0 && f->sel < f->dn) {
        int i = f->order[f->sel];
        if (!fm_is_dir(f, i)) {
            char src[FS_PATH_MAX];
            fm_join(f->cwd, f->names[i], src, sizeof(src));
            fs_entry_t *e = fs_open_file(src);
            fs_entry_t *d = e ? fs_create_file(path) : 0;
            if (e && d) {
                int sz = fs_file_size(e);
                for (int k = 0; k < sz && k < FS_DATA_MAX; k++) d->data[k] = e->data[k];
                d->size = (uint16_t)sz;
                if (fs_save(d) == 0 && fs_delete(src) == 0) rc2 = 0;
            }
        }
    }
    f->edit_mode = FM_EDIT_NONE;
    if (rc2 == 0) { xcopy(f->status, sizeof(f->status), trs("Done", "已完成")); fm_refresh(f); }
    else {
        xcopy(f->status, sizeof(f->status), trs("Operation failed", "操作失败"));
        block *st = btable_get(f->status_blk);
        if (st) gui_mark_dirty(st->id);
        fm_repaint(f);
    }
    ser_write("FM:edit rc="); fm_ser_dec((uint32_t)(rc2 == 0 ? 0 : 1)); ser_write("\n");
}

static int fm_key(int code, void *ud) {
    fm_inst_t *f = (fm_inst_t *)ud;
    if (!f || !f->in_use) return 0;
    gui_caret_poke();   /* 按键重置闪烁相位 */

    if (f->edit_mode != FM_EDIT_NONE) {
        if (code == 10) { fm_edit_commit(f); return 1; }
        if (code == 27) { f->edit_mode = FM_EDIT_NONE; fm_repaint(f); return 1; }
        if (code == 8) {
            int l = xlen(f->edit_buf);
            if (l) f->edit_buf[l - 1] = 0;
            fm_repaint(f); return 1;
        }
        if (code >= 0x20 && code <= 0x7E) {
            int l = xlen(f->edit_buf);
            if (l < FM_NAME_LEN - 1) { f->edit_buf[l] = (char)code; f->edit_buf[l + 1] = 0; }
            fm_repaint(f); return 1;
        }
        return 1;
    }
    if (f->search_mode) {
        if (code == 10) { f->search_mode = 0; fm_repaint(f); return 1; }
        if (code == 27) { f->search_mode = 0; f->filter[0] = 0; fm_rebuild_disp(f); fm_repaint(f); return 1; }
        if (code == 8) {
            int l = xlen(f->filter);
            if (l) f->filter[l - 1] = 0;
            fm_rebuild_disp(f); fm_repaint(f); return 1;
        }
        if (code >= 0x20 && code <= 0x7E) {
            int l = xlen(f->filter);
            if (l < (int)sizeof(f->filter) - 1) { f->filter[l] = (char)code; f->filter[l + 1] = 0; }
            fm_rebuild_disp(f); fm_repaint(f);
            ser_write("FM:filter "); ser_write(f->filter); ser_write("\n");
            return 1;
        }
        return 1;
    }
    if (f->info_mode) {
        if (code == 27 || code == 10) { f->info_mode = 0; fm_repaint(f); return 1; }
    }
    if (f->menu && code == 27) { fm_menu_close(f); return 1; }
    if (code == 27) {
        fm_close_inst(f->slot, 1); return 1;
    }
    if (code == '/') {
        f->search_mode = 1; f->edit_mode = FM_EDIT_NONE; f->info_mode = 0;
        fm_repaint(f); return 1;
    }
    if (code == 0x01) {           /* Ctrl+A：全选 */
        for (int i = 0; i < f->dn; i++) f->sel_map[i] = 1;
        fm_repaint(f);
        ser_write("FM:selectall n="); fm_ser_dec((uint32_t)f->dn); ser_write("\n");
        return 1;
    }
    if (f->dn == 0) return 1;
    switch (code) {
    case KB_UP:
        if (f->sel > 0) f->sel--;
        f->sel_map[f->sel] = 1;
        if (f->view == FM_VIEW_ICON) {
            int cols = fm_cols(f);
            int row = f->sel / cols;
            if (row < f->scroll) f->scroll = row;
        } else if (f->sel < f->scroll) f->scroll = f->sel;
        break;
    case KB_DOWN:
        if (f->sel < f->dn - 1) { f->sel++; f->sel_map[f->sel] = 1; }
        {
            int rows = fm_visible_rows(f);
            int selrow = (f->view == FM_VIEW_ICON) ? f->sel / fm_cols(f) : f->sel;
            if (selrow >= f->scroll + rows) f->scroll = selrow - rows + 1;
        }
        break;
    case 10: fm_open_entry(f, f->sel); return 1;
    case 8:  fm_open_parent(f); return 1;
    case ' ':
        if (f->sel >= 0 && f->sel < f->dn) {
            f->sel_map[f->sel] = !f->sel_map[f->sel];
            ser_write("FM:multisel n="); fm_ser_dec((uint32_t)fm_sel_count(f)); ser_write("\n");
        }
        break;
    default: return 0;
    }
    fm_repaint(f);
    return 1;
}

static int fm_wheel(int dz, void *ud) {
    fm_inst_t *f = (fm_inst_t *)ud;
    if (!f || !f->in_use) return 1;
    int rows = fm_visible_rows(f);
    int total = (f->view == FM_VIEW_ICON) ? (f->dn + fm_cols(f) - 1) / fm_cols(f) : f->dn;
    if (total <= rows) return 1;
    int ns = f->scroll - dz;
    if (ns < 0) ns = 0;
    if (ns > total - rows) ns = total - rows;
    if (ns != f->scroll) {
        f->scroll = ns;
        fm_repaint(f);
        ser_write("FM:wheel scroll="); fm_ser_dec((uint32_t)ns); ser_write("\n");
    }
    return 1;
}

int (*gui_fm_wheel_fn(void))(int dz, void *ud) { return fm_wheel; }
int (*gui_fm_key_fn(void))(int code, void *ud) { return fm_key; }

/* ---- 打开（构建窗口） ---------------------------------------------------- */

static blk_spec fm_spec(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer; s.z = 0;
    s.visible = 1;
    s.role_fg = ROLE_FG; s.role_accent = ROLE_ACCENT; s.role_bg = ROLE_PANEL;
    s.fg = INHERIT_COLOR; s.bg = INHERIT_COLOR; s.accent = INHERIT_COLOR;
    s.scale = 1; s.border_w = border;
    return s;
}

void gui_filemgr_open(const char *path) {
    int slot = -1;
    for (int i = 0; i < FM_MAX; i++) if (!pool[i]) { slot = i; break; }
    if (slot < 0) {
        for (int i = 0; i < FM_MAX; i++)
            if (pool[i] && pool[i]->in_use) { fm_focus(i); break; }
        return;
    }
    fm_inst_t *f = kvmalloc(sizeof(fm_inst_t), 16);
    if (!f) return;
    memset(f, 0, sizeof(*f));
    pool[slot] = f;
    f->in_use = 1;
    f->slot = slot;
    f->sel = -1;
    f->view = FM_VIEW_ICON;
    f->sort_key = FM_SORT_NAME;
    f->sort_asc = 1;
    f->edit_mode = FM_EDIT_NONE;
    xcopy(f->cwd, sizeof(f->cwd), (path && path[0]) ? path : "/");

    int sw = disp_w(), sh = disp_h();
    int win_w, win_h;
    fm_win_size(sw, sh, &win_w, &win_h);
    f->preview_on = (sw >= 1200);   /* 小屏（720 宽）收起预览栏，留宽给列表 */

    block_id root_id = gui_root_block()->id;
    blk_spec root = fm_spec(LAYER_WORK, win_w, win_h, 1);
    root.pad_l = root.pad_r = root.pad_t = root.pad_b = FM_PAD;
    root.gap = FM_GAP;
    /* P0-B 回归：根块是 BLK_ROOT(stack) 子块，layout_stack 对 STRETCH 子块
     * 会置 h=父框高；根块不允许纵向拉满，固定几何由 req_w/req_h 给出。
     * 横向跟随由内部子块（toolbar/mainrow/sidebar/content/preview/status）
     * 各自的 STRETCH 负责，根块自身不参与交叉轴拉伸。 */
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;
    root.corner_tl = root.corner_tr = root.corner_br = root.corner_bl = FM_RADIUS;
    root.elevation = 2;
    root.usr = f;
    f->root = b_column(root_id, &root);
    block *pr = btable_get(f->root);
    {
        /* D5-c：首实例居中；多实例沿 12px 级联，越界回绕左上（8px 栅格）。 */
        int x = (sw - win_w) / 2, y = (sh - win_h) / 2;
        if (slot > 0) {
            x += slot * 12;
            y += slot * 12;
            if (x + win_w > sw - 8) x = 8;
            if (y + win_h > sh - 8) y = 8;
        }
        gui_set_pos(pr, x, y);
    }
    ser_write("FM:win sw="); fm_ser_dec((uint32_t)sw);
    ser_write(" sh="); fm_ser_dec((uint32_t)sh);
    ser_write(" w="); fm_ser_dec((uint32_t)win_w);
    ser_write(" h="); fm_ser_dec((uint32_t)win_h); ser_write("\n");
    ui_z_front(pr);
    ser_write("POS:fm idx="); fm_ser_dec((uint32_t)slot);
    ser_write(" x="); fm_ser_dec((uint32_t)pr->x);
    ser_write(" y="); fm_ser_dec((uint32_t)pr->y); ser_write("\n");

    xcopy(f->title_buf, sizeof(f->title_buf), trs("Files ", "文件 "));
    { char d[2]; d[0] = (char)('0' + slot + 1); d[1] = 0; xcat(f->title_buf, sizeof(f->title_buf), d); }
    blk_spec title = fm_spec(LAYER_WORK, 0, FM_TITLE_H, 0);
    title.pad_l = 4; title.pad_r = 8; title.pad_t = 0; title.pad_b = 0;
    title.gap = 0;
    gui_tbar_t tbar;
    memset(&tbar, 0, sizeof(tbar));
    gui_tbar_build(f->root, &title, f->title_buf, fm_close_click, f, 1, &tbar);
    f->title_blk = tbar.bar;

    blk_spec tb = fm_spec(LAYER_WORK, 0, FM_TOOLBAR_H, 0);
    tb.on_click = fm_toolbar_click;
    tb.render = fm_toolbar_render;
    tb.usr = f;
    f->toolbar = b_rect(f->root, &tb);
    block *tbb = btable_get(f->toolbar);
    if (tbb) tbb->align_cross = XALN_STRETCH;

    blk_spec mainrow = fm_spec(LAYER_WORK, 0, 0, 0);
    mainrow.grow = 1;
    mainrow.gap = 0;
    block_id main_id = b_row(f->root, &mainrow);
    block *mb = btable_get(main_id);
    if (mb) { mb->align_cross = XALN_STRETCH; mb->grow = 1; }

    blk_spec sb = fm_spec(LAYER_WORK, FM_SIDEBAR_W, 0, 0);
    sb.on_click = fm_sidebar_click;
    sb.render = fm_sidebar_render;
    sb.usr = f;
    f->sidebar = b_rect(main_id, &sb);
    block *sbb = btable_get(f->sidebar);
    if (sbb) sbb->align_cross = XALN_STRETCH;

    blk_spec cb = fm_spec(LAYER_WORK, 0, 0, 0);
    cb.grow = 1;
    cb.on_click = fm_content_click;
    cb.on_dblclick = fm_content_dbl;
    cb.on_rclick = fm_content_rclick;
    cb.render = fm_content_render;
    cb.usr = f;
    f->content = b_rect(main_id, &cb);
    block *cbb = btable_get(f->content);
    if (cbb) { cbb->align_cross = XALN_STRETCH; cbb->grow = 1; }

    blk_spec pv = fm_spec(LAYER_WORK, FM_PREVIEW_W, 0, 0);
    pv.render = fm_preview_render;
    pv.usr = f;
    f->preview = b_rect(main_id, &pv);
    block *pvb = btable_get(f->preview);
    if (pvb) {
        pvb->align_cross = XALN_STRETCH;
        if (!f->preview_on) gui_set_geom(pvb, 0, 0);
    }

    blk_spec st = fm_spec(LAYER_WORK, 0, FM_STATUS_H, 0);
    st.render = fm_status_render;
    st.usr = f;
    f->status_blk = b_rect(f->root, &st);
    block *stb = btable_get(f->status_blk);
    if (stb) stb->align_cross = XALN_STRETCH;

    fm_crumbs(f);
    fm_refresh(f);
    fm_update_status(f);
    layout_run();
    gui_frame();

    f->inst_id = inst_register(INST_KIND_FM, f->root, f->title_buf, f, 0);
    if (!f->inst_id) {
        if (f->root) b_remove(f->root);
        f->root = 0;
        f->in_use = 0;
        kvmfree(f);
        pool[slot] = 0;
        return;
    }
    gui_focus_set(f->inst_id);
    ser_write("FM:open idx="); fm_ser_dec((uint32_t)slot);
    ser_write(" cwd="); ser_write(f->cwd);
    ser_write(" view="); ser_write(f->view == FM_VIEW_LIST ? "list" : "icon");
    ser_write(" n="); fm_ser_dec((uint32_t)f->dn); ser_write("\n");
}

void gui_filemgr_close(void) {
    for (int i = FM_MAX - 1; i >= 0; i--) fm_close_inst(i, 0);
}

int gui_filemgr_is_open(void) { return fm_reg_active_inst() ? 1 : 0; }
int gui_filemgr_count(void) {
    fm_inst_t *f = fm_reg_active_inst();
    return f ? f->dn : 0;
}

/* B12：语言切换同步 */
/* v2.90：caret 相位翻转时重绘搜索框（工具条）/ 内联编辑框（内容区）。 */
void fm_caret_mark(void) {
    for (int i = 0; i < FM_MAX; i++) {
        fm_inst_t *f = fm_slot_inst(i);
        if (!f) continue;
        if (f->search_mode && f->toolbar) gui_mark_dirty(f->toolbar);
        if (f->edit_mode != FM_EDIT_NONE && f->content) gui_mark_dirty(f->content);
    }
}

void fm_lang_sync(void) {
    for (int s = 0; s < FM_MAX; s++) {
        fm_inst_t *f = pool[s];
        if (!f || !f->in_use) continue;
        xcopy(f->title_buf, sizeof(f->title_buf), trs("Files ", "文件 "));
        { char d[2]; d[0] = (char)('0' + s + 1); d[1] = 0; xcat(f->title_buf, sizeof(f->title_buf), d); }
        block *bar = btable_get(f->title_blk);
        if (bar) {
            for (block *c = bar->first_child; c; c = c->next_sibling) {
                if (c->kind == BLK_TEXT) { c->text = f->title_buf; gui_mark_dirty(c->id); break; }
            }
        }
        fm_refresh(f);
    }
}

/* ---- 探针口径（多实例隔离 / 视图切换） ---------------------------------- */

const char *gui_fm_cwd_inst(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    return f ? f->cwd : "";
}
int gui_fm_count_inst(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    return f ? f->dn : 0;
}
int gui_fm_sel_inst(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    return f ? f->sel : -1;
}
void gui_fm_select(int slot, int i) {
    fm_inst_t *f = fm_slot_inst(slot);
    if (!f || i < 0 || i >= f->dn) return;
    f->sel = i;
    for (int k = 0; k < f->dn; k++) f->sel_map[k] = 0;
    f->sel_map[i] = 1;
    fm_repaint(f);
}

/* 2026-12-09 探针：取证脚本设置视图/排序/侧栏/菜单（只走组件内部状态） */
void gui_fm_probe_set(int slot, int view, int sort_key, int sort_asc) {
    fm_inst_t *f = fm_slot_inst(slot);
    if (!f) return;
    if (view >= 0) f->view = (uint8_t)view;
    if (sort_key >= 0) f->sort_key = (uint8_t)sort_key;
    if (sort_asc >= 0) f->sort_asc = (uint8_t)sort_asc;
    fm_rebuild_disp(f);
    fm_clamp_scroll(f);
    fm_repaint(f);
    ser_write("FM:probe view="); ser_write(f->view ? "list" : "icon");
    ser_write(" sort="); ser_write(f->sort_key == FM_SORT_SIZE ? "size"
                               : f->sort_key == FM_SORT_TIME ? "time" : "name");
    ser_write(" asc="); fm_ser_dec(f->sort_asc ? 1 : 0); ser_write("\n");
}
void gui_fm_probe_sidebar(int slot, int collapsed) {
    fm_inst_t *f = fm_slot_inst(slot);
    block *sb = f ? btable_get(f->sidebar) : 0;
    if (!f || !sb) return;
    f->sidebar_min = collapsed ? 1 : 0;
    gui_set_geom(sb, collapsed ? FM_SIDEBAR_MIN : FM_SIDEBAR_W, 0);
    layout_run();
    fm_repaint(f);
    ser_write("FM:sidebar open="); fm_ser_dec(collapsed ? 0 : 1); ser_write("\n");
}
int gui_fm_probe_menu(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    if (!f || !f->content || f->dn == 0) return 0;
    block *c = btable_get(f->content);
    int d = (f->sel >= 0 && f->sel < f->dn) ? f->sel : 0;
    f->sel = d;
    f->sel_map[d] = 1;
    fm_menu_open(f, c->x + c->w / 2, c->y + 80);
    return f->menu ? 1 : 0;
}
void gui_fm_probe_info(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    if (!f) return;
    f->info_mode = 1;
    fm_repaint(f);
}

int gui_fm_probe_view(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    return f ? (int)f->view : -1;
}
int gui_fm_probe_sortkey(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    return f ? (int)f->sort_key : -1;
}
int gui_fm_probe_asc(int slot) {
    fm_inst_t *f = fm_slot_inst(slot);
    return f ? (int)f->sort_asc : -1;
}

/* which: 0 root 1 content 2 toolbar 3 sidebar 4 status 5 preview */
int gui_fm_probe_rect(int slot, int which, int *x, int *y, int *w, int *h) {
    fm_inst_t *f = fm_slot_inst(slot);
    if (!f) return 0;
    block_id id = f->root;
    if (which == 1) id = f->content;
    else if (which == 2) id = f->toolbar;
    else if (which == 3) id = f->sidebar;
    else if (which == 4) id = f->status_blk;
    else if (which == 5) id = f->preview;
    block *b = btable_get(id);
    if (!b) return 0;
    if (x) *x = b->x;
    if (y) *y = b->y;
    if (w) *w = b->w;
    if (h) *h = b->h;
    return 1;
}
