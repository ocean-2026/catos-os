/*
 * paint.c -- LFB 原语封装与节点绘制（规格 §5）。
 *
 * 原语：fill_rect / blit24 / draw_text（8x16 位图字形）/ draw_border。
 * 全部走裁剪栈：clip 矩形与父链求交；无效区域外不写 VRAM。
 * v1 无 alpha / 圆角 / 阴影 / 半透明；位图 1:1 blit，越界裁剪。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "gui/svg.h"
#include "gfx24.h"
#include "render_be.h"
#include "paging.h"
#include "serial_log.h"

/* 裁剪不再用定深栈（旧 CLIP_DEPTH=8 静态数组在 .bss，超深即静默丢裁剪）。
 * 生效裁剪口是单值 clip_rect_t，随 paint_node 递归帧按值下传：子帧
 * clip' = 父帧 clip ∩ 自身生效区；递归深度天然被树深约束，不另设上限，
 * 也不动态分配裁剪缓冲。 */
typedef struct { int x0, y0, x1, y1; int on; } clip_rect_t;
static clip_rect_t g_clip;          /* 当前帧生效裁剪口（递归帧保存/还原） */

/* T-2026-12-12-07 崩前最后绘制点：异常入口打印 id/kind/render 指针，
 * 用于区分「悬空 block 上跑旧 render」与「render 函数内部炸」。 */
volatile uint32_t g_draw_id, g_draw_kind, g_draw_render;

/* PF:NODE 环形留档（临时诊断，只记最近 8 个进入绘制的节点；不改控制流）。 */
#define PF_NODE_RING 8
static struct { uint32_t seq, id, kind, render, parent; } pf_node_ring[PF_NODE_RING];
static uint32_t pf_node_n;

/* 降级直画路径的窗口矩形裁剪栈：damage 口之上再交窗口根矩形，用完弹回。 */
#define CLIP_STACK_MAX 8
static clip_rect_t g_clip_stack[CLIP_STACK_MAX];
static int g_clip_sp;

static clip_rect_t clip_none(void) {
    clip_rect_t c;
    c.x0 = 0; c.y0 = 0; c.x1 = disp_w(); c.y1 = disp_h(); c.on = 0;
    return c;
}

/* c ∩ 矩形 (x,y,w,h)；c.on=0 时直接取该矩形。退化矩形收敛为空口。 */
static clip_rect_t clip_with(clip_rect_t c, int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) { c.x0 = c.x1; c.y0 = c.y1; return c; }
    if (!c.on) {
        c.x0 = x; c.y0 = y; c.x1 = x + w; c.y1 = y + h; c.on = 1;
        return c;
    }
    if (x > c.x0) c.x0 = x;
    if (y > c.y0) c.y0 = y;
    if (x + w < c.x1) c.x1 = x + w;
    if (y + h < c.y1) c.y1 = y + h;
    if (c.x1 < c.x0) c.x1 = c.x0;
    if (c.y1 < c.y0) c.y1 = c.y0;
    return c;
}

/* 平移栈（OVF_SCROLL 视口偏移；只改绘制落点，不改子块几何）。 */
#define TRANS_DEPTH 8
static int tr_stack[TRANS_DEPTH][2];
static int tr_depth;

static void paint_trans_push(int dx, int dy) {
    if (tr_depth >= TRANS_DEPTH) return;
    int px = tr_depth ? tr_stack[tr_depth - 1][0] : 0;
    int py = tr_depth ? tr_stack[tr_depth - 1][1] : 0;
    tr_stack[tr_depth][0] = px + dx;
    tr_stack[tr_depth][1] = py + dy;
    tr_depth++;
}

static void paint_trans_pop(void) {
    if (tr_depth > 0) tr_depth--;
}

static int trans_x(void) { return tr_depth ? tr_stack[tr_depth - 1][0] : 0; }
static int trans_y(void) { return tr_depth ? tr_stack[tr_depth - 1][1] : 0; }

/* 帧级裁剪口（damage 矩形）：与当前口求交。递归路径不再走 push/pop，
 * 裁剪口由 paint_node 帧内保存/还原；pop 保留空壳兼容旧符号引用。 */
void paint_clip_push(int x, int y, int w, int h) {
    g_clip = clip_with(g_clip, x, y, w, h);
}

void paint_clip_pop(void) {
    /* 单值裁剪无栈可弹；递归帧退出时由 paint_node_r 还原父帧口。 */
}

/* 降级直画：在当前裁剪口上再交一个窗口根矩形，保存旧口以便弹回。 */
void paint_clip_push_window(int x, int y, int w, int h) {
    if (g_clip_sp < CLIP_STACK_MAX) g_clip_stack[g_clip_sp++] = g_clip;
    g_clip = clip_with(g_clip, x, y, w, h);
}

void paint_clip_pop_window(void) {
    if (g_clip_sp > 0) g_clip = g_clip_stack[--g_clip_sp];
}

static int clip_rect(int *x, int *y, int *w, int *h) {
    if (g_clip.on) {
        if (*x < g_clip.x0) { *w += *x - g_clip.x0; *x = g_clip.x0; }
        if (*y < g_clip.y0) { *h += *y - g_clip.y0; *y = g_clip.y0; }
        if (*x + *w > g_clip.x1) *w = g_clip.x1 - *x;
        if (*y + *h > g_clip.y1) *h = g_clip.y1 - *y;
    }
    return *w > 0 && *h > 0;
}

/* 当前正在绘制的块：blit 路径据此取覆盖率（签名冻结，靠绘制期线程态传递）。 */
static const block *paint_cur;

/* A7.4 帧日志：本帧实际写入像素数 + 本帧合成裁剪口记录。
 * 只读统计，不参与绘制决策；帧首由 compose.c 复位。 */
static uint32_t s_paint_px;
#define PAINT_CLIP_REC_MAX 8
static struct { int x, y, w, h; } s_clip_rec[PAINT_CLIP_REC_MAX];
static int s_clip_rec_n;
static uint32_t s_clip_rec_total;

void paint_px_reset(void) { s_paint_px = 0; }
uint32_t paint_px_count(void) { return s_paint_px; }

void paint_clip_record_reset(void) { s_clip_rec_n = 0; s_clip_rec_total = 0; }
uint32_t paint_clip_record_count(void) { return s_clip_rec_total; }
int paint_clip_record_get(int i, int *x, int *y, int *w, int *h) {
    if (i < 0 || i >= s_clip_rec_n) return 0;
    *x = s_clip_rec[i].x; *y = s_clip_rec[i].y;
    *w = s_clip_rec[i].w; *h = s_clip_rec[i].h;
    return 1;
}

static void blend_px(int x, int y, uint32_t color, int cov);
static int  clip_putpx(int x, int y, uint32_t rgb);
static int  cap2_shape_declared(const block *b);

void gui_fill_rect(int x, int y, int w, int h, uint32_t rgb) {
    x -= trans_x(); y -= trans_y();
    if (!clip_rect(&x, &y, &w, &h)) return;
    s_paint_px += (uint32_t)(w * h);
    gfx24_rect(x, y, w, h, rgb);
}

void gui_blit24_stride(const uint8_t *src, int x, int y, int w, int h,
                       int stride) {
    if (!src || w <= 0 || h <= 0) return;
    x -= trans_x(); y -= trans_y();
    int ox = x, oy = y;
    if (!clip_rect(&x, &y, &w, &h)) return;
    /* cap2：带 alpha / 圆角的位图按覆盖率逐像素混合，不得整块覆盖。 */
    if (paint_cur && (paint_cur->alpha || cap2_shape_declared(paint_cur))) {
        for (int j = 0; j < h; j++) {
            int dy = y + j;
            for (int i = 0; i < w; i++) {
                int dx = x + i;
                const uint8_t *s = src +
                    ((uint32_t)(oy + j) * (uint32_t)stride +
                     (uint32_t)(ox + i)) * 3u;
                uint32_t sc = ((uint32_t)s[0] << 16) |
                              ((uint32_t)s[1] <<  8) | (uint32_t)s[2];
                int cov = blk_cov((block *)paint_cur, dx, dy);
                blend_px(dx, dy, sc, cov);
            }
        }
        return;
    }
    /* 裁剪后源指针按原始步进（stride 列）偏移到被保留的子矩形起点。 */
    const uint8_t *s = src +
        ((uint32_t)(y - oy) * (uint32_t)stride + (uint32_t)(x - ox)) * 3u;
    s_paint_px += (uint32_t)(w * h);
    gfx24_blit_stride(s, x, y, w, h, stride);
}

void gui_blit24(const uint8_t *src, int x, int y, int w, int h) {
    gui_blit24_stride(src, x, y, w, h, w);
}

/* v2.83 A7.3 整数最近邻缩放：列/行源索引表在进入像素循环前预计算一次，整行
 * 复用，禁止每像素做除法。mode=FIT_FILL 拉伸铺满 dst 矩形；FIT_NONE 回退 1:1。
 * 源/目标均 RGB24 紧凑排列。 */
void gui_blit24_scaled(int dx, int dy, int dw, int dh, const uint8_t *src,
                       int sw, int sh, int mode) {
    if (!src || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    if (mode == FIT_NONE) { gui_blit24(src, dx, dy, dw, dh); return; }

    dx -= trans_x(); dy -= trans_y();
    int ox = dx, oy = dy, ow = dw, oh = dh;
    if (!clip_rect(&dx, &dy, &dw, &dh)) return;

    static int col[DISP_MAX_W], row[DISP_MAX_H];
    for (int i = 0; i < ow && i < disp_w(); i++) col[i] = (i * sw) / ow;
    for (int j = 0; j < oh && j < disp_h(); j++) row[j] = (j * sh) / oh;

    int blend = paint_cur && (paint_cur->alpha || cap2_shape_declared(paint_cur));
    int xoff = dx - ox, yoff = dy - oy;   /* 裁剪后相对原始目标矩形的偏移 */
    volatile uint8_t *lfb = gfx24_lfb_ptr();
    int pitch = gfx24_pitch();
    uint8_t stride = gfx24_stride();
    int packed4 = (stride == 4u) && lfb;
    for (int j = 0; j < dh; j++) {
        int sy = row[yoff + j];
        const uint8_t *srow = src + (uint32_t)sy * (uint32_t)sw * 3u;
        int X = dx, Y = dy + j;
        volatile uint8_t *drow = packed4 ? lfb + (uint32_t)Y * (uint32_t)pitch : 0;
        for (int i = 0; i < dw; i++) {
            int sx = col[xoff + i];
            const uint8_t *p = srow + (uint32_t)sx * 3u;
            uint32_t sc = ((uint32_t)p[0] << 16) |
                          ((uint32_t)p[1] <<  8) | (uint32_t)p[2];
            if (blend) {
                int cov = blk_cov((block *)paint_cur, X + i, Y);
                blend_px(X + i, Y, sc, cov);
            } else if (packed4) {
                volatile uint32_t *dp = (volatile uint32_t *)(drow + (uint32_t)(X + i) * 4u);
                *dp = sc | (0xFFu << 24);
                s_paint_px++;
            } else {
                clip_putpx(X + i, Y, sc);
            }
        }
    }
}

/* v2.83 A7.3 指针逆映射：块内局部坐标 -> 源图像坐标（最近邻同口径）。
 * fit=NONE 或源/目标尺寸缺失时恒等映射；结果按源尺寸钳制不越界。 */
void gui_fit_inv_map(block *b, int lx, int ly, int *sx, int *sy) {
    if (!b || !sx || !sy) return;
    if (b->fit == FIT_NONE || b->pix_w <= 0 || b->pix_h <= 0 ||
        b->w <= 0 || b->h <= 0) { *sx = lx; *sy = ly; return; }
    int mx = (lx * b->pix_w) / b->w;
    int my = (ly * b->pix_h) / b->h;
    if (mx < 0) mx = 0; if (mx >= b->pix_w) mx = b->pix_w - 1;
    if (my < 0) my = 0; if (my >= b->pix_h) my = b->pix_h - 1;
    *sx = mx; *sy = my;
}

void gui_draw_text(int x, int y, const char *txt, uint32_t fg, uint8_t scale) {
    if (!txt) return;
    x -= trans_x(); y -= trans_y();
    if (scale != 2) scale = 1;
    int step = 8 * scale;
    for (const char *p = txt; *p; p++) {
        const unsigned char *g = render_font_glyph((unsigned char)*p);
        for (int j = 0; j < 16; j++) {
            unsigned row = g[j];
            for (int i = 0; i < 8; i++) {
                if (!(row & (1u << (7 - i)))) continue;
                if (scale == 2) {
                    clip_putpx(x + i * 2,     y + j * 2,     fg);
                    clip_putpx(x + i * 2 + 1, y + j * 2,     fg);
                    clip_putpx(x + i * 2,     y + j * 2 + 1, fg);
                    clip_putpx(x + i * 2 + 1, y + j * 2 + 1, fg);
                } else {
                    clip_putpx(x + i, y + j, fg);
                }
            }
        }
        x += step;
    }
}


/* v2.83 T-05：UTF-8 画字（ASCII 步进 8px，宽字 16px 双宽）。
 * 终端与记事本共用：宽字走 render_font_hz 的 16×16 点阵，亚宽字回退 8×16。 */
static int u8_dec(const char *p, uint32_t *cp) {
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

int gui_text_width_utf8(const char *txt) {
    int w = 0;
    if (!txt) return 0;
    const char *p = txt;
    while (*p) {
        uint32_t cp; int n = u8_dec(p, &cp);
        if (!n) break;
        if (cp >= 0x1100u && render_font_hz(cp)) w += 16;
        else w += 8;
        p += n;
    }
    return w;
}

void gui_draw_text_utf8(int x, int y, const char *txt, uint32_t fg, uint8_t scale) {
    if (!txt) return;
    x -= trans_x(); y -= trans_y();
    if (scale != 2) scale = 1;
    const char *p = txt;
    while (*p) {
        uint32_t cp; int n = u8_dec(p, &cp);
        if (!n) break;
        const uint8_t *hz = (cp >= 0x1100u) ? render_font_hz(cp) : 0;
        if (hz) {
            for (int r = 0; r < 16; r++) {
                for (int c = 0; c < 16; c++) {
                    if (!(hz[r * 2 + (c >> 3)] & (1u << (7 - (c & 7)))) ) continue;
                    if (scale == 2) {
                        clip_putpx(x + c * 2,     y + r * 2,     fg);
                        clip_putpx(x + c * 2 + 1, y + r * 2,     fg);
                        clip_putpx(x + c * 2,     y + r * 2 + 1, fg);
                        clip_putpx(x + c * 2 + 1, y + r * 2 + 1, fg);
                    } else {
                        clip_putpx(x + c, y + r, fg);
                    }
                }
            }
            x += 16 * scale;
        } else {
            const unsigned char *g = render_font_glyph((unsigned char)cp);
            for (int r = 0; r < 16; r++)
                for (int c = 0; c < 8; c++) {
                    if (!(g[r] & (1u << (7 - c)))) continue;
                    if (scale == 2) {
                        clip_putpx(x + c * 2,     y + r * 2,     fg);
                        clip_putpx(x + c * 2 + 1, y + r * 2,     fg);
                        clip_putpx(x + c * 2,     y + r * 2 + 1, fg);
                        clip_putpx(x + c * 2 + 1, y + r * 2 + 1, fg);
                    } else {
                        clip_putpx(x + c, y + r, fg);
                    }
                }
            x += 8 * scale;
        }
        p += n;
    }
}

void gui_draw_border(int x, int y, int w, int h, uint32_t color, uint8_t bw) {
    if (w <= 0 || h <= 0) return;
    if (bw < 1) bw = 1;
    /* 外层 1px 描边。 */
    gui_fill_rect(x, y, w, 1, color);
    gui_fill_rect(x, y + h - 1, w, 1, color);
    gui_fill_rect(x, y, 1, h, color);
    gui_fill_rect(x + w - 1, y, 1, h, color);
    if (bw >= 2) {
        /* v1 第二层：内缩 1px 的同色细线（无阴影/无圆角）。 */
        gui_fill_rect(x + 1, y + 1, w - 2, 1, color);
        gui_fill_rect(x + 1, y + h - 2, w - 2, 1, color);
        gui_fill_rect(x + 1, y + 1, 1, h - 2, color);
        gui_fill_rect(x + w - 2, y + 1, 1, h - 2, color);
    }
}

/* ---- 样式继承：显式色 → 父链 → 活动令牌角色（三级回落） ------------- */

static uint32_t role_token(uint8_t role, const struct style *tok) {
    switch (role) {
    case ROLE_FG:     return tok->fg;
    case ROLE_BG:     return tok->bg;
    case ROLE_PANEL:  return tok->panel;
    case ROLE_BAR:    return tok->bar;
    case ROLE_ACCENT: return tok->accent;
    case ROLE_BORDER: return tok->border;
    case ROLE_LINE:   return tok->line;
    /* v2.92 主题风格扩展角色（原本主题取等价默认值，零漂移）。 */
    case ROLE_TITLE:   return tok->title_a;
    case ROLE_TITLE_FG:return tok->title_fg;
    case ROLE_TASKBAR: return tok->bar_a;
    case ROLE_DESK_FG: return tok->desk_fg;
    case ROLE_PAPER:   return tok->paper;
    case ROLE_START:   return tok->start_a;
    case ROLE_MUTED:   return tok->muted;
    default:          return 0;
    }
}

static uint32_t resolve_color(block *b, int which) {
    const struct style *tok = gui_active_style();
    block *cur = b;
    while (cur) {
        if (which == 0) {
            if (cur->st.fg)       return cur->st.fg;
            if (cur->st.role_fg)  return role_token(cur->st.role_fg, tok);
        }
        if (which == 1) {
            if (cur->st.bg)       return cur->st.bg;
            if (cur->st.role_bg)  return role_token(cur->st.role_bg, tok);
        }
        if (which == 2) {
            if (cur->st.accent)       return cur->st.accent;
            if (cur->st.role_accent)  return role_token(cur->st.role_accent, tok);
        }
        cur = cur->parent;
    }
    return which == 1 ? tok->bg : tok->fg;
}

/* NO_FILL_COLOR 是「透明无底」哨兵，不是可填充色：容器/文本/浮层铺底条件
 * 必须把它算作未声明底色，否则标题栏钮组会在父条上再铺一块近白方块。 */
static int declared_bg(block *b) {
    return (b->st.bg && b->st.bg != NO_FILL_COLOR) || b->st.role_bg;
}

int gui_text_trim(const char *txt, int max_w, uint8_t scale,
                  char *out, int outsz) {
    int step = 8 * scale;
    int cap = max_w / step;
    int len = 0;
    while (txt && txt[len]) len++;
    if (len <= cap) {
        int n = len < outsz - 1 ? len : outsz - 1;
        for (int i = 0; i < n; i++) out[i] = txt[i];
        out[n] = 0;
        return len;
    }
    /* 超宽截断，尾部补 "..."。 */
    int keep = cap - 3;
    if (keep < 0) keep = 0;
    int o = 0;
    for (int i = 0; i < keep && o < outsz - 4; i++) out[o++] = txt[i];
    out[o++] = '.'; out[o++] = '.'; out[o++] = '.'; out[o] = 0;
    return len;
}

/* ---- cap3：角部离线掩码（ARC / SQ5 / SQ45 三套，4×4 子采样面积覆盖率） ---- */

#define CALM_R_N 4
static const int CALM_RADII[CALM_R_N] = { 8, 12, 16, 24 };

/* cap3 形态下标：0=ARC（n=2.0 圆），1=SQ5（n=5.0 超椭圆，旧 calm 档位），
 * 2=SQ45（n=4.5 超椭圆）。每套 4 档 × 24×24，合计 3×2304 B .bss。 */
#define CAP3_ARC   0
#define CAP3_SQ5   1
#define CAP3_SQ45  2
#define CAP3_N_SHAPE 3
static const int CAP3_N10[CAP3_N_SHAPE] = { 20, 50, 45 };  /* 阶数 ×10 */

static uint8_t cap3_tab[CAP3_N_SHAPE][CALM_R_N][24][24];
static uint8_t cap3_built;                  /* 位图：bit<shape> 已生成 */
static int     cap3_warn_n_range;           /* WARN_RADIUS_N_RANGE 计数 */

/* Q16 整数平方根：输入 x ≤ 2^32，输出 floor(sqrt(x))（Q16 域 0..65535）。 */
static uint32_t q16_sqrt(uint32_t x) {
    uint32_t r = 0, b = 1u << 16;
    while (b) {
        uint32_t t = r + b;
        if ((uint64_t)t * t <= (uint64_t)x) r = t;
        b >>= 1;
    }
    return r;
}

/* 单个子样本是否在超椭圆内部：|u|^n + |v|^n <= r^n（纯整数，无浮点/SSE）。
 * u8/v8/r8 均为 1/8 px 单位；n10 = 阶数 ×10（20/45/50）。 */
static int cap3_inside(int u8, int v8, int r8, int n10) {
    if (u8 < 0) u8 = -u8;
    if (v8 < 0) v8 = -v8;
    if (n10 == 20) {
        uint64_t a = (uint64_t)u8 * (uint64_t)u8;
        uint64_t b = (uint64_t)v8 * (uint64_t)v8;
        uint64_t rr = (uint64_t)r8 * (uint64_t)r8;
        return a + b <= rr;
    }
    /* Q16 归一化：F = |u|/r ∈ [0,65535]。 */
    uint32_t fu = (uint32_t)u8 * 65535u / (uint32_t)r8;
    uint32_t fv = (uint32_t)v8 * 65535u / (uint32_t)r8;
    uint32_t pu, pv;
    uint32_t u2 = (fu * fu) >> 16, v2 = (fv * fv) >> 16;
    if (n10 == 50) {
        uint32_t u4 = (u2 * u2) >> 16, v4 = (v2 * v2) >> 16;
        pu = (u4 * fu) >> 16;
        pv = (v4 * fv) >> 16;
    } else { /* 45：n=4.5 = u^4 · sqrt(u) */
        uint32_t u4 = (u2 * u2) >> 16, v4 = (v2 * v2) >> 16;
        pu = (u4 * q16_sqrt(fu << 16)) >> 16;
        pv = (v4 * q16_sqrt(fv << 16)) >> 16;
    }
    return pu + pv <= 65535u;
}

/*
 * cap3: 面积采样重写入口 —— 单个 r×r 覆盖率表的唯一生成点。
 *
 * 表布局：UL 象限 row-major，out[dy*r+dx] ∈ [0,255]；255=块内，0=角外。
 * 每像素 4×4=16 个子样本（八分量中点），按形态方程判定后取计数/16 量化。
 * 档位/尺寸由调用方参数化（calm 旧档 8..24；cap2 逐角档 4..64）。
 *
 * shape_n：超椭圆阶数 ×10；20 = n=2.0（ARC），45 = n=4.5，50 = n=5.0。
 */
static void corner_mask_build(int radius, int shape_n, uint8_t *out) {
    static const int OFF[4] = { 1, 3, 5, 7 };   /* 1/8 px 子样本中点 */
    int r8 = radius * 8;
    for (int dy = 0; dy < radius; dy++)
        for (int dx = 0; dx < radius; dx++) {
            int count = 0;
            for (int sy = 0; sy < 4; sy++) {
                int y8 = dy * 8 + OFF[sy];
                for (int sx = 0; sx < 4; sx++) {
                    int x8 = dx * 8 + OFF[sx];
                    /* 角象限：u/v 为到圆心 (r,r) 的距离，角点 (0,0) 在形外。 */
                    if (cap3_inside(radius * 8 - x8, radius * 8 - y8,
                                    r8, shape_n))
                        count++;
                }
            }
            out[dy * radius + dx] = (uint8_t)(count * 255 / 16);
        }
}

/* 惰性生成指定形态的整套 calm 档位表；已生成则直接返回（built_mask 位图控制）。 */
static void cap3_ensure(int shape) {
    if (cap3_built & (1u << shape)) return;
    for (int ri = 0; ri < CALM_R_N; ri++)
        corner_mask_build(CALM_RADII[ri], CAP3_N10[shape],
                          (uint8_t *)cap3_tab[shape][ri]);
    cap3_built |= (uint8_t)(1u << shape);
}

/* 由块声明解析形态：非 SQUIRCLE 一律 ARC；SQUIRCLE 的 corner_n 仅认 0/45/50，
 * 其它值钳到 50（SQ5）并记一次 WARN_RADIUS_N_RANGE。返回表形态下标，*n10 带出阶数。
 * 告警按块去重：同一(块, 越界 n) 只计一次，避免逐像素重复累加。 */
static const block *warn_last_b;
static uint8_t      warn_last_n;

static int cap3_shape_of(const block *b, int *n10) {
    if (b->corner_shape != 1) { *n10 = 20; return CAP3_ARC; }
    uint8_t n = b->corner_n;
    if (n == 45) { *n10 = 45; return CAP3_SQ45; }
    if (n == 0 || n == 50) { *n10 = 50; return CAP3_SQ5; }
    if (warn_last_b != b || warn_last_n != n) {
        cap3_warn_n_range++;
        warn_last_b = b;
        warn_last_n = n;
    }
    *n10 = 50; return CAP3_SQ5;
}

/* ---- 探针导出（cap2p_render.c 自行 extern 声明；不入 gui_int.h） ---- */

void gui_cap3_generator(int radius, int shape_n, uint8_t *out) {
    corner_mask_build(radius, shape_n, out);
}

const uint8_t *gui_cap3_table(int shape, int ri) {
    if (shape < 0 || shape >= CAP3_N_SHAPE || ri < 0 || ri >= CALM_R_N)
        return 0;
    cap3_ensure(shape);
    return (const uint8_t *)cap3_tab[shape][ri];
}

void gui_cap3_build(int shape) {
    if (shape >= 0 && shape < CAP3_N_SHAPE) cap3_ensure(shape);
}

uint32_t gui_cap3_built_mask(void) { return cap3_built; }
int      gui_cap3_warn_count(void) { return cap3_warn_n_range; }


/* ---- 覆盖率合成：out = under*(1-cov) + color*cov，under 为当前父表面结果 ---- */

/* 像素级裁剪：clip 栈非空时丢弃框外像素。文本/图标/覆盖率的逐像素路径
 * 全部经此处收口——未声明 OVF_VISIBLE 的块内容绝不越出父框（R4 硬约束）。 */
static int clip_putpx(int x, int y, uint32_t rgb) {
    if (g_clip.on && (x < g_clip.x0 || y < g_clip.y0 ||
                      x >= g_clip.x1 || y >= g_clip.y1)) return 0;
    gfx24_putpx(x, y, rgb);
    s_paint_px++;
    return 1;
}

static void blend_px(int x, int y, uint32_t color, int cov) {
    if (cov <= 0) return;                       /* 角外：逐像素保留父表面原值 */
    if (cov >= 255) { clip_putpx(x, y, color); return; }
    uint32_t under = gfx24_getpx(x, y);
    int ia = 255 - cov;
    int r = ((int)(under >> 16 & 0xFF) * ia + (int)(color >> 16 & 0xFF) * cov) / 255;
    int g = ((int)(under >>  8 & 0xFF) * ia + (int)(color >>  8 & 0xFF) * cov) / 255;
    int b = ((int)(under      & 0xFF) * ia + (int)(color      & 0xFF) * cov) / 255;
    clip_putpx(x, y, ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b);
}

/* ---- per-corner 贴边判定：8pt 量化后坐标精确相等（容差 0）即贴边 ---- */

/* 与 layout.c::grid_snap 同口径：calm 档位下内边距归整到 {4,8,12,16,24}。 */
static int snap_pad(int v) {
    if (!gui_style_calm() || v <= 0) return v;
    static const int steps[5] = { 4, 8, 12, 16, 24 };
    for (int i = 0; i < 5; i++)
        if (v <= steps[i]) return steps[i];
    return 24;
}

/* v2.83 需求 8：智能吸附——边距 ≤ N px 视为贴边（默认 8，可关）。
 * 只在既有 per-corner 贴边判定上加容差，不重写合成器。 */
static int near_edge(int a, int b_) {
    int d = a - b_;
    if (d < 0) d = -d;
    int n = gui_desk_snap_on() ? gui_desk_snap_px() : 0;
    return d <= n;
}

static void flush_edges(block *b, int *fl, int *fr, int *ft, int *fb) {
    *fl = *fr = *ft = *fb = 0;
    block *p = b->parent;
    if (!p) { *fl = *fr = *ft = *fb = 1; return; }
    int pl = snap_pad(p->pad_l), pr = snap_pad(p->pad_r);
    int pt = snap_pad(p->pad_t), pb = snap_pad(p->pad_b);
    int cx = p->x + pl, cy = p->y + pt;
    int cw = p->w - pl - pr, ch = p->h - pt - pb;
    if (cw < 0) cw = 0;
    if (ch < 0) ch = 0;
    if (b->bleed) { cx = p->x; cy = p->y; cw = p->w; ch = p->h; }
    if (near_edge(b->x, cx))     *fl = 1;
    if (near_edge(b->x + b->w, cx + cw)) *fr = 1;
    if (near_edge(b->y, cy))     *ft = 1;
    if (near_edge(b->y + b->h, cy + ch)) *fb = 1;
    /* 同列兄弟紧贴（含吸附容差）：相接边整条方角。 */
    for (block *s = p->first_child; s; s = s->next_sibling) {
        if (s == b) continue;
        int dx = b->x - s->x; if (dx < 0) dx = -dx;
        int dw = (b->x + b->w) - (s->x + s->w); if (dw < 0) dw = -dw;
        if (dx == 0 && dw == 0) {
            if (near_edge(s->y + s->h, b->y)) *ft = 1;
            if (near_edge(b->y + b->h, s->y)) *fb = 1;
        }
    }
}

/* 2026-12-07 用户拍板（长期规则）：取消圆角合并。
 * 原实现「贴边角强制 0（直角）」就是相邻/贴边组件互削圆角的判定，现场后果：
 * 三个按钮被当成贴着容器底边 → 下两角被削成直角；标题块与按钮行各自成框 →
 * 视觉两层面板；子块按「父是直角」算位置 → 画进父圆角切掉的区域（穿模）。
 * 现在：每个控件四角一律按自己的半径画完整圆角；相邻不合并、不互削。
 * flush 参数保留只为签名兼容（flush_edges 仍供排版/探针使用，不再参与着色）。 */
static int corner_ri(int base_ri, int flush) { (void)flush; return base_ri; }

static int calm_on(void) {
    if (!gui_style_calm()) return 0;
    return gui_active_token() != TOK_HIGH_CONTRAST;
}

/* full-bleed / 根块 / chrome / 桌面底：不圆角、不加外扩边距、不画阴影。 */
static int calm_shape_eligible(block *b) {
    if (!calm_on()) return 0;
    if (b->kind == BLK_ROOT || b->bleed) return 0;
    if (b->layer == LAYER_CHROME || b->layer == LAYER_BG) return 0;
    if (b->st.corner_mode == 1) return 0;
    return 1;
}

static int calm_r_index(int w, int h) {
    int s = w < h ? w : h;
    if (s >= 128) return 3;   /* 24：应用图标 / 大型欢迎卡 */
    if (s >= 64)  return 2;   /* 16：面板 / 弹出层外框 */
    if (s >= 32)  return 1;   /* 12：按钮 / 图标卡 */
    return 0;                 /* 8：小控件 */
}

/* 取某角掩码在 (col,row) 处的覆盖率；ri=-1（方角）返回 255。 */
static int corner_cov(int ri, int r, int col, int row,
                       int w, int h, int corner) {
    if (ri < 0 || r <= 0) return 255;
    int dy, dx;
    switch (corner) {
    case 0: dy = row;            dx = col;            break;  /* TL */
    case 1: dy = row;            dx = r - 1 - (col - (w - r)); break; /* TR */
    case 2: dy = (h - 1 - row); dx = col;    break;  /* BL */
    default:dy = (h - 1 - row); dx = r - 1 - (col - (w - r)); break; /* BR */
    }
    if (dy < 0 || dy >= r || dx < 0 || dx >= r) return 255;
    return cap3_tab[CAP3_SQ5][ri][dy][dx];
}

/* 旧 calm 自动阶梯路径：沿用 n=5.0（SQ5）档位表，惰性生成。 */
static void calm_masks_init(void) { cap3_ensure(CAP3_SQ5); }

/* 逐角覆盖率填充：角带逐像素混合，中段不透明直写；cov=0 保留父表面原值。 */
/* v2.83 圆角几何（T-2026-12-06-08）：**解析式覆盖率**，不再查档位表降档。
 *
 * 旧实现 corner_fit_ri() 为了"保住直边段"按 CALM_RADII 档位一路下调
 * （16 → 12 → 8 → 无），一旦 2r >= 短边就退成直角 —— 表现为"圆角突然被切掉
 * 一块、接出一段直角"，即用户实测的矩形缺口。档位跳变（16→8）还会让同一圈
 * 边框在角上出现台阶。
 *
 * 现在：请求半径按实际短边连续裁剪 r = min(r_req, (min(w,h)-1)/2)，四角各自
 * 裁剪；覆盖率用像素中心到圆心的距离做线性抗锯齿，边与角连续，没有档位跳变，
 * 也不会出现"2r == 短边"时两弧在边中部对撞的缺口（直边段恒 >= 1px）。 */
static int corner_cov_px(int r, int dx, int dy) {
    if (r <= 0) return 255;
    /* 以 0.5px 为单位的定点：像素中心 (col+0.5,row+0.5)，圆心 (r-0.5,r-0.5)。 */
    int dxh = 2 * (dx - r) + 1;
    int dyh = 2 * (dy - r) + 1;
    int d2 = dxh * dxh + dyh * dyh;
    int rr = 2 * r;
    int R2 = rr * rr;
    if (d2 <= R2 - 2 * rr) return 255;
    if (d2 >= R2 + 2 * rr) return 0;
    return (R2 + 2 * rr - d2) * 255 / (4 * rr);
}

static void fill_round_px(block *b, int rtl, int rtr, int rbl, int rbr,
                          uint32_t color) {
    int w = b->w, h = b->h;
    if (w <= 0 || h <= 0) return;
    int cap = ((w < h ? w : h) - 1) / 2;     /* 直边段恒 >= 1px */
    if (cap < 0) cap = 0;
    if (rtl > cap) rtl = cap;
    if (rtr > cap) rtr = cap;
    if (rbl > cap) rbl = cap;
    if (rbr > cap) rbr = cap;

    for (int row = 0; row < h; row++) {
        int top = row < rtl, bot = row >= h - rbl;
        int rL = top ? rtl : (bot ? rbl : 0);
        int topR = row < rtr, botR = row >= h - rbr;
        int rR = topR ? rtr : (botR ? rbr : 0);
        int y = b->y + row;
        int dyL = top ? row : (h - 1 - row);
        int dyR = topR ? row : (h - 1 - row);
        for (int col = 0; col < rL; col++)
            blend_px(b->x + col, y, color, corner_cov_px(rL, col, dyL));
        for (int col = w - rR; col < w; col++)
            blend_px(b->x + col, y, color,
                     corner_cov_px(rR, w - 1 - col, dyR));
        int mx = rL, mw = w - rL - rR;
        if (mw > 0) gui_fill_rect(b->x + mx, y, mw, 1, color);
    }
}

/* v2.83 T-2026-12-06-13 复用入口：任意矩形按短边连续裁半径 + 解析式圆角填充。
 *
 * 资源管理器改造（T-06-20/-21/-22）要吃同一份几何：`radius:"pill"` 的 12x12
 * 圆点（2r == 短边）、20px 高搜索框（2r == 短边）都正好落在旧降档逻辑画不出
 * 胶囊的临界上。以后一律调这两个函数，不许各写一份圆角画法：
 *   int  gui_radius_fit(int r_req, int w, int h);   // r = min(r_req,(min(w,h)-1)/2)
 *   void gui_fill_round_rect(x,y,w,h,r,color);      // 四角同半径、抗锯齿、无档位跳变
 */
int gui_radius_fit(int r_req, int w, int h) {
    int s = w < h ? w : h;
    int cap = (s - 1) / 2;
    if (cap < 0) cap = 0;
    if (r_req < 0) r_req = 0;
    return r_req > cap ? cap : r_req;
}

void gui_fill_round_rect(int x, int y, int w, int h, int r, uint32_t color) {
    if (gui_active_style()->flat_geom) r = 0;     /* v2.92 上游：全界面直角 */
    block tmp;
    unsigned char *z = (unsigned char *)&tmp;
    for (unsigned i = 0; i < sizeof(tmp); i++) z[i] = 0;
    tmp.x = x; tmp.y = y; tmp.w = w; tmp.h = h;
    fill_round_px(&tmp, r, r, r, r, color);
}

/* 档位索引入口：转成像素半径后交给解析式填充（保留旧调用方签名）。 */
static void fill_round(block *b, int ri_tl, int ri_tr, int ri_bl, int ri_br,
                       uint32_t color) {
    fill_round_px(b,
                  ri_tl < 0 ? 0 : CALM_RADII[ri_tl],
                  ri_tr < 0 ? 0 : CALM_RADII[ri_tr],
                  ri_bl < 0 ? 0 : CALM_RADII[ri_bl],
                  ri_br < 0 ? 0 : CALM_RADII[ri_br],
                  color);
}


/* T-2026-12-05-07：半径硬约束 + 探针。
 *
 * 现象（用户实测）：弹窗本体与每颗按钮的左边、右边各被咬掉一个近似矩形的小
 * 缺口，位置在边中部。这类"边中段缺口"只有一种成因：四角弧半径 2r 不小于短边，
 * 上弧与下弧在边中部对撞，直边段长度 w-2r 归零甚至为负——缺口就长在直边该在的
 * 地方。
 *
 * 根因在 corner_ris()：顶部贴边的子块会把父块的半径档直接继承下来
 * （gui_corner_resolve(parent,..)），而父窗 300x120/520x360 的档位是 16/24；
 * 一旦这个档位落到 24 高的按钮或 24 高的文字块上，r 就是 h 的一半甚至更多。
 * resolve_corner() 的 lim 只保证 2r <= 短边，仍然没有直边段（2r == h 时上下弧
 * 正好在中间相接，缺口宽度 = 整条弧的"零覆盖"尾部）。
 *
 * 这里做两件事：
 *   corner_fit_ri(): 继承来的档位按本块短边降档，直到 2r 严格小于短边；
 *                     连最小档 8 都放不下（短边 <= 16）就给直角。
 *   corner_probe():  每个块几何/角度变化时打一行，供隔离图对账。 */
static int corner_fit_ri(int ri, int w, int h) {
    if (ri < 0) return -1;
    int s = w < h ? w : h;
    if (s <= 0) return -1;
    /* 不再按档位降档、也不再退成直角（那正是"圆角缺口"的成因）：
     * 半径由 fill_round_px 按实际短边连续裁剪到 (s-1)/2，四角各自收口。 */
    (void)w; (void)h;
    return ri;
}

static void p_ser_dec(int v) {
    char nb[12]; int nn = 0; unsigned u = v < 0 ? (unsigned)(-v) : (unsigned)v;
    if (v < 0) ser_putc('-');
    if (!u) nb[nn++] = '0';
    while (u) { nb[nn++] = (char)('0' + u % 10); u /= 10; }
    while (nn) ser_putc(nb[--nn]);
}

static void corner_probe(block *b, int tl, int tr, int bl, int br, int bw) {
    static int l_id = -1, l_tl, l_tr, l_bl, l_br, l_w, l_h, l_bw, l_x, l_y;
    if (!b) return;
    if (b->id == l_id && tl == l_tl && tr == l_tr && bl == l_bl && br == l_br &&
        b->w == l_w && b->h == l_h && bw == l_bw && b->x == l_x && b->y == l_y) return;
    l_id = b->id; l_tl = tl; l_tr = tr; l_bl = bl; l_br = br;
    l_w = b->w; l_h = b->h; l_bw = bw; l_x = b->x; l_y = b->y;
    ser_write("[corner] id="); p_ser_dec(b->id);
    ser_write(" x="); p_ser_dec(b->x); ser_write(" y="); p_ser_dec(b->y);
    ser_write(" ri="); p_ser_dec(tl); ser_putc(','); p_ser_dec(tr);
    ser_putc(','); p_ser_dec(bl); ser_putc(','); p_ser_dec(br);
    ser_write(" r="); p_ser_dec(tl < 0 ? 0 : CALM_RADII[tl]); ser_putc(',');
    p_ser_dec(tr < 0 ? 0 : CALM_RADII[tr]); ser_putc(',');
    p_ser_dec(bl < 0 ? 0 : CALM_RADII[bl]); ser_putc(',');
    p_ser_dec(br < 0 ? 0 : CALM_RADII[br]);
    ser_write(" mode="); p_ser_dec(b->st.corner_mode);
    ser_write(" w="); p_ser_dec(b->w); ser_write(" h="); p_ser_dec(b->h);
    ser_write(" bw="); p_ser_dec(bw);
    ser_write(" straight="); p_ser_dec(b->w - 2 * (tl < 0 ? 0 : CALM_RADII[tl]));
    ser_write("\n");
}

static void corner_ris(block *b, int base, int *tl, int *tr, int *bl, int *br);

int gui_corner_resolve(block *b, int corner) {
    if (!b) return -1;
    int tl, tr, bl, br;
    int base = calm_r_index(b->w, b->h);
    corner_ris(b, base, &tl, &tr, &bl, &br);
    switch (corner) {
    case 0: return tl; case 1: return tr; case 2: return bl; default: return br;
    }
}
static void corner_ris(block *b, int base,
                       int *tl, int *tr, int *bl, int *br) {
    int fl, fr, ft, fb;
    flush_edges(b, &fl, &fr, &ft, &fb);
    /* 顶部贴边的头部子块（标题栏）：上两角随父窗角半径一起收口，而不是被
     * 贴边判成方角——否则矩形标题栏会在父窗圆角处露出尖锐直角（T-07）。
     * 半径档取父块 gui_corner_resolve 同口径结果；父角方角（-1）时回落
     * 本块贴边方角。不在此处硬编码半径。 */
    /* 顶部贴边的头部子块（标题栏）：上两角随父窗角半径一起收口，而不是被
     * 贴边判成方角——否则矩形标题栏会在父窗圆角处露出尖锐直角（T-07）。
     * 半径档取父块 gui_corner_resolve 同口径结果；父角方角（-1）时回落
     * 本块贴边方角。不在此处硬编码半径。 */
    /* 拼角一并取消：不再「顶部贴边就继承父窗角半径去拼成一个圆」。
     * 子块用自己的档位，父窗的圆角由父自己画满。 */
    int ptl = -1;
    int ptr = -1;
    /* T-2026-12-05-07：继承/自适应的档位一律按本块短边降档，保证 2r < 短边、
     * 仍留出直边段；否则上下弧在边中部对撞出"凹矩形"缺口。 */
    *tl = corner_fit_ri(ptl >= 0 ? ptl : corner_ri(base, fl || ft), b->w, b->h);
    *tr = corner_fit_ri(ptr >= 0 ? ptr : corner_ri(base, fr || ft), b->w, b->h);
    *bl = corner_fit_ri(corner_ri(base, fl || fb), b->w, b->h);
    *br = corner_fit_ri(corner_ri(base, fr || fb), b->w, b->h);
}

/* ================= cap2：alpha 继承 / 抖动 / 逐角圆角 ==================== */

static const uint8_t BAYER44[16] = {
    0,  8,  2, 10,
   12,  4, 14,  6,
    3, 11,  1,  9,
   15,  7, 13,  5
};

uint8_t blk_alpha_of(block *b) {
    uint32_t a = 255;
    for (block *c = b; c; c = c->parent) {
        uint32_t ca = c->alpha ? c->alpha : 255;
        a = a * ca / 255u;
    }
    return a ? (uint8_t)a : 1;
}

/* 单像素 alpha 覆盖率：mode 0 = ordered16（Bayer 二值抖动 16 档）；
 * mode 1 = none（四舍五入最近档，不抖动）。 */
static int alpha_cov_px(uint8_t alpha, uint8_t mode, int x, int y) {
    if (alpha >= 255) return 255;
    if (mode == 1) {
        int q = ((uint32_t)alpha * 15u + 127u) / 255u;
        return (int)((uint32_t)q * 255u / 15u);
    }
    int level = (int)((uint32_t)alpha * 15u / 255u);
    int t = BAYER44[((y & 3) << 2) | (x & 3)];
    return t <= level ? 255 : 0;
}

/* 逐角覆盖率表：分档 {4..64}，按形态惰性在页后备堆生成（静态数组 ≤4KiB 红线）。
 * cap3：三套形态各一份堆表；首帧用到某形态才为该形态分配 8 档。 */
#define CAP2_R_N 8
static const int CAP2_RADII[CAP2_R_N] = { 4, 8, 12, 16, 24, 32, 48, 64 };
static uint8_t *cap2_mask[CAP3_N_SHAPE][CAP2_R_N];
static uint8_t  cap2_built;                     /* 位图：bit<shape> 堆表已生成 */

static void cap2_masks_init(int shape) {
    if (shape < 0 || shape >= CAP3_N_SHAPE) return;
    if (cap2_built & (1u << shape)) return;
    for (int ri = 0; ri < CAP2_R_N; ri++) {
        int r = CAP2_RADII[ri];
        uint8_t *m = (uint8_t *)kzalloc_frame();
        if (!m) { cap2_mask[shape][ri] = 0; continue; }
        cap2_mask[shape][ri] = m;
        corner_mask_build(r, CAP3_N10[shape], m);
    }
    cap2_built |= (uint8_t)(1u << shape);
}

static int cap2_bucket(int r) {
    for (int i = 0; i < CAP2_R_N; i++)
        if (CAP2_RADII[i] >= r) return i;
    return CAP2_R_N - 1;
}

/* 子树 HC 强制：本块或任一祖先声明 hc_force（绘制漫游沿父链下传；父块
 * hc_force=1 时整棵子树按 HC 规则渲染）。活动令牌自身的 HC 主题口径由
 * hc_forced 另行并入，二者正交。 */
static int hc_force_tree(block *b) {
    for (; b; b = b->parent)
        if (b->hc_force) return 1;
    return 0;
}

static int hc_forced(block *b) {
    const struct style *tok = gui_active_style();
    return tok->radius_hc_zero || hc_force_tree(b);
}

/* 有效描边宽度：子树 HC 强制取令牌 border_w_hc（缺省 2）；否则走本块声明。
 * 主题 HC 不改变既有声明宽度，保持旧帧像素零漂移。 */
static uint8_t eff_border_w(block *b) {
    const struct style *tok = gui_active_style();
    if (hc_force_tree(b)) return tok->border_w_hc ? tok->border_w_hc : 2;
    return b->st.border_w;
}

/* 是否需要描边：沿用本块声明（HC 主题/继承不自动补边，避免既有帧漂移）。 */
static int eff_border_on(block *b) {
    return b->st.border_w;
}

/* v2.90：未逐角声明但带形状档（st.corner_radius>0）的控件/组件也按圆角绘制。
 * 排除：根块、全出血块、顶层窗口/浮层（其圆角须显式声明，避免改变离屏合成
 * 路径）、HC 强制、显式直角模式。 */
static int auto_corner_radius(const block *b) {
    const struct style *tk = gui_active_style();
    if (!b || b->kind == BLK_ROOT || b->bleed) return 0;
    if (tk->flat_geom) return 0;                 /* v2.92 上游：强制直角 */
    if (b->parent && b->parent->kind == BLK_ROOT) {
        /* v2.92 小清新：顶层窗口也吃圆角（更圆润的 24px 弧）。 */
        if (tk->flavor == FLAVOR_FRESH &&
            (b->layer == LAYER_WORK || b->layer == LAYER_OVERLAY) &&
            b->st.corner_radius > 0)
            return (int)b->st.corner_radius + 8;
        return 0;
    }
    if (hc_forced(b)) return 0;
    if (b->st.corner_mode == 1) return 0;
    return b->st.corner_radius > 0 ? (int)b->st.corner_radius : 0;
}

static int cap2_shape_declared(const block *b) {
    if (b->corner_tl || b->corner_tr || b->corner_br || b->corner_bl) return 1;
    return auto_corner_radius(b) > 0;
}

static uint8_t corner_raw(block *b, int k) {
    switch (k) {
    case 0: return b->corner_tl;
    case 1: return b->corner_tr;
    case 2: return b->corner_bl;
    default:return b->corner_br;
    }
}

static int parent_radius(block *p, int k) {
    if (!p) return 0;
    uint8_t raw = corner_raw(p, k);
    int w = p->w, h = p->h;
    int lim = (w < h ? w : h) / 2;
    if (raw == 128) { int r = (w < h ? w : h) / 2; return r > 64 ? 64 : r; }
    if (raw == 255) {
        if (!calm_on()) return 0;
        return CALM_RADII[calm_r_index(w, h)];
    }
    if (raw) return raw > 63 ? 63 : (raw > lim ? lim : raw);
    return 0;
}

static int resolve_corner(block *b, int k, int w, int h, int flush) {
    if (gui_active_style()->flat_geom) return 0;   /* v2.92 上游：强制直角 */
    if (hc_forced(b)) return 0;
    uint8_t raw = corner_raw(b, k);
    if (raw == 0) return 0;
    int lim = (w < h ? w : h) / 2;
    if (raw == 128) {
        int r = (w < h ? w : h) / 2;
        return r > 64 ? 64 : (r < 0 ? 0 : r);
    }
    if (raw == 255) {
        if (!calm_on() || flush) return 0;
        int r = CALM_RADII[calm_r_index(w, h)];
        block *p = b->parent;
        if (p) {
            int pr = parent_radius(p, k);
            int pad = 0;
            if (k == 0 || k == 2) pad = p->pad_l ? p->pad_l : p->pad_t;
            else                  pad = p->pad_r ? p->pad_r : p->pad_t;
            if (pr > 0) {
                int cr = pr - pad;
                if (cr < r) r = cr;
            }
        }
        if (r > lim) r = lim;
        return r > 0 ? r : 0;
    }
    int r = raw > 63 ? 63 : raw;
    if (r > lim) r = lim;
    return r;
}

static void cap2_resolve(block *b, int r[4]) {
    int w = b->w, h = b->h;
    int fl, fr, ft, fb;
    flush_edges(b, &fl, &fr, &ft, &fb);
    int flush[4] = { fl || ft, fr || ft, fl || fb, fr || fb };
    int ar = (b->corner_tl || b->corner_tr || b->corner_bl || b->corner_br)
             ? 0 : auto_corner_radius(b);
    for (int k = 0; k < 4; k++) {
        int v = ar > 0 ? ar : resolve_corner(b, k, w, h, flush[k]);
        if (v > 0) {
            /* T-2026-12-05-07：两点必须同时成立，否则边中部会出现缺口——
             * (1) 半径量化到桶值：cap2_corner_cov() 用桶半径 R 算弧内偏移、
             *     却用声明值 r 算直边起点 (w - r)，r 不在桶上时两者错位；
             * (2) 保证 2r 严格小于短边，留出直边段。 */
            v = CAP2_RADII[cap2_bucket(v)];
            int lim = (w < h ? w : h) / 2;
            if (lim > 0 && v >= lim) v = lim - 1;
            if (v < 4) v = 0;
        }
        r[k] = v;
    }
}

static int cap2_corner_cov(int shape, int r, int col, int row, int w, int h, int k) {
    if (r <= 0) return 255;
    int bi = cap2_bucket(r);
    int R = CAP2_RADII[bi];
    uint8_t *m = cap2_mask[shape][bi];
    if (!m) return 255;
    int dy, dx;
    switch (k) {
    case 0: dy = row;                 dx = col; break;
    case 1: dy = row;                 dx = R - 1 - (col - (w - r)); break;
    case 2: dy = (h - 1 - row); dx = col; break;
    default:dy = (h - 1 - row); dx = R - 1 - (col - (w - r)); break;
    }
    if (dy < 0) dy = 0;
    if (dy >= R) dy = R - 1;
    if (dx < 0) dx = 0;
    if (dx >= R) dx = R - 1;
    return m[dy * R + dx];
}

static int cap2_shape_cov(block *b, int r[4], int col, int row) {
    int w = b->w, h = b->h;
    int k = -1;
    if (row < r[0] && col < r[0])                k = 0;
    else if (row < r[1] && col >= w - r[1])      k = 1;
    else if (row >= h - r[2] && col < r[2])      k = 2;
    else if (row >= h - r[3] && col >= w - r[3]) k = 3;
    if (k < 0) return 255;
    int n10;
    int shape = cap3_shape_of(b, &n10);
    cap3_ensure(shape);
    cap2_masks_init(shape);
    return cap2_corner_cov(shape, r[k], col, row, w, h, k);
}

uint8_t blk_cov(block *b, int x, int y) {
    if (!b) return 0;
    if (x < b->x || y < b->y || x >= b->x + b->w || y >= b->y + b->h) return 0;
    uint8_t a = blk_alpha_of(b);
    int r[4];
    cap2_resolve(b, r);
    int rounded = r[0] || r[1] || r[2] || r[3];
    if (a == 255 && !rounded) return 255;       /* 快速路径：逐像素不变 */
    /* 继承 HC：关闭有序抖动（四舍五入最近档）；主题 HC 不改既有抖动行为。 */
    uint8_t mode = hc_force_tree(b) ? 1 : b->alpha_mode;
    int cov = alpha_cov_px(a, mode, x, y);
    if (!rounded) return (uint8_t)cov;
    int cc = cap2_shape_cov(b, r, x - b->x, y - b->y);
    return (uint8_t)((uint32_t)cov * (uint32_t)cc / 255u);
}

void blk_px_blend(int x, int y, uint32_t color, int cov) {
    blend_px(x, y, color, cov);
}

/* cap2 覆盖率填充：alpha × 逐角圆角，逐像素合成。 */
static void fill_round_cap2(block *b, int r[4], uint32_t color) {
    int w = b->w, h = b->h;
    if (w <= 0 || h <= 0) return;
    uint8_t a = blk_alpha_of(b);
    int rounded = r[0] || r[1] || r[2] || r[3];
    if (a == 255 && !rounded) { gui_fill_rect(b->x, b->y, w, h, color); return; }
    int n10;
    int shape = cap3_shape_of(b, &n10);
    cap3_ensure(shape);
    cap2_masks_init(shape);
    /* 继承 HC：关闭有序抖动；主题 HC 不改既有抖动行为。 */
    uint8_t mode = hc_force_tree(b) ? 1 : b->alpha_mode;
    for (int row = 0; row < h; row++) {
        for (int col = 0; col < w; col++) {
            int cov = alpha_cov_px(a, mode, b->x + col, b->y + row);
            if (cov && rounded) {
                int cc = cap2_shape_cov(b, r, col, row);
                cov = cov * cc / 255;
            }
            blend_px(b->x + col, b->y + row, color, cov);
        }
    }
}

/* T-2026-12-05-07：cap2 路径的几何探针（alpha/声明形状的块走这条路，
 * 弹窗本体与按钮就在其中；calm 路径的探针在 corner_probe）。 */
static void corner_probe_cap2(block *b, const int r[4], int bw) {
    static int l_id = -1, l_r0, l_r1, l_r2, l_r3, l_w, l_h, l_bw, l_x, l_y;
    if (!b) return;
    int mr = r[0] > r[1] ? r[0] : r[1];
    if (r[2] > mr) mr = r[2];
    if (r[3] > mr) mr = r[3];
    if (b->id == l_id && r[0] == l_r0 && r[1] == l_r1 && r[2] == l_r2 &&
        r[3] == l_r3 && b->w == l_w && b->h == l_h && bw == l_bw &&
        b->x == l_x && b->y == l_y) return;
    l_id = b->id; l_r0 = r[0]; l_r1 = r[1]; l_r2 = r[2]; l_r3 = r[3];
    l_w = b->w; l_h = b->h; l_bw = bw; l_x = b->x; l_y = b->y;
    ser_write("[corner] id="); p_ser_dec(b->id);
    ser_write(" x="); p_ser_dec(b->x); ser_write(" y="); p_ser_dec(b->y);
    ser_write(" ri=-1,-1,-1,-1 r="); p_ser_dec(r[0]); ser_putc(',');
    p_ser_dec(r[1]); ser_putc(','); p_ser_dec(r[2]); ser_putc(','); p_ser_dec(r[3]);
    ser_write(" mode=cap2 w="); p_ser_dec(b->w); ser_write(" h="); p_ser_dec(b->h);
    ser_write(" bw="); p_ser_dec(bw);
    ser_write(" straight="); p_ser_dec(b->w - 2 * mr);
    ser_write("\n");
}

static void body_fill_cap2(block *b, uint32_t color) {
    int r[4];
    cap2_resolve(b, r);
    corner_probe_cap2(b, r, 0);
    fill_round_cap2(b, r, color);
}

/* cap2 路径按边描边：只画 sides 声明的边；角带逐像素取圆角掩码覆盖率，
 * 角外 cov=0 保留父表面原值（边色不得长出圆角外）。bw×bw 角方归水平边，
 * 垂直边遇邻接水平边跳过，角落只混合一次、不加深。 */
static void border_sides_cap2(block *b, uint32_t color, uint8_t bw,
                              uint8_t sides, int r[4]) {
    int w = b->w, h = b->h;
    int L = sides & 1, R = sides & 2, T = sides & 4, B = sides & 8;
    for (int row = 0; row < h; row++) {
        int hzt = T && row < bw;
        int hzb = B && row >= h - bw;
        for (int col = 0; col < w; col++) {
            int vtl = L && col < bw;
            int vtr = R && col >= w - bw;
            if (!hzt && !hzb && !vtl && !vtr) continue;
            /* 角方去重：水平边在场时，垂直边放弃 bw×bw 交接方块。 */
            if ((vtl || vtr) && (hzt || hzb)) continue;
            int cov = 255;
            int k = -1;
            if (row < r[0] && col < r[0])                k = 0;
            else if (row < r[1] && col >= w - r[1])      k = 1;
            else if (row >= h - r[2] && col < r[2])      k = 2;
            else if (row >= h - r[3] && col >= w - r[3]) k = 3;
            if (k >= 0) cov = cap2_shape_cov(b, r, col, row);
            blend_px(b->x + col, b->y + row, color, cov);
        }
    }
}

/* 非 cap2 路径的按边描边：不透明直写；角方同色重复覆盖不加深。 */
static void border_sides_plain(block *b, uint32_t color, uint8_t bw,
                               uint8_t sides) {
    int x = b->x, y = b->y, w = b->w, h = b->h;
    if (sides & 1) gui_fill_rect(x, y, bw, h, color);
    if (sides & 2) gui_fill_rect(x + w - bw, y, bw, h, color);
    if (sides & 4) gui_fill_rect(x, y, w, bw, color);
    if (sides & 8) gui_fill_rect(x, y + h - bw, w, bw, color);
}

static void body_border_cap2(block *b, uint32_t color, uint32_t bg,
                             uint8_t bw, uint8_t sides) {
    if (bw < 1) return;
    int r[4];
    cap2_resolve(b, r);
    corner_probe_cap2(b, r, bw);
    if (!sides) {
        fill_round_cap2(b, r, color);
        block inner = *b;
        inner.x += bw; inner.y += bw;
        inner.w -= 2 * bw; inner.h -= 2 * bw;
        if (inner.w > 0 && inner.h > 0)
            fill_round_cap2(&inner, r, bg);
        return;
    }
    border_sides_cap2(b, color, bw, sides, r);
}

static void body_fill(block *b, uint32_t color) {
    if (cap2_shape_declared(b) || b->alpha) { body_fill_cap2(b, color); return; }
    if (calm_shape_eligible(b)) {
        calm_masks_init();
        int tl, tr, bl, br;
        corner_ris(b, calm_r_index(b->w, b->h), &tl, &tr, &bl, &br);
        corner_probe(b, tl, tr, bl, br, 0);
        fill_round(b, tl, tr, bl, br, color);
    } else {
        gui_fill_rect(b->x, b->y, b->w, b->h, color);
    }
}

/* v2.90：导出块体实际四角半径，判定顺序与 body_fill/body_border 完全一致：
 * 声明了逐角圆角（或带 alpha）走 cap2_resolve；否则 calm 形态走自动圆角档；
 * 其余方角。阴影与接触环据此按同一圆角轮廓绘制，不再默认当直角矩形。 */
void gui_block_radii(block *b, int r[4]) {
    r[0] = r[1] = r[2] = r[3] = 0;
    if (!b) return;
    if (cap2_shape_declared(b) || b->alpha) {
        cap2_resolve(b, r);
        return;
    }
    if (calm_shape_eligible(b)) {
        int tl, tr, bl, br;
        corner_ris(b, calm_r_index(b->w, b->h), &tl, &tr, &bl, &br);
        r[0] = tl < 0 ? 0 : CALM_RADII[tl];
        r[1] = tr < 0 ? 0 : CALM_RADII[tr];
        r[2] = bl < 0 ? 0 : CALM_RADII[bl];
        r[3] = br < 0 ? 0 : CALM_RADII[br];
    }
}

static void body_border(block *b, uint32_t color, uint32_t bg,
                        uint8_t bw, uint8_t sides) {
    if (bw < 1) return;
    if (cap2_shape_declared(b) || b->alpha) {
        body_border_cap2(b, color, bg, bw, sides); return;
    }
    if (calm_shape_eligible(b)) {
        calm_masks_init();
        int tl, tr, bl, br;
        corner_ris(b, calm_r_index(b->w, b->h), &tl, &tr, &bl, &br);
        if (!sides) {
            int p_tl = tl < 0 ? 0 : CALM_RADII[tl];
            int p_tr = tr < 0 ? 0 : CALM_RADII[tr];
            int p_bl = bl < 0 ? 0 : CALM_RADII[bl];
            int p_br = br < 0 ? 0 : CALM_RADII[br];
            fill_round(b, tl, tr, bl, br, color);
            if (bw >= 1) {
                block inner = *b;
                inner.x += bw; inner.y += bw;
                inner.w -= 2 * bw; inner.h -= 2 * bw;
                if (inner.w > 0 && inner.h > 0) {
                    /* 同心描边：内圈半径 = 外圈 - 线宽，否则边框在角上变厚/断开。 */
                    int i_tl = p_tl > bw ? p_tl - bw : 0;
                    int i_tr = p_tr > bw ? p_tr - bw : 0;
                    int i_bl = p_bl > bw ? p_bl - bw : 0;
                    int i_br = p_br > bw ? p_br - bw : 0;
                    fill_round_px(&inner, i_tl, i_tr, i_bl, i_br, bg);
                }
            }
        } else {
            /* 按边声明：calm 圆角只作用于块体填充，描边走直边条带。 */
            border_sides_plain(b, color, bw, sides);
        }
    } else {
        if (!sides) gui_draw_border(b->x, b->y, b->w, b->h, color, bw);
        else        border_sides_plain(b, color, bw, sides);
    }
}

/* ================= v2.92 主题风格绘制：渐变 / 经典 3D 凹凸 / 小清新图案 ========= */

static uint32_t mix_rgb(uint32_t ca, uint32_t cb, int t) {
    if (t < 0) t = 0;
    if (t > 256) t = 256;
    uint32_t ar = (ca >> 16) & 0xFFu, ag = (ca >> 8) & 0xFFu, ab = ca & 0xFFu;
    uint32_t br = (cb >> 16) & 0xFFu, bg = (cb >> 8) & 0xFFu, bb = cb & 0xFFu;
    uint32_t r = (ar * (uint32_t)(256 - t) + br * (uint32_t)t) >> 8;
    uint32_t g = (ag * (uint32_t)(256 - t) + bg * (uint32_t)t) >> 8;
    uint32_t bl = (ab * (uint32_t)(256 - t) + bb * (uint32_t)t) >> 8;
    return (r << 16) | (g << 8) | bl;
}

/* 逐行纵向渐变（上 top → 下 bot）。仅用于方角条带（标题条/任务栏/桌面底）。 */
static void fill_vgrad_r(int x, int y, int w, int h, uint32_t top, uint32_t bot) {
    if (w <= 0 || h <= 0) return;
    if (h == 1) { gui_fill_rect(x, y, w, 1, top); return; }
    for (int row = 0; row < h; row++) {
        uint32_t c = mix_rgb(top, bot, (row * 256) / (h - 1));
        gui_fill_rect(x, y + row, w, 1, c);
    }
}

/* v2.95: public vertical-gradient fill (custom title renders reuse the
 * theme title_a/title_b gradient instead of a flat bar colour). */
void gui_fill_vgrad(int x, int y, int w, int h, uint32_t top, uint32_t bot) {
    fill_vgrad_r(x, y, w, h, top, bot);
}

/* 按角色底自动选择渐变 / 平铺。返回 1 表示已走主题渐变路径。 */
static int body_fill_themed(block *b, uint32_t bg, const struct style *tok) {
    if (b->st.bg) { body_fill(b, bg); return 0; }
    if (b->st.role_bg == ROLE_TITLE && tok->title_grad) {
        fill_vgrad_r(b->x, b->y, b->w, b->h, tok->title_a, tok->title_b);
        if (tok->flavor == FLAVOR_FRESH && b->w > 150 && b->h >= 16) {
            /* 小清新标题条图案：右侧一列柔和圆点（按钮组左侧） */
            int dot = mix_rgb(tok->title_b, 0xFFFFFFu, 120);
            int cy = b->y + b->h / 2 - 2;
            for (int k = 0; k < 5; k++) {
                int dx = b->x + b->w - 132 + k * 10;
                if (dx > b->x + b->w - 60) break;
                gui_fill_round_rect(dx, cy, 4, 4, 2, dot);
            }
        }
        return 1;
    }
    if (b->st.role_bg == ROLE_TASKBAR && (tok->bar_a != tok->bar_b || tok->bar_hi)) {
        fill_vgrad_r(b->x, b->y, b->w, b->h, tok->bar_a, tok->bar_b);
        if (tok->bar_hi && b->h >= 3) {
            gui_fill_rect(b->x + 1, b->y, b->w - 2, 1, mix_rgb(tok->bar_hi, tok->bar_a, 40));
            gui_fill_rect(b->x + 1, b->y + 1, b->w - 2, 1, mix_rgb(tok->bar_hi, tok->bar_a, 130));
        }
        return 1;
    }
    if (b->st.role_bg == ROLE_BG && tok->desk_grad) {
        fill_vgrad_r(b->x, b->y, b->w, b->h, tok->desk_top, tok->desk_bot);
        return 1;
    }
    body_fill(b, bg);
    return 0;
}

/* 上游经典 3D 面板：外 1px 黑框 + 内上/左高光 + 内下/右阴影；pressed 凹陷。 */
static void bevel_panel(block *b, uint32_t face, const struct style *tok, int pressed) {
    body_fill(b, 0x000000u);
    int x = b->x, y = b->y, w = b->w, h = b->h;
    if (w < 4 || h < 4) return;
    gui_fill_rect(x + 1, y + 1, w - 2, h - 2, face);
    uint32_t hi = pressed ? tok->bevel_lo : tok->bevel_hi;
    uint32_t lo = pressed ? tok->bevel_hi : tok->bevel_lo;
    gui_fill_rect(x + 1, y + 1, w - 2, 1, hi);
    gui_fill_rect(x + 1, y + 1, 1, h - 2, hi);
    gui_fill_rect(x + 1, y + h - 2, w - 2, 1, lo);
    gui_fill_rect(x + w - 2, y + 1, 1, h - 2, lo);
}

/* 上游窗框：白纸内衬 + 外 1px 深蓝黑 + 内缩 2px 再一道 1px 黑线（与上游一致）。 */
static void bevel_window(block *b, const struct style *tok) {
    int x = b->x, y = b->y, w = b->w, h = b->h;
    if (w <= 0 || h <= 0) return;
    gui_fill_rect(x, y, w, h, tok->paper ? tok->paper : 0xFFFFFFu);
    if (w < 10 || h < 10) return;
    gui_draw_border(x, y, w, h, 0x0A1736u, 1);
    gui_draw_border(x + 2, y + 2, w - 4, h - 4, 0x000000u, 1);
}

/* 上游输入框：白底 + 外 1px 黑框 + 内上/左 1px 深灰（经典内凹）。 */
static void bevel_input(block *b, const struct style *tok) {
    int x = b->x, y = b->y, w = b->w, h = b->h;
    if (w <= 0 || h <= 0) return;
    body_fill(b, tok->paper ? tok->paper : 0xFFFFFFu);
    if (w < 4 || h < 4) return;
    gui_draw_border(x, y, w, h, 0x000000u, 1);
    gui_fill_rect(x + 1, y + 1, w - 2, 1, tok->bevel_lo);
    gui_fill_rect(x + 1, y + 1, 1, h - 2, tok->bevel_lo);
}

static uint32_t mix_black(uint32_t c, int kpermil) {
    int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, bl = c & 0xFF;
    r = r * (1000 - kpermil) / 1000;
    g = g * (1000 - kpermil) / 1000;
    bl = bl * (1000 - kpermil) / 1000;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

/* v2.90：按块体同一圆角轮廓画 1px 接触/投影环（下移 oy），覆盖率 =
 * 外轮廓覆盖率 − 内缩 1px 轮廓覆盖率（同心圆角），再按 permil/1000 混黑。
 * 方角块走旧直角路径（像素完全等价），圆角块不再画成直角方框。 */
static void halo_ring(block *b, const int r[4], int oy, int permil) {
    int x0 = b->x, y0 = b->y + oy;
    int w = b->w, h = b->h;
    if (w <= 0 || h <= 0) return;
    int px0 = x0 - 1, py0 = y0 - 1, px1 = x0 + w + 1, py1 = y0 + h + 1;
    int dw = disp_w(), dh = disp_h();
    if (px0 < 0) px0 = 0;
    if (py0 < 0) py0 = 0;
    if (px1 > dw) px1 = dw;
    if (py1 > dh) py1 = dh;
    int rt2[4], ir2[4];
    for (int k = 0; k < 4; k++) {
        int v = r[k]; if (v < 0) v = 0; if (v > 63) v = 63;
        rt2[k] = v * 2;
        v = r[k] - 1; if (v < 0) v = 0; if (v > 63) v = 63;
        ir2[k] = v * 2;
    }
    int w2 = w * 2, h2 = h * 2;
    int iw = w - 2, ih = h - 2;
    for (int y = py0; y < py1; y++) {
        for (int x = px0; x < px1; x++) {
            int dout = gui_round_sdf2(2 * (x - x0) + 1, 2 * (y - y0) + 1,
                                      w2, h2, rt2[0], rt2[1], rt2[2], rt2[3]);
            int co = 1 - dout;                 /* 0..2：外轮廓像素覆盖率×2 */
            if (co <= 0) continue;
            if (co > 2) co = 2;
            int ci = 0;
            if (iw > 0 && ih > 0 && ir2[0] >= 0) {
                int din = gui_round_sdf2(2 * (x - (x0 + 1)) + 1,
                                         2 * (y - (y0 + 1)) + 1,
                                         iw * 2, ih * 2,
                                         ir2[0], ir2[1], ir2[2], ir2[3]);
                ci = 1 - din;
                if (ci < 0) ci = 0;
                if (ci > 2) ci = 2;
            }
            int ring = co - ci;
            if (ring <= 0) continue;
            int cov = ring * permil * 255 / (2 * 1000);
            if (cov <= 0) continue;
            blend_px(x, y, 0x000000u, cov);
        }
    }
}

/* 双层柔和阴影：WORK 卡片单层接触；OVERLAY/TOAST 双层。贴边/成组紧贴的块
 * 不投影（接缝处不得造假空隙或暗带），阴影只出现在自由边外侧。 */
static void paint_halo(block *b) {
    if (!calm_shape_eligible(b)) return;
    int el = 0;
    if (b->layer == LAYER_OVERLAY || b->layer == LAYER_TOAST) el = 2;
    else if (b->layer == LAYER_WORK) el = 1;
    if (!el) return;

    int fl, fr, ft, fb;
    flush_edges(b, &fl, &fr, &ft, &fb);
    /* 成组紧贴（上下接兄弟）或贴父上/下边：不投接触/投影层。 */
    if (ft || fb) return;

    int r[4];
    gui_block_radii(b, r);
    if (r[0] || r[1] || r[2] || r[3]) {
        halo_ring(b, r, 1, 180);           /* 接触层：黑 18% */
        if (el == 2) {
            halo_ring(b, r, 3, 100);       /* 投影层：黑 10% */
            halo_ring(b, r, 4, 100);
        }
        return;
    }

    uint32_t under = b->parent ? resolve_color(b->parent, 1)
                               : gui_active_style()->bg;
    uint32_t contact = mix_black(under, 180);   /* 接触层：黑 18% */
    gui_draw_border(b->x, b->y + 1, b->w, b->h, contact, 1);
    if (el == 2) {
        uint32_t drop = mix_black(under, 100); /* 投影层：黑 10% */
        gui_draw_border(b->x, b->y + 3, b->w, b->h, drop, 1);
        gui_draw_border(b->x, b->y + 4, b->w, b->h, drop, 1);
    }
}

/* v3：按钮图标 blit。返回文字区左侧应预留的宽度（图标宽 + 间距）；
 * 0 = 无图标。mono 兜底图标取前景色；文件 SVG 保留原色。 */
static int button_icon_blit(block *b, const struct svg_icon *ic, uint32_t fgc) {
    if (!ic || ic->w <= 0 || ic->h <= 0) return 0;
    int iw = ic->w, ih = ic->h;
    int notext = !b->text || !*b->text;
    int ix = notext ? b->x + (b->w - iw) / 2 : b->x + b->pad_l;
    int iy = b->y + (b->h - ih) / 2;
    if (ix < b->x) ix = b->x;
    if (ix + iw > b->x + b->w) ix = b->x + b->w - iw;
    if (iy < b->y) iy = b->y;
    if (iy + ih > b->y + b->h) iy = b->y + b->h - ih;
    for (int dy = 0; dy < ih; dy++) {
        const uint8_t *mr = ic->mask + dy * iw;
        const uint8_t *rr = ic->rgb ? ic->rgb + dy * iw * 3 : 0;
        for (int dx = 0; dx < iw; dx++) {
            int cov = mr[dx];
            if (!cov) continue;
            uint32_t color;
            if (ic->mono) color = fgc;
            else color = 0xFF000000u | ((uint32_t)rr[dx * 3] << 16) |
                         ((uint32_t)rr[dx * 3 + 1] << 8) | rr[dx * 3 + 2];
            int bc = blk_cov(b, ix + dx, iy + dy);
            cov = cov * bc / 255;
            if (cov > 0) blk_px_blend(ix + dx, iy + dy, color, cov);
        }
    }
    return notext ? 0 : iw + 6;
}

/* 只画本块 body（不递归子块、不改脏位）：供 damage 矩形重合成按层序逐节点
 * 调用。paint_cur 由调用方 paint_node 维护；body-only 路径不依赖它。 */
void paint_node_body(block *b) {
    if (!b || !b->visible) return;

    uint32_t fg = resolve_color(b, 0);
    uint32_t bg = resolve_color(b, 1);
    uint32_t accent = resolve_color(b, 2);
    const struct style *tok = gui_active_style();
    uint8_t bw = eff_border_w(b);
    int border_on = eff_border_on(b);

    paint_halo(b);

    /* cap2：elevation 九宫阴影（画在块体之外，先于本体绘制）。
     * HC 强制（含子树继承）：无阴影，elevation 清零不下传投影层。 */
    sh_paint(b, hc_forced(b) ? 0 : b->elevation);

    switch (b->kind) {
    case BLK_RECT:
        if (tok->bevel && border_on && !b->border_sides) {
            bevel_panel(b, bg, tok, 0);          /* v2.92 上游：凸起 3D 面板 */
        } else {
            body_fill_themed(b, bg, tok);
            if (border_on)
                body_border(b, tok->border, bg, bw, b->border_sides);
        }
        break;
    case BLK_TEXT: {
        /* 只在自己声明了底（st.bg / role_bg）时才铺底色：文本叶子压在同色容器上
         * 若沿父链继承底色，会把父条自身填充割成多段（P1-1 标题条三段拼接）。
         * 透明底 = 只画字形，由父块负责那一层像素。 */
        if (declared_bg(b)) body_fill_themed(b, bg, tok);
        txt_draw_block(b, fg);      /* cap2：折行/省略/字号/伪粗/等宽统一入口 */
        break;
    }
    case BLK_IMAGE:
    case BLK_SURFACE:
        if (b->fit == FIT_FILL)
            gui_blit24_scaled(b->x, b->y, b->w, b->h, b->pix,
                              b->pix_w, b->pix_h, FIT_FILL);
        else
            gui_blit24(b->pix, b->x, b->y, b->pix_w, b->pix_h);
        break;
    case BLK_CANVAS: {
        if (b->fit == FIT_FILL) {
            gui_blit24_scaled(b->x, b->y, b->w, b->h, b->buf,
                              b->pix_w, b->pix_h, FIT_FILL);
            cv_dirty_clear(b);
            break;
        }
        int rx, ry, rw, rh;
        if (cv_dirty_rect(b, &rx, &ry, &rw, &rh)) {
            const uint8_t *s = b->buf +
                ((uint32_t)ry * (uint32_t)b->pix_w + (uint32_t)rx) * 3u;
            gui_blit24_stride(s, b->x + rx, b->y + ry, rw, rh, b->pix_w);
            cv_dirty_clear(b);
        } else if (!b->usr && b->buf && b->pix_w > 0 && b->pix_h > 0) {
            /* 手工挂表的 canvas（图片查看器视口）：缓冲来自组件自己的 frame_alloc
             * 页链，没有 cv_pool 记录，脏矩形永远取不到 —— 旧实现因此一像素都不画
             * （视口只剩面板底色，IMAGES 门只看"非桌面底"才没红）。这里按块级
             * dirty_paint 整幅 blit，脏区仍由块矩形 + 裁剪栈收口。 */
            gui_blit24(b->buf, b->x, b->y, b->pix_w, b->pix_h);
        }
        break;
    }
    case BLK_DIVIDER:
        gui_fill_rect(b->x, b->y, b->w, 1, gui_active_style()->line);
        break;
    case BLK_BUTTON: {
        uint32_t bgc = bg, fgc = fg;
        /* v2.83：声明 NO_FILL_COLOR 的按钮透明——只画字形/图标，底色由
         * 父条透出（标题栏 [-][□][x] 不得在蓝底上再铺一块方块）。 */
        int nofill = (b->st.bg == NO_FILL_COLOR);
        int up_bevel = tok->bevel && !nofill;
        if (b->focused && !nofill && !up_bevel) { fgc = bg; bgc = fg; }   /* 按压/聚焦反色反馈 */
        if (up_bevel) {
            /* v2.92 上游：经典灰面凸起按钮；聚焦=按下凹陷（不反色）。显式底色优先。 */
            uint32_t face = b->st.bg ? b->st.bg : tok->bar;
            bevel_panel(b, face, tok, b->focused ? 1 : 0);
        } else if (!nofill) {
            body_fill(b, bgc);
            if (border_on)
                body_border(b, tok->border, bgc, bw, b->border_sides);
        } else {
            /* NO_FILL 按钮的 hover/pressed 软底：按压比 hover 更深。底色走
             * body_fill 同一圆角/裁剪口径，半径由既有角解析给出，不在此硬编码。 */
            block *hov = gui_hover_target();
            block *prs = gui_press_target();
            if (hov == b || prs == b)
                body_fill(b, prs == b ? tok->bg : tok->panel);
        }
        int l_inset = 0;
        if (b->img && *b->img) {
            /* 缓存命中 O(槽数) 哈希比对；失败/回落已在 svg.c 内打点一次。 */
            const struct svg_icon *ic = svg_resolve(b->img, b->icon_sz, 0);
            l_inset = button_icon_blit(b, ic, fgc);
        } else if (b->icon) {
            /* 品牌/内置字形：按钮也能带 16px 图标，着色跟 fgc（聚焦反色时随之反转） */
            int ix = b->x + (b->pad_l ? b->pad_l : 4);
            int iy = b->y + (b->h - 16) / 2;
            if (ix + 16 > b->x + b->w) ix = b->x + b->w - 16;
            if (iy < b->y) iy = b->y;
            icon_glyph_run(b, (uint8_t)b->icon, fgc, ix, iy, 1);
            l_inset = 16 + 3;
        }
        txt_draw_block_lr(b, fgc, l_inset, 0);  /* 文字区让出左侧图标位 */
        break;
    }
    case BLK_INPUT:
        if (tok->bevel) {
            bevel_input(b, tok);                 /* v2.92 上游：经典内凹白框 */
        } else {
            body_fill(b, bg);
            if (border_on)
                body_border(b, tok->border, bg, bw, b->border_sides);
        }
        break;
    case BLK_COLUMN:
    case BLK_ROW:
    case BLK_STACK:
    case BLK_FREE:
    case BLK_ROOT:
        if (tok->bevel && border_on && !b->border_sides &&
            b->parent && b->parent->kind == BLK_ROOT &&
            b->layer == LAYER_WORK) {
            /* v2.92 上游：顶层窗口 = 深蓝黑外框 + 白衬 + 黑内线 */
            bevel_window(b, tok);
        } else if (tok->bevel && border_on && !b->border_sides &&
                   b->layer != LAYER_CHROME) {
            /* v2.92 上游：容器 3D 凸起面板（任务栏 chrome 层除外，见下） */
            if (b->layer == LAYER_OVERLAY || declared_bg(b)) bevel_panel(b, bg, tok, 0);
        } else if (b->layer == LAYER_CHROME && tok->bevel && border_on &&
                   !b->border_sides && b->st.bg) {
            /* 任务栏按钮：显式底色（活动/空闲蓝）+ 3D 凸起 */
            bevel_panel(b, b->st.bg, tok, 0);
        } else {
            if (declared_bg(b)) body_fill_themed(b, bg, tok);
            /* 顶层窗根显式声明 border_w 时补 1px 描边（P1-2 窗口无外框）；
             * 仍由本块声明驱动（eff_border_on），不给所有容器自动补边。 */
            if (border_on)
                body_border(b, tok->border, bg, bw, b->border_sides);
        }
        break;
    case BLK_POPOVER:
        /* 浮层本体：底色 + 描边由这里画；几何（翻转/钳制）由 popover.c 在布局期算。 */
        if (tok->bevel && border_on && !b->border_sides) {
            bevel_panel(b, bg, tok, 0);
        } else {
            if (declared_bg(b)) body_fill_themed(b, bg, tok);
            if (border_on)
                body_border(b, tok->border, bg, bw, b->border_sides);
        }
        break;
    case BLK_ICON:
        icon_draw(b, fg, accent);
        break;
    default:
        break;
    }

    /* 组件自绘：在默认绘制之后、本块裁剪框内回调；回调只打脏位。 */
    g_draw_id = (uint32_t)b->id;
    g_draw_kind = (uint32_t)b->kind;
    g_draw_render = (uint32_t)(uintptr_t)b->render;
    PF_CHK_CALL("render", b->render, b->id);
    if (b->render) b->render(b->id);
    g_draw_render = 0;

    /* hover 高亮：可缩放/整块可拖的块，悬停走令牌 accent 描边，不硬编码配色。
     * 自带 render 自绘的块（桌面条目容器）其 hover/选中视觉由 render 回调统一绘制
     * （border 令牌细描边 / 选中 accent 粗描边 + 淡底）；这里跳过，避免命中叶子时走
     * render 灰边、命中容器留白时又走本路径 accent 蓝边，同一条目出现两种 hover 视觉。 */
    block *hov = gui_hover_target();
    if (hov == b && !b->render && (b->resize_dir || b->drag_mode == DRAG_FULL))
        gui_draw_border(b->x, b->y, b->w, b->h, accent, 1);
}

/* 祖先链局部链表上限：仅防异常深树越界，不做裁剪深度限制；真正的裁剪求交
 * 沿父链逐层进行，递归深度由树本身约束。32 个指针 = 128B 栈内量，不进 .bss。 */
#define CLIP_CHAIN_MAX 32

/* 递归绘制：parent 为父帧生效裁剪口；本帧口 own = parent ∩ 自身生效区，
 * 按值传给子帧。逃逸子块（自身/父 VISIBLE、层高于父）回退用父帧口，不压自身框。 */
static void paint_node_r(block *b, clip_rect_t parent) {
    if (!b || !b->visible) return;
    const block *prev_cur = paint_cur;
    paint_cur = b;

    /* PF:NODE：进入绘制的节点留档（环形 8）；崩溃前最后一条即正在画的块。 */
    {
        uint32_t _ni = pf_node_n % PF_NODE_RING;
        pf_node_ring[_ni].seq    = pf_node_n;
        pf_node_ring[_ni].id     = (uint32_t)b->id;
        pf_node_ring[_ni].kind   = (uint32_t)b->kind;
        pf_node_ring[_ni].render = (uint32_t)(uintptr_t)b->render;
        pf_node_ring[_ni].parent = b->parent ? (uint32_t)b->parent->id : 0;
        pf_node_n++;
        ser_write("PF:NODE id=");  ser_hex("", (uint32_t)b->id);
        ser_write(" kind=");       ser_hex("", (uint32_t)b->kind);
        ser_write(" render=");     ser_hex("", (uint32_t)(uintptr_t)b->render);
        ser_write(" par=");        ser_hex("", pf_node_ring[_ni].parent);
        ser_write(" seq=");        ser_hex("", pf_node_n);
        ser_write("\n");
    }

    int clip_self = (b->overflow != OVF_VISIBLE);
    clip_rect_t own = parent;
    if (clip_self) {
        int ex, ey, ew, eh;
        gui_eff_clip(b, &ex, &ey, &ew, &eh);
        own = clip_with(parent, ex, ey, ew, eh);
    }
    clip_rect_t saved = g_clip;
    /* v2.92：自身 body 画在「整块矩形 ∩ 父口」——pad 是给子块的内边距，
     * 不能用来裁自己的外框/3D 边框（上游主题窗框 pad=2，旧口径把 2px 边框
     * 整个裁掉，只剩内容区）。子块帧口仍用 own（内容框）。 */
    g_clip = clip_self ? clip_with(parent, b->x, b->y, b->w, b->h) : parent;

    paint_node_body(b);

    g_clip = own;   /* 子块沿用自身生效区（内容框 ∩ 父口） */
    if (b->overflow == OVF_SCROLL)
        paint_trans_push(b->scroll_x, b->scroll_y);
    for (block *c = b->first_child; c; c = c->next_sibling) {
        /* 逃逸父框：子块自身 VISIBLE / 父块放开裁剪 / 层高于父级浮层。 */
        int escape = c->layer > b->layer ||
                     c->overflow == OVF_VISIBLE ||
                     b->overflow == OVF_VISIBLE;
        clip_rect_t child_clip = (escape && clip_self) ? parent : own;
        paint_node_r(c, child_clip);
    }
    if (b->overflow == OVF_SCROLL) paint_trans_pop();
    /* cap2：标准滚动条在平移栈之外画（track/thumb 固定，不随内容滚动）。 */
    if (b->overflow == OVF_SCROLL) {
        sb_trace_diag(b, "node_r");
        if (sb_visible(b)) sb_paint(b);
    }

    g_clip = saved;
    /* 角外像素由覆盖率合成保留父表面原值，不再用全局桌面底色覆写（漏底根因）。 */

    b->dirty_paint = 0;
    b->snap = 0;
    paint_cur = prev_cur;
}

void paint_node(block *b) {
    paint_node_r(b, clip_none());
}

/* 祖先链生效裁剪逐层求交（与递归路径同口径），返回累计口。scroll 祖先的平移
 * 偏移由调用方按链单独压平移栈。 */
static clip_rect_t clip_chain(block *b, int scroll_push) {
    clip_rect_t c = clip_none();
    block *chain[CLIP_CHAIN_MAX];
    int n = 0;
    for (block *p = b->parent; p && p->parent && n < CLIP_CHAIN_MAX - 1;
         p = p->parent)
        chain[n++] = p;
    for (int k = n - 1; k >= 0; k--) {
        block *p = chain[k];
        if (b->overflow == OVF_VISIBLE || p->overflow == OVF_VISIBLE) continue;
        if (b->layer > p->layer) continue;         /* 浮层逃逸父框 */
        int ax, ay, aw, ah;
        gui_eff_clip(p, &ax, &ay, &aw, &ah);
        c = clip_with(c, ax, ay, aw, ah);
        if (scroll_push && p->overflow == OVF_SCROLL)
            paint_trans_push(p->scroll_x, p->scroll_y);
    }
    return c;
}

/* 平面遍历入口：脏叶子可能挂在未脏的祖先容器下（祖先本帧 snap=0，未走
 * 递归绘制）。先把祖先链裁剪框求交成本地口，再交递归路径；与递归同口径。 */
void paint_node_clipped(block *b) {
    if (!b || !b->visible) return;
    clip_rect_t c = clip_chain(b, 0);
    paint_node_r(b, c);
}

/* 平面遍历入口（只画自身 body）：祖先链裁剪框与 damage 帧口求交后调用
 * paint_node_body，不清 dirty/snap；供 damage 矩形重合成按层序逐节点调用。 */
void paint_node_body_clipped(block *b) {
    if (!b || !b->visible) return;
    int tdepth0 = tr_depth;
    clip_rect_t c = clip_chain(b, 1);
    if (g_clip.on)
        c = clip_with(c, g_clip.x0, g_clip.y0,
                      g_clip.x1 - g_clip.x0, g_clip.y1 - g_clip.y0);
    clip_rect_t saved = g_clip;
    g_clip = c;
    paint_node_body(b);
    /* 损伤矩形重合成路径：与递归路径 paint_node_r 同口径补画标准滚动条。
     * 此前这里只画 body，sb_paint 只挂在 paint_node_r 尾部，而真实帧路径
     * （compose.c 第二遍）只走 paint_node_body_clipped → 滚动条从不上屏。 */
    if (b->overflow == OVF_SCROLL) {
        sb_trace_diag(b, "body_clipped");
        if (sb_visible(b)) sb_paint(b);
    }
    g_clip = saved;
    while (tr_depth > tdepth0)
        paint_trans_pop();
}

void paint_begin_frame(void) {
    g_clip = clip_none();
    g_clip_sp = 0;
    tr_depth = 0;
}

void paint_clip_push_rect(int x, int y, int w, int h) {
    if (s_clip_rec_n < PAINT_CLIP_REC_MAX) {
        s_clip_rec[s_clip_rec_n].x = x; s_clip_rec[s_clip_rec_n].y = y;
        s_clip_rec[s_clip_rec_n].w = w; s_clip_rec[s_clip_rec_n].h = h;
        s_clip_rec_n++;
    }
    s_clip_rec_total++;
    paint_clip_push(x, y, w, h);
}
