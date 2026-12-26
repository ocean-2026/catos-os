/*
 * input.c -- 命中、焦点、拖拽 / resize（规格 §8）。
 *
 * 命中顺序：layer 降序 → z 降序 → 最深层；inert 跳过。
 * 拖拽期间被捕获子树的内容块不参与命中，其他子树不重排。
 * 焦点：focused_block 单槽 + focus_stack[4]。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/decl.h"
#include "mouse.h"
#include "keyboard.h"
#include "gfx24.h"
#include "intr.h"
#include "render_be.h"
#include "render.h"

extern void ser_write(const char *s);
extern void ser_putc(char c);
extern void ser_putc(char c);

static void ser_dec_u(uint32_t v) {
    char buf[12]; int n = 0;
    if (v == 0) { ser_write("0"); return; }
    while (v) { buf[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(buf[--n]);
}

#define DRAG_NONE   0
#define DRAG_MOVE   1
#define DRAG_RESIZE 2
#define TITLE_H     24
#define HANDLE      12

static int       exit_requested;
/* 2026-12-09 UI-G2：最近一次鼠标坐标（只读导出给自绘组件做 hover）。 */
static int       last_mx, last_my;
static block    *focused;
static block    *focus_stack[4];
static int       focus_n;
static block    *drag_block;
static int       drag_mode;
static uint8_t   drag_resize_dir;
static int       drag_off_x, drag_off_y;
static block    *hover_block;
static block    *pressed_block;     /* E 轮新增：左键按住期间命中的按钮（三态按下反馈） */

/* v2.83 A7.2 松开命中触发：按下只记账，松开时重算命中同块才回调。仅
 * click_on_up=1 的按钮/菜单行/开始菜单行进入此态；进 drag（位移超阈值或块
 * 进 DRAG_*）立即清 armed。 */
static block    *armed_block;
static int       armed_x0, armed_y0;

/* R5 双击判定：同一块在 DBLCLICK_MS 窗口内二次按下算双击；本次手势发生过
 * 超阈值拖拽则不参与配对。时间源 uptime_ms()（不走 rtc）。 */
#define DBLCLICK_MS       450
#define DBL_DRAG_THRESH   4
static block    *last_press_block;
static uint32_t  last_press_ms;
static int       last_press_was_drag;
static block    *cur_press_block;
static int       press_x0, press_y0;
static int       press_dragged;

/* 运行时调试开关（默认关，release 惰性）：故障注入时对硬禁拖块临时放行，
 * 仅用于核验“被拖块出现在本不该出现的位置时，兜底重合成仍不烙残影”。
 * 唯一绕过点：drag_denied / drag_band_hit；不写任何像素。 */
int g_dbg_dragfull = 0;

void gui_dbg_set_dragfull(int on) {
    g_dbg_dragfull = on ? 1 : 0;
    ser_write("GUI:warn fault=dragfull ");
    ser_write(g_dbg_dragfull ? "on\n" : "off\n");
}

block *gui_hover_target(void) { return hover_block; }
block *gui_press_target(void) { return pressed_block; }

/* 组件键盘钩子：返回 1 表示消费该键，默认 Esc 退出路径不再触发。 */
static int       (*key_hook)(int code, void *ud);
static void     *key_ud;

/* 组件滚轮钩子：自绘组件（终端 / 记事本）在没有 OVF_SCROLL 滚动条时接管
 * notch；返回 1 表示消费，不再走 owner 兜底回投。 */
static int       (*wheel_hook)(int dz, void *ud);
static void     *wheel_ud;

/* popover.c 内部入口（gui_int.h 冻结清单之外）。 */
extern void pop_bridge_note(int x, int y);

/* sb.c 拖动态访问器（gui_int.h 冻结清单之外的本地接线）。 */
extern block *sb_drag_target(void);
extern void   sb_state_reset(void);

void gui_set_key_hook(int (*fn)(int code, void *ud), void *ud) {
    key_hook = fn;
    key_ud = ud;
}

/* 当前键盘钩子的归属实例指针（只读）：任务栏单活动项高亮以此为唯一口径。 */
void *gui_key_hook_owner(void) { return key_ud; }

void gui_set_wheel_hook(int (*fn)(int dz, void *ud), void *ud) {
    wheel_hook = fn;
    wheel_ud = ud;
}

static int inside(block *b, int x, int y) {
    return x >= b->x && x < b->x + b->w &&
           y >= b->y && y < b->y + b->h;
}

/* 命中与视觉同真：祖先为 CLIP/SCROLL 且本块层不高于祖先时，点必须落在
 * 祖先生效区内；OVF_VISIBLE 放开；层高于父级的浮层逃逸父框。
 * 生效区只读 gui_eff_clip（R2 唯一出处），input 不再重算父框 / pad。 */
static int hit_allowed(block *b, int x, int y) {
    for (block *p = b->parent; p; p = p->parent) {
        if (p->kind == BLK_ROOT) {
            /* 根 = 屏幕天花板：不论层高低，屏外点一律不可命中（R2 / R5.2）。 */
            if (x < 0 || x >= disp_w() || y < 0 || y >= disp_h()) return 0;
            continue;
        }
        if (b->layer > p->layer) continue;
        if (b->overflow == OVF_VISIBLE || p->overflow == OVF_VISIBLE) continue;
        int ex, ey, ew, eh;
        gui_eff_clip(p, &ex, &ey, &ew, &eh);
        if (x < ex || x >= ex + ew || y < ey || y >= ey + eh) return 0;
    }
    return 1;
}

#define HIT_MAX 256
static block *hit_list[HIT_MAX];
static block *hit_win[HIT_MAX];    /* 命中块所属窗口（root 的直接子块） */
static int    hit_depth[HIT_MAX];
static int    hit_n;

/* 命中块所属窗口：沿父链上溯到 root 的直接子块。跨窗口比较必须先比窗口层序，
 * 否则"打开更早的窗口"会靠更深的叶子块截住上层窗口的点击（2026-12-10 穿透）。 */
static block *hit_window_of(block *b) {
    block *w = b;
    while (w && w->parent && w->parent->kind != BLK_ROOT) w = w->parent;
    return (w && w->parent) ? w : 0;
}

/* 命中优先级：叶子 layer → 所属窗口 layer → 所属窗口 z（叠放次序）→ 树深
 * （窗内更内层优先）→ 叶子 z → id（后建者在上）。 */
static int hit_prior(int i, int j) {
    block *a = hit_list[i], *b = hit_list[j];
    if (a->layer != b->layer) return a->layer > b->layer;
    block *wa = hit_win[i], *wb = hit_win[j];
    int la = wa ? wa->layer : -1, lb = wb ? wb->layer : -1;
    if (la != lb) return la > lb;
    int za = wa ? wa->z : 0, zb = wb ? wb->z : 0;
    if (za != zb) return za > zb;
    if (hit_depth[i] != hit_depth[j]) return hit_depth[i] > hit_depth[j];
    if (a->z != b->z) return a->z > b->z;
    return a->id > b->id;
}

static void hit_collect(block *b, int depth) {
    if (!b) return;
    if (b->visible && !b->inert && hit_n < HIT_MAX) {
        hit_list[hit_n] = b;
        hit_win[hit_n] = hit_window_of(b);
        hit_depth[hit_n] = depth;
        hit_n++;
    }
    for (block *c = b->first_child; c; c = c->next_sibling)
        hit_collect(c, depth + 1);
}

/* 命中顺序：叶子 layer 降 → 所属窗口 layer 降 → 所属窗口 z 降 → 深度降 → 叶子 z 降；
 * 选择排序，首个命中即返回。 */
static block *hit_test(int x, int y) {
    hit_n = 0;
    hit_collect(gui_root_block(), 0);
    for (int i = 0; i < hit_n; i++) {
        int best = i;
        for (int j = i + 1; j < hit_n; j++)
            if (hit_prior(j, best)) best = j;
        if (best != i) {
            block *tb = hit_list[i]; hit_list[i] = hit_list[best];
            hit_list[best] = tb;
            block *tw = hit_win[i]; hit_win[i] = hit_win[best];
            hit_win[best] = tw;
            int td = hit_depth[i]; hit_depth[i] = hit_depth[best];
            hit_depth[best] = td;
        }
        if (inside(hit_list[i], x, y) && hit_allowed(hit_list[i], x, y))
            return hit_list[i];
    }
    return 0;
}

/* ---- v2 声明式手势：resize 边缘带 > 拖拽带 > 子块命中 ------------- */

static uint8_t resize_dir_at(block *b, int x, int y) {
    uint8_t dir = b->resize_dir ? b->resize_dir : (RESIZE_R | RESIZE_B);
    int edge = b->resize_edge ? b->resize_edge : 6;
    uint8_t d = 0;
    if ((dir & RESIZE_L) && x < b->x + edge)            d |= RESIZE_L;
    if ((dir & RESIZE_R) && x >= b->x + b->w - edge)    d |= RESIZE_R;
    if ((dir & RESIZE_T) && y < b->y + edge)            d |= RESIZE_T;
    if ((dir & RESIZE_B) && y >= b->y + b->h - edge)    d |= RESIZE_B;
    return d;
}

static int in_resize_band(block *b, int x, int y) {
    return resize_dir_at(b, x, y) != 0;
}

static int drag_band_hit(block *cur, int y) {
    /* 故障注入开关：临时把禁拖块视为整块可拖（仅此一处）。 */
    if (g_dbg_dragfull) return 1;
    /* 默认 DRAG_NONE 不可拖；仅显式声明 TITLE/FULL 的块参与拖拽带判定，
     * 不再把 0 回落成标题带可拖。 */
    if (cur->drag_mode == DRAG_FULL) return 1;
    if (cur->drag_mode == DRAG_TITLE && y < cur->y + TITLE_H) return 1;
    return 0;
}

/* 硬禁拖：背景层 / 内容层 / 根块 / 全出血块一律不可拖，即使显式声明
 * DRAG_FULL 也忽略。这类块是桌面底、容器或任务栏，拖拽只会误移动底色。 */
static int drag_denied(block *b) {
    if (!b) return 1;
    /* 故障注入开关：临时放行硬禁拖块（仅此一处绕过，默认关）。 */
    if (g_dbg_dragfull) return 0;
    if (b->layer == LAYER_BG || b->layer == LAYER_CONTENT) return 1;
    if (b->kind == BLK_ROOT) return 1;
    if (b->bleed) return 1;
    return 0;
}

/* 命中优先级：先上溯到最近的可聚焦面板（叶子文本/行不单独拖），
 * 再判 resize 边缘带 > 标题/整块拖拽带。返回作用块；*mode 为
 * DRAG_NONE/MOVE/RESIZE，*rdir 填缩放方向位。 */
static block *resolve_interaction(block *b, int x, int y,
                                  int *mode, uint8_t *rdir) {
    *mode = DRAG_NONE; *rdir = 0;

    /* 交互目标：沿父链上溯到最近的可聚焦面板；点标题文字时拖的是面板本体，
     * 而不是那个字块。根的直接子块即停（根不可拖）。自身声明了缩放方向或
     * 显式拖拽模式的块本身就是交互目标，不继续上溯。 */
    block *target = b;
    while (target->parent && target->parent->kind != BLK_ROOT &&
           !target->focusable && !target->resize_dir &&
           target->drag_mode == DRAG_NONE)
        target = target->parent;

    /* 硬禁拖：背景层 / 内容层 / 根块 / 全出血块一律不可拖，即使声明
     * DRAG_FULL 也忽略；记串口告警供探针核验。 */
    if (drag_denied(target)) {
        ser_write("GUI:warn dragdeny id="); ser_dec_u(target->id);
        ser_write(" layer="); ser_dec_u(target->layer); ser_write("\n");
        *mode = DRAG_NONE;
        return target;
    }

    /* 0) 可点击控件优先：标题带里的 [-][□][x] 等声明了 on_click 的子块不得被
     * 窗口拖动吞掉（v2.83 需求 4：标题栏按钮必须可点）。命中链上 target 之前
     * 若已有可点击块，本次手势按点击处理，不进拖拽/缩放。 */
    for (block *cb = b; cb && cb != target; cb = cb->parent) {
        if (cb->on_click || cb->on_dblclick) { *mode = DRAG_NONE; return target; }
    }

    /* 1) resize 边缘带（优先于拖拽带）。 */
    if (in_resize_band(target, x, y)) {
        *mode = DRAG_RESIZE;
        *rdir = resize_dir_at(target, x, y);
        return target;
    }
    /* 2) 拖拽带：整块 DRAG_FULL，或标题带 TITLE_H。 */
    if (drag_band_hit(target, y)) {
        *mode = DRAG_MOVE;
        return target;
    }
    return target;
}

/* v2.95: pointer shape for the block under (x,y).  0 arrow, 1 move,
 * 2 h-resize, 3 v-resize, 4 diagonal resize.  Mirrors the drag/resize
 * resolution above so hover feedback matches the gesture that will start. */
#define CURSOR_ARROW 0
#define CURSOR_MOVE  1
#define CURSOR_HRES  2
#define CURSOR_VRES  3
#define CURSOR_DRES  4

static int cursor_shape_at(block *b, int x, int y) {
    if (!b) return CURSOR_ARROW;
    int mode; uint8_t rdir;
    resolve_interaction(b, x, y, &mode, &rdir);
    if (mode == DRAG_RESIZE) {
        int h = (rdir & (RESIZE_L | RESIZE_R)) != 0;
        int v = (rdir & (RESIZE_T | RESIZE_B)) != 0;
        if (h && v) return CURSOR_DRES;
        if (v)      return CURSOR_VRES;
        return CURSOR_HRES;
    }
    if (mode == DRAG_MOVE) return CURSOR_MOVE;
    return CURSOR_ARROW;
}

static int last_cursor_shape = -1;
static void cursor_shape_sync(block *b, int x, int y) {
    int shape = cursor_shape_at(b, x, y);
    struct render_be *be = con_backend();
    if (be && be->mouse_cursor_shape) be->mouse_cursor_shape(shape);
    if (shape != last_cursor_shape) {
        last_cursor_shape = shape;
        ser_write("CURSOR:shape="); ser_dec_u((uint32_t)shape); ser_write("\n");
    }
}

static int clamp_step(int v, int step) {
    if (step <= 0) return v;
    int r = v % step;
    return r >= step / 2 ? v - r + step : v - r;
}

static void focus_set(block *b) {
    if (focused) focused->focused = 0;
    focused = b;
    if (b) {
        b->focused = 1;
        if (focus_n < 4) focus_stack[focus_n++] = b;
        else {
            for (int i = 1; i < 4; i++) focus_stack[i - 1] = focus_stack[i];
            focus_stack[3] = b;
        }
    }
}

/* ---- v2.93 Tab 焦点链：在当前活动窗口内按树序循环可交互控件 ----
 * 候选取「叶子型」交互块：按钮 / 输入框 / 无可交互后代的 on_click 控件，
 * 跳过不可见、inert、零尺寸与纯容器；容器带 on_click 但内部有按钮时只走
 * 子控件，避免一次 Tab 先停在整窗背景上。 */
static int tab_has_stop(block *b) {
    if (!b || !b->visible || b->inert || b->w <= 0 || b->h <= 0) return 0;
    if (b->layer < LAYER_WORK) return 0;
    if (b->kind == BLK_INPUT || b->kind == BLK_BUTTON) return 1;
    for (block *c = b->first_child; c; c = c->next_sibling)
        if (tab_has_stop(c)) return 1;
    return b->on_click != 0;
}

static int tab_is_stop(block *b) {
    if (!b || !b->visible || b->inert || b->w <= 0 || b->h <= 0) return 0;
    if (b->layer < LAYER_WORK) return 0;
    if (b->kind == BLK_INPUT || b->kind == BLK_BUTTON) return 1;
    if (!b->on_click) return 0;
    for (block *c = b->first_child; c; c = c->next_sibling)
        if (tab_has_stop(c)) return 0;
    return 1;
}

static void tab_collect(block *b, block **out, int *n, int cap) {
    if (!b || *n >= cap) return;
    for (block *c = b->first_child; c && *n < cap; c = c->next_sibling) {
        if (tab_is_stop(c)) out[(*n)++] = c;
        else tab_collect(c, out, n, cap);
    }
}

int gui_tab_focus_root(block_id root_id, int backward) {
    block *scope = btable_get(root_id);
    if (!scope || !scope->visible) return 0;
    block *list[96];
    int n = 0;
    tab_collect(scope, list, &n, 96);
    if (n <= 0) return 0;
    int cur = -1;
    for (int i = 0; i < n; i++) if (list[i] == focused) { cur = i; break; }
    int next = cur < 0 ? (backward ? n - 1 : 0)
                       : (backward ? (cur + n - 1) % n : (cur + 1) % n);
    block *old = focused, *nb = list[next];
    focus_set(nb);
    if (old && btable_get(old->id) == old) gui_mark_dirty(old->id);
    if (nb && btable_get(nb->id) == nb) gui_mark_dirty(nb->id);
    return 1;
}

block_id gui_focus_id(void) { return focused ? focused->id : 0; }

static int tab_focus_move(int backward) {
    const inst_rec_t *a = inst_active();
    return (a && a->root) ? gui_tab_focus_root(a->root, backward) : 0;
}

/* 键盘 Tab 统一入口：菜单 > 顶层浮层 > 活动窗口控件链。1=已消费。 */
int gui_tab_step(int backward) {
    if (gui_menu_is_open()) return gui_menu_tab(backward);
    if (pop_key(backward ? KB_UP : KB_DOWN)) return 1;
    return tab_focus_move(backward);
}

/* 沿父链找最近的可滚动块（OVF_SCROLL 且滚动条可见）；没有则返回 0。 */
static block *scroll_ancestor(block *b) {
    for (; b; b = b->parent)
        if (b->overflow == OVF_SCROLL && sb_visible(b)) return b;
    return 0;
}

/* 滚轮分发：命中可滚动块则内核滚动一格（3 行），并把 ev_kind=4 回投该块
 * 所属应用；命中块整条父链都没有滚动条时，回投最近带 owner 的祖先，免得
 * 应用收不到滚轮。 */
static void on_wheel(int x, int y, int dz) {
    block *b = hit_test(x, y);
    if (!b) return;
    block *sc = scroll_ancestor(b);
    if (sc) {
        sb_wheel(sc, dz);
        decl_post_wheel(sc, 0, dz * 3);
        sc->dirty_layout = 1;
        gui_mark_dirty(sc->id);
        return;
    }
    /* 自绘组件（终端 / 记事本）单槽滚轮钩子：无滚动条容器时优先交给当前活动
     * 组件；钩子消费（返回 1）即不再回投 owner。 */
    /* PF:HOOK：滚轮钩子目标区间核对（同 key，只打不 abort）。 */
    {
        uint32_t fn = (uint32_t)(uintptr_t)wheel_hook;
        ser_write("PF:HOOK kind=wheel fn="); ser_hex("", fn);
        ser_write(" ud="); ser_hex("", (uint32_t)(uintptr_t)wheel_ud);
        if (fn < 0x1000000u || fn >= (uint32_t)_bss_end) {
            ser_write(" BAD ret=");
            ser_hex("", (uint32_t)__builtin_return_address(0));
        }
        ser_write("\n");
    }
    if (wheel_hook && wheel_hook(dz, wheel_ud)) return;
    block *own = b;
    while (own && !own->owner) own = own->parent;
    if (own) decl_post_wheel(own, 0, dz * 3);
}

static void on_press(int x, int y) {
    last_mx = x; last_my = y;
    /* 点在最上层浮层矩形外：先关闭浮层并回投 dismiss，本帧不再向下下发点击。 */
    if (pop_dismiss_at(x, y)) return;
    block *b = hit_test(x, y);

    /* 菜单模态：点菜单外部（下层全部 inert 后命中为空，或命中低于 overlay 的
     * chrome/work 块）只关闭菜单，不下发命中。必须在 !b 早退之前判——桌面空白、
     * 任务栏、下层窗口被 modal inert 后命中为空，若先早退就会把这次点击吞掉，
     * 菜单点其它位置关不掉（T-2026-12-04-11）。 */
    if (gui_menu_is_open() && (!b || b->layer < LAYER_OVERLAY)) {
        gui_menu_close();
        return;
    }
    if (!b) return;

    /* 滚动条 thumb 按下：进入拖动态，抢占窗口拖拽 / 点击回投（点在 track
     * 空白处不算抓到，落回下面的常规路径）。 */
    block *sc = scroll_ancestor(b);
    if (sc) sb_mouse(sc, x, y, 0);
    if (sc && sb_drag_target()) {
        sc->dirty_layout = 1;
        gui_mark_dirty(sc->id);
        return;
    }

    /* E 轮三态：左键按住期间记录命中块（优先上溯到按钮），供按下反馈；松开清空。 */
    { block *p = b; while (p && p->kind != BLK_BUTTON) p = p->parent;
      pressed_block = p ? p : b; }

    /* 2026-12-10：点窗即聚焦。原先只有"点在窗内空白、命中窗根"才会走组件自己的
     * root_click 聚焦；点任何自带 on_click 的控件（按钮/行/开关）只执行控件回调，
     * 从不通知所属窗口，于是"设置开着、焦点却留在底层图片窗"。这里在派发前统一
     * 把命中块所属窗口置为活跃（并置前），控件回调随后照常执行。 */
    {
        block *win = hit_window_of(b);
        uint32_t wid = win ? inst_id_of_root(win->id) : 0;
        const inst_rec_t *act_inst = inst_active();
        if (wid && (!act_inst || act_inst->inst_id != wid))
            gui_focus_set(wid);
    }

    /* 点击冒泡：命中的通常是最里层的标签/文本块，而 on_click 声明在
     * 行/面板上。向上找最近一个带 on_click 的祖先（含自身），否则
     * Start、菜单条目这类"行 + 文本子块"永远点不动。 */
    block *act = b;
    while (act && !act->on_click) act = act->parent;
    block *act_dbl = b;
    while (act_dbl && !act_dbl->on_dblclick) act_dbl = act_dbl->parent;

    /* R5 双击配对：同一个带 on_dblclick 的祖先块、上一次手势未拖出阈值、
     * 间隔在窗口内才算双击。配对锚点取解析后的祖先（两次命中叶子可能
     * 分别是图标块或标签块）。 */
    block *dbl_anchor = act_dbl ? act_dbl : act;
    uint32_t now_ms = uptime_ms();
    int is_dbl = (last_press_block == dbl_anchor && !last_press_was_drag &&
                  now_ms - last_press_ms <= DBLCLICK_MS);
    cur_press_block = dbl_anchor; press_x0 = x; press_y0 = y; press_dragged = 0;

    if (act && act->focusable) focus_set(act);
    else if (b->focusable)    focus_set(b);

    /* 输入框聚焦：接管键盘；点到别处则释放输入框钩子。
     * act 上溯到无 on_click 的祖先可能为 null，故按命中块 b 回退判 BLK_INPUT。 */
    block *ib_target = (act && act->kind == BLK_INPUT) ? act
                     : (b->kind == BLK_INPUT) ? b : 0;
    if (ib_target) {
        gui_set_key_hook(ib_key, (void *)ib_target->id);
        ib_activate(ib_target->id);
    }
    else if (ib_is_active())           gui_set_key_hook(0, 0);

    /* 拖拽/缩放：解析到可聚焦面板（resize 边缘带 > 标题/整块拖拽带）。 */
    int mode; uint8_t rdir;
    block *drag_target = resolve_interaction(b, x, y, &mode, &rdir);
    if (mode == DRAG_RESIZE) {
        drag_block = drag_target; drag_mode = DRAG_RESIZE; drag_resize_dir = rdir;
        drag_off_x = x - drag_target->x; drag_off_y = y - drag_target->y;
    } else if (mode == DRAG_MOVE) {
        drag_block = drag_target; drag_mode = DRAG_MOVE;
        drag_off_x = x - drag_target->x; drag_off_y = y - drag_target->y;
    }
    /* 手势进入拖拽/缩放：不再是一次点击，清掉 armed 按钮。 */
    if (mode != DRAG_NONE) armed_block = 0;

    /* v2.93：所有控件默认 click_on_up（btable 初始化 1，可显式置 0 改回按下
     * 触发）：按下只记账，松开重算命中同块且未超位移阈值才回调。 */
    int armed = act && act->click_on_up;
    if (armed) { armed_block = act; armed_x0 = x; armed_y0 = y; }
    if (is_dbl && act_dbl && act_dbl->on_dblclick) {
        /* 双击在第二次按下即派发：撤销本次 armed，松开不再补一次单击。 */
        if (armed_block == act) armed_block = 0;
        act_dbl->on_dblclick(act_dbl->id, x - act_dbl->x, y - act_dbl->y);
    } else if (!armed && act && act->on_click) {
        PF_CHK_CALL("on_click", act->on_click, act->id);
        act->on_click(act->id, x - act->x, y - act->y);
    }
    /* 声明式应用块：命中事件回投到所属应用队列；fit 缩放块按逆映射换算到源坐标。 */
    if (b->owner) {
        int isx = x - b->x, isy = y - b->y;
        gui_fit_inv_map(b, isx, isy, &isx, &isy);
        decl_post_click(b, isx, isy);
    }
}

/* 任意按下手势都跟踪位移阈值：不是只有进入 drag_block 才算拖拽。
 * 按钮/输入框上按住后移动超过 4px 即取消 armed，松开不补发 click。 */
static void press_track_move(int x, int y) {
    if (!cur_press_block) return;
    if (x - press_x0 > DBL_DRAG_THRESH || press_x0 - x > DBL_DRAG_THRESH ||
        y - press_y0 > DBL_DRAG_THRESH || press_y0 - y > DBL_DRAG_THRESH) {
        press_dragged = 1;
        armed_block = 0;
    }
}

static void on_drag_move(int x, int y) {
    press_track_move(x, y);
    block *sb = sb_drag_target();
    if (sb) {
        sb_mouse(sb, x, y, 1);
        sb->dirty_layout = 1; sb->moved = 1;
        /* 只标脏滚动容器子树（含 thumb/track），旧 thumb 位由损伤矩形底色补齐。 */
        gui_mark_dirty(sb->id);
        return;
    }
    if (!drag_block) return;
    block *b = drag_block;
    if (drag_mode == DRAG_MOVE) {
        /* 位移超阈值即判定本次手势为拖拽，松开后不参与双击配对；同时清 armed。 */
        if (cur_press_block &&
            (x - press_x0 > DBL_DRAG_THRESH || press_x0 - x > DBL_DRAG_THRESH ||
             y - press_y0 > DBL_DRAG_THRESH || press_y0 - y > DBL_DRAG_THRESH)) {
            press_dragged = 1;
            armed_block = 0;
        }
        /* 脏矩形：改几何前缓存旧矩形，供合成层算「旧 ∪ 新」损伤条带。 */
        b->old_x = b->x; b->old_y = b->y;
        b->old_w = b->w; b->old_h = b->h; b->has_old = 1;
        /* 顶层窗口根纯位移：允许 compose 复用已有离屏 surface 按像素搬运，
         * 不整窗重绘（仅当子树无其他脏且尺寸未变时生效，见 compose.c）。 */
        if (b->parent && b->parent->kind == BLK_ROOT) b->move_only = 1;
        int nx = x - drag_off_x, ny = y - drag_off_y;
        /* 位移只交声明位置 setter：pos_x/pos_y + moved，drag_bounds 约束在
         * setter 内单次应用；input 阶段不就地夹紧、不落绝对几何（R1.1 / R3.1）。
         * 绝对几何由下一帧 layout 按 pos 落；绘制/命中分别由像素裁剪栈与
         * hit_allowed 按生效区收口。 */
        gui_set_pos(b, nx, ny);
        if (b->on_drag) b->on_drag(b->id, 0, 0, 1);
        /* VISIBLE 子块移动：父块脏区并入，旧位置由父底色补齐防残影。 */
        if (b->overflow == OVF_VISIBLE && b->parent)
            gui_mark_dirty(b->parent->id);
    } else if (drag_mode == DRAG_RESIZE) {
        b->old_x = b->x; b->old_y = b->y;
        b->old_w = b->w; b->old_h = b->h; b->has_old = 1;
        uint8_t d = drag_resize_dir;
        int nl = b->x, nt = b->y, nr = b->x + b->w, nb = b->y + b->h;
        if (d & RESIZE_L) nl = x;
        if (d & RESIZE_R) nr = x;
        if (d & RESIZE_T) nt = y;
        if (d & RESIZE_B) nb = y;
        int nw = nr - nl, nh = nb - nt;
        int minw = b->resize_min_w ? b->resize_min_w : 24;
        int minh = b->resize_min_h ? b->resize_min_h : 24;
        if (nw < minw) nw = minw;
        if (nh < minh) nh = minh;
        if (b->resize_max_w && nw > b->resize_max_w) nw = b->resize_max_w;
        if (b->resize_max_h && nh > b->resize_max_h) nh = b->resize_max_h;
        nw = clamp_step(nw, b->resize_step);
        nh = clamp_step(nh, b->resize_step);
        if (d & RESIZE_L) nl = nr - nw;
        if (d & RESIZE_T) nt = nb - nh;
        /* 尺寸走声明尺寸 setter，位置走声明位置 setter；不落绝对几何（R1.1）。 */
        gui_set_geom(b, nw, nh);
        gui_set_pos(b, nl, nt);
        if (b->on_drag) b->on_drag(b->id, nw, nh, 1);
    }
    b->dirty_layout = 1;
    /* 损伤 = 被拖块子树新包围盒 ∪ 旧包围盒（compose 第一遍按 has_old 回推旧位，
     * dmg_add_pad 已含阴影外扩）；损伤矩形内先以底色填实再重绘相交节点，旧位置
     * 由背景/兄弟在同帧补齐，不再整树标脏。OVF_VISIBLE 逃逸子块的父块脏位已在
     * 上方并入。旧位残影以 gui_pixel_assert drag 组 old-rect 断言复核。
     * v2.93：顶层窗口纯位移只标窗口根自身，子树内容未变——compose 因此可复用
     * 已绘制 surface 做像素搬运，不再把整窗子树标脏后重画。 */
    if (drag_mode == DRAG_MOVE && b->parent && b->parent->kind == BLK_ROOT) {
        b->dirty_paint = 1;
    } else {
        gui_mark_dirty(b->id);
    }
}

static void on_release(int x, int y) {
    /* A7.2 松开命中触发：armed 按钮在松开点重算命中，仍落在同一回调块上才触发；
     * 已进拖拽 / 位移超阈值 / 移出块外都取消，不回调。 */
    if (armed_block) {
        block *ab = armed_block;
        armed_block = 0;
        int moved = x - armed_x0 > DBL_DRAG_THRESH || armed_x0 - x > DBL_DRAG_THRESH ||
                    y - armed_y0 > DBL_DRAG_THRESH || armed_y0 - y > DBL_DRAG_THRESH;
        if (!drag_block && !press_dragged && !moved &&
            btable_get(ab->id) == ab) {
            block *rb = hit_test(x, y);
            block *ract = rb;
            while (ract && !ract->on_click) ract = ract->parent;
            if (ract == ab && ab->on_click) {
                PF_CHK_CALL("on_click-drag", ab->on_click, ab->id);
                ab->on_click(ab->id, x - ab->x, y - ab->y);
            }
        }
    }
    pressed_block = 0;
    if (drag_block && drag_block->on_drag)
        drag_block->on_drag(drag_block->id, 0, 0, 2); /* phase 2 = end */
    /* 记录本次按下供下一次双击配对；发生过拖拽的手势不参与配对。 */
    last_press_block = cur_press_block;
    last_press_ms = uptime_ms();
    last_press_was_drag = press_dragged;
    cur_press_block = 0;
    press_dragged = 0;
    drag_block = 0;
    drag_mode = DRAG_NONE;
    block *sb = sb_drag_target();
    if (sb) sb_mouse(sb, 0, 0, 2);
}

/* v2.83：右键派发到命中链上最近声明 on_rclick 的块（文件管理返回上级等）。 */
static void on_right_press(int x, int y) {
    block *b = hit_test(x, y);
    block *act = b;
    while (act && !act->on_rclick) act = act->parent;
    if (act && act->on_rclick)
        act->on_rclick(act->id, x - act->x, y - act->y);
}

/* T-2026-12-13-11：块槽回收后 btable 只清 id，input 侧的 hover/pressed/
 * armed/drag 指针不会收到通知。这里用“id 反查必须仍是同一指针”做一次
 * 代际校验，避免后续按悬垂指针遍历 parent 链/标脏。 */
static void input_revalidate(void) {
    if (hover_block && btable_get(hover_block->id) != hover_block)
        hover_block = 0;
    if (pressed_block && btable_get(pressed_block->id) != pressed_block)
        pressed_block = 0;
    if (armed_block && btable_get(armed_block->id) != armed_block)
        armed_block = 0;
    if (drag_block && btable_get(drag_block->id) != drag_block) {
        drag_block = 0;
        drag_mode = DRAG_NONE;
    }
    if (focused && btable_get(focused->id) != focused) focused = 0;
}

void gui_pump_input(void) {
    input_revalidate();
    mouse_event_t e;
    while (mouse_poll_event(&e)) {
        surf_note_event();
        if (e.synth) {                       /* v2.96: agent bridge synthetic tag */
            ser_write("SYNTH:mouse x="); ser_dec_u((uint32_t)e.x);
            ser_write(" y="); ser_dec_u((uint32_t)e.y);
            ser_write(" btn="); ser_dec_u((uint32_t)e.buttons);
            ser_write(" chg="); ser_dec_u((uint32_t)e.changed);
            ser_write(" dz="); ser_dec_u((uint32_t)(e.dz < 0 ? -e.dz : e.dz));
            ser_write("\n");
        }
        if (e.dz) {
            on_wheel(e.x, e.y, e.dz);
            continue;
        }
        if (e.down && (e.changed & MOUSE_BTN_RIGHT)) { on_right_press(e.x, e.y); continue; }
        if (e.down && (e.changed & MOUSE_BTN_LEFT)) on_press(e.x, e.y);
        else if (!(e.buttons & MOUSE_BTN_LEFT)) {
            pressed_block = 0;
            if (drag_mode != DRAG_NONE || sb_drag_target()) on_release(e.x, e.y);
            else if (armed_block) on_release(e.x, e.y);  /* armed 按钮松开重算命中 */
            else {
                last_mx = e.x; last_my = e.y;
                block *old_hov = hover_block;
                block *new_hov = hit_test(e.x, e.y);
                hover_block = new_hov;
                /* hover 目标切换：旧/新目标及其祖先（到根的直接子层为止）补脏，
                 * hover 描边/底色才进损伤矩形重绘。不改命中链，只补损伤标记。 */
                if (old_hov != new_hov) {
                    for (block *p = old_hov; p; p = p->parent) {
                        ser_putc('#');
                        { char nb[12]; int nn = 0; uint32_t v = (uint32_t)p->id;
                          if (!v) nb[nn++]='0';
                          while (v) { nb[nn++] = (char)('0' + v % 10); v /= 10; }
                          while (nn) ser_putc(nb[--nn]); }
                    }
                    ser_write("\n");
                    for (block *p = old_hov; p; p = p->parent) {
                        gui_mark_dirty(p->id);
                        if (p->parent && p->parent->kind == BLK_ROOT) break;
                    }
                    for (block *p = new_hov; p; p = p->parent) {
                        gui_mark_dirty(p->id);
                        if (p->parent && p->parent->kind == BLK_ROOT) break;
                    }
                }
                cursor_shape_sync(new_hov, e.x, e.y);
            }
            pop_bridge_note(e.x, e.y);
        } else if (drag_block) {
            on_drag_move(e.x, e.y);
            /* 拖拽/缩放期间保持手势对应的指针形态。 */
            if (drag_mode == DRAG_RESIZE) {
                int h = (drag_resize_dir & (RESIZE_L | RESIZE_R)) != 0;
                int v = (drag_resize_dir & (RESIZE_T | RESIZE_B)) != 0;
                int shape = (h && v) ? CURSOR_DRES : (v ? CURSOR_VRES : CURSOR_HRES);
                struct render_be *be = con_backend();
                if (be && be->mouse_cursor_shape) be->mouse_cursor_shape(shape);
                if (shape != last_cursor_shape) {
                    last_cursor_shape = shape;
                    ser_write("CURSOR:shape="); ser_dec_u((uint32_t)shape); ser_write("\n");
                }
            } else if (drag_mode == DRAG_MOVE) {
                struct render_be *be = con_backend();
                if (be && be->mouse_cursor_shape) be->mouse_cursor_shape(CURSOR_MOVE);
                if (CURSOR_MOVE != last_cursor_shape) {
                    last_cursor_shape = CURSOR_MOVE;
                    ser_write("CURSOR:shape="); ser_dec_u((uint32_t)CURSOR_MOVE); ser_write("\n");
                }
            }
        } else if (sb_drag_target()) {
            on_drag_move(e.x, e.y);
        } else if (pressed_block || armed_block || cur_press_block) {
            press_track_move(e.x, e.y);   /* 未进拖拽也按阈值取消 click */
        }
    }
    int k = kb_getkey_timed(1);
    if (k >= 0) {
        surf_note_event();
        if (kb_last_key_synth()) {           /* v2.96: agent bridge synthetic key */
            ser_write("SYNTH:key code="); ser_dec_u((uint32_t)k); ser_write("\n");
        }
        int alt_held = kb_alt();
        int alpha = (k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z');
        if (alt_held && alpha) {
            /* Alt+字母：菜单加速键（开菜单 / 直达匹配），一律吞键，不落输入框。 */
            gui_menu_accel(k);
            k = -1;
        } else if ((k == KB_F10 || k == KB_F11) && gui_tbar_key(k)) {
            k = -1;                              /* v2.83：最小化 / 全屏 */
        } else if (k == KB_TAB) {
            /* v2.93：菜单/浮层优先用 Tab 在条目间循环；否则在活动窗口的
             * 可交互控件间 Tab / Shift+Tab 循环。未消费时（如登录卡）留给
             * 当前 key_hook，保持原有行为。 */
            int sh = kb_shift();
            if (gui_tab_step(sh)) k = -1;
        } else if (k == 10 && !key_hook && gui_desk_key_enter()) {
            /* v2.83 T-06：桌面回车打开选中条目——只在没有组件持有键盘钩子时生效。
             * T-2026-12-05-03：原实现无条件先于 key_hook 抢 Enter，记事本里按回车
             * 会被桌面重新打开选中条目，旧的未保存缓冲被丢弃（表现为"回车内容消失"）。 */
            k = -1;
        } else if (key_hook) {
            /* PF:HOOK：全局键钩子目标留档；区间外打调用者返回地址，不改控制流。 */
            {
                uint32_t fn = (uint32_t)(uintptr_t)key_hook;
                ser_write("PF:HOOK kind=key fn="); ser_hex("", fn);
                ser_write(" ud=");   ser_hex("", (uint32_t)(uintptr_t)key_ud);
                ser_write(" code="); ser_hex("", (uint32_t)k);
                if (fn < 0x1000000u || fn >= (uint32_t)_bss_end) {
                    ser_write(" BAD ret=");
                    ser_hex("", (uint32_t)__builtin_return_address(0));
                }
                ser_write("\n");
            }
            if (key_hook(k, key_ud)) k = -1;          /* 组件消费，不走默认路径 */
        } else if (pop_key(k)) {
            k = -1;                                  /* 浮层导航消费 */
        }
    }
    if (k == 27) {
        if (gui_sak_esc()) return;             /* SAK 面板优先消费 Esc */
        if (pop_esc()) return;                  /* Esc 先关最上层浮层 */
        if (gui_menu_is_open()) gui_menu_close();  /* Esc 先关菜单 */
        else exit_requested = 1;                   /* Esc 退回文本控制台 */
    }
}

void gui_focus_raise(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    focus_set(b);
    /* 摘挂到父链末尾 + 同层 z 递增 + 整树标脏（摘挂后父指针已清空，必须先
     * 缓存父节点再重挂；z 同步重算，避免点一次"跳层"或摘树后消失）。 */
    gui_raise_to_front(id);
}

int gui_should_exit(void) { return exit_requested; }

void gui_request_exit(void) { exit_requested = 1; }

/* v2.80 hotfix: 每次进桌面必须把输入态归零。
 * `exit_requested` / 拖拽捕获 / 焦点栈都是 static，Esc 退出后不清会把
 * "上一轮的退出请求"带进下一轮，第二次 `gui` 一进来就立刻退出（看起来像闪退）。 */
void gui_input_reset(void) {
    exit_requested = 0;
    drag_block = 0;
    drag_mode = DRAG_NONE;
    drag_off_x = drag_off_y = 0;
    focused = 0;
    focus_n = 0;
    for (int i = 0; i < 4; i++) focus_stack[i] = 0;
    hover_block = 0;
    pressed_block = 0;
    armed_block = 0;
    armed_x0 = armed_y0 = 0;
    last_press_block = 0;
    last_press_ms = 0;
    last_press_was_drag = 0;
    cur_press_block = 0;
    press_dragged = 0;
    key_hook = 0;
    key_ud = 0;
    wheel_hook = 0;
    wheel_ud = 0;
    sb_state_reset();
}

/* ---- 探针注入钩子：复用真实命中 / 拖拽路径，不另起一套模拟。 ---- */
void gui_inject_press(int x, int y)  { on_press(x, y); }
void gui_inject_move(int x, int y)   { on_drag_move(x, y); }
void gui_inject_rpress(int x, int y) { on_right_press(x, y); }
void gui_inject_release(void)        { on_release(armed_x0, armed_y0); }
void gui_inject_release_at(int x, int y) { on_release(x, y); }
void gui_inject_wheel(int x, int y, int dz) { on_wheel(x, y, dz); }
void gui_inject_hover(int x, int y) { last_mx = x; last_my = y; hover_block = hit_test(x, y); }
void gui_cursor_get(int *x, int *y) { if (x) *x = last_mx; if (y) *y = last_my; }
/* v2.96: current pointer shape (CURSOR_* enum in this file) for the agent bridge. */
int gui_cursor_shape_get(void) { return last_cursor_shape < 0 ? 0 : last_cursor_shape; }
void gui_inject_press_block(block_id id) { pressed_block = btable_get(id); }
void gui_inject_hover_block(block_id id) { hover_block = btable_get(id); }
void gui_inject_key(int code) {
    /* PF:HOOK：注入路径同一 key_hook 第二调用点（kind=inject），同形留档。 */
    if (key_hook) {
        uint32_t fn = (uint32_t)(uintptr_t)key_hook;
        ser_write("PF:HOOK kind=inject fn="); ser_hex("", fn);
        ser_write(" ud="); ser_hex("", (uint32_t)(uintptr_t)key_ud);
        ser_write(" code="); ser_hex("", (uint32_t)code);
        if (fn < 0x1000000u || fn >= (uint32_t)_bss_end) {
            ser_write(" BAD ret=");
            ser_hex("", (uint32_t)__builtin_return_address(0));
        }
        ser_write("\n");
        key_hook(code, key_ud);
    }
}
block_id gui_hit_test(int x, int y) {
    block *b = hit_test(x, y);
    return b ? b->id : 0;
}

/* 探针复用：解析某点的手势归属（resize 边缘带 > 拖拽带 > 子块命中）。
 * 返回内部模式 DRAG_NONE/MOVE/RESIZE；*out 填作用块 id，*rdir 填缩放方向。 */
int gui_interaction_at(int x, int y, block_id *out, uint8_t *rdir) {
    block *b = hit_test(x, y);
    if (!b) { if (out) *out = 0; if (rdir) *rdir = 0; return DRAG_NONE; }
    int mode; uint8_t d;
    block *act = resolve_interaction(b, x, y, &mode, &d);
    if (out) *out = act ? act->id : 0;
    if (rdir) *rdir = d;
    return mode;
}

/* v2.95 光标探针：在当前最大可拖窗口上依次采样 正文 / 标题栏 / 左缘 / 上缘 /
 * 左上角，逐点用 mouse_inject_abs 落指针并按真实命中解析形状，串口逐点打
 * `CURSOR:shot=<arrow|move|hres|vres|dres>`，供 tests/ 探针抓图与形状断言。
 * 末段做一次左右来回晃动（≥3 次方向反转、路径 ≥36px），打 `CURSOR:shot=zoom`
 * 复核晃动放大。 */
void gui_probe_cursor_walk(void) {
    block *win = 0; int area = 0;
    for (uint32_t id = 1; id <= btable_capacity(); id++) {
        block *b = btable_get(id);
        if (!b || b->layer != LAYER_WORK) continue;
        if (b->drag_mode == DRAG_NONE && !b->resize_dir) continue;
        int a = b->w * b->h;
        if (a > area) { area = a; win = b; }
    }
    if (!win) { ser_write("CURSOR:shot=nowin\n"); return; }

    int cx = win->x + win->w / 2, cy = win->y + win->h / 2;
    int edge = win->resize_edge ? win->resize_edge : 6;
    struct { int x, y; const char *name; } pts[] = {
        { cx, cy,                                   "arrow" },
        { cx, win->y + TITLE_H / 2,                 "move"  },
        { win->x + edge / 2, cy,                    "hres"  },
        { cx, win->y + edge / 2,                     "vres"  },
        { win->x + edge / 2, win->y + edge / 2,    "dres"  },
    };
    for (int i = 0; i < 5; i++) {
        int x = pts[i].x, y = pts[i].y;
        mouse_inject_abs(x, y);
        gui_inject_hover(x, y);
        cursor_shape_sync(hover_block, x, y);
        ser_write("CURSOR:shot="); ser_write(pts[i].name); ser_write("\n");
    }
    /* 晃动放大：水平往返三次（方向反转 5 次），路径 >36px，随后停稳。 */
    int sx = cx, seq[6] = { 18, -18, 18, -18, 18, 0 };
    for (int k = 0; k < 6; k++) {
        sx += seq[k];
        mouse_inject_abs(sx, cy);
        gui_inject_hover(sx, cy);
    }
    cursor_shape_sync(hover_block, sx, cy);
    ser_write("CURSOR:shot=zoom\n");
}

/* 供探针 / M3 使用：模态块出现时向下层块设 inert。 */
void gui_modal_inert(block_id overlay_id) {
    block *ov = btable_get(overlay_id);
    if (!ov) return;
    for (uint32_t id = 1; id <= btable_capacity(); id++) {
        block *b = btable_get(id);
        if (b && b->layer < ov->layer) b->inert = 1;
    }
}
