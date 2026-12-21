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
#include "kstring.h"
#include <stdint.h>

#define TBAR_DOT_SZ   16        /* 圆点块 16x16；corner=128 → paint 满圆哨兵（直径 = 块宽） */
#define TBAR_DOT_GAP  4         /* 圆点间隙：16 + 4 = 圆心间距 20 px */
#define TBAR_DOT_PAD  8         /* 最右圆右缘距「窗口右缘」目标（8..10 可接受） */
#define TBAR_DOT_MIN_H (TBAR_DOT_SZ + 4)   /* 标题条至少要 20 px（上下各 2 px 余量） */
/* v2.92 上游：经典方块窗控钮（16x16 灰底 3D 凸起 + 黑字形），间距 2。 */
#define TBAR_CLS_SZ    16
#define TBAR_CLS_GAP   2

/* 圆点配色由活动令牌 dot_close/dot_min/dot_full 给出（三主题同值），
 * 组件内不再保存 RGB 字面量。 */
#define DOT_KIND_CLOSE 0
#define DOT_KIND_MIN   1
#define DOT_KIND_FULL  2

static void tbar_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

/* T-2026-12-13-07 只读探针：登记 gui_tbar_dots 建出的 (bar, grp) 对，帧尾打印
 * 一次对齐/落点（值变化才打，避免刷屏）。只读，不参与布局与绘制。 */
#define TBAR_PROBE_MAX 8
static struct {
    block_id bar, grp;
    int32_t  last_x, last_align, last_w;
} s_tbar_probe[TBAR_PROBE_MAX];
static int s_tbar_probe_n;

static void tbar_probe_note(block_id bar, block_id grp) {
    int slot = -1;
    for (int i = 0; i < s_tbar_probe_n; i++)
        if (s_tbar_probe[i].bar == bar) { slot = i; break; }
    if (slot < 0 && s_tbar_probe_n < TBAR_PROBE_MAX) slot = s_tbar_probe_n++;
    if (slot < 0) return;
    s_tbar_probe[slot].bar = bar;
    s_tbar_probe[slot].grp = grp;
    s_tbar_probe[slot].last_x = -1;
    s_tbar_probe[slot].last_align = -1;
    s_tbar_probe[slot].last_w = -1;
}

void gui_tbar_probe_frame(void) {
    for (int i = 0; i < s_tbar_probe_n; i++) {
        block *b = btable_get(s_tbar_probe[i].bar);
        block *g = btable_get(s_tbar_probe[i].grp);
        if (!b || !g) continue;
        int32_t grp_x = g->x - b->x;
        /* 沿父链走到窗口根（parent 为 BLK_ROOT 的那一层，同 tbar_owner），
         * 算圆点组右缘到「窗口右缘」的像素间距（断言口径，目标
         * TBAR_DOT_PAD=8，容差 8..10）。只读，不回写几何。 */
        block *owner = b;
        while (owner->parent && owner->parent->kind != BLK_ROOT) owner = owner->parent;
        int32_t root_right = owner->x + owner->w;
        int32_t grp_right  = g->x + g->w;
        int32_t gap_r = root_right - grp_right;
        if (grp_x == s_tbar_probe[i].last_x &&
            (int32_t)b->align_main == s_tbar_probe[i].last_align &&
            b->w == s_tbar_probe[i].last_w) continue;
        s_tbar_probe[i].last_x = grp_x;
        s_tbar_probe[i].last_align = b->align_main;
        s_tbar_probe[i].last_w = b->w;
        ser_write("TBAR:align bar="); tbar_dec(b->id);
        ser_write(" align="); tbar_dec((uint32_t)b->align_main);
        ser_write(" grp_x="); tbar_dec((uint32_t)grp_x);
        ser_write(" grp_w="); tbar_dec((uint32_t)g->w);
        ser_write(" bar_w="); tbar_dec((uint32_t)b->w);
        ser_write(" pad_r="); tbar_dec((uint32_t)b->pad_r);
        ser_write(" gap_r="); tbar_dec((uint32_t)gap_r);
        ser_write("\n");
    }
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
    /* T-2026-12-06-17：窗根自己已 invisible，paint 直接跳过它；union 只覆盖同层
     * 兄弟，桌面底没人重画 → 像素留在屏幕上，现场就是"点了只掉焦点、窗口不收起"。
     * 根全树标脏，保证洞被补齐。 */
    gui_mark_dirty(gui_root_block()->id);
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

/* ---- v2.83 三色圆点（macOS 语汇） --------------------------------------
 * 圆是几何图元，不是字形：16x16 块内用「逐行跨度」画满圆（半径 8，
 * 直径 = 块宽 = 16）。不走 paint 的圆角档：paint 为了留住直边段（T-07 的
 * 2r < 短边 守卫）会把 16x16 + r8 降到 r7、画成圆角方块；这里按几何直接
 * 算跨度，paint.c 一行不改。
 * HC 主题下颜色不可作为唯一编码：改空心描边 + 形状承担语义
 * （圆 = 关闭 / 方 = 最小化 / 菱形 = 全屏还原）。 */

/* 2026-12-09 UI-G2：三色圆点改由活动令牌给出（取值与旧常量逐字节相同）。
 * 组件内不再保存 RGB 字面量；主题切换时圆点随令牌走。 */
static uint32_t tbar_dot_rgb(int kind) {
    const struct style *tok = gui_active_style();
    switch (kind) {
    case DOT_KIND_MIN:  return tok->dot_min;
    case DOT_KIND_FULL: return tok->dot_full;
    default:            return tok->dot_close;
    }
}

static int tbar_hc_lights(void) {
    return gui_active_token() == TOK_HIGH_CONTRAST;
}

/* 在块内按形状画满圆 / 空心环。坐标用 4 倍定点的像素中心，避免浮点。
 * shape: DOT_KIND_CLOSE=圆 / DOT_KIND_MIN=方 / DOT_KIND_FULL=菱形
 * rin = 0 表示实心；>0 时挖掉内芯成描边环。 */
static void tbar_dot_spans(block *b, uint32_t color, int rout, int rin, int shape) {
    int w = b->w, h = b->h;
    if (w <= 0 || h <= 0) return;
    const int r2o = 4 * rout * rout, r2i = 4 * rin * rin;
    for (int y = 0; y < h; y++) {
        int dy = 2 * y + 1 - h, run = -1;
        for (int x = 0; x <= w; x++) {
            int ink = 0;
            if (x < w) {
                int dx = 2 * x + 1 - w;
                int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
                int out, in = 0;
                if (shape == DOT_KIND_MIN)            /* 方：切比雪夫半径 */
                    out = (ax > ay ? ax : ay) <= 2 * rout;
                else if (shape == DOT_KIND_FULL)      /* 菱形：曼哈顿半径 */
                    out = (ax + ay) <= 2 * rout;
                else                                  /* 圆：欧氏半径 */
                    out = (dx * dx + dy * dy) <= r2o;
                if (out && rin > 0) {
                    if (shape == DOT_KIND_MIN)
                        in = (ax > ay ? ax : ay) <= 2 * rin;
                    else if (shape == DOT_KIND_FULL)
                        in = (ax + ay) <= 2 * rin;
                    else
                        in = (dx * dx + dy * dy) <= r2i;
                }
                ink = out && !in;
            }
            if (ink && run < 0) run = x;
            else if (!ink && run >= 0) {
                gui_fill_rect(b->x + run, b->y + y, x - run, 1, color);
                run = -1;
            }
        }
    }
}

/* 2026-12-10 修复「点关闭钮无效」：圆点块的 usr 曾被写成 kind，导致
 * filemgr/browser/term 的 on_close 取不到自己的实例指针（读到 0 → 判空
 * return）。现在 usr 归还调用方，种类改由三个独立 render 入口承载
 * （render 只能收 block_id，故每题一个函数，不再借 usr 传递）。 */
static void tbar_dot_render_kind(block_id id, int kind) {
    block *b = btable_get(id);
    if (!b || b->w <= 0 || b->h <= 0) return;
    if (kind < 0 || kind > 2) kind = DOT_KIND_CLOSE;
    int rout = (b->w < b->h ? b->w : b->h) / 2;
    if (rout < 3) rout = 3;
    if (tbar_hc_lights()) {
        const struct style *tok = gui_active_style();
        uint32_t fg = tok->fg ? tok->fg : tok->border;
        int rin = rout - 2;
        tbar_dot_spans(b, fg, rout, rin > 0 ? rin : 0, kind);
    } else {
        tbar_dot_spans(b, tbar_dot_rgb(kind), rout, 0, DOT_KIND_CLOSE);
    }
}

static void tbar_dot_render_close(block_id id) { tbar_dot_render_kind(id, DOT_KIND_CLOSE); }
static void tbar_dot_render_min(block_id id)   { tbar_dot_render_kind(id, DOT_KIND_MIN); }
static void tbar_dot_render_full(block_id id)  { tbar_dot_render_kind(id, DOT_KIND_FULL); }

/* v2.92 上游主题：经典方块窗控钮（[–][□][×]），灰面 3D 凸起 + 黑色字形。 */
static void tbar_cls_render_kind(block_id id, int kind) {
    block *b = btable_get(id);
    if (!b || b->w < 8 || b->h < 8) return;
    const struct style *tok = gui_active_style();
    uint32_t face = tok->bar;
    int x = b->x, y = b->y, w = b->w, h = b->h;
    gui_fill_rect(x, y, w, h, 0x000000u);
    gui_fill_rect(x + 1, y + 1, w - 2, h - 2, face);
    gui_fill_rect(x + 1, y + 1, w - 2, 1, tok->bevel_hi);
    gui_fill_rect(x + 1, y + 1, 1, h - 2, tok->bevel_hi);
    gui_fill_rect(x + 1, y + h - 2, w - 2, 1, tok->bevel_lo);
    gui_fill_rect(x + w - 2, y + 1, 1, h - 2, tok->bevel_lo);
    uint32_t ink = 0x000000u;
    if (kind == DOT_KIND_MIN) {
        gui_fill_rect(x + w / 2 - 4, y + h - 6, 8, 2, ink);
    } else if (kind == DOT_KIND_FULL) {
        gui_draw_border(x + w / 2 - 5, y + h / 2 - 5, 10, 9, ink, 2);
    } else {
        for (int i = 0; i < 8; i++) {
            int cx = x + w / 2 - 4 + i;
            gui_fill_rect(cx, y + h / 2 - 4 + i, 2, 1, ink);
            gui_fill_rect(cx, y + h / 2 - 3 + i, 1, 1, ink);
            gui_fill_rect(cx, y + h / 2 + 3 - i, 2, 1, ink);
            gui_fill_rect(cx, y + h / 2 + 2 - i, 1, 1, ink);
        }
    }
}
static void tbar_cls_render_close(block_id id) { tbar_cls_render_kind(id, DOT_KIND_CLOSE); }
static void tbar_cls_render_min(block_id id)   { tbar_cls_render_kind(id, DOT_KIND_MIN); }
static void tbar_cls_render_full(block_id id)  { tbar_cls_render_kind(id, DOT_KIND_FULL); }

static int tbar_upstream(void) { return gui_active_style()->flavor == FLAVOR_UPSTREAM; }

static block_id tbar_dot(block_id bar, const blk_spec *proto, int32_t h,
                         int kind,
                         void (*cb)(block_id, int32_t, int32_t), void *usr) {
    blk_spec s = *proto;
    if (tbar_upstream()) {
        /* v2.92 上游：方块窗控钮 */
        s.req_w = TBAR_CLS_SZ;
        s.req_h = (h > 0 && h < TBAR_CLS_SZ) ? h : TBAR_CLS_SZ;
        s.layer = proto->layer;
        s.bg = NO_FILL_COLOR;
        s.role_bg = ROLE_NONE;
        s.border_w = 0;
        s.text = 0; s.icon = 0;
        s.pad_l = s.pad_r = s.pad_t = s.pad_b = 0;
        s.align_cross = XALN_CENTER;
        s.on_click = cb;
        s.usr = usr;
        s.render = (kind == DOT_KIND_MIN)  ? tbar_cls_render_min
                 : (kind == DOT_KIND_FULL) ? tbar_cls_render_full
                 :                           tbar_cls_render_close;
        return b_button(bar, &s, 0);
    }
    s.req_w = TBAR_DOT_SZ;
    s.req_h = (h > 0 && h < TBAR_DOT_SZ) ? h : TBAR_DOT_SZ;
    s.layer = proto->layer;
    s.bg = NO_FILL_COLOR;        /* 本体一律自绘，不让 paint 铺方底 */
    s.role_bg = ROLE_NONE;
    s.border_w = 0;
    s.text = 0;
    s.icon = 0;
    s.pad_l = s.pad_r = s.pad_t = s.pad_b = 0;
    s.align_cross = XALN_CENTER;
    s.on_click = cb;
    s.usr = usr;                             /* 归还调用方：on_close 靠它取实例 */
    s.render = (kind == DOT_KIND_MIN)  ? tbar_dot_render_min
             : (kind == DOT_KIND_FULL) ? tbar_dot_render_full
             :                           tbar_dot_render_close;
    return b_button(bar, &s, 0);
}

/* v2.92：给自建标题条（设置窗）用——建一个经典方块窗控钮（调用方需已确认上游风味）。 */
block_id gui_tbar_classic_button(block_id bar, uint16_t layer, int kind,
                                 void (*cb)(block_id, int32_t, int32_t)) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = TBAR_CLS_SZ; s.req_h = TBAR_CLS_SZ;
    s.layer = layer;
    s.visible = 1; s.scale = 1;
    s.bg = NO_FILL_COLOR; s.role_bg = ROLE_NONE;
    s.fg = INHERIT_COLOR; s.role_fg = ROLE_FG;
    s.accent = INHERIT_COLOR; s.role_accent = ROLE_ACCENT;
    s.border_w = 0;
    s.align_cross = XALN_CENTER;
    s.on_click = cb;
    s.render = (kind == DOT_KIND_MIN)  ? tbar_cls_render_min
             : (kind == DOT_KIND_FULL) ? tbar_cls_render_full
             :                           tbar_cls_render_close;
    return b_button(bar, &s, 0);
}

/* 右侧三色圆点组：唯一几何/配色/命中入口。gui_tbar_build 与自绘标题条
 * 的组件（终端 / 图片查看器）共用，避免各自手搓 16x16 方块钮导致尺寸、
 * 间距、右缘留白再次跑偏（这正是本轮 1/2/4 统一要治的病）。
 * bar_h = 标题条实测高度；proto = 标题条原型（取 layer 等声明）。
 * 返回组块 id；out 可为 0。关闭钮必须给（窗口不能没有关闭路径）。 */
block_id gui_tbar_dots(block_id bar, const blk_spec *bar_proto, int32_t bar_h,
                       void (*on_close)(block_id, int32_t, int32_t), void *usr,
                       int with_min, gui_tbar_t *out) {
    if (!bar || !bar_proto || !on_close) return 0;
    /* 关必给；最小化/Option 由调用方声明（设置面板不挂任务栏，故不给最小化）。 */
    int nbtn = 1 + (with_min ? 1 : 0) + 1;
    int bsz = tbar_upstream() ? TBAR_CLS_SZ : TBAR_DOT_SZ;
    int bgap = tbar_upstream() ? TBAR_CLS_GAP : TBAR_DOT_GAP;
    blk_spec grp = *bar_proto;
    grp.req_w = nbtn * bsz + (nbtn - 1) * bgap;
    grp.req_h = bar_h > 0 ? bar_h : TBAR_DOT_MIN_H;
    grp.gap = bgap;
    grp.pad_l = grp.pad_r = grp.pad_t = grp.pad_b = 0;
    grp.bg = NO_FILL_COLOR;
    grp.role_bg = ROLE_NONE;
    grp.border_w = 0;
    grp.align_cross = XALN_CENTER;
    grp.align_main = ALN_END;
    block_id grp_id = b_row(bar, &grp);
    if (!grp_id) return 0;
    /* T-2026-12-13-07：组内 ALN_END 只让三圆在组内右对齐，整组仍按父 bar 的
     * align_main 落位；任务管理器 / 安装向导的标题条 spec 缺 align_main（默认
     * ALN_START），圆点组就贴到标题文字左侧。单点收口：建组后若父 bar 已有
     * 其它子块（标题文字等），把父 bar 改 SPACE_BETWEEN，由布局把剩余空间
     * 全部让给「文字 ↔ 圆点组」之间；只有圆点组自己的 bar 保持原语义不动。 */
    block *pb = btable_get(bar);
    if (pb) {
        int others = 0;
        for (block *c = pb->first_child; c; c = c->next_sibling)
            if (c->id != grp_id) others++;
        if (others > 0) {
            pb->align_main = ALN_SPACE_BETWEEN;
            pb->dirty_layout = 1;
        }
    }
    /* v2.83 T-2026-12-06-09：用户口径左起 黄(最小化) / 绿(全屏) / 红(关闭)。
     * b_row 按建块先后排列，所以必须按显示顺序建：先 min、再 full、最后 close。 */
    block_id bmin = with_min
        ? tbar_dot(grp_id, bar_proto, bar_h,
                   DOT_KIND_MIN, tbar_min_click, usr)
        : 0;
    block_id bfull = tbar_dot(grp_id, bar_proto, bar_h,
                              DOT_KIND_FULL, tbar_full_click, usr);
    block_id bclose = tbar_dot(grp_id, bar_proto, bar_h,
                               DOT_KIND_CLOSE, on_close, usr);
    if (out) {
        out->bar = bar; out->text = 0;
        out->bmin = bmin; out->bfull = bfull; out->bclose = bclose;
    }
    ser_write("TBAR:dots bar="); tbar_dec(bar);
    ser_write(" close="); tbar_dec(bclose);
    ser_write(" min="); tbar_dec(bmin);
    ser_write(" full="); tbar_dec(bfull);
    ser_write(" bar_h="); tbar_dec((uint32_t)bar_h);
    ser_write("\n");
    tbar_probe_note(bar, grp_id);
    return grp_id;
}

void gui_tbar_build(block_id root, const blk_spec *bar_proto, const char *text,
                    void (*on_close)(block_id, int32_t, int32_t), void *usr,
                    int with_min, gui_tbar_t *out) {
    if (!root || !bar_proto) return;
    blk_spec bar = *bar_proto;
    bar.req_w = 0;                    /* 需求 2：跟窗口内容宽度走 */
    bar.align_cross = XALN_STRETCH;
    bar.align_main = ALN_SPACE_BETWEEN;
    /* 最右圆右缘到「窗口右缘」固定 TBAR_DOT_PAD：bar 右边缘已内缩了窗口根
     * 的 pad_r，这里把差额补回来，不硬编码 8。必须在建 bar 之前算。 */
    block *wroot0 = btable_get(root);
    int root_pad_r = wroot0 ? wroot0->pad_r : 0;
    int pad_r = TBAR_DOT_PAD - root_pad_r;
    if (pad_r < 0) pad_r = 0;
    bar.pad_l = 4; bar.pad_r = pad_r;
    bar.role_bg = ROLE_TITLE;              /* v2.92：标题条角色（随主题渐变/配色） */
    bar.bg = INHERIT_COLOR;
    bar.role_fg = ROLE_TITLE_FG;
    block_id bid = b_row(root, &bar);
    if (!bid) return;
    block *tb = btable_get(bid);
    int32_t bh = tb ? tb->h : 0;
    if (bh <= 0) bh = TBAR_DOT_MIN_H;
    if (bh < TBAR_DOT_MIN_H) {
        ser_write("TBAR:warn dots_need_h=");
        tbar_dec((uint32_t)TBAR_DOT_MIN_H);
        ser_write(" bar_h="); tbar_dec((uint32_t)bh);
        ser_write(" (不缩圆点，允许少量越界并如实上报)\n");
    }
    block_id txt = b_text(bid, 0, text);
    if (txt && gui_active_style()->bold_title) {
        block *tb0 = btable_get(txt);
        if (tb0) tb0->font_bold = 1;       /* 上游：标题白粗字 */
    }

    /* 右侧按钮组独立成行：bar 是 [标签][钮组] 两段，钮组内部紧凑排列，
     * SPACE_BETWEEN 只把钮组推到右边（否则所有块等分会把钮摊到中间）。 */
    int nbtn = 1 + (with_min ? 1 : 0) + (on_close ? 1 : 0);
    int bsz = tbar_upstream() ? TBAR_CLS_SZ : TBAR_DOT_SZ;
    int bgap = tbar_upstream() ? TBAR_CLS_GAP : TBAR_DOT_GAP;
    blk_spec grp = *bar_proto;
    grp.req_w = nbtn * bsz + (nbtn - 1) * bgap;
    grp.req_h = bh;
    grp.gap = bgap;
    grp.pad_l = grp.pad_r = 0;
    grp.bg = NO_FILL_COLOR;
    grp.role_bg = ROLE_NONE;
    grp.border_w = 0;
    grp.align_cross = XALN_CENTER;
    grp.align_main = ALN_END;
    block_id grp_id = b_row(bid, &grp);
    if (!grp_id) return;

    /* v2.83 T-2026-12-06-09：左起 黄(最小化) / 绿(全屏) / 红(关闭)。 */
    block_id bclose = 0, bmin = 0, bfull = 0;
    if (with_min)
        bmin = tbar_dot(grp_id, bar_proto, bh, DOT_KIND_MIN,
                        tbar_min_click, usr);
    bfull = tbar_dot(grp_id, bar_proto, bh, DOT_KIND_FULL,
                     tbar_full_click, usr);
    if (on_close)
        bclose = tbar_dot(grp_id, bar_proto, bh, DOT_KIND_CLOSE,
                          on_close, usr);

    if (out) {
        out->bar = bid; out->text = txt;
        out->bmin = bmin; out->bfull = bfull; out->bclose = bclose;
    }
    ser_write("TBAR:dots root="); tbar_dec(root);
    ser_write(" bar="); tbar_dec(bid);
    ser_write(" close="); tbar_dec(bclose);
    ser_write(" min="); tbar_dec(bmin);
    ser_write(" full="); tbar_dec(bfull);
    ser_write(" bar_h="); tbar_dec((uint32_t)bh);
    ser_write(" pad_r="); tbar_dec((uint32_t)(pad_r > 0 ? pad_r : 0));
    ser_write("\n");
}
