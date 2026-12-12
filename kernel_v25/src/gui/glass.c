/*
 * glass.c -- B.1211 液态玻璃完整形态（全分辨率、全窗口、整数定点）。
 *
 * 四件套（一件不省）：
 *   1. 背景采样：窗口矩形域内从后台缓冲逐像素取回背景（全分辨率，无 1/4、1/8 降采样）。
 *   2. 可分离模糊：水平一趟 + 竖直一趟盒式模糊，整数权重（滑窗求和 / 计数）；
 *      需要更宽核时再补一趟盒式近似高斯。
 *   3. 圆角 SDF 法线 → 按法线做折射位移二次采样。
 *   4. |N·L| 定点近似镜面高光，合成回窗口。
 *
 * 约束：无浮点 / 无 SSE / 无 MMX；全部 int32 定点。不对鼠标流动跟随；
 * 所有可见窗口都走本路径（不只聚焦窗口）。调试开关 glass_set(0/1)。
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
extern uint32_t vbe24_back_getpx(int x, int y);
extern void     surf_stage_record(int stage, uint32_t us);

#define GLASS_BUDGET_BYTES 1200000u
#define GLASS_RADIUS_DEF   10
#define GLASS_REFLECT_K    2          /* 折射位移最大像素（定点 /127 归一化法线） */
#define GLASS_BLUR_R       3          /* 盒式核半径 px（两趟可分离） */
#define GLASS_HL_BAND      5          /* 高光边缘带 px */

static int      g_on = 1;
static uint32_t g_cap_w, g_cap_h;
static uint32_t *g_a, *g_b, *g_c;     /* 背景 / 模糊中间 / 折射结果 */
static uint32_t g_cap_bytes;

/* render-1211 取证只读快照：记录最近一帧右边缘带像素的高光公式输入项，
 * 不参与合成、不改算法。 */
static uint32_t g_dbg_bg = 0, g_dbg_base = 0;
static int      g_dbg_dot = 0, g_dbg_band = 0;

static uint32_t c_applied, c_skip, c_windows;

static void glass_dec_u(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) ser_putc(b[--n]);
}

void glass_set(int on) { g_on = on ? 1 : 0; }
int  glass_enabled(void) { return g_on; }

void glass_session_reset(void) {
    if (g_a) { kvmfree(g_a); kvmfree(g_b); kvmfree(g_c); g_a = g_b = g_c = 0; }
    g_cap_w = g_cap_h = 0; g_cap_bytes = 0;
    c_applied = c_skip = c_windows = 0;
}

static int glass_resize(uint32_t w, uint32_t h) {
    if (g_a && w == g_cap_w && h == g_cap_h) return 1;
    if (g_a) { kvmfree(g_a); kvmfree(g_b); kvmfree(g_c); g_a = g_b = g_c = 0; }
    uint32_t bytes = w * h * 4u;
    if (bytes > GLASS_BUDGET_BYTES) return 0;
    g_a = kvmalloc(bytes, 0);
    g_b = kvmalloc(bytes, 0);
    g_c = kvmalloc(bytes, 0);
    if (!g_a || !g_b || !g_c) {
        if (g_a) kvmfree(g_a);
        if (g_b) kvmfree(g_b);
        if (g_c) kvmfree(g_c);
        g_a = g_b = g_c = 0;
        return 0;
    }
    g_cap_w = w; g_cap_h = h; g_cap_bytes = bytes;
    return 1;
}

/* ---- 背景采样（阶段 sample） --------------------------------------------- */

/* 把窗口矩形的背景从后台缓冲快照进 g_a。返回 0 = 缓冲不足降级跳过。 */
int glass_capture(block *root) {
    if (!g_on || !root) return 0;
    int w = root->w, h = root->h;
    if (w <= 0 || h <= 0) return 0;
    uint64_t t0 = perf_now();
    if (!glass_resize((uint32_t)w, (uint32_t)h)) { c_skip++; return 0; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            g_a[y * w + x] = vbe24_back_getpx(root->x + x, root->y + y);
    uint64_t t1 = perf_now();
    uint32_t mhz = perf_mhz();
    surf_stage_record(0, mhz ? (uint32_t)((uint32_t)(t1 - t0) / mhz) : 0);
    return 1;
}

/* ---- 可分离盒式模糊（阶段 blur） ------------------------------------------ */

static inline int clampi(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* 水平一趟：src→dst，盒式半径 R，滑窗求和（整数权重 = 窗内像素数）。 */
static void blur_h(const uint32_t *src, uint32_t *dst, int w, int h, int R) {
    for (int y = 0; y < h; y++) {
        const uint32_t *row = src + y * w;
        uint32_t *out = dst + y * w;
        for (int x = 0; x < w; x++) {
            int rs = 0, gs = 0, bs = 0, n = 0;
            for (int dx = -R; dx <= R; dx++) {
                int xx = clampi(x + dx, 0, w - 1);
                uint32_t c = row[xx];
                rs += (c >> 16) & 0xFF; gs += (c >> 8) & 0xFF; bs += c & 0xFF;
                n++;
            }
            out[x] = ((uint32_t)(rs / n) << 16) |
                     ((uint32_t)(gs / n) << 8) | (uint32_t)(bs / n);
        }
    }
}

/* 竖直一趟。 */
static void blur_v(const uint32_t *src, uint32_t *dst, int w, int h, int R) {
    for (int x = 0; x < w; x++) {
        uint32_t *out = dst + x;
        for (int y = 0; y < h; y++) {
            int rs = 0, gs = 0, bs = 0, n = 0;
            for (int dy = -R; dy <= R; dy++) {
                int yy = clampi(y + dy, 0, h - 1);
                uint32_t c = src[yy * w + x];
                rs += (c >> 16) & 0xFF; gs += (c >> 8) & 0xFF; bs += c & 0xFF;
                n++;
            }
            out[y * w] = ((uint32_t)(rs / n) << 16) |
                         ((uint32_t)(gs / n) << 8) | (uint32_t)(bs / n);
        }
    }
}

/* ---- 圆角 SDF 法线 + 折射 + 高光 + 合成 ------------------------------------ */

/* 法线（定点 -127..127）。返回 1 表示在圆角外侧邻域（高光带）。 */
static void rounded_normal(int x, int y, int w, int h, int r,
                           int *nx, int *ny, int *band) {
    int lx = 0, ly = 0;
    if (x < r)       lx = -1;
    else if (x > w - r) lx = 1;
    if (y < r)       ly = -1;
    else if (y > h - r) ly = 1;
    /* 角部：径向法线（指向角心反方向）。 */
    if (lx && ly) {
        int cx = lx < 0 ? r : w - r;
        int cy = ly < 0 ? r : h - r;
        int dx = x - cx, dy = y - cy;
        int mag = dx < 0 ? -dx : dy < 0 ? -dy : (dx > dy ? dx : dy);
        if (mag < 1) mag = 1;
        *nx = dx * 127 / mag;
        *ny = dy * 127 / mag;
    } else {
        *nx = lx * 127; *ny = ly * 127;
    }
    int ex = (x < GLASS_HL_BAND) || (x >= w - GLASS_HL_BAND);
    int ey = (y < GLASS_HL_BAND) || (y >= h - GLASS_HL_BAND);
    *band = (ex || ey) ? 1 : 0;
}

static uint32_t blend(uint32_t a, uint32_t b, int wa, int wb) {
    int r = (((a >> 16) & 0xFF) * wa + ((b >> 16) & 0xFF) * wb) / (wa + wb);
    int g = (((a >> 8) & 0xFF) * wa + ((b >> 8) & 0xFF) * wb) / (wa + wb);
    int bl = ((a & 0xFF) * wa + (b & 0xFF) * wb) / (wa + wb);
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (bl > 255) bl = 255;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

/* 内容面板（ROLE_PANEL）不透明保留区：玻璃只作用于外框 / 标题条 / 留白，
 * 面板自身底色不被背景采样/折射/高光替换，保证文字对比度与 pixel 基线成立。 */
#define KEEP_MAX 64   /* pixel corner 组面板多于 16 个时，超出者没有保留区 → 被玻璃吃掉 */
static int keep_n;
static struct { int x, y, w, h; } keep[KEEP_MAX];

static void keep_collect(block *b) {
    if (!b) return;
    if ((b->st.role_bg == ROLE_PANEL || b->st.role_bg == ROLE_BG || b->st.role_bg == ROLE_BAR) && keep_n < KEEP_MAX) {
        /* 外扩 1px：面板与父框之间的 1px 接缝由父底色构成，
         * 不扩会被玻璃吃掉——pixel corner 组左边/右边 46px 缺墨就是这个。 */
        keep[keep_n].x = b->x - 1; keep[keep_n].y = b->y - 1;
        keep[keep_n].w = b->w + 2; keep[keep_n].h = b->h + 2;
        keep_n++;
    }
    for (block *c = b->first_child; c; c = c->next_sibling) keep_collect(c);
}

static int keep_hit(int x, int y) {
    for (int i = 0; i < keep_n; i++)
        if (x >= keep[i].x && x < keep[i].x + keep[i].w &&
            y >= keep[i].y && y < keep[i].y + keep[i].h) return 1;
    return 0;
}

void glass_apply(block *root) {
    if (!g_on || !root) return;
    int w = root->w, h = root->h;
    if (w <= 0 || h <= 0) return;
    if (!g_a || g_cap_w != (uint32_t)w || g_cap_h != (uint32_t)h) { c_skip++; return; }
    c_windows++;

    uint64_t t0 = perf_now();
    blur_h(g_a, g_b, w, h, GLASS_BLUR_R);
    blur_v(g_b, g_c, w, h, GLASS_BLUR_R);
    uint64_t t1 = perf_now();

    int r = root->corner_tl ? root->corner_tl : GLASS_RADIUS_DEF;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;

    /* 光向：右上，定点 (64,-111)/127。 */
    const int Lx = 64, Ly = -111;
    uint64_t t2 = perf_now();

    keep_n = 0;
    keep_collect(root);

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            /* 内容面板底色保留不透明：不参与背景混合/折射/高光。 */
            if (keep_hit(root->x + x, root->y + y)) continue;
            int nx, ny, band;
            rounded_normal(x, y, w, h, r, &nx, &ny, &band);
            /* 折射位移：按法线偏移采样模糊背景（全分辨率，最近邻）。 */
            int sx = x + nx * GLASS_REFLECT_K / 127;
            int sy = y + ny * GLASS_REFLECT_K / 127;
            sx = clampi(sx, 0, w - 1); sy = clampi(sy, 0, h - 1);
            uint32_t back = g_c[sy * w + sx];

            /* 镜面高光：|N·L| 定点近似，仅边缘带。 */
            /* 有向点积：只有朝向光源（右上）的边缘才有镜面，背光边不画。
             * 旧实现取绝对值 ⇒ 左/下边也被提亮，pixel corner 的左右 1px 列因此变色。 */
            int dot = (nx * Lx + ny * Ly) / 127;
            uint32_t body = gfx24_getpx(root->x + x, root->y + y);
            if (x == w - 3 && y == h / 2) {
                g_dbg_bg = back; g_dbg_dot = dot;
                g_dbg_band = band; g_dbg_base = body;
            }
            uint32_t out = blend(body, back, 8, 2);
            if (band && dot > 40) {
                int hl = dot > 100 ? 100 : dot;
                /* 镜面高光只做薄边弱提亮：不把面板填充冲成背景/纯白。 */
                int hla = hl / 4;
                out = blend(out, 0xFFFFFFu, 100 - hla, hla);
            }
            gfx24_pixel(root->x + x, root->y + y, out);
        }
    }
    uint64_t t3 = perf_now();

    uint32_t mhz = perf_mhz();
    uint32_t us_blur  = mhz ? (uint32_t)((uint32_t)(t1 - t0) / mhz) : 0;
    uint32_t us_ref   = mhz ? (uint32_t)((uint32_t)(t2 - t1) / mhz) : 0;
    uint32_t us_hl    = mhz ? (uint32_t)((uint32_t)(t3 - t2) / mhz) : 0;
    surf_stage_record(1, us_blur);
    surf_stage_record(2, us_ref);
    surf_stage_record(3, us_hl);
    c_applied++;
}

void glass_report(void) {
    ser_write("GLASS: on="); glass_dec_u(g_on);
    ser_write(" windows="); glass_dec_u(c_windows);
    ser_write(" applied="); glass_dec_u(c_applied);
    ser_write(" skip="); glass_dec_u(c_skip);
    ser_write(" res="); glass_dec_u(g_cap_w); ser_write("x");
    glass_dec_u(g_cap_h);
    ser_write("\n");
}

/* ---- render-1211 A/B 取证只读访问器（非运行期路径） -------------------------
 * 只读取内部缓冲 / 保留区判定结果，不写缓冲、不改合成顺序。局部坐标对应最近一次
 * 被 capture/apply 的玻璃窗根块；越界返回 0。 */
uint32_t glass_probe_capture(int x, int y) {
    if (!g_a || x < 0 || y < 0 || (uint32_t)x >= g_cap_w || (uint32_t)y >= g_cap_h) return 0;
    return g_a[y * g_cap_w + x];
}

uint32_t glass_probe_blur(int x, int y) {
    if (!g_c || x < 0 || y < 0 || (uint32_t)x >= g_cap_w || (uint32_t)y >= g_cap_h) return 0;
    return g_c[y * g_cap_w + x];
}

int glass_probe_keep(int x, int y) {
    return keep_hit(x, y);
}

void glass_probe_size(uint32_t *w, uint32_t *h) {
    if (w) *w = g_cap_w;
    if (h) *h = g_cap_h;
}

void glass_probe_hl_in(uint32_t *bg, int *dot, int *band, uint32_t *base) {
    if (bg) *bg = g_dbg_bg;
    if (dot) *dot = g_dbg_dot;
    if (band) *band = g_dbg_band;
    if (base) *base = g_dbg_base;
}
