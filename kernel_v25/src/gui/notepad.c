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
#include "boot_mode.h"   /* T-32: preview read-only message */
#include "ro_mode.h"     /* T-31/T-32: read-only session gate (delegates) */
#include "lang.h"       /* i18n 第一刀：标题/状态 trs 内联对 */
#include "gfx24.h"
#include "display.h"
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
static int         np_save_err;          /* 最近一次保存失败（显式提示，不静默） */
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

/* 关闭三态弹窗（dirty 时弹出：保存 / 不保存 / 取消；非 dirty 直接关）。 */
static block_id    dlg_root, dlg_b_save, dlg_b_nosave, dlg_b_cancel;
static int         dlg_open;
static int         dlg_sel;          /* 0 保存 / 1 不保存 / 2 取消 */

static void np_close_now(void);
static int  np_save(void);
static void np_request_close(void);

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
/* T-2026-12-05-03：路径同一性判定（freestanding，不引 strcmp）。 */
static int np_same_path(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == 0 && *b == 0;
}
static void np_ser_dec(int v) {
    char tmp[12]; int n = 0;
    if (v <= 0) { ser_putc('0'); return; }
    while (v > 0) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(tmp[--n]);
}

/* H21 探针：块声明底色解析（与 paint.c resolve_color 同向，仅取本块，不沿父链），
 * 用来区分弹窗环带 42 是"面板自己铺的 PANEL 色"还是"透明角透出下层本体"。 */
static uint32_t np_probe_bg(block *b) {
    const struct style *tok = gui_active_style();
    if (!b || !tok) return 0;
    if (b->st.bg && b->st.bg != INHERIT_COLOR && b->st.bg != NO_FILL_COLOR)
        return b->st.bg;
    switch (b->st.role_bg) {
        case ROLE_PANEL: return tok->panel;
        case ROLE_BAR:   return tok->bar;
        case ROLE_BG:    return tok->bg;
        case ROLE_FG:    return tok->fg;
        case ROLE_ACCENT:return tok->accent;
        default:         return tok->bg;
    }
}

static void xnum(char *d, int cap, int v) {
    char tmp[12]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    int o = xlen(d);
    while (n && o < cap - 1) d[o++] = tmp[--n];
    d[o] = 0;
}

/* 文本模型前置声明（UTF-8 助手要用行定位）。 */
static int np_line_count(void);
static int np_line_start(int row);
static int np_line_len(int row);

/* ---- v2.83 T-07/T-08：UTF-8 显示宽度与软换行 --------------------------- */

static char *np_linebuf;               /* 渲染行缓冲（堆 4096B），不用栈上 char[64] */
#define NP_LINEBUF_SZ 4096

static int np_u8(const char *p, uint32_t *cp) {
    unsigned char c = (unsigned char)p[0];
    if (!c) { *cp = 0; return 0; }
    if (c < 0x80) { *cp = c; return 1; }
    if ((c & 0xE0) == 0xC0 && p[1]) {
        *cp = ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
        return 2;
    }
    if ((c & 0xF0) == 0xE0 && p[1] && p[2]) {
        *cp = ((uint32_t)(c & 0x0F) << 12) |
              ((uint32_t)(p[1] & 0x3F) << 6) | (uint32_t)(p[2] & 0x3F);
        return 3;
    }
    *cp = '?'; return 1;
}

/* 一列 = 8px；宽字占 2 列。 */
static int np_wide_cols(uint32_t cp) { return cp >= 0x1100u ? 2 : 1; }

/* 当前文本区可见列数（跟随块宽，缩放后自动变）。 */
static int np_cols(void) {
    block *b = btable_get(np_body);
    int w = b ? b->w : NP_BODY_W;
    int c = (w - NP_PAD * 2) / 8;
    if (c < 8) c = 8;
    return c;
}

/* 逻辑行显示宽度（列）。 */
static int np_line_cols(int row) {
    int s = np_line_start(row), ln = np_line_len(row), w = 0;
    int i = 0;
    while (i < ln) {
        uint32_t cp; int n = np_u8(np_buf + s + i, &cp);
        if (!n) break;
        w += np_wide_cols(cp);
        i += n;
    }
    return w;
}

/* 逻辑行占几个视觉行（软换行）。 */
static int np_line_vis(int row) {
    int c = np_cols();
    int w = np_line_cols(row);
    int v = (w + c - 1) / c;
    return v < 1 ? 1 : v;
}

/* 前 row 个逻辑行的累计视觉行数。 */
static int np_vis_top(int row) {
    int v = 0;
    for (int r = 0; r < row; r++) v += np_line_vis(r);
    return v;
}

/* 总视觉行数。 */
static int np_total_vis(void) {
    int n = np_line_count();
    int v = 0;
    for (int r = 0; r < n; r++) v += np_line_vis(r);
    return v < 1 ? 1 : v;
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

static int np_rows_visible(void) {
    block *b = btable_get(np_body);
    int h = b ? b->h : NP_BODY_H;
    int r = h / 16;
    return r < 1 ? 1 : r;
}

static int np_max_scroll(void) {
    int m = np_total_vis() - np_rows_visible();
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
    /* 视觉行：光标在逻辑行内按显示列折行后落第几行。 */
    int vrow = np_vis_top(np_row);
    if (np_col > 0) {
        int skip = np_cols();
        int disp = 0;
        int i = np_line_start(np_row);
        int end = i + np_line_len(np_row);
        while (i < end && (i - np_line_start(np_row)) < np_col) {
            uint32_t cp; int n = np_u8(np_buf + i, &cp);
            if (!n) break;
            disp += np_wide_cols(cp);
            i += n;
        }
        vrow += disp / skip;
    }
    int rows_visible = np_rows_visible();
    if (vrow < np_scroll) np_scroll = vrow;
    if (vrow >= np_scroll + rows_visible)
        np_scroll = vrow - rows_visible + 1;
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
    if (np_save_err == FS_ERR_RO)
        xcat(np_status, sizeof(np_status),
             trs("  read-only (preview)", "  预览模式只读"));
    else if (np_save_err) xcat(np_status, sizeof(np_status), trs("  save failed", "  保存失败"));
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
    uint32_t fg = tok->fg, bg = tok->paper, accent = tok->accent;
    gui_fill_rect(b->x, b->y, b->w, b->h, bg);
    if (!np_linebuf) return;                 /* 缓冲未分配（未开窗）：空画 */

    int cols = np_cols();
    int rows_visible = np_rows_visible();
    int nlines = np_line_count();
    /* 视觉行 -> 逻辑行 + 行内第几个视觉行（软换行，不改文件内容）。 */
    int v = 0, row = 0, sub = 0, found = 0;
    for (row = 0; row < nlines; row++) {
        int nv = np_line_vis(row);
        if (v + nv > np_scroll) { sub = np_scroll - v; found = 1; break; }
        v += nv;
    }
    if (!found) { row = 0; sub = 0; }

    for (int i = 0; i < rows_visible; i++) {
        if (row >= nlines) break;
        int s0 = np_line_start(row), ln = np_line_len(row);
        /* 取该视觉行的显示列区间 [sub*cols, sub*cols+cols)。 */
        int skip = sub * cols;
        int need = cols;
        int i0 = 0, disp = 0, out = 0;
        while (i0 < ln) {
            uint32_t cp; int n = np_u8(np_buf + s0 + i0, &cp);
            if (!n) break;
            int wd = np_wide_cols(cp);
            if (disp + wd > skip + need) break;
            if (disp >= skip) {
                if (out + n >= NP_LINEBUF_SZ) break;
                for (int k = 0; k < n; k++) np_linebuf[out++] = np_buf[s0 + i0 + k];
            }
            disp += wd; i0 += n;
        }
        np_linebuf[out] = 0;
        if (out > 0)
            gui_draw_text_utf8(b->x + NP_PAD, b->y + NP_PAD + i * 16, np_linebuf, fg, 1);

        /* 进入下一个视觉行；跨逻辑行时前移。 */
        sub++;
        if (sub >= np_line_vis(row)) {
            row++;
            sub = 0;
            if (row < nlines) { s0 = np_line_start(row); (void)s0; }
        }
    }

    /* 光标：按显示列定位（宽字双列）。 */
    int vrow = np_vis_top(np_row);
    int start = np_line_start(np_row);
    int end = start + np_line_len(np_row);
    int disp = 0, i = start;
    while (i < end && (i - start) < np_col) {
        uint32_t cp; int n = np_u8(np_buf + i, &cp);
        if (!n) break;
        disp += np_wide_cols(cp);
        i += n;
    }
    vrow += disp / np_cols();
    int ccol = disp % np_cols();
    if (vrow >= np_scroll && vrow < np_scroll + rows_visible && gui_caret_visible()) {
        int cy = b->y + NP_PAD + (vrow - np_scroll) * 16;
        int cx = b->x + NP_PAD + ccol * 8;
        gui_fill_rect(cx, cy, 2, 16, accent);
    }
}

/* v2.90：caret 相位翻转时重绘编辑区（显/隐光标）。 */
void np_caret_mark(void) {
    if (np_body) gui_mark_dirty(np_body);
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
    np_request_close();
}

/* 点击窗口任意位置：raise 置前 + 切回记事本自己的键盘钩子。 */
static void np_root_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (!np_is_open()) return;
    gui_focus_set(np_inst_id);
    ser_write("FOCUS:kind=notepad idx=0\n");
}

/* ---- 关闭三态弹窗 ---- */
static void dlg_teardown(void) {
    if (dlg_root) {
        /* T-2026-12-06-15：先取矩形再摘块。弹窗是桌面根的子块，父窗关闭时若只
         * 重绘父窗矩形，弹窗那块旧像素没人负责补回 —— 现场就是"notepad 关了、
         * 弹窗还留在桌面"。这里按弹窗自己的矩形标脏（根全树标脏），并强制下一帧。 */
        block *d = btable_get(dlg_root);
        int rx = d ? d->x : 0, ry = d ? d->y : 0;
        int rw = d ? d->w : 0, rh = d ? d->h : 0;
        b_remove(dlg_root);
        if (rw > 0 && rh > 0) gui_mark_dirty_union(gui_root_block(), rx, ry, rw, rh);
        gui_mark_dirty(gui_root_block()->id);
        gui_force_next_frame();
        dlg_root = 0;
    }
    dlg_b_save = dlg_b_nosave = dlg_b_cancel = 0;
    dlg_open = 0;
}

static void dlg_do_save(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    np_save();
    dlg_teardown();
    np_close_now();
}

static void dlg_do_nosave(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    dlg_teardown();
    np_close_now();
}

static void dlg_do_cancel(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    dlg_teardown();   /* 窗口保留，dirty 不变；R17 关机守卫继续按脏位拒绝 */
}

static void dlg_mark_sel(void) {
    block *bs = btable_get(dlg_b_save), *bn = btable_get(dlg_b_nosave),
          *bc = btable_get(dlg_b_cancel);
    if (bs) bs->focused = (dlg_sel == 0);
    if (bn) bn->focused = (dlg_sel == 1);
    if (bc) bc->focused = (dlg_sel == 2);
    gui_mark_dirty(dlg_root);
}

static void dlg_build(void) {
    /* T-2026-12-06-15：幂等。request_close 一旦被重复触发（按键 + 点钮、press/up
     * 双触发等），原实现直接再建一个弹窗并覆盖 dlg_root → 前一个变成挂在桌面根上的
     * 孤儿，任何 teardown 都摸不到它，只能肉眼看着"弹窗关不掉"。 */
    if (dlg_root) dlg_teardown();
    /* T-2026-12-05-06：尺寸/字号/内边距一律保持原值（实测文字没有溢出、留白正常），
     * 只修两件真问题：位置夹取与立即合成。
     * 宽度预算：内容宽 = 300 - 2*10 = 280；按钮行 88*3 + gap*2 原为 8 -> 280 > 276
     * 内容框，第三颗被 clamp 成 84、行尾挤满。把 gap 收到 6：88*3 + 12 = 276，
     * 与内容框严格相等，不动按钮与文字。 */
    /* 2026-12-07 用户规范（结构只有一层背景）：
     *  - 整个对话框只画一层圆角面板（r=8，border 1）；
     *  - 标题是纯文本（无自身面板底色/圆角/边框），不再是"第二个面板"；
     *  - 三颗按钮是这一层里的一行子控件，各自完整圆角 r=8，彼此及对父各留 8 外边距；
     *  - pad=8 >= r=8：子控件永远不落进父圆角切除区（防穿模的硬约束）。 */
    const int R = 8, PAD = GUI_PAD_IN, MO = GUI_MARGIN_OUT;
    const int BW = 88, BH = 24, TW = 16, GAP = 8;
    int pw = PAD * 2 + BW * 3 + MO * 6;          /* 3 颗按钮各左右 8 外边距 */
    int ph = PAD + TW + GAP + BH + PAD;
    block *pr = btable_get(np_root);
    int px = pr ? pr->x : 140, py = pr ? pr->y : 64;
    int dx = px + 30, dy = py + 50;
    if (pr) {
        if (dx + pw > pr->x + pr->w) dx = pr->x + pr->w - pw;
        if (dy + ph > pr->y + pr->h) dy = pr->y + pr->h - ph;
        if (dx < pr->x) dx = pr->x;
        if (dy < pr->y) dy = pr->y;
    }
    if (dx + pw > disp_w()) dx = disp_w() - pw;
    if (dy + ph > disp_h()) dy = disp_h() - ph;
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;

    blk_spec d = np_panel(LAYER_OVERLAY, pw, ph, 1);
    d.role_bg = ROLE_BAR;            /* 面板深色，按钮用 panel 色 → 圆角可见、层次单层 */
    d.pad_l = d.pad_r = d.pad_t = d.pad_b = PAD;
    d.gap = GAP;
    d.corner_tl = d.corner_tr = d.corner_bl = d.corner_br = R;
    dlg_root = b_column(gui_root_block()->id, &d);
    block *pd = btable_get(dlg_root);
    gui_set_pos(pd, dx, dy);

    /* 标题：纯文本（同底色、无边框、无圆角、无内外边距装饰）。 */
    blk_spec tp = np_panel(LAYER_OVERLAY, pw - PAD * 2, TW, 0);
    tp.bg = INHERIT_COLOR;                       /* 与面板同色 → 只有一层背景 */
    tp.corner_tl = tp.corner_tr = tp.corner_bl = tp.corner_br = 0;
    tp.pad_l = tp.pad_r = tp.pad_t = tp.pad_b = 0;
    b_text(dlg_root, &tp, trs("Save changes?", "保存更改？"));

    /* 按钮行：这一层里的子行，行内左右各留 8，行本身不再铺底色/圆角。 */
    blk_spec rp = np_panel(LAYER_OVERLAY, pw - PAD * 2, BH, 0);
    rp.bg = INHERIT_COLOR;
    rp.corner_tl = rp.corner_tr = rp.corner_bl = rp.corner_br = 0;
    rp.pad_l = rp.pad_r = rp.pad_t = rp.pad_b = 0;
    rp.gap = MO * 2;                  /* 行内按钮间距 = 左右外边距之和（16） */
    block_id row = b_row(dlg_root, &rp);

    blk_spec bp = np_panel(LAYER_OVERLAY, BW, BH, 1);
    bp.role_bg = ROLE_PANEL;                      /* 与面板底色分层，才看得见自己的圆角 */
    bp.corner_tl = bp.corner_tr = bp.corner_bl = bp.corner_br = R;
    bp.m_l = bp.m_r = MO;                         /* 声明外边距（row 以 gap=2*MO 落实） */
    bp.m_t = bp.m_b = 0;
    bp.on_click = dlg_do_save;
    dlg_b_save = b_button(row, &bp, trs("Save", "保存"));
    bp.on_click = dlg_do_nosave;
    dlg_b_nosave = b_button(row, &bp, trs("Don't save", "不保存"));
    bp.on_click = dlg_do_cancel;
    dlg_b_cancel = b_button(row, &bp, trs("Cancel", "取消"));

    dlg_sel = 0;
    dlg_mark_sel();
    layout_run();
    /* 2026-12-07 判据：面板/按钮的几何与半径一次打串口，门禁断言不吃肉眼。 */
    {
        block *pb = btable_get(dlg_root);
        block *b0 = btable_get(dlg_b_save), *b1 = btable_get(dlg_b_nosave),
              *b2 = btable_get(dlg_b_cancel);
        ser_write("GUI:dlggeom panel=");
        np_ser_dec(pb ? pb->x : 0); ser_putc(','); np_ser_dec(pb ? pb->y : 0);
        ser_putc(','); np_ser_dec(pb ? pb->w : 0); ser_putc(','); np_ser_dec(pb ? pb->h : 0);
        ser_write(" r="); np_ser_dec(R);
        ser_write(" pad="); np_ser_dec(PAD);
        ser_write(" mo="); np_ser_dec(MO);
        block *bs[3]; bs[0] = b0; bs[1] = b1; bs[2] = b2;
        for (int i = 0; i < 3; i++) {
            ser_write(" b"); np_ser_dec(i); ser_putc('=');
            np_ser_dec(bs[i] ? bs[i]->x : 0); ser_putc(',');
            np_ser_dec(bs[i] ? bs[i]->y : 0); ser_putc(',');
            np_ser_dec(bs[i] ? bs[i]->w : 0); ser_putc(',');
            np_ser_dec(bs[i] ? bs[i]->h : 0);
        }
        ser_write("\n");
    }
    /* H21 归属探针：弹窗与 notepad 根的 parent/layer/z/alpha/role_bg/解析底色。 */
    {
        block *pd = btable_get(dlg_root);
        block *pr = btable_get(np_root);
        ser_write("GUI:dlgprobe dlg id=");
        np_ser_dec(pd ? pd->id : 0);
        ser_write(" parent="); np_ser_dec(pd && pd->parent ? pd->parent->id : 0);
        ser_write(" layer="); np_ser_dec(pd ? pd->layer : 0);
        ser_write(" z="); np_ser_dec(pd ? pd->z : 0);
        ser_write(" alpha="); np_ser_dec(pd ? pd->alpha : 0);
        ser_write(" role_bg="); np_ser_dec(pd ? pd->st.role_bg : 0);
        ser_hex(" bg=", np_probe_bg(pd));
        ser_write(" | np id="); np_ser_dec(pr ? pr->id : 0);
        ser_write(" parent="); np_ser_dec(pr && pr->parent ? pr->parent->id : 0);
        ser_write(" layer="); np_ser_dec(pr ? pr->layer : 0);
        ser_write(" role_bg="); np_ser_dec(pr ? pr->st.role_bg : 0);
        ser_hex(" bg=", np_probe_bg(pr));
        ser_write("\n");
    }
    /* T-2026-12-05-06：建完立刻提交一帧。原来只置脏，呈现交给桌面空闲环的
     * 3-tick 门控（gui_idle_step）甚至下一次外部事件，现场是"点关闭要过一会
     * 才弹出询问框"。与其它即时开窗路径一致：force + 直接合成。 */
    gui_force_next_frame();
    gui_frame();
}

static void np_request_close(void) {
    if (!np_is_open()) return;
    if (np_dirty) { dlg_open = 1; dlg_build(); }
    else np_close_now();
}

static void np_close_now(void) {
    if (!np_is_open()) return;
    /* T-2026-12-06-15 销毁顺序：先级联模态子窗，再拆父窗。顺序反了会在模态栈里
     * 留孤儿（父块没了，弹窗还挂在桌面根上）。 */
    dlg_teardown();
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(np_root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    uint32_t iid = np_inst_id;
    if (np_root) { b_remove(np_root); np_root = 0; }
    np_body = 0; np_status_blk = 0;
    np_inst_id = 0;
    if (iid) inst_unregister(iid);
    if (np_buf) { kvmfree(np_buf); np_buf = 0; }
    if (np_linebuf) { kvmfree(np_linebuf); np_linebuf = 0; }
    /* Closing the window drops the unsaved buffer (existing semantics); the
     * dirty flag must not survive the close, otherwise the shutdown guard
     * keeps refusing after the notepad is already gone. */
    np_dirty = 0; np_len = 0; np_pos = 0; np_full = 0; np_save_err = 0; np_scroll = 0;
    np_path[0] = 0;
    /* focus 移交由唯一入口统一完成（04-C3.3 F-4）：跨 kind 取在跑最靠前实例接管；
     * 全表空才清钩子。记事本不再私有扫描补位。 */
    gui_focus_set(inst_focus_topmost());
    /* 释放矩形 ∪ 与之相交的同层兄弟标脏：补回被面板盖住的旧像素。 */
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

/* 只读探针（T-06-15/17 判据用）：open=窗口在册；attached=弹窗块仍在块表；
 * vis/mined=窗口根的可见性位。 */
int np_probe_open(void) { return np_is_open(); }
void np_probe_vis(int *vis, int *mined) {
    block *r = np_root ? btable_get(np_root) : 0;
    *vis = r ? r->visible : -1;
    *mined = r ? r->mined : -1;
}
void np_probe_root(int r[4]) {
    block *b = np_root ? btable_get(np_root) : 0;
    r[0] = r[1] = r[2] = r[3] = 0;
    if (b) { r[0] = b->x; r[1] = b->y; r[2] = b->w; r[3] = b->h; }
}
void np_dlg_probe(int *open_, int *attached, int r[4]) {
    block *d = dlg_root ? btable_get(dlg_root) : 0;
    *open_ = dlg_open;
    *attached = d ? 1 : 0;
    r[0] = r[1] = r[2] = r[3] = 0;
    if (d) { r[0] = d->x; r[1] = d->y; r[2] = d->w; r[3] = d->h; }
}
void np_dlg_save_rect(int r[4]) {
    block *b = dlg_b_save ? btable_get(dlg_b_save) : 0;
    r[0] = r[1] = r[2] = r[3] = 0;
    if (b) { r[0] = b->x; r[1] = b->y; r[2] = b->w; r[3] = b->h; }
}

/* 2026-12-07 探针：造脏数据并弹保存询问框（几何门禁用）。 */
void gui_notepad_probe_dlg(void) {
    if (!np_is_open() || !np_buf) return;
    static const char *t = "asdfasdfasdfasdf line2\nthird line\n";
    int n = xlen(t);
    if (n > FS_DATA_MAX - 1) n = FS_DATA_MAX - 1;
    for (int i = 0; i < n; i++) np_buf[i] = t[i];
    np_len = n; np_buf[n] = 0; np_pos = n; np_dirty = 1;
    np_recompute_cursor();
    np_update_status();
    gui_mark_dirty(np_body);
    np_request_close();
}

void gui_notepad_close(void) {
    np_close_now();
}

void gui_notepad_request_close(void) {
    np_request_close();
}

static void np_load(const char *path) {
    xcopy(np_path, sizeof(np_path), path ? path : "/notes.txt");
    np_file = fs_open_file(np_path);
    if (!np_file) np_file = fs_create_file(np_path);
    np_len = 0; np_pos = 0; np_dirty = 0; np_full = 0; np_save_err = 0; np_scroll = 0;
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
    /* T-2026-12-05-03：同一路径已打开且有未保存修改时只切焦点，不静默丢弃缓冲。
     * 下面第一行的 gui_notepad_close() 走 np_close_now()（绕过脏位弹窗），
     * 重复打开同一文件会把没保存的内容直接扔掉——这是"回车/双击后内容回到
     * 上次保存"的第二条路径，必须挡在重开之前。 */
    if (np_is_open() && np_dirty && path && np_same_path(np_path, path)) {
        gui_focus_set(np_inst_id);
        ser_write("NP:reopen-skip dirty same-path\n");
        return;
    }
    gui_notepad_close();
    np_buf = kvmalloc(FS_DATA_MAX, 16);
    if (!np_buf) return;
    np_linebuf = kvmalloc(NP_LINEBUF_SZ, 16);   /* T-07：渲染行缓冲走堆 */
    np_load(path);

    block_id root_id = gui_root_block()->id;
    blk_spec root = np_panel(LAYER_WORK, NP_BODY_W + NP_PAD * 2,
                             NP_TITLE_H + NP_BODY_H + NP_STAT_H
                             + NP_PAD * 4, 1);
    root.pad_l = NP_PAD; root.pad_r = NP_PAD;
    root.pad_t = NP_PAD; root.pad_b = NP_PAD;
    root.gap = NP_PAD;
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;   /* v2.83 需求 3：标题带拖动整窗（落 pos_x/pos_y） */
    root.on_click = np_root_click;
    np_root = b_column(root_id, &root);
    block *pr = btable_get(np_root);
    gui_set_pos(pr, 140, 64);
    pr->st.corner_radius = 16;   /* §16.1 外框 r16 */
    ui_z_front(pr);   /* z 来源 (c)：挂树时取一次本层 max+1，只赋本块 */

    /* v2.83 需求 1/2/4：统一标题栏（宽度跟随窗口 + [-][□][x]，钮不铺底）。 */
    blk_spec title = np_panel(LAYER_WORK, NP_BODY_W, NP_TITLE_H, 0);
    xcopy(np_title, sizeof(np_title), trs("Notepad", "记事本"));
    gui_tbar_t tbar;
    gui_tbar_build(np_root, &title, np_title, np_close_click, 0, 1, &tbar);

    /* 文本区块（自绘）。v3：grow=1 吸收窗口纵向剩余高度（F11/拉高后文本区
     * 跟着长高），横向 STRETCH 跟随窗口宽度；默认尺寸下剩余为 0，几何不变。 */
    blk_spec body = np_panel(LAYER_WORK, NP_BODY_W, NP_BODY_H, 0);
    body.render = np_render;
    body.focusable = 1;
    body.grow = 1;
    body.align_cross = XALN_STRETCH;
    np_body = b_rect(np_root, &body);

    /* 状态行。v3：锚底（ANC_B）+ 横向跟随，窗口拉高后仍贴底。 */
    blk_spec st = np_panel(LAYER_WORK, NP_BODY_W, NP_STAT_H, 0);
    st.anchor = ANC_B;
    st.align_cross = XALN_STRETCH;
    st.align_main = ALN_START;   /* v2.92.3 P2-4: 状态行左对齐 + 单行省略，长路径不再被左裁切 */
    st.ellipsis = 1;
    st.wrap_lines = 0;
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
    if (np_len >= FS_DATA_MAX - 1) {
        /* 上限不得静默丢字：置满标记并串口打点，状态行随 np_full 提示“已满”。 */
        if (!np_full) {
            np_full = 1;
            ser_write("NP:full len="); np_ser_dec(np_len); ser_write("\n");
        }
        return;
    }
    for (int i = np_len; i > np_pos; i--) np_buf[i] = np_buf[i - 1];
    np_buf[np_pos++] = c;
    np_len++;
    np_buf[np_len] = 0;   /* 维持末尾 NUL：模型以 np_len 为准，避免缓冲被当 C 串越界读 */
    np_dirty = 1;
}

static void np_backspace(void) {
    if (np_pos <= 0) return;
    for (int i = np_pos - 1; i < np_len - 1; i++) np_buf[i] = np_buf[i + 1];
    np_len--; np_pos--;
    np_buf[np_len] = 0;
    np_dirty = 1;
}

static int np_save(void) {
    /* T-2026-12-05-04：fs_open_file() 返回的是全系统唯一的静态句柄 g_ent（fs.c:28），
     * 桌面布局落盘 / 配置持久化 / 客态 file_write 都会覆写它。记事本从打开起一直
     * 持有这个别名，任何中途的文件访问都会让第二次保存写到别人的目录项上，原文件
     * 停在首次内容（"只能保存开机第一次"）。保存前按路径重开，保证句柄就是本文件，
     * 且重开与写盘之间不插入任何 fs 调用。 */
    if (!np_path[0]) { np_save_err = 1; np_update_status(); return -1; }
    /* preview mode: refuse before touching any file handle, and say why in
     * the window status bar (visible, no silent no-op).  rc 保持 FS_ERR_RO，
     * 串口 NP:save rc=-6 是 T-32 探针的判据。 */
    if (ro_mode_active()) {
        ro_mode_block("保存文档 / save document");
        np_save_err = FS_ERR_RO;
        np_update_status();
        return FS_ERR_RO;
    }
    np_file = fs_open_file(np_path);
    if (!np_file) np_file = fs_create_file(np_path);
    if (!np_file) { np_save_err = 1; return -1; }
    for (int i = 0; i < np_len; i++) np_file->data[i] = np_buf[i];
    np_file->data[np_len] = 0;   /* 落盘视图同样补 NUL 兜底 */
    np_file->size = (uint16_t)np_len;
    int r = fs_save(np_file);
    if (r == 0) { np_dirty = 0; np_full = 0; np_save_err = 0; }
    else np_save_err = (r == FS_ERR_RO) ? FS_ERR_RO : 1;
    return r;
}

static int np_key(int code, void *ud) {
    (void)ud;
    if (!np_is_open()) return 0;
    gui_caret_poke();   /* 按键重置闪烁相位 */

    /* 关闭三态弹窗优先接管键盘：保存 / 不保存 / 取消。 */
    if (dlg_open) {
        if (code == KB_LEFT || code == KB_TAB) {
            dlg_sel = (dlg_sel + 2) % 3; dlg_mark_sel(); return 1;
        }
        if (code == KB_RIGHT) {
            dlg_sel = (dlg_sel + 1) % 3; dlg_mark_sel(); return 1;
        }
        if (code == 10) {   /* Enter：激活当前选中项 */
            if (dlg_sel == 0) dlg_do_save(0, 0, 0);
            else if (dlg_sel == 1) dlg_do_nosave(0, 0, 0);
            else dlg_do_cancel(0, 0, 0);
            return 1;
        }
        if (code == 27) { dlg_do_cancel(0, 0, 0); return 1; }   /* Esc = 取消 */
        return 1;   /* 弹窗打开期间禁止向编辑器喂字 */
    }

    if (code == 27) { np_request_close(); return 1; }      /* Esc 关闭（dirty 先弹窗） */
    if (code == 19) {                                        /* Ctrl+S 保存 */
        int rc = np_save();
        np_update_status();
        block *sb = btable_get(np_status_blk);
        if (sb) gui_mark_dirty(sb->id);
        ser_write("NP:save rc=");
        if (rc < 0) ser_putc('-');
        np_ser_dec(rc < 0 ? -rc : rc);
        ser_write(" dirty="); np_ser_dec(np_dirty);
        ser_write(" len="); np_ser_dec(np_len);
        ser_write("\n");
        return 1;
    }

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
int  gui_notepad_row(void)      { return np_row; }
int  gui_notepad_pos(void)      { return np_pos; }
int  gui_notepad_dirty(void)    { return np_dirty; }
int  gui_notepad_dialog_open(void) { return dlg_open; }
int  gui_notepad_full(void)     { return np_full; }
int       gui_notepad_len(void)    { return np_len; }
const char *gui_notepad_text(void) { return np_buf; }
const char *gui_notepad_path(void) { return np_path; }
block_id  gui_notepad_root(void)   { return np_root; }

/* 任务栏按钮聚焦：复用根块点击路径（raise + 切回记事本键盘钩子）。 */
void gui_notepad_focus(void) {
    if (np_is_open()) np_root_click(np_root, 0, 0);
}

/* 钩子函数句柄导出：gui_focus_set 按 kind 取回（04-C3.1）；不把钩子指针存进组件私有态。 */
int  (*gui_np_key_fn(void))(int code, void *ud)  { return np_key; }
int  (*gui_np_wheel_fn(void))(int dz, void *ud) { return np_wheel; }
