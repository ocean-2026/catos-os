/*
 * anim.c -- cap2 固定缓动动画：16ms tick 预生成帧表 + 6 属性独立插值 + 可中断。
 *
 * 口径（规格 cap2 §B）：
 *   - 7 种缓动：1 linear / 2 in / 3 out / 4 inout / 5 out-back /
 *     6 in-back / 7 step；0 = none（零开销，像素不变）。
 *   - 时长档 48/96/144/192/288 ms；帧表按 19 帧上限预生成，整数千分比，
 *     过冲 / 回弹允许帧值越出 0..1000，但末帧必须精确落 1000。
 *   - anim_mask 8 属性各自独立：bit0 x / bit1 y / bit2 w / bit3 h /
 *     bit4 alpha / bit5 elevation（elevation 整档取最近档）/
 *     bit6 scroll_y / bit7 scroll_x（OVF_SCROLL 视口内偏移）。
 *   - 可中断：新目标到来时 anim_kick 接管，起点 = 当前帧值；到点精确落目标，
 *     无残帧。anim_ms==0 时本模块零开销。
 *   - reduced_motion 全局开关：开启后所有动画一帧直达目标。
 *
 * v2.87 内容动画（从"盒子变形"到"内容演出"）：
 *   - 进入起点（anim_flags）：ENTER_Y 起点 y = 目标 y + anim_dy（子块上浮入位）；
 *     ENTER_A 起点 alpha = anim_a0（从透明淡入；0 视作 1，因 block.alpha==0 在
 *     paint 链里表示"未声明≡255"，写 0 会被当成不透明）。
 *   - 逐子延迟（anim_stagger，16ms 步进）：容器声明后，第 i 个直接子块的槽
 *     带 delay = i * stagger * 16 ms；延迟期不动 elapsed、只落一次起始帧
 *     （ANIM_F_HELD，之后不重复标脏），延迟扣完余量转进 elapsed（无累计误差）。
 *   - 编排入口 anim_kick_walk(root)：提交/建块后对整棵树 DFS 一次建档；
 *     槽满时排不上的子块不建档、直接落在终态（不抢占已建档兄弟）。
 *
 * 实现约束：整数运算，无浮点 / SSE；槽表与帧表总体积 < 2 KiB。
 */
#include "gui/block.h"
#include "gui_int.h"

#define ANIM_SLOTS   16
#define ANIM_MAX_IDX 18
#define ANIM_ELEV_MAX 5

/* 内容动画位（anim_flags） */
#define ANIM_F_Y    0x01        /* ENTER_Y：起点 sy = ty + dy */
#define ANIM_F_A    0x02        /* ENTER_A：起点 sa = a0 */
#define ANIM_F_HELD 0x04        /* 延迟期已落过起始帧（内部位） */
/* anim_mask 高两位 */
#define ANIM_MK_SCY 0x40        /* bit6 scroll_y */
#define ANIM_MK_SCX 0x80        /* bit7 scroll_x */

typedef struct {
    block_id  id;
    uint16_t  ms;
    uint16_t  elapsed;
    uint16_t  delay;            /* 剩余延迟 ms（stagger）；>0 时 elapsed 不推进 */
    uint8_t   ease, mask;
    uint8_t   active;
    uint8_t   pending;          /* 目标待布局后首次 apply 采集 */
    uint8_t   flags, a0;        /* ENTER_* 位 / 起始 alpha */
    int16_t   dy;               /* ENTER_Y 起始偏移 px */
    int16_t   ssx, tsx, ssy, tsy;   /* scroll 起止（mask bit6/7） */
    int32_t   sx, sy, sw, sh;  /* 起始几何（当前帧值） */
    int32_t   tx, ty, tw, th;  /* 目标几何（布局结果） */
    uint8_t   sa, ta, se, te;   /* 起始 / 目标 alpha、elevation */
} anim_slot_t;

static anim_slot_t slots[ANIM_SLOTS];
static uint8_t     reduced_motion;
static int16_t     ease_tab[8][ANIM_MAX_IDX + 1];
static int         tab_built;

/* ---- 帧表：千分比曲线，启动期一次性预生成 -------------------------------- */

static void build_table(void) {
    if (tab_built) return;
    for (int i = 0; i <= ANIM_MAX_IDX; i++) {
        int t  = i * 1000 / ANIM_MAX_IDX;      /* 0..1000 */
        int u  = t - 1000;                     /* -1000..0 */
        int t2 = t * t / 1000;
        int u2 = u * u / 1000;
        int u3 = u * u * u / 1000000;
        ease_tab[1][i] = (int16_t)t;
        ease_tab[2][i] = (int16_t)t2;
        ease_tab[3][i] = (int16_t)(1000 - u2);
        ease_tab[4][i] = (int16_t)(t < 500 ? 2 * t2 : 1000 - 2 * u2);
        /* out-back / in-back：c1=1.702，c3=2.703（千分比系数）。 */
        ease_tab[5][i] = (int16_t)(1000 + 2703 * u3 / 1000 + 1702 * u2 / 1000);
        ease_tab[6][i] = (int16_t)(2703 * u3 / 1000 + 1702 * u2 / 1000);
        ease_tab[7][i] = (int16_t)(i == ANIM_MAX_IDX ? 1000 : 0);
    }
    tab_built = 1;
}

/* ---- 槽位 --------------------------------------------------------------- */

static anim_slot_t *find_slot(block_id id, int alloc) {
    for (int i = 0; i < ANIM_SLOTS; i++)
        if (slots[i].active && slots[i].id == id) return &slots[i];
    if (!alloc) return 0;
    for (int i = 0; i < ANIM_SLOTS; i++)
        if (!slots[i].active) return &slots[i];
    /* 槽满：覆写已推进最久的一条（可中断语义下旧动画直接让位）。 */
    anim_slot_t *old = &slots[0];
    for (int i = 1; i < ANIM_SLOTS; i++)
        if (slots[i].elapsed > old->elapsed) old = &slots[i];
    return old;
}

static int32_t lerp_i(int32_t s, int32_t t, int v1000) {
    int32_t diff = t - s;
    return s + diff * v1000 / 1000;
}

void anim_kick_ex(block *b, uint16_t delay_ms) {
    if (!b) return;
    /* 0 = 无动画；未声明动画属性时零开销，不建档。 */
    if (!b->anim_ms || !b->anim_mask || b->anim_ease == 0) return;
    if (reduced_motion) return;                 /* 直达目标，不建档 */
    anim_slot_t *s = find_slot(b->id, 1);
    if (!s) return;
    s->id      = b->id;
    s->active  = 1;
    s->pending = 1;
    s->ms      = b->anim_ms;
    s->elapsed = 0;
    s->delay   = delay_ms;
    s->ease    = b->anim_ease > 7 ? 7 : b->anim_ease;
    s->mask    = b->anim_mask;
    s->flags   = (uint8_t)(b->anim_flags & (ANIM_F_Y | ANIM_F_A));
    s->a0      = b->anim_a0;
    s->dy      = b->anim_dy;
    /* 起点 = 当前帧值（可中断接管：不从旧动画半途卡死）。 */
    s->sx = b->x; s->sy = b->y; s->sw = b->w; s->sh = b->h;
    s->sa = b->alpha ? b->alpha : 255;
    s->se = b->elevation;
    s->ssx = b->anim_scx; s->tsx = b->scroll_x;
    s->ssy = b->anim_scy; s->tsy = b->scroll_y;
}

void anim_kick(block *b) { anim_kick_ex(b, 0); }

int anim_slot_free(void) {
    int n = 0;
    for (int i = 0; i < ANIM_SLOTS; i++)
        if (!slots[i].active) n++;
    return n;
}

void anim_cancel(block_id id) {
    for (int i = 0; i < ANIM_SLOTS; i++)
        if (slots[i].active && slots[i].id == id) slots[i].active = 0;
}

/* DFS 编排：自身按 anim_ms 建档（delay 继承自父容器 stagger），再管孩子。
 * 槽满时（无空闲且本块尚无槽）不建档 —— 让该块直接留在布局终态，不去
 * 抢占已建档兄弟的槽（溢出行为确定性、可断言）。 */
static void kick_walk(block *b, uint16_t delay_ms) {
    if (!b) return;
    if (b->anim_ms > 0 && b->anim_mask != 0 && b->anim_ease != 0) {
        if (find_slot(b->id, 0) || anim_slot_free() > 0)
            anim_kick_ex(b, delay_ms);
    }
    int i = 0;
    for (block *c = b->first_child; c; c = c->next_sibling, i++) {
        uint16_t cd = delay_ms;
        if (b->anim_stagger > 0) {
            uint32_t dd = (uint32_t)i * (uint32_t)b->anim_stagger * 16u + delay_ms;
            cd = dd > 60000u ? (uint16_t)60000u : (uint16_t)dd;
        }
        kick_walk(c, cd);
    }
}

void anim_kick_walk(block *root) {
    if (!root || reduced_motion) return;
    kick_walk(root, 0);
}

void anim_tick(uint16_t dt_ms) {
    if (reduced_motion) return;
    build_table();
    for (int i = 0; i < ANIM_SLOTS; i++) {
        uint16_t dt = dt_ms;
        if (!slots[i].active) continue;
        if (slots[i].delay) {
            if (slots[i].delay > dt) { slots[i].delay -= dt; continue; }
            dt = (uint16_t)(dt - slots[i].delay);
            slots[i].delay = 0;
        }
        uint32_t e = (uint32_t)slots[i].elapsed + dt;
        slots[i].elapsed = e > 65535 ? 65535 : (uint16_t)e;
    }
}

/* 把千分比帧值 v 落到块属性上（v=0 即起始帧）。 */
static void anim_pose(block *b, anim_slot_t *s, int v) {
    if (s->mask & 1)  b->x = lerp_i(s->sx, s->tx, v);
    if (s->mask & 2)  b->y = lerp_i(s->sy, s->ty, v);
    if (s->mask & 4)  b->w = lerp_i(s->sw, s->tw, v);
    if (s->mask & 8)  b->h = lerp_i(s->sh, s->th, v);
    if (s->mask & 16) {
        /* alpha 下限 1：block.alpha==0 在 paint 链里被当作"未声明≡255"，
         * 写 0 会把淡入起始帧画成全不透明。1 在 ordered16 下只有 1/16 亮。 */
        int32_t a = lerp_i((int32_t)s->sa, (int32_t)s->ta, v);
        if (a < 1) a = 1;
        if (a > 255) a = 255;
        b->alpha = (uint8_t)a;
    }
    if (s->mask & 32) {
        /* elevation 整档切换：不插值，过半切到目标档，取最近整档。 */
        int e = v >= 500 ? s->te : s->se;
        if (e < 0) e = 0;
        if (e > ANIM_ELEV_MAX) e = ANIM_ELEV_MAX;
        b->elevation = (uint8_t)e;
    }
    if (s->mask & ANIM_MK_SCY) {
        int32_t y = lerp_i((int32_t)s->ssy, (int32_t)s->tsy, v);
        if (y > 32767) y = 32767;
        if (y < -32768) y = -32768;
        b->scroll_y = (int16_t)y;
        b->anim_scy = b->scroll_y;
    }
    if (s->mask & ANIM_MK_SCX) {
        int32_t x = lerp_i((int32_t)s->ssx, (int32_t)s->tsx, v);
        if (x > 32767) x = 32767;
        if (x < -32768) x = -32768;
        b->scroll_x = (int16_t)x;
        b->anim_scx = b->scroll_x;
    }
}

void anim_apply(block *b) {
    if (!b) return;
    anim_slot_t *s = find_slot(b->id, 0);
    if (!s) return;

    if (s->pending) {
        /* 布局后采集目标：几何 / alpha / elevation 以本帧布局结果为准。 */
        s->tx = b->x; s->ty = b->y; s->tw = b->w; s->th = b->h;
        s->ta = b->alpha ? b->alpha : 255;
        s->te = b->elevation;
        if (s->mask & ANIM_MK_SCY) s->tsy = b->scroll_y;
        if (s->mask & ANIM_MK_SCX) s->tsx = b->scroll_x;
        /* 进入起点：从目标几何/alpha 反推起始帧（新块没有旧几何可言）。 */
        if ((s->flags & ANIM_F_Y) && (s->mask & 2)) s->sy = s->ty + s->dy;
        if ((s->flags & ANIM_F_A) && (s->mask & 16)) s->sa = s->a0;
        s->pending = 0;
    }

    if (s->delay) {
        /* 延迟期：只落一次起始帧并标脏，之后原地等待不重复标脏。 */
        if (!(s->flags & ANIM_F_HELD)) {
            s->flags |= ANIM_F_HELD;
            anim_pose(b, s, 0);
            gui_mark_dirty(b->id);
        }
        return;
    }

    int done = reduced_motion || s->elapsed >= s->ms;
    int v = 1000;
    if (!done) {
        int frac = (int)s->elapsed * 1000 / (int)s->ms;
        if (frac > 1000) frac = 1000;
        int idx = frac * ANIM_MAX_IDX / 1000;
        v = ease_tab[s->ease][idx];
    }

    if (done) {
        /* 到点精确落目标：无残帧。 */
        b->x = s->tx; b->y = s->ty; b->w = s->tw; b->h = s->th;
        b->alpha = s->ta; b->elevation = s->te;
        if (s->mask & ANIM_MK_SCY) { b->scroll_y = s->tsy; b->anim_scy = s->tsy; }
        if (s->mask & ANIM_MK_SCX) { b->scroll_x = s->tsx; b->anim_scx = s->tsx; }
        s->active = 0;
    } else {
        anim_pose(b, s, v);
    }
    /* 只标脏绘制：动画期间块几何以帧值为准，不参与父级重排纠正。 */
    gui_mark_dirty(b->id);
}

void anim_reduced(int on) {
    reduced_motion = on ? 1 : 0;
    if (reduced_motion) {
        /* 开关落下：在途槽先把目标值落回块（否则会停在半途帧值上），再作废。 */
        for (int i = 0; i < ANIM_SLOTS; i++) {
            anim_slot_t *s = &slots[i];
            if (!s->active) continue;
            block *b = btable_get(s->id);
            if (b) {
                if (!s->pending) {           /* 未采集目标 = 布局值仍是目标，不动 */
                    b->x = s->tx; b->y = s->ty; b->w = s->tw; b->h = s->th;
                    b->alpha = s->ta; b->elevation = s->te;
                    if (s->mask & ANIM_MK_SCY) { b->scroll_y = s->tsy; b->anim_scy = s->tsy; }
                    if (s->mask & ANIM_MK_SCX) { b->scroll_x = s->tsx; b->anim_scx = s->tsx; }
                }
                gui_mark_dirty(b->id);
            }
            s->active = 0;
        }
    }
}

int anim_busy(void) {
    for (int i = 0; i < ANIM_SLOTS; i++)
        if (slots[i].active) return 1;
    return 0;
}

/* 会话复位：gui_begin 重建块表后清空在途槽，避免旧 id 复用误动画。 */
void anim_reset(void) {
    for (int i = 0; i < ANIM_SLOTS; i++) slots[i].active = 0;
    reduced_motion = 0;
}
