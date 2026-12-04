/*
 * titlebar.c -- v2.83 统一窗口标题栏（需求 1/2/4）。
 *
 * 四个窗口（记事本 / 浏览器 / 文件管理 / 设置）此前各自手写标题条与关闭钮，
 * 底色、边框、尺寸互不一致：关闭钮在蓝底标题条上铺了一块 accent 色方块。
 * 本文件是唯一构建入口：
 *   - 标题条宽度跟随窗口（req_w=0 + XALN_STRETCH），缩放后与窗口等宽；
 *   - 按钮不声明底色（NO_FILL_COLOR）→ 只画字形，底由标题条透出；
 *   - 右侧按钮序 [-][□][x]：最小化 / 全屏 / 关闭；
 *   - 最小化保留实例与几何，只隐藏块并让出焦点；任务栏按钮/键盘 F10 还原；
 *   - 全屏铺满工作区并记住还原几何，F11 / 再次点击还原。
 *
 * 几何一律走 gui_set_pos / gui_set_geom，像素只经画布通道。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "gfx24.h"
#include "keyboard.h"
#include "serial_log.h"
#include <stdint.h>

#define TBAR_BTN_W 18
#define TBAR_BTN_H 16

static void tbar_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

/* 按钮 → 所属窗口根（root 的直接子块）。 */
static block *tbar_owner(block_id btn) {
    block *b = btable_get(btn);
    while (b && b->parent && b->parent->kind != BLK_ROOT) b = b->parent;
    return (b && b->parent) ? b : 0;
}

static void tbar_restore(block *w) {
    if (!w) return;
    w->mined = 0;
    w->visible = 1;
    w->dirty_layout = 1;
    w->dirty_paint = 1;
    gui_mark_dirty(w->id);
}

static void tbar_minimize(block *w, const char *why) {
    if (!w) return;
    w->mined = 1;
    w->visible = 0;
    gui_focus_set(0);                       /* 让出实例焦点与键盘钩子 */
    gui_mark_dirty_union(0, w->x, w->y, w->w, w->h);   /* 旧框由桌面重合成补齐 */
    gui_force_next_frame();
    ser_write("TBAR:min "); ser_write(why);
    ser_write(" id="); tbar_dec(w->id); ser_write("\n");
}

static void tbar_unminimize_note(block *w) {
    if (!w || !w->mined) return;
    tbar_restore(w);
    gui_force_next_frame();
    ser_write("TBAR:min off id="); tbar_dec(w->id); ser_write("\n");
}

static void tbar_full_toggle(block *w) {
    if (!w) return;
    w->old_x = w->x; w->old_y = w->y;
    w->old_w = w->w; w->old_h = w->h; w->has_old = 1;
    if (w->maxed) {
        gui_set_geom(w, w->rg_w, w->rg_h);
        gui_set_pos(w, w->rg_x, w->rg_y);
        w->maxed = 0;
        ser_write("TBAR:full off id="); tbar_dec(w->id); ser_write("\n");
    } else {
        w->rg_x = w->x; w->rg_y = w->y; w->rg_w = w->w; w->rg_h = w->h;
        int aw = disp_w(), ah = disp_h();
        gui_work_area(&aw, &ah);
        gui_set_geom(w, aw, ah);
        gui_set_pos(w, 0, 0);
        w->maxed = 1;
        ser_write("TBAR:full on id="); tbar_dec(w->id);
        ser_write(" w="); tbar_dec((uint32_t)aw);
        ser_write(" h="); tbar_dec((uint32_t)ah); ser_write("\n");
    }
    gui_mark_dirty(w->id);
    gui_force_next_frame();
}

static void tbar_min_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *w = tbar_owner(id);
    if (!w) return;
    if (w->mined) tbar_unminimize_note(w);
    else          tbar_minimize(w, "click");
}

static void tbar_full_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    tbar_full_toggle(tbar_owner(id));
}

/* 键盘：F10 最小化 / F11 全屏，作用于当前聚焦实例（无实例时忽略）。 */
int gui_tbar_key(int code) {
    const inst_rec_t *a = inst_active();
    if (!a || !a->root) return 0;
    block *w = btable_get(a->root);
    if (!w || w->parent == 0 || w->parent->kind != BLK_ROOT) return 0;
    if (code == KB_F10) { tbar_minimize(w, "key"); return 1; }
    if (code == KB_F11) { tbar_full_toggle(w); return 1; }
    return 0;
}

static block_id tbar_btn(block_id bar, const blk_spec *proto, int32_t h,
                         const char *glyph, uint8_t icon,
                         void (*cb)(block_id, int32_t, int32_t), void *usr) {
    blk_spec s = *proto;
    s.req_w = TBAR_BTN_W;
    s.req_h = h > 0 ? h : TBAR_BTN_H;
    s.layer = proto->layer;
    s.bg = NO_FILL_COLOR;        /* 不铺底：标题条颜色透出，只留字形 */
    s.role_bg = ROLE_NONE;
    s.border_w = 0;
    s.icon = icon;
    s.align_cross = XALN_CENTER;
    s.on_click = cb;
    s.usr = usr;
    return b_button(bar, &s, glyph);
}

void gui_tbar_build(block_id root, const blk_spec *bar_proto, const char *text,
                    void (*on_close)(block_id, int32_t, int32_t), void *usr,
                    int with_min, gui_tbar_t *out) {
    if (!root || !bar_proto) return;
    blk_spec bar = *bar_proto;
    bar.req_w = 0;                    /* 需求 2：跟窗口内容宽度走 */
    bar.align_cross = XALN_STRETCH;
    bar.align_main = ALN_SPACE_BETWEEN;
    bar.pad_l = 4; bar.pad_r = 4;
    bar.role_bg = ROLE_BAR;
    bar.bg = INHERIT_COLOR;
    bar.role_fg = ROLE_FG;
    block_id bid = b_row(root, &bar);
    if (!bid) return;
    block *tb = btable_get(bid);
    int32_t bh = tb ? tb->h : 0;
    if (bh <= 0) bh = TBAR_BTN_H;

    block_id txt = b_text(bid, 0, text);

    /* 右侧按钮组独立成行：bar 是 [标签][钮组] 两段，钮组内部紧凑排列，
     * SPACE_BETWEEN 只把钮组推到右边（否则四个块等分会把钮摊到中间）。 */
    int nbtn = 1 + (with_min ? 1 : 0) + (on_close ? 1 : 0);
    blk_spec grp = *bar_proto;
    grp.req_w = nbtn * TBAR_BTN_W + (nbtn - 1) * 2;
    grp.req_h = bh;
    grp.gap = 2;
    grp.pad_l = grp.pad_r = 0;
    grp.bg = NO_FILL_COLOR;
    grp.role_bg = ROLE_NONE;
    grp.border_w = 0;
    grp.align_cross = XALN_CENTER;
    grp.align_main = ALN_END;
    block_id grp_id = b_row(bid, &grp);
    if (!grp_id) return;

    block_id bmin = 0;
    if (with_min)
        bmin = tbar_btn(grp_id, bar_proto, bh, "-", 0, tbar_min_click, usr);
    block_id bfull = tbar_btn(grp_id, bar_proto, bh, "[]", 0, tbar_full_click, usr);
    block_id bclose = 0;
    if (on_close)
        bclose = tbar_btn(grp_id, bar_proto, bh, "", 7, on_close, usr);

    if (out) {
        out->bar = bid; out->text = txt;
        out->bmin = bmin; out->bfull = bfull; out->bclose = bclose;
    }
    ser_write("TBAR:build root="); tbar_dec(root);
    ser_write(" bar="); tbar_dec(bid);
    ser_write(" min="); tbar_dec(bmin);
    ser_write(" full="); tbar_dec(bfull);
    ser_write(" close="); tbar_dec(bclose); ser_write("\n");
}
