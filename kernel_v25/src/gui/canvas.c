/*
 * canvas.c -- BLK_CANVAS 兼容层（规格 §7 组件层 / §7 像素缓冲）。
 *
 * 一块 24bpp 不透明缓冲，运行时帧分配（不入 .bss 大数组），销毁归还。
 * 原语全部经块内裁剪；内容变化只标自身 dirty_paint，按 damage 只 blit
 * 脏区；不缩放、不 alpha、不圆角。
 *
 * 本文件同时承载内置绘图工具（Paint）：画笔 / 橡皮 / 直线 / 矩形 / 椭圆 /
 * 取色，笔宽 1..8，撤销/重做各 ≥20 步，清空，落盘 BMP 到
 * /home/screenshots/draw-*.bmp。几何工具走锚点→当前点橡皮筋预览；自由笔
 * 笔触按点序列回放。指针位置每帧由 mouse_get_state() 轮询（不改动共享
 * input.c 的按压/拖拽协议）。
 *
 * 已知限制：内核只内置 PNG 解码器（png.c），无 PNG 编码器，故落盘为
 * 未压缩 24bpp BMP；文件名后缀 .bmp（需求口径允许 BMP 回退）。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "gfx24.h"
#include "paging.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"
#include "lang.h"       /* i18n 第一刀：标题 trs 内联对 */
#include "fs.h"
#include "kvheap.h"
#include "mouse.h"
#include "keyboard.h"
#include "display.h"

#define CV_MAX_PAGES 64

/* 逻辑画布尺寸（与 shot-canvas / pixel 门禁几何对齐：左上 158,104，200×160）。 */
#define PW 200
#define PH 160

/* ---- 工具枚举 ---- */
enum {
    TOOL_PEN = 0,
    TOOL_ERASE,
    TOOL_LINE,
    TOOL_RECT,
    TOOL_ELLIPSE,
    TOOL_PICK,
    TOOL_N
};

#define STROKE_MAX 24          /* 撤销/重做栈容量（≥20 步口径） */
#define PTS_MAX    768         /* 单笔最多采样点 */

struct cv_alloc {
    uint32_t *phys;               /* PFN 表：帧分配一页，不入 .bss 静态数组 */
    int      pages;
    int      w, h;
    int      dx, dy, dw, dh;      /* 脏子矩形；dw=0 = 无脏区 */
};

static struct cv_alloc cv_pool[2];

/* ---- 帧缓冲分配 / 归还 -------------------------------------------------- */

static struct cv_alloc *cv_alloc_record(int w, int h) {
    int bytes = w * h * 3;
    int pages = (bytes + 4095) / 4096;
    if (pages > CV_MAX_PAGES) return 0;
    for (int i = 0; i < 2; i++) {
        if (cv_pool[i].pages == 0 && !cv_pool[i].phys) {
            uint32_t ppt = frame_alloc();
            if (!ppt) return 0;
            uint32_t *phys = (uint32_t *)ppt;
            for (int p = 0; p < pages; p++) {
                uint32_t pa = frame_alloc();
                if (!pa) {
                    for (int q = 0; q < p; q++) frame_free(phys[q]);
                    frame_free(ppt);
                    return 0;
                }
                phys[p] = pa;
            }
            cv_pool[i].phys = phys;
            cv_pool[i].pages = pages;
            cv_pool[i].w = w; cv_pool[i].h = h;
            cv_pool[i].dx = 0; cv_pool[i].dy = 0;
            cv_pool[i].dw = w; cv_pool[i].dh = h;   /* 首帧整幅脏 */
            return &cv_pool[i];
        }
    }
    return 0;
}

static void cv_free_record(struct cv_alloc *r) {
    if (!r) return;
    for (int p = 0; p < r->pages; p++) frame_free(r->phys[p]);
    if (r->phys) frame_free((uint32_t)r->phys);
    memset(r, 0, sizeof(*r));
}

/* 脏子矩形并集（裁剪到缓冲内）；绘后由合成层清位。 */
static void cv_union_rect(struct cv_alloc *r, int x, int y, int w, int h) {
    if (!r || w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > r->w) w = r->w - x;
    if (y + h > r->h) h = r->h - y;
    if (w <= 0 || h <= 0) return;
    if (r->dw == 0) {
        r->dx = x; r->dy = y; r->dw = w; r->dh = h;
    } else {
        int x0 = r->dx < x ? r->dx : x;
        int y0 = r->dy < y ? r->dy : y;
        int x1 = r->dx + r->dw > x + w ? r->dx + r->dw : x + w;
        int y1 = r->dy + r->dh > y + h ? r->dy + r->dh : y + h;
        r->dx = x0; r->dy = y0; r->dw = x1 - x0; r->dh = y1 - y0;
    }
}

/* ---- 建块 --------------------------------------------------------------- */

block_id b_canvas(block_id parent, const blk_spec *s, int w, int h) {
    blk_spec local;
    if (s) local = *s; else memset(&local, 0, sizeof(local));
    local.req_w = w; local.req_h = h;
    local.layer = local.layer ? local.layer : LAYER_WORK;
    local.visible = 1;
    struct cv_alloc *r = cv_alloc_record(w, h);
    if (!r) return 0;
    block *b = btable_alloc(BLK_CANVAS);
    if (!b) { cv_free_record(r); return 0; }
    block *p = btable_get(parent);
    tree_attach(p ? p : gui_root_block(), b);
    if (s) {
        b->layer = s->layer; b->z = s->z; b->visible = s->visible;
        b->focusable = s->focusable; b->inert = s->inert;
        b->on_click = s->on_click; b->on_drag = s->on_drag;
        b->render = s->render;
    }
    b->req_w = w; b->req_h = h;
    b->pix_w = w; b->pix_h = h;
    b->buf = (uint8_t *)r->phys[0];
    b->usr = r;
    b->dirty_layout = 1;
    memset(b->buf, 0, w * h * 3);
    return b->id;
}

uint8_t *gui_canvas_buffer(block_id id) {
    block *b = btable_get(id);
    return b ? b->buf : 0;
}

/* ---- 原语（块内裁剪） ---------------------------------------------------- */

static int cv_clip(block *b, int *x, int *y) {
    if (*x < 0 || *y < 0 || *x >= b->pix_w || *y >= b->pix_h) return 0;
    return 1;
}

void cv_pixel(block_id id, int x, int y, uint32_t rgb) {
    block *b = btable_get(id);
    if (!b || !b->buf) return;
    if (!cv_clip(b, &x, &y)) return;
    uint8_t *p = b->buf + (y * b->pix_w + x) * 3;
    p[0] = (uint8_t)(rgb >> 16);
    p[1] = (uint8_t)(rgb >> 8);
    p[2] = (uint8_t)(rgb);
    cv_union_rect(b->usr, x, y, 1, 1);
    b->dirty_paint = 1;
}

void cv_hline(block_id id, int x0, int x1, int y, uint32_t rgb) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    for (int x = x0; x <= x1; x++) cv_pixel(id, x, y, rgb);
}

void cv_vline(block_id id, int x, int y0, int y1, uint32_t rgb) {
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y++) cv_pixel(id, x, y, rgb);
}

void cv_fill_rect(block_id id, int x, int y, int w, int h, uint32_t rgb) {
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++) cv_pixel(id, xx, yy, rgb);
}

void cv_blit24(block_id id, const uint8_t *src, int x, int y,
               int w, int h, int src_stride) {
    block *b = btable_get(id);
    if (!b || !b->buf || !src) return;
    for (int yy = 0; yy < h; yy++) {
        int dy = y + yy;
        if (dy < 0 || dy >= b->pix_h) continue;
        for (int xx = 0; xx < w; xx++) {
            int dx = x + xx;
            if (dx < 0 || dx >= b->pix_w) continue;
            const uint8_t *s = src + yy * src_stride + xx * 3;
            uint8_t *d = b->buf + (dy * b->pix_w + dx) * 3;
            d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
        }
    }
    cv_union_rect(b->usr, x, y, w, h);
    b->dirty_paint = 1;
}

/* 子矩形标脏：只重 blit 该子矩形；绘后由合成层清位。 */
void cv_dirty(block_id id, int x, int y, int w, int h) {
    block *b = btable_get(id);
    if (!b || !b->usr) return;
    cv_union_rect(b->usr, x, y, w, h);
    b->dirty_paint = 1;
}

int cv_dirty_rect(block *b, int *rx, int *ry, int *rw, int *rh) {
    if (!b || !b->usr) return 0;
    struct cv_alloc *r = b->usr;
    if (r->dw <= 0) return 0;
    *rx = r->dx; *ry = r->dy; *rw = r->dw; *rh = r->dh;
    return 1;
}

void cv_dirty_clear(block *b) {
    if (!b || !b->usr) return;
    struct cv_alloc *r = b->usr;
    r->dw = 0; r->dh = 0;
}

/* ==========================================================================
 * 内置绘图工具（Paint）
 * ========================================================================== */

typedef struct {
    uint8_t  tool;
    uint32_t color;
    int      width;
    int      n;
    int16_t *x;
    int16_t *y;
} pstroke;

static int         paint_active;
static block_id    paint_root;
static block_id    paint_cv;
static block_id    paint_status;

static int         cur_tool;
static int         cur_color_idx;
static int         cur_width;
static uint32_t    picked_color;       /* 取色器覆盖色；0 = 未取色 */

static pstroke     undo_s[STROKE_MAX];
static int         undo_n;
static pstroke     redo_s[STROKE_MAX];
static int         redo_n;

static int         stroking;          /* 左键按住期间的在笔笔触 */
static pstroke     cur;               /* 在笔笔触（未提交） */
static int         ax, ay;            /* 笔触锚点 */
static int         bx, by;            /* 笔触当前点 */

static char        paint_status_buf[140];

/* ---- 小字符串助手 ------------------------------------------------------- */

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
static void xnum(char *d, int cap, int v) {
    char tmp[12]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    int o = xlen(d);
    while (n && o < cap - 1) d[o++] = tmp[--n];
    d[o] = 0;
}

/* ---- 调色板：全部取活动令牌角色色，不烧死 RGB ----------------------------- */

static int palette_n(void) { return 6; }

static uint32_t palette_color(int idx) {
    const struct style *tok = gui_active_style();
    switch (idx) {
    case 0: return tok->fg;
    case 1: return tok->bg;
    case 2: return tok->accent;
    case 3: return tok->panel;
    case 4: return tok->border;
    default: return tok->line;
    }
}

static uint32_t current_color(void) {
    return picked_color ? picked_color : palette_color(cur_color_idx);
}

static uint32_t paper_color(void) { return gui_active_style()->bg; }

/* ---- 底层光栅化（直接写 backing，坐标已裁剪到 PW×PH） ------------------- */

static uint8_t *paint_buf(void) {
    block *b = btable_get(paint_cv);
    return b ? b->buf : 0;
}

static void px(uint8_t *buf, int x, int y, uint32_t c) {
    if (x < 0 || y < 0 || x >= PW || y >= PH) return;
    uint8_t *p = buf + (y * PW + x) * 3;
    p[0] = (uint8_t)(c >> 16); p[1] = (uint8_t)(c >> 8); p[2] = (uint8_t)c;
}

static void dot(uint8_t *buf, int x, int y, int w, uint32_t c) {
    int h = w / 2;
    for (int yy = y - h; yy <= y + h; yy++)
        for (int xx = x - h; xx <= x + h; xx++)
            px(buf, xx, yy, c);
}

static void line_seg(uint8_t *buf, int x0, int y0, int x1, int y1,
                     int w, uint32_t c) {
    int dx = x1 - x0, dy = y1 - y0;
    int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int err = (ax > ay ? ax : -ay) / 2;
    int x = x0, y = y0;
    for (;;) {
        dot(buf, x, y, w, c);
        if (x == x1 && y == y1) break;
        int e2 = err;
        if (e2 > -ax) { err -= ay; x += sx; }
        if (e2 <  ay) { err += ax; y += sy; }
    }
}

static void rect_outline(uint8_t *buf, int x0, int y0, int x1, int y1,
                         int w, uint32_t c) {
    int l = x0 < x1 ? x0 : x1, r = x0 < x1 ? x1 : x0;
    int t = y0 < y1 ? y0 : y1, bm = y0 < y1 ? y1 : y0;
    line_seg(buf, l, t, r, t, w, c);
    line_seg(buf, l, bm, r, bm, w, c);
    line_seg(buf, l, t, l, bm, w, c);
    line_seg(buf, r, t, r, bm, w, c);
}

static void ellipse_outline(uint8_t *buf, int x0, int y0, int x1, int y1,
                            int w, uint32_t c) {
    int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    int rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
    if (rx < 1) rx = 1;
    if (ry < 1) ry = 1;
    int x = rx, y = 0;
    int err = 0;
    while (y <= ry) {
        dot(buf, cx + x, cy + y, w, c);
        dot(buf, cx - x, cy + y, w, c);
        dot(buf, cx + x, cy - y, w, c);
        dot(buf, cx - x, cy - y, w, c);
        y++;
        err += 2 * x + 1;
        if (2 * err > 2 * ry * x + ry) { x--; err -= 2 * ry + 1; }
    }
    x = 0; y = ry; err = 0;
    while (x <= rx) {
        dot(buf, cx + x, cy + y, w, c);
        dot(buf, cx - x, cy + y, w, c);
        dot(buf, cx + x, cy - y, w, c);
        dot(buf, cx - x, cy - y, w, c);
        x++;
        err += 2 * y + 1;
        if (2 * err > 2 * rx * y + rx) { y--; err -= 2 * rx + 1; }
    }
}

static void stroke_replay(uint8_t *buf, const pstroke *s) {
    if (s->n <= 0) return;
    switch (s->tool) {
    case TOOL_PEN:
    case TOOL_ERASE:
        for (int i = 1; i < s->n; i++)
            line_seg(buf, s->x[i - 1], s->y[i - 1], s->x[i], s->y[i],
                     s->width, s->color);
        dot(buf, s->x[0], s->y[0], s->width, s->color);
        break;
    case TOOL_LINE:
        line_seg(buf, s->x[0], s->y[0], s->x[s->n - 1], s->y[s->n - 1],
                 s->width, s->color);
        break;
    case TOOL_RECT:
        rect_outline(buf, s->x[0], s->y[0], s->x[s->n - 1], s->y[s->n - 1],
                     s->width, s->color);
        break;
    case TOOL_ELLIPSE:
        ellipse_outline(buf, s->x[0], s->y[0], s->x[s->n - 1], s->y[s->n - 1],
                        s->width, s->color);
        break;
    default: break;
    }
}

/* ---- 笔触栈 ------------------------------------------------------------- */

static void stroke_free(pstroke *s) {
    if (s->x) { kvmfree(s->x); s->x = 0; }
    if (s->y) { kvmfree(s->y); s->y = 0; }
    s->n = 0;
}

static void stroke_reset(pstroke *s) {
    stroke_free(s);
    s->tool = (uint8_t)cur_tool;
    s->color = current_color();
    s->width = cur_width;
    s->n = 0;
}

static void stroke_add_point(pstroke *s, int x, int y) {
    if (s->n >= PTS_MAX) return;
    if (!s->x) s->x = kvmalloc(PTS_MAX * sizeof(int16_t), 16);
    if (!s->y) s->y = kvmalloc(PTS_MAX * sizeof(int16_t), 16);
    if (!s->x || !s->y) return;
    s->x[s->n] = (int16_t)x;
    s->y[s->n] = (int16_t)y;
    s->n++;
}

static void redo_clear(void) {
    for (int i = 0; i < redo_n; i++) stroke_free(&redo_s[i]);
    redo_n = 0;
}

static void commit_stroke(void) {
    if (cur.n == 0) { stroke_free(&cur); return; }
    if (undo_n >= STROKE_MAX) {
        stroke_free(&undo_s[0]);
        for (int i = 1; i < STROKE_MAX; i++) undo_s[i - 1] = undo_s[i];
        undo_n = STROKE_MAX - 1;
    }
    undo_s[undo_n] = cur;
    undo_n++;
    memset(&cur, 0, sizeof(cur));
    redo_clear();
}

static int paint_undo(void) {
    if (undo_n <= 0) return 0;
    pstroke s = undo_s[undo_n - 1];
    undo_n--;
    if (redo_n >= STROKE_MAX) { stroke_free(&redo_s[0]);
        for (int i = 1; i < STROKE_MAX; i++) redo_s[i - 1] = redo_s[i];
        redo_n = STROKE_MAX - 1; }
    redo_s[redo_n++] = s;
    return 1;
}

static int paint_redo(void) {
    if (redo_n <= 0) return 0;
    pstroke s = redo_s[redo_n - 1];
    redo_n--;
    if (undo_n >= STROKE_MAX) { stroke_free(&undo_s[0]);
        for (int i = 1; i < STROKE_MAX; i++) undo_s[i - 1] = undo_s[i];
        undo_n = STROKE_MAX - 1; }
    undo_s[undo_n++] = s;
    return 1;
}

/* ---- 重绘 --------------------------------------------------------------- */

static void paint_seed(uint8_t *buf) {
    /* 初始种子：棋盘 + 渐变 + 强调色方块（保持 shot-canvas / pixel 门禁几何与
     * 前景像素口径不回退）。 */
    for (int y = 0; y < PH; y++)
        for (int x = 0; x < PW; x++) {
            uint8_t *p = buf + (y * PW + x) * 3;
            p[0] = 30; p[1] = 30; p[2] = 38;
        }
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            int on = ((x / 8) ^ (y / 8)) & 1;
            uint8_t *p = buf + (y * PW + x) * 3;
            if (on) { p[0] = 232; p[1] = 232; p[2] = 236; }
            else    { p[0] = 24;  p[1] = 24;  p[2] = 30;  }
        }
    for (int y = 0; y < PH; y++)
        for (int x = 72; x < PW; x++) {
            uint8_t *p = buf + (y * PW + x) * 3;
            int t = (x - 72) * 255 / (PW - 72);
            p[0] = 40; p[1] = (uint8_t)t; p[2] = 255;
        }
    const struct style *tok = gui_active_style();
    for (int y = 80; y < 96; y++)
        for (int x = 72; x < 88; x++) {
            uint8_t *p = buf + (y * PW + x) * 3;
            p[0] = (uint8_t)(tok->accent >> 16);
            p[1] = (uint8_t)(tok->accent >> 8);
            p[2] = (uint8_t)tok->accent;
        }
}

static void paint_repaint(void) {
    uint8_t *buf = paint_buf();
    if (!buf) return;
    uint32_t paper = paper_color();
    for (int y = 0; y < PH; y++)
        for (int x = 0; x < PW; x++) {
            uint8_t *p = buf + (y * PW + x) * 3;
            p[0] = (uint8_t)(paper >> 16);
            p[1] = (uint8_t)(paper >> 8);
            p[2] = (uint8_t)paper;
        }
    for (int i = 0; i < undo_n; i++) stroke_replay(buf, &undo_s[i]);
    if (stroking && cur.n > 0) stroke_replay(buf, &cur);
    cv_dirty(paint_cv, 0, 0, PW, PH);
}

static void paint_update_status(void) {
    static const char *tn[] = {
        "Pen", "Eraser", "Line", "Rect", "Ellipse", "Picker"
    };
    static const char *tn_zh[] = {
        "画笔", "橡皮", "直线", "矩形", "椭圆", "取色"
    };
    xcopy(paint_status_buf, sizeof(paint_status_buf),
          trs(tn[cur_tool], tn_zh[cur_tool]));
    xcat(paint_status_buf, sizeof(paint_status_buf), "  w=");
    xnum(paint_status_buf, sizeof(paint_status_buf), (uint32_t)cur_width);
    xcat(paint_status_buf, sizeof(paint_status_buf), "  undo=");
    xnum(paint_status_buf, sizeof(paint_status_buf), (uint32_t)undo_n);
    xcat(paint_status_buf, sizeof(paint_status_buf), "/");
    xnum(paint_status_buf, sizeof(paint_status_buf), (uint32_t)STROKE_MAX);
    block *st = btable_get(paint_status);
    if (st) { st->text = paint_status_buf; gui_mark_dirty(st->id); }
}

/* ---- 坐标映射：绝对屏幕 → 逻辑画布 ------------------------------------- */

static int paint_local(int mx, int my, int *lx, int *ly) {
    block *b = btable_get(paint_cv);
    if (!b || b->w <= 0 || b->h <= 0) return 0;
    if (mx < b->x || mx >= b->x + b->w || my < b->y || my >= b->y + b->h)
        return 0;
    *lx = (mx - b->x) * PW / b->w;
    *ly = (my - b->y) * PH / b->h;
    if (*lx < 0) *lx = 0;
    if (*lx >= PW) *lx = PW - 1;
    if (*ly < 0) *ly = 0;
    if (*ly >= PH) *ly = PH - 1;
    return 1;
}

/* ---- 落盘：未压缩 24bpp BMP（PNG 编码器不可用，见文件头限制） ------------ */

static int paint_save_bmp(void) {
    fs_mkdir("/home/screenshots");
    char path[FS_PATH_MAX];
    int seq = 1;
    for (; seq <= 9; seq++) {
        xcopy(path, sizeof(path), "/home/screenshots/draw-");
        xnum(path, sizeof(path), (uint32_t)seq);
        xcat(path, sizeof(path), ".bmp");
        uint32_t cl, sz;
        if (fs_resolve_file(path, &cl, &sz) != 0) break;
    }
    if (seq > 9) { xcopy(paint_status_buf, sizeof(paint_status_buf),
                          trs("save: slots full", "保存：槽位已满")); return -1; }

    int stride = (PW * 3 + 3) & ~3;
    int hdr = 54;
    int bytes = hdr + PH * stride;
    uint8_t *out = kvmalloc((uint32_t)bytes, 16);
    if (!out) { xcopy(paint_status_buf, sizeof(paint_status_buf),
                      trs("save: out of memory", "保存：内存不足")); return -1; }
    for (int i = 0; i < bytes; i++) out[i] = 0;

    uint32_t file_size = (uint32_t)bytes;
    out[0] = 'B'; out[1] = 'M';
    out[2] = (uint8_t)(file_size); out[3] = (uint8_t)(file_size >> 8);
    out[4] = (uint8_t)(file_size >> 16); out[5] = (uint8_t)(file_size >> 24);
    out[10] = 54;                                   /* data offset */
    out[14] = 40;                                   /* info header size */
    out[18] = (uint8_t)PW; out[19] = (uint8_t)(PW >> 8);
    out[22] = (uint8_t)PH; out[23] = (uint8_t)(PH >> 8);
    out[26] = 1;                                   /* planes */
    out[28] = 24;                                  /* bpp */
    uint32_t img_size = (uint32_t)(PH * stride);
    out[34] = (uint8_t)img_size; out[35] = (uint8_t)(img_size >> 8);
    out[36] = (uint8_t)(img_size >> 16); out[37] = (uint8_t)(img_size >> 24);

    uint8_t *buf = paint_buf();
    for (int y = 0; y < PH; y++) {
        int dst_y = PH - 1 - y;                     /* BMP bottom-up */
        uint8_t *d = out + hdr + dst_y * stride;
        const uint8_t *s = buf + y * PW * 3;
        for (int x = 0; x < PW; x++) {
            d[x * 3 + 0] = s[x * 3 + 2];            /* BGR */
            d[x * 3 + 1] = s[x * 3 + 1];
            d[x * 3 + 2] = s[x * 3 + 0];
        }
    }
    int rc = fs_write_raw_mode(path, (char *)out, (uint32_t)bytes, 0);
    kvmfree(out);
    if (rc == 0) {
        /* 探针回验记录：落盘成功把路径与 rc 打串口（GUI 帧不可读文本，串口是唯一测量源）。 */
        ser_write("PAINT:save rc=0 path="); ser_write(path); ser_write("\n");
        xcopy(paint_status_buf, sizeof(paint_status_buf), trs("saved ", "已保存 "));
        xcat(paint_status_buf, sizeof(paint_status_buf), path);
    } else {
        char nbuf[12]; nbuf[0] = 0;
        xnum(nbuf, sizeof(nbuf), (uint32_t)rc);
        ser_write("PAINT:save rc="); ser_write(nbuf); ser_write("\n");
        xcopy(paint_status_buf, sizeof(paint_status_buf), trs("save failed", "保存失败"));
    }
    return rc;
}

/* ---- 控件回调 ----------------------------------------------------------- */

static blk_spec cv_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer; s.z = 0;
    s.visible = 1; s.focusable = 0; s.inert = 0;
    s.role_fg = ROLE_FG; s.role_accent = ROLE_ACCENT;
    s.role_bg = ROLE_PANEL;
    s.fg = INHERIT_COLOR; s.bg = INHERIT_COLOR; s.accent = INHERIT_COLOR;
    s.scale = 1; s.border_w = border;
    return s;
}

static void paint_root_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (!paint_active) return;
    gui_raise_to_front(paint_root);
    gui_set_key_hook(0, 0);
    ser_write("FOCUS:kind=canvas idx=0\n");
}

static void paint_cv_click(block_id id, int32_t lx, int32_t ly) {
    (void)id;
    if (!paint_active) return;
    block *b = btable_get(paint_cv);
    int lcx = lx, lcy = ly;
    if (b && b->w > 0) {
        lcx = lx * PW / b->w; lcy = ly * PH / b->h;
    }
    if (cur_tool == TOOL_PICK) {
        uint8_t *buf = paint_buf();
        if (buf && lcx >= 0 && lcx < PW && lcy >= 0 && lcy < PH) {
            uint8_t *p = buf + (lcy * PW + lcx) * 3;
            picked_color = ((uint32_t)p[0] << 16) |
                           ((uint32_t)p[1] << 8) | p[2];
        }
        paint_update_status();
        return;
    }
    stroke_reset(&cur);
    stroke_add_point(&cur, lcx, lcy);
    ax = bx = lcx; ay = by = lcy;
    stroking = 1;
}

static void paint_tool_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    cur_tool = (int)(intptr_t)b->usr;
    picked_color = 0;
    paint_update_status();
}

static void paint_color_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    cur_color_idx = (int)(intptr_t)b->usr;
    picked_color = 0;
    paint_update_status();
}

static void paint_w_down(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (cur_width > 1) cur_width--;
    paint_update_status();
}
static void paint_w_up(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (cur_width < 8) cur_width++;
    paint_update_status();
}
static void paint_undo_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    paint_undo(); paint_repaint(); paint_update_status();
}
static void paint_redo_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    paint_redo(); paint_repaint(); paint_update_status();
}
static void paint_clear_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    redo_clear();
    for (int i = 0; i < undo_n; i++) stroke_free(&undo_s[i]);
    undo_n = 0;
    paint_repaint(); paint_update_status();
}
static void paint_save_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    paint_save_bmp();
    block *st = btable_get(paint_status);
    if (st) { st->text = paint_status_buf; gui_mark_dirty(st->id); }
}

static void paint_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    gui_canvas_close_all();
}

static int paint_key(int code, void *ud) {
    (void)ud;
    if (!paint_active) return 0;
    if (code == 27) { gui_canvas_close_all(); return 1; }
    if (code == 19) { paint_save_bmp(); paint_update_status(); return 1; }  /* Ctrl+S */
    if (code == 26) { paint_undo(); paint_repaint(); paint_update_status(); return 1; } /* Ctrl+Z */
    if (code == 25) { paint_redo(); paint_repaint(); paint_update_status(); return 1; } /* Ctrl+Y */
    return 0;
}

/* ---- 帧驱动：轮询指针，维护在笔笔触 ------------------------------------- */

void gui_canvas_frame_tick(void) {
    if (!paint_active) return;
    block *b = btable_get(paint_cv);
    if (!b) return;

    if (stroking) {
        int mx, my; uint8_t btn = 0;
        mouse_get_state(&mx, &my, &btn);
        int lx, ly;
        int inside = paint_local(mx, my, &lx, &ly);
        if (!(btn & MOUSE_BTN_LEFT) || !inside) {
            stroking = 0;
            commit_stroke();
            paint_repaint();
            paint_update_status();
        } else {
            bx = lx; by = ly;
            if (cur.tool == TOOL_PEN || cur.tool == TOOL_ERASE)
                stroke_add_point(&cur, lx, ly);
            else if (cur.n == 1)
                stroke_add_point(&cur, lx, ly);
            else if (cur.n > 1) { cur.x[cur.n - 1] = (int16_t)lx;
                                  cur.y[cur.n - 1] = (int16_t)ly; }
            paint_repaint();
        }
    }
}

/* ---- 打开 / 关闭 --------------------------------------------------------- */

void gui_canvas_close_all(void) {
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(paint_root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    if (paint_root) { b_remove(paint_root); paint_root = 0; }
    for (int i = 0; i < undo_n; i++) stroke_free(&undo_s[i]);
    for (int i = 0; i < redo_n; i++) stroke_free(&redo_s[i]);
    undo_n = redo_n = 0;
    stroke_free(&cur);
    stroking = 0;
    for (int i = 0; i < 2; i++) cv_free_record(&cv_pool[i]);
    paint_active = 0;
    paint_cv = paint_status = 0;
    gui_set_key_hook(0, 0);
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

static block_id paint_make_button(block_id row, int w, const char *en,
                                  const char *zh,
                                  void (*fn)(block_id, int32_t, int32_t)) {
    blk_spec bp = cv_panel(LAYER_WORK, w, 22, 1);
    bp.role_bg = ROLE_PANEL;
    bp.corner_tl = bp.corner_tr = bp.corner_bl = bp.corner_br = 8;
    bp.on_click = fn;
    return b_button(row, &bp, trs(en, zh));
}

void gui_canvas_demo(void) {
    gui_canvas_close_all();
    block_id root_id = gui_root_block()->id;

    cur_tool = TOOL_PEN;
    cur_color_idx = 0;
    cur_width = 3;
    picked_color = 0;
    undo_n = redo_n = 0; stroking = 0;
    memset(&cur, 0, sizeof(cur));

    /* 三行控件（工具 / 调色板 / 动作）各自收在内容宽内，避免溢出子块落到窗口外。 */
    blk_spec root = cv_panel(LAYER_WORK, PW + 16, PH + 120, 1);
    root.pad_l = 8; root.pad_r = 8; root.pad_t = 8; root.pad_b = 8;
    root.gap = 4;
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;
    root.on_click = paint_root_click;
    paint_root = b_column(root_id, &root);
    block *pr = btable_get(paint_root);
    gui_set_pos(pr, 150, 80);
    pr->st.corner_radius = 16;
    ui_z_front(pr);

    /* 标题条：标签 + 关闭圆点。 */
    blk_spec title = cv_panel(LAYER_WORK, PW, 16, 0);
    title.role_bg = ROLE_BAR; title.bg = INHERIT_COLOR;
    title.align_cross = XALN_STRETCH;
    title.align_main = ALN_SPACE_BETWEEN;
    block_id ibar = b_row(paint_root, &title);
    b_text(ibar, 0, trs("Paint", "绘图"));
    gui_tbar_t tbar;
    gui_tbar_dots(ibar, &title, 16, paint_close_click, 0, 1, &tbar);

    /* 画布块：逻辑 PW×PH，随窗口横向拉伸；映射在 paint_local 内做缩放。 */
    blk_spec cv = cv_panel(LAYER_WORK, PW, PH, 0);
    cv.focusable = 1;
    cv.align_cross = XALN_STRETCH;
    cv.on_click = paint_cv_click;
    paint_cv = b_canvas(paint_root, &cv, PW, PH);
    block *cb = btable_get(paint_cv);
    if (cb) {
        uint8_t *buf = cb->buf;
        if (buf) paint_seed(buf);
        cv_dirty(paint_cv, 0, 0, PW, PH);
    }

    /* 工具行：笔/橡皮/直线/矩形/椭圆/取色。 */
    blk_spec trow = cv_panel(LAYER_WORK, PW, 22, 0);
    trow.bg = INHERIT_COLOR; trow.gap = 4;
    block_id tr = b_row(paint_root, &trow);
    static const char *ten[] = { "Pen", "Eraser", "Line", "Rect", "Ellipse", "Picker" };
    static const char *tzh[] = { "画笔", "橡皮", "直线", "矩形", "椭圆", "取色" };
    for (int i = 0; i < TOOL_N; i++) {
        blk_spec bp = cv_panel(LAYER_WORK, 26, 22, 1);
        bp.role_bg = ROLE_PANEL;
        bp.corner_tl = bp.corner_tr = bp.corner_bl = bp.corner_br = 8;
        bp.on_click = paint_tool_click;
        bp.usr = (void *)(intptr_t)i;
        b_button(tr, &bp, trs(ten[i], tzh[i]));
    }

    /* 调色板行：6 个色样，单独一行收在内容宽内。 */
    blk_spec prow = cv_panel(LAYER_WORK, PW, 22, 0);
    prow.bg = INHERIT_COLOR; prow.gap = 6;
    block_id prw = b_row(paint_root, &prow);
    for (int i = 0; i < palette_n(); i++) {
        blk_spec sw = cv_panel(LAYER_WORK, 18, 18, 1);
        sw.role_bg = ROLE_NONE;
        sw.bg = palette_color(i);
        sw.on_click = paint_color_click;
        sw.usr = (void *)(intptr_t)i;
        b_button(prw, &sw, "");
    }

    /* 动作行：笔宽 +/-、撤销/重做/清空/保存。 */
    blk_spec arow = cv_panel(LAYER_WORK, PW, 22, 0);
    arow.bg = INHERIT_COLOR; arow.gap = 4;
    block_id ar = b_row(paint_root, &arow);
    paint_make_button(ar, 26, "-", "-", paint_w_down);
    paint_make_button(ar, 26, "+", "+", paint_w_up);
    paint_make_button(ar, 26, "Undo", "撤销", paint_undo_click);
    paint_make_button(ar, 26, "Redo", "重做", paint_redo_click);
    paint_make_button(ar, 26, "Clear", "清空", paint_clear_click);
    paint_make_button(ar, 26, "Save", "保存", paint_save_click);

    /* 状态行。 */
    blk_spec st = cv_panel(LAYER_WORK, PW, 16, 0);
    st.anchor = ANC_B;
    st.align_cross = XALN_STRETCH;
    paint_status = b_text(paint_root, &st, paint_status_buf);
    paint_update_status();

    layout_run();
    paint_active = 1;
    gui_set_key_hook(paint_key, 0);
    gui_mark_dirty_union(pr, pr->x, pr->y, pr->w, pr->h);
}

/* 探针读取口径（chrome.c 探针打点使用）。 */
int  gui_canvas_active(void) { return paint_active; }
int  gui_canvas_w(void)       { return PW; }
int  gui_canvas_h(void)       { return PH; }
