/*
 * notepad.c -- 记事本组件（块子树，规格 §7 组件层）。
 *
 * 标题条块 + 文本区块（自绘回调）+ 状态行块；不引入进程 / IPC / 显示
 * 服务。键盘走现有输入路径，钩子回调内只打脏位，禁止嵌套提交。
 * 多行渲染按 8×16 位图字形、行高固定、不换行（超宽截断 "..."）。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "fs.h"
#include "lang.h"       /* i18n 第一刀：标题/状态 trs 内联对 */
#include "gfx24.h"
#include "keyboard.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"
#include "kvheap.h"     /* np_buf 编辑缓冲走堆（P4-c / O4），不进 .bss 大数组 */

#define NP_BODY_W   512
#define NP_BODY_H   272
#define NP_TITLE_H  24
#define NP_STAT_H   16
#define NP_PAD      4

static char        *np_buf;             /* 编辑缓冲，堆分配（open 期分配，close 期释放） */
static int         np_len;
static int         np_pos;            /* 光标绝对下标 */
static int         np_row, np_col;
static int         np_scroll;
static int         np_dirty;
static int         np_full;
static uint32_t    np_inst_id;         /* registry 登记句柄，0 = 未登记（P4-c） */
static int         np_key(int code, void *ud);
static int         np_wheel(int dz, void *ud);
static char        np_path[FS_PATH_MAX];
static char        np_title[80];
static char        np_status[120];
static fs_entry_t *np_file;

static block_id    np_root;
static block_id    np_body;
static block_id    np_status_blk;

/* 在开判定：活跃身份只认 registry 登记句柄（04-C3.3 F-1），不另存私有 active。 */
static int np_is_open(void) { return np_inst_id != 0; }

/* ---- Freestanding 小字符串助手 ---------------------------------------- */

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
static void np_ser_dec(int v) {
    char tmp[12]; int n = 0;
    if (v <= 0) { ser_putc('0'); return; }
    while (v > 0) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(tmp[--n]);
}

static void xnum(char *d, int cap, int v) {
    char tmp[12]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    int o = xlen(d);
    while (n && o < cap - 1) d[o++] = tmp[--n];
    d[o] = 0;
}

/* ---- 文本模型 ---------------------------------------------------------- */

static int np_line_count(void) {
    int n = 1;
    for (int i = 0; i < np_len; i++)
        if (np_buf[i] == '\n') n++;
    return n;
}

static int np_line_start(int row) {
    int r = 0;
    for (int i = 0; i <= np_len; i++) {
        if (r == row) return i;
        if (i < np_len && np_buf[i] == '\n') r++;
    }
    return np_len;
}

static int np_line_len(int row) {
    int s = np_line_start(row);
    int e = s;
    while (e < np_len && np_buf[e] != '\n') e++;
    return e - s;
}

static int np_rows_visible(void) { return NP_BODY_H / 16; }

static int np_max_scroll(void) {
    int m = np_line_count() - np_rows_visible();
    return m < 0 ? 0 : m;
}

static void np_clamp_scroll(void) {
    if (np_scroll < 0) np_scroll = 0;
    int m = np_max_scroll();
    if (np_scroll > m) np_scroll = m;
}

/* 由绝对光标下标重算行列；边界钳制，滚动跟随光标。 */
static void np_recompute_cursor(void) {
    if (np_pos < 0) np_pos = 0;
    if (np_pos > np_len) np_pos = np_len;
    np_row = 0; np_col = 0;
    for (int i = 0; i < np_pos; i++) {
        if (np_buf[i] == '\n') { np_row++; np_col = 0; }
        else np_col++;
    }
    int rows_visible = np_rows_visible();
    if (np_row < np_scroll) np_scroll = np_row;
    if (np_row >= np_scroll + rows_visible)
        np_scroll = np_row - rows_visible + 1;
    np_clamp_scroll();
}

/* 串口滚动口径：首行(0 起) / 总行数，供探针核验。 */
static void np_scroll_dump(void) {
    np_clamp_scroll();
    ser_write("SCROLL:note top="); np_ser_dec(np_scroll);
    ser_write(" total="); np_ser_dec(np_line_count());
    ser_write("\n");
}

static void np_update_status(void) {
    xcopy(np_status, sizeof(np_status), np_path);
    xcat(np_status, sizeof(np_status), trs(" L", "  行"));
    xnum(np_status, sizeof(np_status), np_row + 1);
    xcat(np_status, sizeof(np_status), "/");
    xnum(np_status, sizeof(np_status), np_line_count());
    xcat(np_status, sizeof(np_status), trs(" C", "  列"));
    xnum(np_status, sizeof(np_status), np_col + 1);
    xcat(np_status, sizeof(np_status), np_dirty ? trs("  dirty", "  未保存") : trs("  saved", "  已保存"));
    if (np_full) xcat(np_status, sizeof(np_status), trs("  full", "  已满"));
    block *st = btable_get(np_status_blk);
    if (st) {
        st->text = np_status;
        gui_mark_dirty(st->id);
    }
}

/* ---- 自绘回调 ---------------------------------------------------------- */

static void np_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    uint32_t fg = tok->fg, bg = tok->panel, accent = tok->accent;
    gui_fill_rect(b->x, b->y, b->w, b->h, bg);

    int rows_visible = b->h / 16;
    int cols = (b->w - NP_PAD * 2) / 8;
    char line[64];

    for (int v = 0; v < rows_visible; v++) {
        int row = np_scroll + v;
        if (row >= np_line_count()) break;
        int s = np_line_start(row);
        int ln = np_line_len(row);
        int cap = ln < cols ? ln : cols - 3;
        if (cap < 0) cap = 0;
        int i;
        for (i = 0; i < cap; i++) line[i] = np_buf[s + i];
        if (ln > cols) { line[i++] = '.'; line[i++] = '.'; line[i++] = '.'; }
        line[i] = 0;
        gui_draw_text(b->x + NP_PAD, b->y + NP_PAD + v * 16, line, fg, 1);
    }

    /* 光标：竖线高亮。 */
    if (np_row >= np_scroll && np_row < np_scroll + rows_visible) {
        int cy = b->y + NP_PAD + (np_row - np_scroll) * 16;
        int cx = b->x + NP_PAD + np_col * 8;
        gui_fill_rect(cx, cy, 2, 16, accent);
    }
}

/* ---- 面板规格（本地副本，跟随活动令牌角色） ----------------------------- */

static blk_spec np_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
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

/* ---- 打开 / 关闭 -------------------------------------------------------- */

static void np_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    gui_notepad_close();
}

/* 点击窗口任意位置：raise 置前 + 切回记事本自己的键盘钩子。 */
static void np_root_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (!np_is_open()) return;
    gui_focus_set(np_inst_id);
    ser_write("FOCUS:kind=notepad idx=0\n");
}

void gui_notepad_close(void) {
    if (!np_is_open()) return;
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(np_root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    uint32_t iid = np_inst_id;
    if (np_root) { b_remove(np_root); np_root = 0; }
    np_body = 0; np_status_blk = 0;
    np_inst_id = 0;
    if (iid) inst_unregister(iid);
    if (np_buf) { kvmfree(np_buf); np_buf = 0; }
    /* focus 移交由唯一入口统一完成（04-C3.3 F-4）：跨 kind 取在跑最靠前实例接管；
     * 全表空才清钩子。记事本不再私有扫描补位。 */
    gui_focus_set(inst_focus_topmost());
    /* 释放矩形 ∪ 与之相交的同层兄弟标脏：补回被面板盖住的旧像素。 */
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

static void np_load(const char *path) {
    xcopy(np_path, sizeof(np_path), path ? path : "/notes.txt");
    np_file = fs_open_file(np_path);
    if (!np_file) np_file = fs_create_file(np_path);
    np_len = 0; np_pos = 0; np_dirty = 0; np_full = 0; np_scroll = 0;
    if (np_file && np_file->size > 0 && np_file->size < FS_DATA_MAX) {
        np_len = np_file->size;
        for (int i = 0; i < np_len; i++) np_buf[i] = np_file->data[i];
    }
    np_buf[np_len] = 0;
    np_recompute_cursor();
}

/* B12: 语言切换同步——重写标题常驻缓冲，复用 np_update_status() 重刷状态行；
 * 编辑缓冲/行列/滚动位置保留。标题栏是 np_root 首个 BLK_ROW，其首 BLK_TEXT 为标签。 */
void np_lang_sync(void) {
    if (!np_is_open()) return;
    xcopy(np_title, sizeof(np_title), trs("Notepad", "记事本"));
    block *root = btable_get(np_root);
    block *bar = 0;
    if (root) {
        for (block *c = root->first_child; c; c = c->next_sibling)
            if (c->kind == BLK_ROW) { bar = c; break; }
    }
    if (bar) {
        for (block *c = bar->first_child; c; c = c->next_sibling) {
            if (c->kind == BLK_TEXT) { c->text = np_title; gui_mark_dirty(c->id); break; }
        }
    }
    np_update_status();
}

void gui_notepad_open(const char *path) {
    gui_notepad_close();
    np_buf = kvmalloc(FS_DATA_MAX, 16);
    if (!np_buf) return;                     /* 描述符/缓冲分配失败：不开新槽（04-C6.2） */
    np_load(path);

    block_id root_id = gui_root_block()->id;
    blk_spec root = np_panel(LAYER_WORK, NP_BODY_W + NP_PAD * 2,
                             NP_TITLE_H + NP_BODY_H + NP_STAT_H
                             + NP_PAD * 4, 1);
    root.pad_l = NP_PAD; root.pad_r = NP_PAD;
    root.pad_t = NP_PAD; root.pad_b = NP_PAD;
    root.gap = NP_PAD;
    root.focusable = 1;
    root.on_click = np_root_click;
    np_root = b_column(root_id, &root);
    block *pr = btable_get(np_root);
    gui_set_pos(pr, 140, 64);
    pr->st.corner_radius = 16;   /* §16.1 外框 r16 */
    ui_z_front(pr);   /* z 来源 (c)：挂树时取一次本层 max+1，只赋本块 */

    /* 标题条：固定串标签 + 关闭块，两端分列不叠（E4-⑦）。路径已在状态行显示。 */
    blk_spec title = np_panel(LAYER_WORK, NP_BODY_W, NP_TITLE_H, 0);
    title.role_bg = ROLE_BAR;
    title.bg = INHERIT_COLOR;
    title.align_cross = XALN_CENTER;
    title.align_main = ALN_SPACE_BETWEEN;
    block_id bar = b_row(np_root, &title);
    xcopy(np_title, sizeof(np_title), trs("Notepad", "记事本"));
    b_text(bar, 0, np_title);
    blk_spec close = np_panel(LAYER_WORK, 20, NP_TITLE_H - 4, 1);
    close.border_w = 1;
    close.align_cross = XALN_CENTER;
    close.on_click = np_close_click;
    b_button(bar, &close, "x");

    /* 文本区块（自绘）。 */
    blk_spec body = np_panel(LAYER_WORK, NP_BODY_W, NP_BODY_H, 0);
    body.render = np_render;
    body.focusable = 1;
    np_body = b_rect(np_root, &body);

    /* 状态行。 */
    blk_spec st = np_panel(LAYER_WORK, NP_BODY_W, NP_STAT_H, 0);
    np_status_blk = b_text(np_root, &st, np_status);
    np_update_status();
    layout_run();

    /* 登记 registry（04-C2）：root/title/focus_ud 落库，owner=0 内核实例。 */
    np_inst_id = inst_register(INST_KIND_NP, np_root, np_title, (void *)np_root, 0);
    if (!np_inst_id) {
        /* 描述符满：半初始化子树拆除，不开新槽（04-C6.2）。 */
        if (np_root) b_remove(np_root);
        np_root = np_body = np_status_blk = 0;
        kvmfree(np_buf); np_buf = 0;
        return;
    }
    /* build → layout → register → focus_set；置前/标脏由 focus 唯一入口完成，open 不二次 raise。 */
    gui_focus_set(np_inst_id);
    /* 面板矩形 ∪ 被遮挡的同层兄弟一起标脏，重叠区不得残留示例块像素。 */
    gui_mark_dirty_union(pr, pr->x, pr->y, pr->w, pr->h);
}

/* ---- 键盘编辑 ----------------------------------------------------------- */

static void np_insert(char c) {
    if (np_len >= FS_DATA_MAX - 1) { np_full = 1; return; }
    for (int i = np_len; i > np_pos; i--) np_buf[i] = np_buf[i - 1];
    np_buf[np_pos++] = c;
    np_len++;
    np_dirty = 1;
}

static void np_backspace(void) {
    if (np_pos <= 0) return;
    for (int i = np_pos - 1; i < np_len - 1; i++) np_buf[i] = np_buf[i + 1];
    np_len--; np_pos--;
    np_dirty = 1;
}

static int np_save(void) {
    if (!np_file) return -1;
    for (int i = 0; i < np_len; i++) np_file->data[i] = np_buf[i];
    np_file->size = (uint16_t)np_len;
    int r = fs_save(np_file);
    if (r == 0) { np_dirty = 0; np_full = 0; }
    return r;
}

static int np_key(int code, void *ud) {
    (void)ud;
    if (!np_is_open()) return 0;

    if (code == 27) { gui_notepad_close(); return 1; }      /* Esc 关闭 */
    if (code == 19) { np_save(); np_update_status(); return 1; } /* Ctrl+S */

    int rows_visible = np_rows_visible();

    switch (code) {
    case 10: np_insert('\n'); break;                        /* Enter */
    case 8:  np_backspace(); break;                         /* Backspace */
    case KB_LEFT:  if (np_pos > 0) np_pos--; break;
    case KB_RIGHT: if (np_pos < np_len) np_pos++; break;
    case KB_UP:
        if (np_row > 0) {
            int ln = np_line_len(np_row - 1);
            np_col = np_col < ln ? np_col : ln;
            np_pos = np_line_start(np_row - 1) + np_col;
        }
        break;
    case KB_DOWN:
        if (np_row < np_line_count() - 1) {
            int ln = np_line_len(np_row + 1);
            np_col = np_col < ln ? np_col : ln;
            np_pos = np_line_start(np_row + 1) + np_col;
        }
        break;
    case KB_HOME:  np_pos = np_line_start(np_row); break;
    case KB_END:   np_pos = np_line_start(np_row) + np_line_len(np_row); break;
    case KB_PGUP:  np_scroll -= rows_visible; if (np_scroll < 0) np_scroll = 0; break;
    case KB_PGDN:  np_scroll += rows_visible; break;
    default:
        if (code >= 0x20 && code <= 0x7E) np_insert((char)code);
        else return 0;
    }
    np_recompute_cursor();
    block *b = btable_get(np_body);
    if (b) gui_mark_dirty(b->id);
    np_update_status();
    np_scroll_dump();
    return 1;
}

static int np_wheel(int dz, void *ud) {
    (void)ud;
    if (!np_is_open()) return 0;
    np_scroll += dz > 0 ? 3 : -3;
    np_clamp_scroll();
    block *b = btable_get(np_body);
    if (b) gui_mark_dirty(b->id);
    np_update_status();
    np_scroll_dump();
    return 1;
}

/* 探针读取口径（chrome.c 探针打点使用）。 */
int  gui_notepad_active(void)  { return np_is_open(); }
int  gui_notepad_lines(void)   { return np_line_count(); }
int  gui_notepad_scroll_top(void) { np_clamp_scroll(); return np_scroll; }
int  gui_notepad_col(void)      { return np_col; }
int  gui_notepad_dirty(void)    { return np_dirty; }
int  gui_notepad_full(void)     { return np_full; }
int       gui_notepad_len(void)    { return np_len; }
const char *gui_notepad_text(void) { return np_buf; }
block_id  gui_notepad_root(void)   { return np_root; }

/* 任务栏按钮聚焦：复用根块点击路径（raise + 切回记事本键盘钩子）。 */
void gui_notepad_focus(void) {
    if (np_is_open()) np_root_click(np_root, 0, 0);
}

/* 钩子函数句柄导出：gui_focus_set 按 kind 取回（04-C3.1）；不把钩子指针存进组件私有态。 */
int  (*gui_np_key_fn(void))(int code, void *ud)  { return np_key; }
int  (*gui_np_wheel_fn(void))(int dz, void *ud) { return np_wheel; }
