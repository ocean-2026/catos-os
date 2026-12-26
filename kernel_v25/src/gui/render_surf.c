/*
 * render_surf.c -- A.1211 渲染底座：窗口离屏 surface 池 + 合成器统计 / 遮挡跳过 /
 * 输入合帧 / 背景缓存 / 阶段计时（规格 A.1–A.5）。
 *
 * 内存口径：内核堆 8MB，surface 按需分配、总预算上限 SURF_BUDGET_BYTES；
 * 任一 surface 分配失败即降级为本帧直接画进整屏后台缓冲（legacy 路径），
 * 计数 surf_alloc_fail，不黑屏不漏窗。
 *
 * 全部整数实现：无浮点 / SSE；计时走 perf_now() 周期 / perf_mhz() 换算微秒。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gfx24.h"
#include "kvheap.h"
#include "serial_log.h"
#include "display.h"
#include <stdint.h>

extern uint64_t perf_now(void);
extern uint32_t perf_mhz(void);

extern void frame_stats(uint32_t *total, uint32_t *used);
extern uint32_t kvheap_inuse_bytes(void);

/* ---- surface 池 ---------------------------------------------------------- */

#define SURF_MAX          12
/* 全部窗口 surface 合计硬上限。依据 H3 实测（1280x1024，QEMU -m 256）：
 * 空闲物理帧 52734/58802（≈206 MiB），kvheap 在用 15.6 MiB；单幅全屏离屏
 * 缓冲 1280x1024x3 = 3.93 MiB。8 MiB ≈ 两幅全屏帧 + 余量，约占空闲物理 3.7%，
 * 分配后仍留 >190 MiB。池内单幅超 4 MiB 视为异常大面，直接降级直画。 */
#define SURF_BUDGET_BYTES 8000000u
#define SURF_SINGLE_MAX   4000000u

typedef struct {
    block_id  id;
    uint8_t  *raw;                 /* 含前后 guard 的整块，kvmfree 用这个 */
    uint8_t  *buf;                 /* 可绘制区起点（raw + SURF_GUARD） */
    uint32_t  w, h, pitch, bytes;  /* bytes = 可绘制字节数（不含 guard） */
    uint8_t   valid;               /* 至少完成过一次完整窗口绘制（可供纯位移复用） */
} surf_t;

/* T-2026-12-12-07：每幅 surface 前后各 16B 金丝雀。绘制只允许落在
 * [buf, buf+bytes)，guard 被改写即说明越界写（池袭扰/负坐标/pitch 错）。 */
#define SURF_GUARD        16u
#define SURF_CAN_HEAD     0xC0DEF00Du
#define SURF_CAN_TAIL     0xDEADBEEFu

static surf_t pool[SURF_MAX];
static uint32_t pool_bytes;
static uint32_t pool_peak;         /* 历史峰值（含 guard 前的 payload 口径） */

/* ---- 取证计数器（串口可读，禁止口头描述） ---------------------------------- */

static uint32_t c_alloc_ok, c_alloc_fail;      /* surface 分配成功 / 失败（降级）次数 */
static uint32_t c_surf_frame, c_deg_frame;     /* 本帧走 surface / 降级的窗口数 */
static uint32_t c_occl_win, c_occl_frame;      /* 被完全遮挡跳过合成的窗口 */
static uint32_t c_bg_hit, c_bg_miss, c_bg_inval; /* 背景缓存命中 / 失效重算 / 主动失效 */
static uint32_t c_ev_total, c_ev_coalesced;    /* 输入事件总数 / 合并进帧提交数 */
static uint32_t c_present_retrace, c_present_fallback, c_drop_frame;
static uint32_t c_idle_frame;                  /* 无损伤提交的静止帧 */
static int      g_surf_on = 1;                 /* 调试开关：离屏 surface 合成器 */

void surf_set(int on) { g_surf_on = on ? 1 : 0; }
int  surf_enabled(void) { return g_surf_on; }

/* ---- 背景缓存（壁纸 + 窗口之下已合成结果） --------------------------------- */

static uint8_t *g_bgcache;
static uint32_t g_bgcache_w, g_bgcache_h, g_bgcache_pitch;
static int      g_bg_valid;

/* ---- 阶段计时环形缓冲（32 帧，avg / p95） --------------------------------- */

enum {
    STAGE_SAMPLE = 0, STAGE_BLUR, STAGE_REFRACT, STAGE_HL,
    STAGE_COMP, STAGE_PRESENT,
    STAGE_LAYOUT, STAGE_CURSOR, STAGE_N
};
#define STAGE_RING 32
static uint32_t stage_ring[STAGE_N][STAGE_RING];
static uint32_t stage_n[STAGE_N], stage_head[STAGE_N];

static void surf_dec_u(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) ser_putc(b[--n]);
}

/* ---- surface 池 ---------------------------------------------------------- */

static void surf_free_entry(surf_t *e) {
    if (!e->raw) return;
    kvmfree(e->raw);
    pool_bytes -= e->bytes;
    /* 归还后把金丝雀抹掉，防止 stale 指针再被描一次仍"看起来正常"。 */
    e->raw = 0; e->buf = 0;
    e->w = e->h = e->pitch = e->bytes = 0;
    e->id = 0;
    e->valid = 0;
}

/* 金丝雀写入 / 校验（T-2026-12-12-07）。校验失败打串口并记入崩溃环。 */
static void surf_canary_write(surf_t *e) {
    uint32_t *h = (uint32_t *)e->raw;
    uint32_t *t = (uint32_t *)(e->raw + SURF_GUARD + e->bytes);
    h[0] = SURF_CAN_HEAD ^ e->id;
    t[0] = SURF_CAN_TAIL ^ e->id;
}

void surf_canary_scan(void) {
    for (int i = 0; i < SURF_MAX; i++) {
        surf_t *e = &pool[i];
        if (!e->raw) continue;
        uint32_t *h = (uint32_t *)e->raw;
        uint32_t *t = (uint32_t *)(e->raw + SURF_GUARD + e->bytes);
        uint32_t eh = SURF_CAN_HEAD ^ e->id, et = SURF_CAN_TAIL ^ e->id;
        if (*h != eh || *t != et) {
            ser_write("SURF:canary FAIL slot="); surf_dec_u((uint32_t)i);
            ser_write(" id="); surf_dec_u((uint32_t)e->id);
            ser_write(" head="); surf_dec_u(*h);
            ser_write("/"); surf_dec_u(eh);
            ser_write(" tail="); surf_dec_u(*t);
            ser_write("/"); surf_dec_u(et);
            ser_write("\n");
            crash_note('K', (int32_t)e->id, i,
                       (*h != eh) ? 1 : 2);   /* 1=head 2=tail */
            /* 重写回去，避免同一帧重复刷屏；越界证据已落串口/环。 */
            surf_canary_write(e);
        }
    }
}

void surf_session_reset(void) {
    for (int i = 0; i < SURF_MAX; i++) surf_free_entry(&pool[i]);
    pool_bytes = 0;
    pool_peak = 0;
    c_alloc_ok = c_alloc_fail = 0;
    c_surf_frame = c_deg_frame = 0;
    c_occl_win = c_occl_frame = 0;
    c_bg_hit = c_bg_miss = c_bg_inval = 0;
    c_ev_total = c_ev_coalesced = 0;
    c_present_retrace = c_present_fallback = c_drop_frame = 0;
    c_idle_frame = 0;
    g_bg_valid = 0;
}

/* 取（或新建）某窗口根块的 surface。失败返回 0（调用方降级直画后台缓冲）。
 * 返回缓冲为 BGR 三字节、局部坐标 pitch = w*3。 */
uint8_t *surf_acquire(block_id id, int w, int h, uint32_t *pitch) {
    if (w <= 0 || h <= 0) return 0;
    uint32_t bytes = (uint32_t)w * (uint32_t)h * 3u;
    int slot = -1;
    for (int i = 0; i < SURF_MAX; i++) {
        if (pool[i].id == id) { slot = i; break; }
    }
    if (slot < 0) {
        for (int i = 0; i < SURF_MAX; i++)
            if (!pool[i].buf) { slot = i; break; }
    }
    if (slot < 0) { c_alloc_fail++; return 0; }

    surf_t *e = &pool[slot];
    /* 尺寸变了：释放旧缓冲按新尺寸重建。 */
    if (e->buf && (e->w != (uint32_t)w || e->h != (uint32_t)h))
        surf_free_entry(e);

    if (!e->buf) {
        if (bytes > SURF_SINGLE_MAX) { c_alloc_fail++; return 0; }
        if (pool_bytes + bytes > SURF_BUDGET_BYTES) { c_alloc_fail++; return 0; }
        uint8_t *raw = kvmalloc(bytes + 2u * SURF_GUARD, 0);
        if (!raw) { c_alloc_fail++; return 0; }
        /* v2.91.1 P3: kvmalloc 不清零，复用 extent 会带旧帧像素 -> 新缓冲整块清底。 */
        { volatile uint8_t *z = (volatile uint8_t *)e->buf; for (uint32_t i = 0; i < bytes; i++) z[i] = 0; }
        e->raw = raw; e->buf = raw + SURF_GUARD;
        e->w = (uint32_t)w; e->h = (uint32_t)h;
        e->pitch = (uint32_t)w * 3u; e->bytes = bytes; e->id = id;
        e->valid = 0;   /* 刚清底的缓冲还不是有效窗口内容 */
        pool_bytes += bytes;
        if (pool_bytes > pool_peak) pool_peak = pool_bytes;
        surf_canary_write(e);
        c_alloc_ok++;
    }
    *pitch = e->pitch;
    return e->buf;
}

/* v2.93：窗口 surface 完成一次完整绘制后置有效；纯位移帧可复用它做像素搬运。
 * 尺寸变化/重建/关闭时 valid 自动清零，避免把空缓冲或旧尺寸内容贴上屏。 */
void surf_mark_valid(block_id id) {
    for (int i = 0; i < SURF_MAX; i++) {
        if (pool[i].buf && pool[i].id == id) { pool[i].valid = 1; return; }
    }
}

int surf_is_valid(block_id id, int w, int h) {
    for (int i = 0; i < SURF_MAX; i++) {
        surf_t *e = &pool[i];
        if (e->buf && e->id == id && e->valid &&
            e->w == (uint32_t)w && e->h == (uint32_t)h) return 1;
    }
    return 0;
}

/* 窗口关闭 / 离开：归还其 surface。 */
void surf_invalidate(block_id id) {
    for (int i = 0; i < SURF_MAX; i++)
        if (pool[i].id == id) surf_free_entry(&pool[i]);
}

/* ---- 背景缓存 ------------------------------------------------------------ */

void bgcache_init(void) {
    if (g_bgcache) return;
    uint32_t bytes = (uint32_t)disp_w() * (uint32_t)disp_h() * 3u;
    g_bgcache = kvmalloc(bytes, 0);
    if (g_bgcache) {
        g_bgcache_w = (uint32_t)disp_w();
        g_bgcache_h = (uint32_t)disp_h();
        g_bgcache_pitch = g_bgcache_w * 3u;
        g_bg_valid = 0;
    }
}

void bgcache_invalidate(void) {
    g_bg_valid = 0;
    c_bg_inval++;
}

int  bgcache_valid(void) { return g_bgcache && g_bg_valid; }

/* 快照整屏后台缓冲进缓存（背景层合成后、窗口合成前调用）。 */
void bgcache_snapshot(const uint8_t *back, uint32_t pitch) {
    if (!g_bgcache || !back) return;
    for (uint32_t y = 0; y < g_bgcache_h; y++) {
        const uint8_t *s = back + (uint32_t)y * pitch;
        uint8_t *d = g_bgcache + (uint32_t)y * g_bgcache_pitch;
        for (uint32_t x = 0; x < g_bgcache_w * 3u; x++) d[x] = s[x];
    }
    g_bg_valid = 1;
}

/* 把缓存背景恢复进后台矩形；命中计数。 */
void bgcache_restore(uint8_t *back, uint32_t pitch,
                     int x, int y, int w, int h) {
    if (!g_bgcache || !g_bg_valid || !back) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)g_bgcache_w) w = (int)g_bgcache_w - x;
    if (y + h > (int)g_bgcache_h) h = (int)g_bgcache_h - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        const uint8_t *s = g_bgcache + (uint32_t)(y + j) * g_bgcache_pitch
                         + (uint32_t)x * 3u;
        uint8_t *d = back + (uint32_t)(y + j) * pitch + (uint32_t)x * 3u;
        for (int i = 0; i < w * 3u; i++) d[i] = s[i];
    }
    c_bg_hit++;
}

/* ---- 计数器打点 ---------------------------------------------------------- */

void surf_note_event(void) { c_ev_total++; }

/* 同一帧窗口内的输入事件合并成一次提交：返回本帧待提交事件数并累计合并计数。 */
static uint32_t ev_committed;
uint32_t surf_frame_commit_events(void) {
    uint32_t p = c_ev_total - ev_committed;
    c_ev_coalesced += p;
    ev_committed = c_ev_total;
    return p;
}
void surf_note_occl_window(void) { c_occl_win++; }
void surf_note_bg_miss(void) { c_bg_miss++; }
void surf_note_present_retrace(void) { c_present_retrace++; }
void surf_note_present_fallback(void) { c_present_fallback++; }
void surf_note_drop_frame(void) { c_drop_frame++; }
void surf_note_idle_frame(void) { c_idle_frame++; }
void surf_frame_counters_reset(void) {
    c_surf_frame = 0; c_deg_frame = 0; c_occl_frame = 0;
}
void surf_note_surf(void) { c_surf_frame++; }
void surf_note_deg(void) { c_deg_frame++; }

/* ---- 阶段计时 ------------------------------------------------------------ */

void surf_stage_record(int stage, uint32_t us) {
    if (stage < 0 || stage >= STAGE_N) return;
    stage_ring[stage][stage_head[stage]] = us;
    stage_head[stage] = (stage_head[stage] + 1) % STAGE_RING;
    if (stage_n[stage] < STAGE_RING) stage_n[stage]++;
}

/* 清空阶段计时环：跳过的阶段不应保留上一帧陈旧值污染 avg/p95。 */
void surf_stage_reset(void) {
    for (int i = 0; i < STAGE_N; i++) {
        stage_n[i] = 0; stage_head[i] = 0;
    }
    for (int i = 0; i < STAGE_N; i++)
        for (int k = 0; k < STAGE_RING; k++) stage_ring[i][k] = 0;
}

static const char *stage_name(int i) {
    switch (i) {
    case STAGE_SAMPLE:  return "sample";
    case STAGE_BLUR:    return "blur";
    case STAGE_REFRACT: return "refract";
    case STAGE_HL:      return "highlight";
    case STAGE_COMP:    return "composite";
    case STAGE_PRESENT: return "present";
    case STAGE_LAYOUT:  return "layout";
    case STAGE_CURSOR:  return "cursor";
    default: return "?";
    }
}

static uint32_t stage_sorted[STAGE_RING];

static void stage_dump(int i) {
    uint32_t n = stage_n[i];
    if (!n) { ser_write(" "); ser_write(stage_name(i)); ser_write("=0/-/-"); return; }
    for (uint32_t k = 0; k < n; k++) stage_sorted[k] = stage_ring[i][k];
    for (uint32_t a = 1; a < n; a++) {
        uint32_t key = stage_sorted[a]; int j = (int)a - 1;
        while (j >= 0 && stage_sorted[j] > key) {
            stage_sorted[j + 1] = stage_sorted[j]; j--;
        }
        stage_sorted[j + 1] = key;
    }
    uint32_t sum = 0;
    for (uint32_t k = 0; k < n; k++) sum += stage_ring[i][k];
    ser_write(" "); ser_write(stage_name(i));
    ser_write("=avg"); surf_dec_u(sum / n);
    ser_write("/p95="); surf_dec_u(stage_sorted[(n * 95) / 100]);
}

/* 探针：`gui renderstat` 全量计数 + 阶段耗时。 */
void surf_report(void) {
    ser_write("RENDER: alloc_ok="); surf_dec_u(c_alloc_ok);
    ser_write(" alloc_fail="); surf_dec_u(c_alloc_fail);
    ser_write(" surf_win="); surf_dec_u(c_surf_frame);
    ser_write(" deg_win="); surf_dec_u(c_deg_frame);
    ser_write(" occl_win="); surf_dec_u(c_occl_win);
    ser_write(" bg_hit="); surf_dec_u(c_bg_hit);
    ser_write(" bg_miss="); surf_dec_u(c_bg_miss);
    ser_write(" bg_inval="); surf_dec_u(c_bg_inval);
    ser_write(" ev_total="); surf_dec_u(c_ev_total);
    ser_write(" ev_coalesced="); surf_dec_u(c_ev_coalesced);
    ser_write(" present_retrace="); surf_dec_u(c_present_retrace);
    ser_write(" present_fallback="); surf_dec_u(c_present_fallback);
    ser_write(" drop="); surf_dec_u(c_drop_frame);
    ser_write(" idle="); surf_dec_u(c_idle_frame);
    {
        uint32_t ftot = 0, fused = 0;
        frame_stats(&ftot, &fused);
        ser_write(" mem_free_frames="); surf_dec_u(ftot - fused);
        ser_write("/"); surf_dec_u(ftot);
        ser_write(" heap_inuse="); surf_dec_u(kvheap_inuse_bytes());
        ser_write(" surf_pool="); surf_dec_u(pool_bytes);
        ser_write("/"); surf_dec_u(SURF_BUDGET_BYTES);
    }
    ser_write("\nRENDER: stage_us:");
    for (int i = 0; i < STAGE_N; i++) stage_dump(i);
    ser_write("\n");
}

/* 自测入口只读取当前帧 surface 计数（BUG-B T-2026-12-12-07）。 */
uint32_t surf_surf_win(void)   { return c_surf_frame; }
uint32_t surf_deg_win(void)    { return c_deg_frame; }
uint32_t surf_alloc_fail(void) { return c_alloc_fail; }
uint32_t surf_pool_bytes(void)  { return pool_bytes; }
uint32_t surf_budget_bytes(void) { return SURF_BUDGET_BYTES; }

/* T-2026-12-12-07：每帧一行池水位（每 30 帧或 alloc_fail 变化时打）。
 * 口径：pool_used/pool_peak 为 payload 字节（不含 2×16B guard），与预算同口径。 */
void surf_frame_stat_line(void) {
    static uint32_t tick, last_fail;
    tick++;
    if ((tick % 30) != 0 && c_alloc_fail == last_fail) return;
    last_fail = c_alloc_fail;
    ser_write("SURF:stat pool_used="); surf_dec_u(pool_bytes);
    ser_write(" pool_peak="); surf_dec_u(pool_peak);
    ser_write(" alloc_fail="); surf_dec_u(c_alloc_fail);
    ser_write(" surf="); surf_dec_u(c_surf_frame);
    ser_write(" deg="); surf_dec_u(c_deg_frame);
    ser_write(" heap="); surf_dec_u(kvheap_inuse_bytes());
    ser_write("\n");
}
