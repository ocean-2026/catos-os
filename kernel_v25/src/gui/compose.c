/*
 * compose.c -- 帧调度、damage 合并、统计打点（规格 §4 / §5 / §9）。
 *
 * 节拍：PIT 100Hz，同一 tick 内重复 gui_frame() 只算一次提交
 * （stat_double_commit）。damage 矩形上限 16 个，超出退化为包围盒；
 * 只合成脏区，禁止整帧重绘。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "gfx24.h"
#include "render.h"
#include "render_be.h"
#include "mouse.h"
#include "kstring.h"

/* v2.93：纯位移复用窗口 surface 的计数（探针/性能观测，只增不清）。 */
static uint32_t g_surf_reuse;
uint32_t stat_surf_reuse(void) { return g_surf_reuse; }

extern volatile uint32_t timer_ticks;
extern uint64_t perf_now(void);
extern uint32_t perf_mhz(void);

/* 离屏影子缓冲内部接口（be_vbe24.c；kernel 内部，不进 CE ABI）。 */
extern int  vbe24_shadow_init(void);
extern void vbe24_shadow_sink(int on);
extern void vbe24_shadow_blit_rect(int x, int y, int w, int h);
extern int  vbe24_shadow_mode(void);
extern void vbe24_surf_target(const uint8_t *buf, uint32_t pitch,
                              int ox, int oy, int w, int h);
extern void vbe24_surf_off(void);
extern void vbe24_surf_blit_to_back(int sx, int sy, int sw, int sh,
                                    int dx, int dy);
extern int  vbe24_wait_retrace(void);
extern uint8_t *vbe24_shadow_ptr(void);
extern uint32_t vbe24_shadow_pitch_get(void);
static int s_shadow_ready;

#define DMG_MAX 16
static struct { int x, y, w, h; } dmg[DMG_MAX];
static int dmg_n;
static int dmg_full;

/* cap2 阴影外扩保守量：6 档最大 pad=10，右下光源偏移 ox/oy 最大 6。
 * 贴边/成组紧贴的块本就不投影（paint.c flush_edges），这里按最大外扩留边，
 * 宁多纳一条窄边，不把阴影像素留在损伤区外。 */
#define HALO_PAD_L 10
#define HALO_PAD_T 10
#define HALO_PAD_R 16
#define HALO_PAD_B 16

static uint32_t s_frames, s_layout_nodes, s_double_commit;
static uint32_t s_damage_rects, s_damage_area;
static uint64_t s_frame_cycles;
static uint32_t s_last_us;
static uint32_t s_last_tick;

/* ---- rAF 等价物：合成帧回调注册表（browser-gap-1211） ---------------------
 * 与浏览器 requestAnimationFrame 对齐的最小内核等价物：
 *   - 回调在每一次提交的合成帧上执行（门控之后、损伤收集之前），签名带
 *     帧号与 dt_ms；
 *   - 掉帧语义：按 3 tick 帧间隔基线估算错过的帧节拍，错过的帧不补调；
 *   - 槽位 8 个；同 cb+usr 重复注册幂等返回既有槽；会话复位随 gui_reset_common 清空。
 * 本轮只暴露内核内 API，CE ABI 槽后置。 */
#define FRAME_CB_MAX 8
typedef struct {
    void     (*cb)(void *usr, uint32_t frame_no, uint32_t dt_ms);
    void      *usr;
    uint32_t  frames;        /* 本槽被调用次数 */
    uint32_t  drops;         /* 距上次调用错过的 tick 累计 */
    uint32_t  last_tick;
    int       active;
} frame_cb_t;
static frame_cb_t s_frame_cbs[FRAME_CB_MAX];

int gui_frame_cb_add(void (*cb)(void *, uint32_t, uint32_t), void *usr) {
    if (!cb) return -1;
    for (int i = 0; i < FRAME_CB_MAX; i++)
        if (s_frame_cbs[i].active && s_frame_cbs[i].cb == cb &&
            s_frame_cbs[i].usr == usr) return i;
    for (int i = 0; i < FRAME_CB_MAX; i++)
        if (!s_frame_cbs[i].active) {
            frame_cb_t *s = &s_frame_cbs[i];
            s->cb = cb; s->usr = usr;
            s->frames = 0; s->drops = 0;
            s->last_tick = timer_ticks; s->active = 1;
            return i;
        }
    return -1;
}

void gui_frame_cb_remove(void *usr) {
    for (int i = 0; i < FRAME_CB_MAX; i++)
        if (s_frame_cbs[i].active && (!usr || s_frame_cbs[i].usr == usr))
            s_frame_cbs[i].active = 0;
}

static void gui_frame_cb_tick(void) {
    for (int i = 0; i < FRAME_CB_MAX; i++) {
        frame_cb_t *s = &s_frame_cbs[i];
        if (!s->active) continue;
        uint32_t elapsed = timer_ticks - s->last_tick;   /* 100Hz PIT tick */
        /* 掉帧口径：帧间隔基线 3 tick（空闲循环节流档）；超出基线每满 3 tick
         * 计 1 个错过的帧节拍，错过的帧不补调。 */
        if (elapsed > 3) s->drops += (elapsed - 3) / 3;
        s->last_tick = timer_ticks;
        s->frames++;
        PF_CHK_CALL("anim_cb", s->cb, (uint32_t)(uintptr_t)s->usr);
        s->cb(s->usr, s->frames, elapsed * 10u);         /* dt_ms = ticks × 10ms */
    }
}

void gui_frame_cb_reset(void) {
    for (int i = 0; i < FRAME_CB_MAX; i++) s_frame_cbs[i].active = 0;
}

void gui_frame_cb_stats(int slot, uint32_t *frames, uint32_t *drops) {
    if (frames) *frames = 0;
    if (drops)  *drops = 0;
    if (slot < 0 || slot >= FRAME_CB_MAX) return;
    if (frames) *frames = s_frame_cbs[slot].frames;
    if (drops)  *drops  = s_frame_cbs[slot].drops;
}

/* ---- damage 合并 -------------------------------------------------------- */

static int rects_overlap(int ax, int ay, int aw, int ah,
                         int bx, int by, int bw, int bh) {
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void dmg_reset(void) { dmg_n = 0; dmg_full = 0; }

static void dmg_add(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (dmg_full) return;
    for (int i = 0; i < dmg_n; i++) {
        if (rects_overlap(x, y, w, h, dmg[i].x, dmg[i].y, dmg[i].w, dmg[i].h)) {
            int x0 = x < dmg[i].x ? x : dmg[i].x;
            int y0 = y < dmg[i].y ? y : dmg[i].y;
            int x1 = x + w > dmg[i].x + dmg[i].w ? x + w : dmg[i].x + dmg[i].w;
            int y1 = y + h > dmg[i].y + dmg[i].h ? y + h : dmg[i].y + dmg[i].h;
            dmg[i].x = x0; dmg[i].y = y0; dmg[i].w = x1 - x0; dmg[i].h = y1 - y0;
            return;
        }
    }
    if (dmg_n < DMG_MAX) {
        dmg[dmg_n].x = x; dmg[dmg_n].y = y;
        dmg[dmg_n].w = w; dmg[dmg_n].h = h;
        dmg_n++;
        return;
    }
    /* 超出上限：退化为全部已有 damage 的包围盒。 */
    int x0 = dmg[0].x, y0 = dmg[0].y;
    int x1 = x0 + dmg[0].w, y1 = y0 + dmg[0].h;
    for (int i = 1; i < dmg_n; i++) {
        if (dmg[i].x < x0) x0 = dmg[i].x;
        if (dmg[i].y < y0) y0 = dmg[i].y;
        if (dmg[i].x + dmg[i].w > x1) x1 = dmg[i].x + dmg[i].w;
        if (dmg[i].y + dmg[i].h > y1) y1 = dmg[i].y + dmg[i].h;
    }
    dmg[0].x = x0; dmg[0].y = y0; dmg[0].w = x1 - x0; dmg[0].h = y1 - y0;
    dmg_n = 1;
    dmg_full = 1;
}

/* 子树绝对坐标包围盒（含 OVF_VISIBLE 逃逸子块；阴影外扩由 dmg_add_pad 加）。 */
static void subtree_bbox(block *b, int *x0, int *y0, int *x1, int *y1) {
    if (!b) return;
    if (b->x < *x0) *x0 = b->x;
    if (b->y < *y0) *y0 = b->y;
    if (b->x + b->w > *x1) *x1 = b->x + b->w;
    if (b->y + b->h > *y1) *y1 = b->y + b->h;
    for (block *c = b->first_child; c; c = c->next_sibling)
        subtree_bbox(c, x0, y0, x1, y1);
}

/* 带阴影外扩地纳入损伤，并裁到屏内。 */
static void dmg_add_pad(int x, int y, int w, int h) {
    int x0 = x - HALO_PAD_L, y0 = y - HALO_PAD_T;
    int x1 = x + w + HALO_PAD_R, y1 = y + h + HALO_PAD_B;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > disp_w()) x1 = disp_w();
    if (y1 > disp_h()) y1 = disp_h();
    dmg_add(x0, y0, x1 - x0, y1 - y0);
}

/* 两矩形是否重叠或 1px 邻接（可并成一条带）。 */
static int dmg_touch(int i, int j) {
    int ax = dmg[i].x, ay = dmg[i].y, aw = dmg[i].w, ah = dmg[i].h;
    int bx = dmg[j].x, by = dmg[j].y, bw = dmg[j].w, bh = dmg[j].h;
    int xov = ax < bx + bw + 1 && bx < ax + aw + 1;
    int yov = ay < by + bh + 1 && by < ay + ah + 1;
    return xov && yov;
}

static void dmg_merge_into(int i, int j) {
    int x0 = dmg[i].x < dmg[j].x ? dmg[i].x : dmg[j].x;
    int y0 = dmg[i].y < dmg[j].y ? dmg[i].y : dmg[j].y;
    int x1 = dmg[i].x + dmg[i].w > dmg[j].x + dmg[j].w
             ? dmg[i].x + dmg[i].w : dmg[j].x + dmg[j].w;
    int y1 = dmg[i].y + dmg[i].h > dmg[j].y + dmg[j].h
             ? dmg[i].y + dmg[i].h : dmg[j].y + dmg[j].h;
    dmg[i].x = x0; dmg[i].y = y0; dmg[i].w = x1 - x0; dmg[i].h = y1 - y0;
    dmg[j] = dmg[dmg_n - 1];
    dmg_n--;
}

/* 区域合并：先两两 union 收敛，再做水平扫描带（同带内 y 交叠的相邻
 * 条带并成一条），减少上报给 perf 的小矩形数。 */
static void dmg_coalesce(void) {
    int changed = 1;
    while (changed && dmg_n > 1) {
        changed = 0;
        for (int i = 0; i < dmg_n && !changed; i++) {
            for (int j = i + 1; j < dmg_n; j++) {
                if (dmg_touch(i, j)) { dmg_merge_into(i, j); changed = 1; break; }
            }
        }
    }
}

/* ---- 绘制顺序收集：结构序（祖先先于后代）→ layer 升序 → z 升序 → id 升序 -- */

#define GUI_PAINT_MAX 256
static block *paint_list[GUI_PAINT_MAX];
static int paint_count;

/* 路径二只读导出：探针开关，转储 sort_paint() 输出的绘制顺序表（不改既有
 * 绘制逻辑）。1 时在排序后把 paint_list 逐项打成 DRAW_ORDER 串口行。 */
static int s_probe_order_dump = 0;
void gui_probe_order_dump(int on) { s_probe_order_dump = on ? 1 : 0; }

/* 路径三只读导出：本帧合并后、最终用于刷屏的 damage 矩形集合。纯拷贝静态
 * dmg[]，不改既有合并/提交行为（同样的 area、同样的刷屏范围）。 */
int gui_damage_export(int *n, struct gui_dmg_rect *out, int cap) {
    int total = dmg_n;
    if (n) *n = total;
    if (!out || cap <= 0) return total;
    int k = total < cap ? total : cap;
    for (int i = 0; i < k; i++) {
        out[i].x = dmg[i].x; out[i].y = dmg[i].y;
        out[i].w = dmg[i].w; out[i].h = dmg[i].h;
    }
    return total;
}

/* 探针转储开关（默认关，探针里显式打开）：1 时在帧提交后把 damage 矩形集合
 * 打成 DMG 串口行。只读 dmg[]，不参与绘制/提交决策。 */
static int s_probe_dmg_dump = 0;
void gui_probe_dmg_dump(int on) { s_probe_dmg_dump = on ? 1 : 0; }

static void anim_apply_walk(block *b) {
    if (!b) return;
    anim_apply(b);
    for (block *c = b->first_child; c; c = c->next_sibling)
        anim_apply_walk(c);
}

static void collect(block *b) {
    if (!b) return;
    /* T-2026-12-06-17：隐藏的块连同其子树都不参与绘制。原实现只跳过自身、
     * 仍然递归收子块 —— 最小化把窗根 visible 置 0 后，子块照常进绘制表，
     * 于是窗口"看起来还在"（用户现场：点最小化只掉焦点、窗口不收起）。
     * 2026-12-07 合并归因修正：根节点是容器不是图层（tree.c:71-74 memset 后
     * 只设 id/kind/layer，visible 恒 0），若连根一起早退则整棵树一个块都收不进
     * 绘制表 —— 实测整屏只剩桌面底色（pixel/drag/stack-* 六门全红）。 */
    if (!b->visible && b != gui_root_block()) return;
    if (paint_count < GUI_PAINT_MAX)
        paint_list[paint_count++] = b;
    for (block *c = b->first_child; c; c = c->next_sibling)
        collect(c);
}

/* a 是否为 b 的祖先（沿 parent 链上溯；树深 ≤6、n ≤ GUI_PAINT_MAX，成本可忽略）。 */
static int block_is_ancestor(block *a, block *b) {
    if (!a || !b) return 0;
    for (block *p = b->parent; p; p = p->parent)
        if (p == a) return 1;
    return 0;
}

/* ---- A.1211 顶层窗口根 / 遮挡合成 ---------------------------------------- */

static block *top_root_of(block *b) {
    block *root = gui_root_block();
    while (b && b->parent && b->parent != root) b = b->parent;
    return b;
}

static int rect_covers(int ax, int ay, int aw, int ah,
                       int bx, int by, int bw, int bh) {
    return bx >= ax && by >= ay && bx + bw <= ax + aw && by + bh <= ay + ah;
}

/* 绘制先后判据（02-§9）：结构序优先——祖先先于后代；互不为祖先（兄弟/跨子树
 * 浮层）时再 layer ↑ → z ↑ → id ↑。z 只在兄弟/非祖先关系之间裁决；同一父子树
 * 内强制结构序，父块不透明底色不得盖掉后代标题条 / 正文 / 状态行上的文字。 */
static int paint_before(block *p, block *q) {
    if (block_is_ancestor(p, q)) return 1;
    if (block_is_ancestor(q, p)) return 0;
    if (p->layer != q->layer) return p->layer < q->layer;
    if (p->z != q->z) return p->z < q->z;
    return p->id < q->id;
}

/* A.3 遮挡判定（方向修正）：只有 **z 更高、本体不透明、声明了底色** 的后续窗，
 * 才能完全覆盖当前窗；半透明/玻璃根永不被遮挡。roots 为 bottom→top 绘制序，
 * 因此覆盖体必须排在当前窗之后（paint_before(q,r)==false），下层兄弟不得盖上层。 */
static int body_declares_bg(block *b) {
    return (b->st.bg && b->st.bg != NO_FILL_COLOR) || b->st.role_bg;
}

static int later_opaque_covers(block *r, block *const *roots, int rn) {
    for (int j = 0; j < rn; j++) {
        block *q = roots[j];
        if (q == r || !q->visible) continue;
        if (q->alpha && q->alpha < 255) continue;          /* 半透明不做覆盖体 */
        if (!body_declares_bg(q)) continue;                /* 透明底不做覆盖体 */
        if (paint_before(q, r)) continue;                   /* q 在 r 之下 */
        if (rect_covers(q->x, q->y, q->w, q->h,
                        r->x, r->y, r->w, r->h))
            return 1;
    }
    return 0;
}

static void sort_paint(void) {
    /* 插入排序：结构序（祖先先于后代）→ layer 升序 → z 升序 → id 升序
     * （02-C2.1 / 02-C3.2 显式平局键）。同父子树内先后由挂树结构决定，
     * 不再退化为扁平 layer/z/id 比较。 */
    for (int i = 1; i < paint_count; i++) {
        block *key = paint_list[i];
        int j = i - 1;
        while (j >= 0 && !paint_before(paint_list[j], key)) {
            paint_list[j + 1] = paint_list[j];
            j--;
        }
        paint_list[j + 1] = key;
    }
}

extern void ser_write(const char *s);
extern void ser_putc(char c);

/* anim.c 会话复位（gui_int.h 冻结清单之外的内部入口）。 */
extern void anim_reset(void);

static void ser_dec_u(uint32_t v) {
    char buf[12]; int n = 0;
    if (v == 0) { ser_write("0"); return; }
    while (v) { buf[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(buf[--n]);
}

/* A7.4 帧日志（默认关，`gui framelog on` 打开）：每帧一行
 *   FRAME t= n= px= dmg=<k>:x,y,w,h[;...] z=<min>,<max> clip=<k>:x,y,w,h[;...]
 * 只读 dmg[]/paint_px/z 快照，不改绘制与提交决策；关闭时仅一次 bool 判断。
 * 矩形一律规范化（w/h>0 由 dmg_add 保证）；每列表最多打 8 项，超出加 +N。 */
static int s_framelog = 0;
void gui_frame_log(int on) { s_framelog = on ? 1 : 0; }

#define FRAMELOG_RECT_MAX 8

static void framelog_rects(const char *tag, int n_total,
                           int (*get)(int, int *, int *, int *, int *)) {
    int k = n_total < FRAMELOG_RECT_MAX ? n_total : FRAMELOG_RECT_MAX;
    ser_write(tag); ser_dec_u((uint32_t)n_total); ser_write(":");
    for (int i = 0; i < k; i++) {
        int x = 0, y = 0, w = 0, h = 0;
        if (!get(i, &x, &y, &w, &h)) continue;
        if (i) ser_write(";");
        ser_dec_u((uint32_t)x); ser_write(",");
        ser_dec_u((uint32_t)y); ser_write(",");
        ser_dec_u((uint32_t)w); ser_write(",");
        ser_dec_u((uint32_t)h);
    }
    if (k == 0) ser_write("-");
    if (n_total > k) { ser_write("+"); ser_dec_u((uint32_t)(n_total - k)); }
    ser_write(" ");
}

static int framelog_get_dmg(int i, int *x, int *y, int *w, int *h) {
    if (i < 0 || i >= dmg_n) return 0;
    *x = dmg[i].x; *y = dmg[i].y; *w = dmg[i].w; *h = dmg[i].h;
    return 1;
}

static void framelog_dec(int v) {
    if (v < 0) { ser_write("-"); ser_dec_u((uint32_t)(-v)); }
    else       { ser_dec_u((uint32_t)v); }
}

static void frame_log_emit(int zmin, int zmax) {
    ser_write("FRAME t="); ser_dec_u(s_frames + 1);
    ser_write(" n="); ser_dec_u((uint32_t)dmg_n);
    ser_write(" px="); ser_dec_u(paint_px_count());
    ser_write(" ");
    framelog_rects("dmg=", dmg_n, framelog_get_dmg);
    ser_write("z="); framelog_dec(zmin); ser_write(","); framelog_dec(zmax);
    ser_write(" ");
    framelog_rects("clip=", (int)paint_clip_record_count(),
                   paint_clip_record_get);
    ser_write("\n");
}

static void dump_paint_order(void) {
    for (int i = 0; i < paint_count; i++) {
        block *b = paint_list[i];
        ser_write("DRAW_ORDER: seq="); ser_dec_u((uint32_t)i);
        ser_write(" id="); ser_dec_u(b->id);
        ser_write(" layer="); ser_dec_u(b->layer);
        ser_write(" z="); ser_dec_u((uint32_t)b->z);
        ser_write(" x="); ser_dec_u((uint32_t)b->x);
        ser_write(" y="); ser_dec_u((uint32_t)b->y);
        ser_write(" w="); ser_dec_u((uint32_t)b->w);
        ser_write(" h="); ser_dec_u((uint32_t)b->h);
        ser_write(" snap="); ser_dec_u((uint32_t)b->snap);
        ser_write("\n");
    }
}

/* DMG 串口转储：汇总行 DMG: rects=<n> area=<total>，逐条 DMG: rect i=.. x=..
 * y=.. w=.. h=..。area 与帧末 stat_note_frame 的口径一致（各矩形 w*h 求和，
 * 不做交叠去重）。 */
static void dump_damage(void) {
    uint32_t area = 0;
    ser_write("DMG: rects="); ser_dec_u((uint32_t)dmg_n);
    for (int i = 0; i < dmg_n; i++) {
        area += (uint32_t)(dmg[i].w * dmg[i].h);
        ser_write(" rect"); ser_dec_u((uint32_t)i);
        ser_write(" x="); ser_dec_u((uint32_t)dmg[i].x);
        ser_write(" y="); ser_dec_u((uint32_t)dmg[i].y);
        ser_write(" w="); ser_dec_u((uint32_t)dmg[i].w);
        ser_write(" h="); ser_dec_u((uint32_t)dmg[i].h);
    }
    ser_write(" area="); ser_dec_u(area);
    ser_write("\n");
}

/* ---- 统计 --------------------------------------------------------------- */

void stat_set_layout_nodes(uint32_t n) { s_layout_nodes = n; }
void stat_add_layout_nodes(uint32_t n)  { s_layout_nodes += n; }
void stat_note_double_commit(void)      { s_double_commit++; }

void stat_note_frame(uint64_t cycles, uint32_t rects, uint32_t area) {
    s_frame_cycles = cycles;
    s_damage_rects = rects;
    s_damage_area = area;
    uint32_t mhz = perf_mhz();
    /* freestanding 无 64 位除法：取低 32 位周期做 32 位换算。 */
    s_last_us = mhz ? (uint32_t)((uint32_t)cycles / mhz) : 0;
}

uint32_t stat_frames(void)          { return s_frames; }
uint32_t stat_layout_nodes(void)    { return s_layout_nodes; }
uint32_t stat_blocks_live(void)     { return btable_live(); }
uint32_t stat_blocks_leaked(void)   {
    uint32_t live = btable_live();
    uint32_t tree = tree_count_nodes();
    return live > tree ? live - tree : 0;
}
uint32_t stat_double_commit(void)    { return s_double_commit; }
uint32_t stat_damage_rects(void)     { return s_damage_rects; }
uint32_t stat_damage_area(void)      { return s_damage_area; }
uint64_t stat_frame_cycles(void)    { return s_frame_cycles; }
uint32_t stat_last_frame_us(void)   { return s_last_us; }

/* ---- 第 2a 轮：帧性能观测环形缓冲（只测量，不做优化） ------------------ */

#define PERF_RING 32
static uint32_t perf_on = 1;
static uint32_t perf_us[PERF_RING];
static uint32_t perf_area[PERF_RING];   /* 本帧 damage 合并区域覆盖像素数（触碰写像素估计） */
static uint32_t perf_rects[PERF_RING];  /* 本帧 damage 合并后区域数 */
static uint32_t perf_n, perf_head;

static void perf_record(uint32_t us, uint32_t area, uint32_t rects) {
    if (!perf_on) return;
    perf_us[perf_head] = us;
    perf_area[perf_head] = area;
    perf_rects[perf_head] = rects;
    perf_head = (perf_head + 1) % PERF_RING;
    if (perf_n < PERF_RING) perf_n++;
}

static uint32_t perf_sorted_us[PERF_RING];

static uint32_t perf_sort_us(void) {
    for (uint32_t i = 0; i < perf_n; i++) perf_sorted_us[i] = perf_us[i];
    for (uint32_t i = 1; i < perf_n; i++) {
        uint32_t key = perf_sorted_us[i];
        int j = (int)i - 1;
        while (j >= 0 && perf_sorted_us[j] > key) {
            perf_sorted_us[j + 1] = perf_sorted_us[j];
            j--;
        }
        perf_sorted_us[j + 1] = key;
    }
    return perf_n;
}

static int perf_eq(const char *a, const char *b) {
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == 0 && *b == 0;
}

void gui_perf_set(const char *op) {
    if (!op || !*op) { gui_perf_dump(); return; }
    if (perf_eq(op, "on"))    { perf_on = 1; return; }
    if (perf_eq(op, "off"))   { perf_on = 0; return; }
    if (perf_eq(op, "reset")) { perf_n = 0; perf_head = 0; perf_on = 1; surf_stage_reset(); return; }
}

void gui_perf_dump(void) {
    if (perf_n == 0) {
        ser_write("GUI:perf n=0\n");
        return;
    }
    uint32_t sum_us = 0, sum_area = 0, sum_rect = 0;
    for (uint32_t i = 0; i < perf_n; i++) {
        sum_us += perf_us[i]; sum_area += perf_area[i]; sum_rect += perf_rects[i];
    }
    uint32_t n = perf_sort_us();
    uint32_t avg_us = (uint32_t)(sum_us / n);
    uint32_t med_us = perf_sorted_us[n / 2];
    uint32_t p95_us = perf_sorted_us[(n * 95) / 100];
    uint32_t avg_area = (uint32_t)(sum_area / n);
    uint32_t avg_rect = (uint32_t)(sum_rect / n);
    ser_write("GUI:perf n="); ser_dec_u(n);
    ser_write(" us_avg="); ser_dec_u(avg_us);
    ser_write(" us_median="); ser_dec_u(med_us);
    ser_write(" us_p95="); ser_dec_u(p95_us);
    ser_write(" px_avg="); ser_dec_u(avg_area);
    ser_write(" rects_avg="); ser_dec_u(avg_rect);
    ser_write("\n");
}

/* ---- v2.90: 全局输入光标（caret）闪烁相位 ------------------------------ */
/* 100Hz 节拍下每 50 tick 翻转一次（0.5s 亮 / 0.5s 灭）；初始与按键后恒为
 * 可见相位（poke 重置），各输入控件只在可见相位绘制光标。相位翻转时由
 * gui_caret_targets_mark() 给当前带光标的控件打脏位，本帧重绘出/擦掉光标。 */
#define CARET_HALF_TICKS 50u
static uint32_t s_caret_t0;
static int      s_caret_on = 1;
static int      s_caret_init;

int  gui_caret_visible(void) { return s_caret_on; }
void gui_caret_poke(void) {
    s_caret_t0 = timer_ticks;
    s_caret_on = 1;
    s_caret_init = 1;
}
static void gui_caret_poll(void) {
    if (!s_caret_init) {
        s_caret_init = 1; s_caret_t0 = timer_ticks; s_caret_on = 1;
        return;
    }
    int on = (((timer_ticks - s_caret_t0) / CARET_HALF_TICKS) & 1u) == 0;
    if (on != s_caret_on) {
        s_caret_on = on;
        gui_caret_targets_mark();
    }
}

/* ---- 帧 ----------------------------------------------------------------- */

/* v2.93 纯位移复用判据：被拖窗口子树除窗口根自己的位置脏外，没有任何
 * 子块需要重排/重绘。动画或内容更新会置子块 dirty/snap，从而拒绝复用。 */
static int subtree_clean_for_move(block *b) {
    for (block *c = b->first_child; c; c = c->next_sibling) {
        if (c->snap || c->dirty_paint || c->dirty_layout || c->move_only) return 0;
        if (!subtree_clean_for_move(c)) return 0;
    }
    return 1;
}

void gui_frame(void) {
    if (timer_ticks == s_last_tick) {
        stat_note_double_commit();
        return;
    }
    s_last_tick = timer_ticks;

    /* v2.90 caret 相位：在快照/损伤收集之前翻转并标脏，本帧即重绘光标态。 */
    gui_caret_poll();

    uint64_t t0 = perf_now();
    uint64_t tl0 = t0;

    paint_count = 0;
    collect(gui_root_block());
    sort_paint();

    /* 布局清位前先快照本帧脏块；布局阶段会清 dirty_layout，绘制以快照为准。 */
    for (int i = 0; i < paint_count; i++)
        paint_list[i]->snap =
            (paint_list[i]->dirty_layout || paint_list[i]->dirty_paint) ? 1 : 0;

    /* 仪表纠正：DRAW_ORDER 转储必须在 snap 快照之后（此前在快照前调用，
     * snap 恒为 0；帧末 442–443 又统一清零，读数失真）。 */
    if (s_probe_order_dump) dump_paint_order();

    /* 动画节拍：tick 推进在布局前；布局后、绘制前把当前帧值写回块几何。
     * 动画期间该块几何以动画帧为准，不参与父级重排纠正。 */
    anim_tick(16);
    layout_run();
    anim_apply_walk(gui_root_block());
    {
        uint64_t tl1 = perf_now();
        uint32_t mhz_l = perf_mhz();
        surf_stage_record(6,   /* STAGE_LAYOUT (render_surf.c enum) */
            mhz_l ? (uint32_t)((uint32_t)(tl1 - tl0) / mhz_l) : 0);
    }

    /* rAF 等价物：布局/动画帧值落定后、损伤收集前回调；回调写回的几何
     * 参与本帧损伤收集与重合成（与 anim_apply 同一时机口径）。 */
    gui_frame_cb_tick();

    /* v2.93：纯位移窗口核验。必须在 damage 收集清 has_old 之前完成。 */
    for (int i = 0; i < paint_count; i++) {
        block *b = paint_list[i];
        b->move_ok = 0;
        if (!b->move_only) continue;
        int ok = b->parent && b->parent->kind == BLK_ROOT &&
                 b->has_old && b->old_w == b->w && b->old_h == b->h &&
                 b->w > 0 && b->h > 0 && subtree_clean_for_move(b);
        b->move_ok = ok ? 1 : 0;
    }

    dmg_reset();
    paint_begin_frame();
    paint_px_reset();
    paint_clip_record_reset();

    struct render_be *be = con_backend();

    /* 第一遍：收集脏块子树包围盒，合并成 damage 链表。
     * 移动损伤 = 旧子树包围盒 ∪ 新子树包围盒（遍历子树取绝对坐标并集，
     * 含逃逸子块与阴影外扩边）；子树随父刚性平移，旧包围盒由新包围盒按
     * 父块位移回推。OVF_VISIBLE 子块脏区并入父块，旧位置由父底色补齐。 */
    for (int i = 0; i < paint_count; i++) {
        block *b = paint_list[i];
        if (!b->snap) continue;
        int x0 = disp_w(), y0 = disp_h(), x1 = 0, y1 = 0;
        subtree_bbox(b, &x0, &y0, &x1, &y1);
        if (b->has_old) {
            int dx = b->old_x - b->x, dy = b->old_y - b->y;
            /* 平移：子树随父刚性移动时，旧包围盒 = 新包围盒按父位移回推。 */
            dmg_add_pad(x0 + dx, y0 + dy, x1 - x0, y1 - y0);
            /* 缩放：宽高同时改变，旧右/下缘不能由平移后的新包围盒覆盖；
             * 旧块矩形（旧 x/y/w/h）直接并入损伤，旧几何边缘才不残留。 */
            dmg_add_pad(b->old_x, b->old_y, b->old_w, b->old_h);
            b->has_old = 0;
        }
        dmg_add_pad(x0, y0, x1 - x0, y1 - y0);
        if (b->overflow == OVF_VISIBLE && b->parent)
            dmg_add_pad(b->parent->x, b->parent->y,
                        b->parent->w, b->parent->h);
    }
    dmg_coalesce();

    /* v2.95：本帧零损伤（静态帧）时整窗跳过玻璃采样/模糊/高光——影子缓冲里
     * 保留的是上一帧已合成的玻璃像素，body 与背景均未变，重算结果逐像素相同；
     * 下一帧出现损伤时再全窗重算。避免静态桌面每帧白付全分辨率玻璃开销。 */
    int frame_static = (dmg_n == 0);

    /* v2.90：静止光标且本帧损伤不碰箭头矩形时，整帧跳过 hide/show——否则
     * 每帧擦除再重画箭头，host 采样下静止指针也会持续闪烁（#闪烁）。 */
    int cur_skip = 0;
    {
        int cx, cy, cw, ch;
        if (be && be->mouse_cursor_hide && be->mouse_cursor_show &&
            be->mouse_cursor_still && be->mouse_cursor_still(&cx, &cy, &cw, &ch)) {
            cur_skip = 1;
            for (int r = 0; r < dmg_n; r++) {
                if (dmg[r].x < cx + cw && dmg[r].x + dmg[r].w > cx &&
                    dmg[r].y < cy + ch && dmg[r].y + dmg[r].h > cy) {
                    cur_skip = 0;
                    break;
                }
            }
        }
    }
    /* 帧前 hide：先把光标存底还原，本帧新内容画在干净底色上；箭头在 dmg
     * 矩形回拷之后由 show 重画（#229）。hide/show 分别计时，求和记 cursor 阶段。 */
    uint64_t th0 = perf_now();
    uint32_t cur_hide_us = 0;
    if (be && be->mouse_cursor_hide && !cur_skip) be->mouse_cursor_hide();
    {
        uint32_t mhz_ch = perf_mhz();
        cur_hide_us = mhz_ch ? (uint32_t)((uint32_t)(perf_now() - th0) / mhz_ch) : 0;
    }

    int shadow = s_shadow_ready;
    if (shadow) vbe24_shadow_sink(1);

    /* A.4 输入合帧：本帧待提交事件合并计数（同 tick 多次输入只一次提交）。 */
    surf_frame_counters_reset();
    surf_frame_commit_events();
    if (dmg_n == 0) surf_note_idle_frame();

    /* 顶层窗口根（root 直接子层），有序去重，供离屏 surface 合成与遮挡跳过。 */
    block *roots[GUI_PAINT_MAX]; int rn = 0;
    int root_dirty[GUI_PAINT_MAX];
    int root_reuse[GUI_PAINT_MAX];
    for (int i = 0; i < paint_count; i++) {
        block *r = top_root_of(paint_list[i]);
        if (!r || r == gui_root_block()) continue;
        int dup = -1;
        for (int k = 0; k < rn; k++) if (roots[k] == r) { dup = k; break; }
        if (dup < 0) {
            dup = rn++;
            roots[dup] = r;
            root_dirty[dup] = 0;
            root_reuse[dup] = 0;
        }
        if (paint_list[i]->snap) root_dirty[dup] = 1;
        if (r->move_ok) root_reuse[dup] = 1;
    }

    /* A.5 背景缓存：命中则先把缓存背景恢复进各损伤矩形；未命中用主题底色兜底。 */
    int bg_ok = bgcache_valid();
    if (!bg_ok) surf_note_bg_miss();
    for (int r = 0; r < dmg_n; r++) {
        if (bg_ok) bgcache_restore(vbe24_shadow_ptr(), vbe24_shadow_pitch_get(),
                                   dmg[r].x, dmg[r].y, dmg[r].w, dmg[r].h);
        else gui_fill_rect(dmg[r].x, dmg[r].y, dmg[r].w, dmg[r].h,
                           gui_active_style()->bg);
    }

    /* B 玻璃：按窗槽位快照背景。时机下移到本窗自己上屏之前、下层（前序窗）
     * 已 blit 进后台缓冲之后——在合成循环里逐窗 capture，避免读到本窗自身面板。 */
    block *glass_roots[GUI_PAINT_MAX]; int gn = 0;

    uint64_t tc0 = perf_now();

    /* A.1 合成器：脏窗口先画进自己的离屏 surface，再按 layer/z 合成进后台缓冲；
     * 干净窗口直接复用上帧 surface 合成。surface 分配失败降级 legacy 直画。
     * A.3 被更高层不透明窗口完全覆盖的窗口跳过合成（计数 occl）。 */
    block *surf_roots[GUI_PAINT_MAX]; int sr_n = 0;
    for (int ri = 0; ri < rn; ri++) {
        block *r = roots[ri];
        if (!r->visible) continue;
        /* 半透明/玻璃根不参与遮挡跳过；仅更高层不透明实底窗可完全覆盖之。 */
        if (!(r->alpha && r->alpha < 255) &&
            later_opaque_covers(r, roots, rn)) {
            surf_note_occl_window();
            continue;
        }
        /* 本窗上屏前快照背景：前序窗已合成进后台，本窗面板尚未写入。
         * 静态帧（零损伤）不采背景，玻璃在帧后处理一并跳过。
         * 任务栏（ROLE_TASKBAR）是不透明 chrome 条，不是浮层窗口：v2.95.0 修
         * “任务栏顶灰白条”——玻璃后处理对它做 blend(body,back,8,2) 会把条身
         * 压成 343441、顶缘 band+镜面高光再把顶部 5 行提成 666670。 */
        if (!frame_static && glass_enabled() && r->st.role_bg != ROLE_TASKBAR &&
            glass_capture(r)) glass_roots[gn++] = r;
        uint32_t pitch = 0;
        /* 声明圆角的顶层浮层（开始菜单等）不走离屏 surface：surface 清底是
         * 不透明面板色，圆角外的像素会留下一个方形底色块覆盖下层；让它们
         * 走 legacy 直画路径，圆角外透出已恢复的底层桌面。 */
        int r4[4]; gui_block_radii(r, r4);
        int rounded_root = r4[0] || r4[1] || r4[2] || r4[3];
        uint8_t *buf = (surf_enabled() && !rounded_root) ?
            surf_acquire(r->id, r->w, r->h, &pitch) : 0;
        if (buf) {
            surf_note_surf();
            /* 纯位移且已有有效 surface：窗口内容一像素未变，只做像素搬运，
             * 不整窗重绘；玻璃/动画/子块更新已在上方判据中排除。 */
            /* 玻璃后处理读的是本帧 shadow 上刚 blit 的窗口本体，并重新采样
             * 新位置的模糊背景；surface 里保存的是绘制阶段本体，不含玻璃
             * 像素，因此玻璃开启时复用同样正确，且旧背景不会残留。 */
            int reuse_buf = root_reuse[ri] &&
                            surf_is_valid(r->id, r->w, r->h);
            if (reuse_buf) g_surf_reuse++;
            /* 先把离屏目标指到本窗持久 buf：脏窗随后重画；干净窗复用上帧 buf，
             * blit 前重新 target，避免 g_surf=0 拷空（T-03 第①步）。 */
            vbe24_surf_target(buf, pitch, r->x, r->y, r->w, r->h);
            if (root_dirty[ri] && !reuse_buf) {
                paint_begin_frame();
                gui_fill_rect(r->x, r->y, r->w, r->h,
                              gui_active_style()->panel);
                paint_node(r);
            }
            surf_mark_valid(r->id);
            surf_roots[sr_n++] = r;
            /* 按 damage 矩形把 surface 合成进后台缓冲。 */
            for (int rc = 0; rc < dmg_n; rc++) {
                int cx0 = dmg[rc].x, cy0 = dmg[rc].y;
                int cx1 = cx0 + dmg[rc].w, cy1 = cy0 + dmg[rc].h;
                int sx = cx0 > r->x ? cx0 - r->x : 0;
                int sy = cy0 > r->y ? cy0 - r->y : 0;
                int ex = cx1 < r->x + r->w ? cx1 - r->x : (int)r->w;
                int ey = cy1 < r->y + r->h ? cy1 - r->y : (int)r->h;
                if (ex <= sx || ey <= sy) continue;
                vbe24_surf_blit_to_back(sx, sy, ex - sx, ey - sy,
                                        r->x + sx, r->y + sy);
            }
            vbe24_surf_off();   /* 必须在 blit 循环之后：off 会清 g_surf，提前清则拷空 */
        } else if (surf_enabled() && !rounded_root) {
            surf_note_deg();
        }
    }

    /* surface 已合成的根不再走 legacy 直画；其余根按 damage 矩形逐节点重合成。 */
    for (int r = 0; r < dmg_n; r++) {
        int rx0 = dmg[r].x, ry0 = dmg[r].y;
        int rx1 = rx0 + dmg[r].w, ry1 = ry0 + dmg[r].h;
        paint_begin_frame();
        paint_clip_push_rect(rx0, ry0, dmg[r].w, dmg[r].h);
        if (dmg[r].w <= 0 || dmg[r].h <= 0) {
            ser_write("GUI:warn coveredskip rect=");
            ser_dec_u(rx0); ser_write(","); ser_dec_u(ry0);
            ser_write(","); ser_dec_u(dmg[r].w);
            ser_write(","); ser_dec_u(dmg[r].h); ser_write("\n");
            paint_begin_frame();
            continue;
        }
        for (int i = 0; i < paint_count; i++) {
            block *b = paint_list[i];
            if (b->x >= rx1 || b->x + b->w <= rx0 ||
                b->y >= ry1 || b->y + b->h <= ry0) continue;
            block *br = top_root_of(b);
            int in_surf = 0;
            for (int k = 0; k < sr_n; k++)
                if (surf_roots[k] == br) { in_surf = 1; break; }
            if (in_surf) continue;
            /* 降级直画：damage 口再交窗口根矩形，避免子块越出本窗溢到邻窗。 */
            paint_clip_push_window(br->x, br->y, br->w, br->h);
            paint_node_body_clipped(b);
            paint_clip_pop_window();
        }
        paint_begin_frame();
    }

    uint64_t tc1 = perf_now();
    {
        uint32_t mhz = perf_mhz();
        surf_stage_record(4, mhz ? (uint32_t)((uint32_t)(tc1 - tc0) / mhz) : 0);
    }

    /* B 玻璃后处理：折射 / 模糊 / 高光 / 合成回窗口（全窗口、全分辨率）。
     * 静态帧零损伤：影子保留上一帧玻璃像素，整段跳过，不在此重算。 */
    if (!frame_static && glass_enabled())
        for (int k = 0; k < gn; k++) glass_apply(glass_roots[k]);

    /* 背景缓存快照：本帧背景层已合成，供下一帧命中。 */
    if (shadow && bgcache_valid() == 0)
        bgcache_snapshot(vbe24_shadow_ptr(), vbe24_shadow_pitch_get());

    /* 帧末统一清本帧绘制过节点的脏位；矩形循环内不清，避免后续矩形/节点
     * 被自己的过滤条件误跳过。 */
    for (int i = 0; i < paint_count; i++) {
        paint_list[i]->dirty_paint = 0;
        paint_list[i]->snap = 0;
        paint_list[i]->move_only = 0;
        paint_list[i]->move_ok = 0;
    }

    /* 影子 → LFB：只回拷本帧损伤矩形，不整屏拷贝。换页前等垂直回扫窗口；
     * 端口状态读不到（无 VGA 回扫寄存器）则走固定节拍降级。 */
    if (shadow) {
        vbe24_shadow_sink(0);
        uint64_t tp0 = perf_now();
        if (vbe24_wait_retrace()) surf_note_present_retrace();
        else                      surf_note_present_fallback();
        for (int r = 0; r < dmg_n; r++)
            vbe24_shadow_blit_rect(dmg[r].x, dmg[r].y, dmg[r].w, dmg[r].h);
        uint64_t tp1 = perf_now();
        uint32_t mhz = perf_mhz();
        surf_stage_record(5, mhz ? (uint32_t)((uint32_t)(tp1 - tp0) / mhz) : 0);
    }

    /* 帧后 show：dmg 矩形已先到 LFB，再重采影子底色、画箭头、仅回拷箭头矩形，
     * 箭头不会被后续 dmg blit 切角；静止帧底色也取最新影子，不自延旧存底（#229）。 */
    uint64_t ts0 = perf_now();
    if (be && be->mouse_cursor_show && !cur_skip) be->mouse_cursor_show();
    {
        uint32_t mhz_cs = perf_mhz();
        uint32_t cur_show_us = mhz_cs ? (uint32_t)((uint32_t)(perf_now() - ts0) / mhz_cs) : 0;
        surf_stage_record(7,   /* STAGE_CURSOR (render_surf.c enum) */
            cur_hide_us + cur_show_us);
    }

    uint64_t t1 = perf_now();

    uint32_t area = 0;
    for (int i = 0; i < dmg_n; i++) area += (uint32_t)(dmg[i].w * dmg[i].h);
    stat_note_frame(t1 - t0, (uint32_t)dmg_n, area);
    perf_record(s_last_us, stat_damage_area(), stat_damage_rects());
    if (s_probe_dmg_dump) dump_damage();

    if (s_framelog) {
        int zmin = 0, zmax = 0, zseen = 0;
        for (int i = 0; i < paint_count; i++) {
            block *b = paint_list[i];
            if (!b->snap) continue;
            if (!zseen || b->z < zmin) zmin = b->z;
            if (!zseen || b->z > zmax) zmax = b->z;
            zseen = 1;
        }
        frame_log_emit(zmin, zmax);
    }

    uint32_t seq = s_frames;
    if (seq == 0) {
        /* 首帧全量合成打点：验收首帧 ≤8ms；frame_us 别名供测量器直取。 */
        ser_write("GUI:frame first=1 us="); ser_dec_u(s_last_us);
        ser_write(" rects="); ser_dec_u((uint32_t)dmg_n);
        ser_write(" area="); ser_dec_u(area);
        ser_write(" frame_us="); ser_dec_u(s_last_us);
        ser_write("\n");
    } else if (seq % 30 == 0) {
        ser_write("GUI:frame n="); ser_dec_u(seq + 1);
        ser_write(" us="); ser_dec_u(s_last_us);
        ser_write("\n");
    }
    s_frames++;

    gui_tbar_probe_frame();
    surf_canary_scan();
    surf_frame_stat_line();
    gui_settings_frame_tick();
    gui_presence_sweep();
}

static void mark_all_paint(block *b) {
    if (!b) return;
    b->dirty_paint = 1;
    b->snap = 1;
    for (block *c = b->first_child; c; c = c->next_sibling)
        mark_all_paint(c);
}

/* 运行期打开组件：建块后显式 layout_run 会清掉 dirty_layout；这里把整棵
 * 新子树标脏，确保下一帧快照命中并整组重绘（否则叶子落在干净帧上不绘制）。 */
static void mark_subtree_paint(block *b) {
    if (!b) return;
    b->dirty_paint = 1;
    /* 帧后回调（anim_apply / rAF 槽）在快照之后标脏：同步置 snap，否则本帧
     * 损伤收集按快照跳过该块，新几何/新文本不进重合成（同 mark_all_paint 口径）。 */
    b->snap = 1;
    for (block *c = b->first_child; c; c = c->next_sibling)
        mark_subtree_paint(c);
}

/* 多实例瓦片摆放：第 idx 个实例按 body 宽度横排铺满一行，换行列另起一行，
 * 越下缘回卷左上角。只改几何/摆放，不触碰实例数据。纵向不错开（同行对齐）。 */
void ui_cascade_place(block *b, int idx, int w, int h, int gap) {
    if (!b) return;
    block *root = gui_root_block();
    int Rw = root && root->w ? root->w : disp_w();
    int Rh = root && root->h ? root->h : disp_h();
    const int M = 8;
    int avail_h = Rh - 40;   /* 任务栏带 + 安全边距，不压任务栏 */
    int cols = (Rw - 2 * M + gap) / (w + gap);
    if (cols < 1) cols = 1;
    int col = idx % cols;
    int row = idx / cols;
    int x = M + col * (w + gap);
    int y = M + row * (h + gap);
    if (x + w > Rw - M) { x = Rw - M - w; if (x < M) x = M; }
    if (y + h > avail_h) { x = M; y = M; }
    /* 级联摆放只写声明位置属性，绝对几何交下一帧 layout 落（R1.1）。 */
    gui_set_pos(b, x, y);
}

/* 同层当前最大 z。02-C2.2 / 02-C2.3：本函数只允许在两个 z 赋值入口内被读取——
 * ui_z_front()（新建实例挂树时取一次）与 gui_raise_to_front()（抬块单点置 z）；
 * 组件回调禁止各自调用它来赋值。 */
int32_t layer_max_z(uint16_t layer) {
    int32_t maxz = -1;
    for (uint32_t i = 1; i <= btable_capacity(); i++) {
        block *q = btable_get(i);
        if (q && q->layer == layer && q->z > maxz) maxz = q->z;
    }
    return maxz;
}

/* z 合法来源 (c)：新建实例挂树后调一次，取本层当前最大 z + 1，只赋这一个块，
 * 不重排同层其他块。新窗口首次出现即位于本层最前；再开一个窗口同理取新 max+1，
 * 永远在后开者之上，无需任何全量重排。 */
void ui_z_front(block *b) {
    if (!b) return;
    b->z = layer_max_z(b->layer) + 1;
}

/* 标脏「子树 b ∪ 与矩形 r 相交的同层兄弟」：开/关面板时，被它遮挡或
 * 释放出的旧像素都要由兄弟/背景在同一帧补齐，避免重叠区穿模或残影。 */
void gui_mark_dirty_union(block *b, int x, int y, int w, int h) {
    mark_subtree_paint(b);
    uint16_t layer = b ? b->layer : LAYER_WORK;
    for (uint32_t i = 1; i <= btable_capacity(); i++) {
        block *q = btable_get(i);
        if (!q || q == b || q->layer != layer) continue;
        if (rects_overlap(x, y, w, h, q->x, q->y, q->w, q->h))
            mark_subtree_paint(q);
    }
}

void gui_mark_dirty(block_id id) {
    /* 根块是静态节点（id=ROOT_ID=1000），不在块表范围内，btable_get 返回 0；
     * 直接查表会让"标脏根"静默失效（菜单关闭后整块旧像素残留）。 */
    block *b = btable_get(id);
    if (!b && gui_root_block() && gui_root_block()->id == id) b = gui_root_block();
    mark_subtree_paint(b);
}

/* 抬到最前（z 合法来源 b）：先缓存父节点（detach 会清空 b->parent），摘挂回
 * 同一父链末尾；只对被抬块单点置 z = 同层当前最大 z + 1，不重排其他块的 z
 * （02-C2.2，A4：除目标块外其余块 z 不变）；整树标脏——面板矩形与其遮挡兄弟
 * 矩形的并集都要重绘，避免旧像素穿模残留。父节点缓存错误会导致块脱离树不再绘制。 */
void gui_raise_to_front(block_id id) {
    block *b = btable_get(id);
    if (!b && gui_root_block() && gui_root_block()->id == id) b = gui_root_block();
    if (!b) return;
    block *p = b->parent;
    if (p) { tree_detach(b); tree_attach(p, b); }
    b->z = layer_max_z(b->layer) + 1;
    mark_all_paint(gui_root_block());
}

/* 强制下一帧提交：同 tick 内连续 gui_frame() 会被双提交门控判为重复，
 * 运行期切档位后需要拆掉该门控，否则切换结果不重绘。 */
void gui_force_next_frame(void) { s_last_tick = 0; }

/* 切主题：换活动令牌后整树标脏重绘（不做局部配色残留）。 */
void gui_theme_set(enum gui_token t) {
    gui_set_token(t);
    bgcache_invalidate();
    mark_all_paint(gui_root_block());
}

/* B12: 整树标脏重绘的对外包装（mark_all_paint 为 compose 内部静态函数）。
 * 与 gui_theme_set 同口径：桌面组件量小，首版整树一帧重绘，不做局部 damage 收窄。 */
void gui_repaint_all(void) {
    mark_all_paint(gui_root_block());
}

/* Presence 回收：标 leaving 的块存活一帧（leaving 帧计数），
 * 下一帧末尾归还块表空闲链；计数到 2 才真正回收。 */
void gui_presence_sweep(void) {
    for (uint32_t id = 1; id <= btable_capacity(); id++) {
        block *b = btable_get(id);
        if (!b || !b->leaving) continue;
        if (b->leaving >= 2) {
            surf_invalidate(b->id);
            b->parent = b->first_child = b->next_sibling = 0;
            btable_free(b);
        } else {
            b->leaving++;
        }
    }
}

static void gui_reset_common(int keep_ce) {
    if (keep_ce) tree_reset_keep_ce();
    else         tree_reset();
    anim_reset();
    gui_frame_cb_reset();
    dmg_reset();
    s_frames = 0; s_layout_nodes = 0; s_double_commit = 0;
    s_damage_rects = 0; s_damage_area = 0;
    s_frame_cycles = 0; s_last_us = 0;
    s_last_tick = 0;
}

void gui_reset(void) { gui_reset_common(0); }

/* gui_begin 会话重建专用：保留控制台阶段已提交的 CE 声明子树（见 tree.c）。 */
void gui_reset_keep_ce(void) { gui_reset_common(1); }

void gui_begin(void) {
    /* v2.80 hotfix: 组件/画布先收摊（画布页池按块持有，不关会跨会话泄漏，
     * 第二次建画布直接失败），再清输入态与 chrome 静态句柄，最后重建块表。 */
    gui_canvas_close_all();
    gui_notepad_close();
    gui_filemgr_close();
    gui_images_close();
    gui_browser_close();
    gui_settings_close();
    gui_term_reset();
    ib_reset();
    gui_input_reset();
    /* 跨会话清残留按键 / 半包 / 积压滚轮：与 GUI 输入态在同一处一起复位，
     * 避免上一轮的 sticky 按键或拖拽捕获带进新一轮桌面。保留绝对落点。 */
    mouse_state_reset();
    gui_chrome_reset();
    gui_reset_keep_ce();
    gfx24_clear(gui_active_style()->bg);
    /* 影子缓冲在会话开始（帧计时之外）一次性分配并与首屏对齐；避免把
     * 1.44MB 堆零写/种子拷计入首帧/拖帧的 frame_us 测量窗口。分配失败
     * 后 s_shadow_ready=0，回退 legacy 直写 LFB，行为同基线。 */
    vbe24_shadow_init();
    s_shadow_ready = vbe24_shadow_mode() != 0;
    surf_session_reset();
    bgcache_init();
    glass_session_reset();
    block *root = gui_root_block();
    root->x = 0; root->y = 0;
    root->w = disp_w(); root->h = disp_h();
    root->dirty_layout = 1;
}

void gui_end(void) {
    /* 退出桌面边界：先清 GUI 拖拽/捕获/焦点/退出请求态，再清鼠标驱动会话态
     * （残留按键 / 半包 / 滚轮），两边一起清，避免半清把 sticky 态留给下一轮。 */
    gui_input_reset();
    mouse_state_reset();
    gui_reset();
}
