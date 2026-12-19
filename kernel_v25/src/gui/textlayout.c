/*
 * textlayout.c -- cap2 文本排版（折行 / 省略 / 四档字号 / 伪粗 / 等宽数字 /
 *                 简版禁则 / 度量缓存）。
 *
 * 冻结接口（gui_int.h）：
 *   txt_font_h / txt_measure_w / txt_wrapped_h / txt_draw_block。
 * 度量与绘制共用同一套原子折行结果；wrap=0 且 16px 档时像素口径与旧版
 * 逐像素一致（旧版：8px/ASCII 字符、16px 字高、溢出尾部 "..."）。
 *
 * 覆盖率合成一律经 blk_cov / blk_px_blend（渲染包提供强定义；本文件内的
 * weak 回落仅为独立分支可链接，集成时被强定义覆盖）。
 */
#include <stdint.h>
#include <stddef.h>
#include "gui/block.h"
#include "gui/tokens.h"
#include "gui_int.h"
#include "gfx24.h"
#include "render_be.h"

/* 8px 档 ASCII 字模（font8.c）。 */
const uint8_t *f8_ascii(unsigned char ch);
void           f8_ascii_bold(unsigned char ch, uint8_t out[16]);

/* ---- 四档字号槽位：font_size 0/1/2/3/4 = 16/8/16/24/32 ------------- */
typedef struct { int h, aw, ww; } slot_t;   /* 字高 / ASCII 步进 / 宽字符步进 */
static const slot_t SLOT[5] = {
    { 16,  8, 16 },   /* 0 -> 16 */
    {  8,  8,  8 },   /* 1 ->  8 */
    { 16,  8, 16 },   /* 2 -> 16 */
    { 24, 12, 24 },   /* 3 -> 24 */
    { 32, 16, 32 },   /* 4 -> 32 */
};

/* v2.91.1: 全局字号偏好（Settings「字号」）。默认档 1 = 不偏移（像素与既有基线一致）；
 * 小=整体降一档、大=整体升一档。weak 回落让不带 settings.o 的工具仍可链接。 */
__attribute__((weak)) int gui_pref_fontsize(void) { return 1; }
static int slot_idx(uint8_t fs) {
    int i;
    switch (fs) {
    case 1: i = 1; break;
    case 3: i = 3; break;
    case 4: i = 4; break;
    case 2: i = 2; break;
    default: i = 0; break;
    }
    int pref = gui_pref_fontsize();
    if (pref == 0) {          /* 小 */
        if (i == 0 || i == 2) return 1;
        if (i == 3) return 0;
        if (i == 4) return 3;
        return i;
    }
    if (pref == 2) {          /* 大 */
        if (i == 0 || i == 2) return 3;
        if (i == 1) return 0;
        if (i == 3) return 4;
        return i;
    }
    return i;
}

/* ---- 探针可见的行结构（cap2p_text.c 镜像同布局） --------------------- */
typedef struct {
    const char *start;
    int    len;         /* 字节长（不含省略号） */
    int    w;           /* 行宽 px（不含省略号） */
    int    n_atom;
    uint8_t ell;        /* 1 = 尾部追加 "..." */
} txt_line_t;

#define MAX_ATOM 256
#define MAX_LINE 8

typedef struct {
    uint32_t cp;
    int      off;
    uint8_t  len;
    uint8_t  wide;
    uint8_t  space;
    uint8_t  close;     /* 行首禁则闭合标点 */
    uint8_t  inv;       /* 加速键前缀 `&`：不绘、不计宽 */
    uint8_t  und;       /* 紧随 `&` 的加速键字符：绘下划线 */
    int      adv;
} atom_t;

/* ---- UTF-8 解码：返回字节数；*cp 落码点；失败回落 '?' --------------- */
static int utf8_decode(const char *s, uint32_t *cp) {
    uint8_t c = (uint8_t)s[0];
    if (!c) return 0;
    if (c < 0x80) { *cp = c; return 1; }
    if ((c & 0xE0) == 0xC0 && s[1]) {
        *cp = ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
        return 2;
    }
    if ((c & 0xF0) == 0xE0 && s[1] && s[2]) {
        *cp = ((uint32_t)(c &  0x0F) << 12) |
              ((uint32_t)(s[1] & 0x3F) <<  6) |
              (uint32_t)(s[2] & 0x3F);
        return 3;
    }
    *cp = '?';
    return 1;
}

/* 行首禁则：闭合标点不得出现在行首。 */
static int is_close_punct(uint32_t cp) {
    switch (cp) {
    case 0x3002: case 0x3001: case 0xFF0C: case 0xFF09:
    case 0x300D: case 0x3011: case 0xFF01: case 0xFF1F:
    case 0xFF1A: case 0xFF1B: case 0x300B: case 0x201D:
    case 0x2019: case 0x300F: case 0x3009: case 0x2026:
    case 0xFF08: /* 成对开括号不参与行首回落，列全避免误判 */
        return cp != 0xFF08;
    }
    return 0;
}

static int is_digit_colon(uint32_t cp) {
    return (cp >= '0' && cp <= '9') || cp == ':';
}

static int build_atoms(const char *s, uint8_t fs, uint8_t sc, uint8_t tabular,
                       atom_t *at, int maxa) {
    const slot_t *sl = &SLOT[slot_idx(fs)];
    int n = 0;
    int amp_next = 0;                 /* 上一个码点是 `&`：下一可见字符加下划线 */
    const char *p = s;
    while (p && *p && n < maxa) {
        uint32_t cp;
        int len = utf8_decode(p, &cp);
        atom_t *a = &at[n];
        a->cp = cp;
        a->off = (int)(p - s);
        a->len = (uint8_t)len;
        a->wide = cp >= 0x1100u ? 1 : 0;
        a->space = (cp == ' ');
        a->close = is_close_punct(cp);
        a->inv = 0;
        a->und = (uint8_t)amp_next;
        int adv = a->wide ? sl->ww : sl->aw;
        if (tabular && is_digit_colon(cp)) adv = sl->aw;  /* 等宽步进 */
        /* 加速键前缀 `&`：自身不绘、不计宽；标记下一可见字符为下划线目标。 */
        if (cp == '&') {
            a->inv = 1; a->und = 0; a->space = 0; a->close = 0; adv = 0;
            amp_next = 1;
        } else {
            amp_next = 0;
        }
        a->adv = adv * sc;
        n++;
        p += len;
    }
    return n;
}

/* ---- 折行核心 -------------------------------------------------------- */
static atom_t  scratch_at[MAX_ATOM];

typedef struct { int at0, at1, w; uint8_t ell; } lrec_t;
static lrec_t scratch_rec[MAX_LINE];

static int layout_core(const char *s, uint8_t fs, uint8_t sc, uint8_t tabular,
                       int max_w, uint8_t wrap, uint8_t ellipsis,
                       txt_line_t *lines, int outsz) {
    atom_t *at = scratch_at;
    lrec_t *rec = scratch_rec;
    int n = build_atoms(s, fs, sc, tabular, at, MAX_ATOM);
    if (n == 0) {
        lines[0].start = s; lines[0].len = 0; lines[0].w = 0;
        lines[0].n_atom = 0; lines[0].ell = 0;
        return 0;
    }

    int max_lines = wrap == 0 ? 1 : (wrap == 255 ? 6 : (wrap > 6 ? 6 : wrap));
    if (max_w < 1) max_w = 1000000;

    int li = 0, i = 0;
    while (i < n && li < max_lines) {
        int start = i, lw = 0;
        while (i < n) {
            atom_t *a = &at[i];
            if (lw + a->adv <= max_w || i == start) {
                lw += a->adv; i++; continue;
            }
            /* 禁则：闭合标点不拉到行首，附加到当前行末（允许轻微溢出）。 */
            if (a->close && i > start) { lw += a->adv; i++; continue; }
            break;
        }
        /* 词边界省略/折行：回退到最后一个空格之后（空格留在上行）。 */
        if (ellipsis == 2 && wrap != 0) {
            int sp = -1;
            for (int k = start; k < i; k++) if (at[k].space) sp = k;
            if (sp > start) i = sp + 1;
        }
        rec[li].at0 = start; rec[li].at1 = i;
        rec[li].w = lw; rec[li].ell = 0;
        li++;
    }

    /* 超出行数：末行截断并按省略模式补 "..."。 */
    if (i < n && li > 0) {
        lrec_t *last = &rec[li - 1];
        if (ellipsis > 0) {
            const slot_t *sl = &SLOT[slot_idx(fs)];
            int dotw = 3 * sl->aw * sc;
            /* 词边界模式：先回退到行内最后一个空格。 */
            if (ellipsis == 2) {
                int sp = -1;
                for (int k = last->at1 - 1; k >= last->at0; k--)
                    if (at[k].space) { sp = k; break; }
                if (sp >= last->at0) last->at1 = sp;   /* 空格留在上行末 */
            }
            while (last->at1 - last->at0 > 1 && last->w + dotw > max_w) {
                last->at1--;
                last->w -= at[last->at1].adv;
            }
            last->ell = 1;
        }
    }

    /* 孤字回收：末行仅 1 个宽字符时并回上一行。 */
    if (li >= 2) {
        lrec_t *ll = &rec[li - 1];
        if (ll->at1 - ll->at0 == 1 && at[ll->at0].wide) {
            lrec_t *pl = &rec[li - 2];
            pl->at1 = ll->at1;
            pl->w += ll->w;
            pl->ell = ll->ell;
            li--;
        }
    }

    for (int k = 0; k < li; k++) {
        const atom_t *a0 = &at[rec[k].at0];
        const atom_t *a1 = &at[rec[k].at1 - 1];
        lines[k].start = s + a0->off;
        lines[k].len = a1->off + a1->len - a0->off;
        lines[k].w = rec[k].w;
        lines[k].n_atom = rec[k].at1 - rec[k].at0;
        lines[k].ell = rec[k].ell;
    }
    if (li > outsz) li = outsz;
    return li;
}

/* ---- 度量缓存 ---------------------------------------------------------- */
#define CACHE_N 8
static struct {
    const char *txt;
    int    max_w;
    uint8_t fs, wrap, ell, lh, sc, tab, used;
    int    lines, natw, h;
} cache[CACHE_N];
static int cache_hits = 0;

static int cache_get(const char *s, int max_w, uint8_t fs, uint8_t wrap,
                     uint8_t ell, uint8_t lh, uint8_t sc, uint8_t tab,
                     int *lines, int *natw, int *h) {
    for (int i = 0; i < CACHE_N; i++) {
        if (!cache[i].used || cache[i].txt != s || cache[i].max_w != max_w ||
            cache[i].fs != fs || cache[i].wrap != wrap || cache[i].ell != ell ||
            cache[i].lh != lh || cache[i].sc != sc || cache[i].tab != tab)
            continue;
        *lines = cache[i].lines; *natw = cache[i].natw; *h = cache[i].h;
        cache_hits++;
        return 1;
    }
    return 0;
}

static void cache_put(const char *s, int max_w, uint8_t fs, uint8_t wrap,
                      uint8_t ell, uint8_t lh, uint8_t sc, uint8_t tab,
                      int lines, int natw, int h) {
    static int ring = 0;
    int i = ring; ring = (ring + 1) % CACHE_N;
    cache[i].txt = s; cache[i].max_w = max_w;
    cache[i].fs = fs; cache[i].wrap = wrap; cache[i].ell = ell;
    cache[i].lh = lh; cache[i].sc = sc; cache[i].tab = tab;
    cache[i].used = 1;
    cache[i].lines = lines; cache[i].natw = natw; cache[i].h = h;
}

/* ---- 行高 -------------------------------------------------------------- */
static int line_height(uint8_t fs, uint8_t sc, uint8_t line_h_px) {
    if (line_h_px) return line_h_px;
    const struct style *tok = gui_active_style();
    if (tok->line_h) return tok->line_h;
    int h = SLOT[slot_idx(fs)].h * sc;
    return h + h / 2;                       /* 16->24, 8->12, 24->36, 32->48 */
}

int txt_font_h(uint8_t font_size, uint8_t scale) {
    uint8_t sc = scale ? scale : 1;
    return SLOT[slot_idx(font_size)].h * sc;
}

int txt_measure_w(const char *s, uint8_t font_size, uint8_t scale,
                  uint8_t tabular) {
    if (!s) return 0;
    uint8_t sc = scale ? scale : 1;
    atom_t at[MAX_ATOM];
    int n = build_atoms(s, font_size, sc, tabular, at, MAX_ATOM);
    int w = 0;
    for (int i = 0; i < n; i++) w += at[i].adv;
    return w;
}

int txt_wrapped_h(const char *s, uint8_t font_size, uint8_t scale,
                  uint8_t tabular, int max_w, uint8_t wrap_lines,
                  uint8_t ellipsis, uint8_t line_h_px) {
    if (!s || !*s) return txt_font_h(font_size, scale);
    uint8_t sc = scale ? scale : 1;
    int lines, natw, h;
    if (cache_get(s, max_w, font_size, wrap_lines, ellipsis, line_h_px, sc,
                  tabular, &lines, &natw, &h))
        return h;
    txt_line_t la[MAX_LINE];
    int nl = layout_core(s, font_size, sc, tabular, max_w, wrap_lines,
                          ellipsis, la, MAX_LINE);
    if (nl == 0) nl = 1;
    int lh = line_height(font_size, sc, line_h_px);
    int maxlw = 0;
    for (int i = 0; i < nl; i++) if (la[i].w > maxlw) maxlw = la[i].w;
    h = nl * lh;
    cache_put(s, max_w, font_size, wrap_lines, ellipsis, line_h_px, sc,
              tabular, nl, maxlw, h);
    return h;
}

/* ---- 字模覆盖率采样 ---------------------------------------------------- */
static int ascii_bit(const void *g, int c, int r) {
    const unsigned char *a = (const unsigned char *)g;
    return a[r] & (1u << (7 - c));
}
static int hz_bit(const void *g, int c, int r) {
    const uint8_t *h = (const uint8_t *)g;
    return h[r * 2 + (c >> 3)] & (1u << (7 - (c & 7)));
}

static const void *glyph_src(uint32_t cp, int *wide) {
    if (cp >= 0x1100u) {
        const uint8_t *hz = render_font_hz(cp);
        if (hz) { *wide = 1; return hz; }
    }
    *wide = 0;
    return render_font_glyph((unsigned char)cp);
}

/* 目标像素覆盖率 0..255；slot 见 SLOT 下标。 */
static int cov_at(int slot, int wide, const void *g, int tx, int ty,
                  int eight) {
    if (slot == 1) {                        /* 8px 档 */
        if (wide) {
            /* 16x16 汉字模 2x2 覆盖率加权降到 8x8：每目标点取源 2x2 块。 */
            int sx0 = tx * 2, sy0 = ty * 2, hits = 0;
            for (int dy = 0; dy < 2; dy++)
                for (int dx = 0; dx < 2; dx++)
                    if (hz_bit(g, sx0 + dx, sy0 + dy)) hits++;
            return hits * 255 / 4;
        }
        const unsigned char *a = (const unsigned char *)g;
        if (eight)                          /* f8 8x8 表 / f8 伪粗 16 行位图 */
            return a[ty] & (1u << (7 - tx)) ? 255 : 0;
        int sr = ty * 2;
        return (a[sr] | a[sr + 1]) & (1u << (7 - tx)) ? 255 : 0;
    }
    if (slot == 4) {                        /* 32px：2 倍 */
        int sx = tx >> 1, sy = ty >> 1;
        return wide ? (hz_bit(g, sx, sy) ? 255 : 0)
                    : (ascii_bit(g, sx, sy) ? 255 : 0);
    }
    if (slot == 3) {                        /* 24px：1.5 倍，面积加权采样 */
        /* T-2026-12-10-23：旧式 `c1=(tx+1)*16/cw-1` 在 16→24 的 1.5 倍下
         * 每 3 个目标列/行落空一次（c0>c1 → tot=0），字形出现空格；
         * 伪粗再以 cov(tx-1) 补这些空列，同一笔画被复制成两列 → 横向重影。
         * 现按目标像素与源像素的真实交叠面积取覆盖率：目标 tx 覆盖源坐标
         * [tx*sw,(tx+1)*sw)（单位 1/cw 源像素），源像素 c 覆盖
         * [c*cw,(c+1)*cw)；交集加权，权重和恒为 sw*sh，除零不可能。 */
        int sw = wide ? 16 : 8, sh = 16;    /* 源字模：汉字 16 宽 / ASCII 8 宽 */
        int cw = wide ? 24 : 12, ch = 24;   /* 目标格：1.5 倍 */
        int x0 = tx * sw, x1 = (tx + 1) * sw;
        int y0 = ty * sh, y1 = (ty + 1) * sh;
        int c0 = x0 / cw, c1 = (x1 - 1) / cw;
        int r0 = y0 / ch, r1 = (y1 - 1) / ch;
        int acc = 0;
        for (int r = r0; r <= r1; r++) {
            int ry1 = (r + 1) * ch < y1 ? (r + 1) * ch : y1;
            int ry0 = r * ch > y0 ? r * ch : y0;
            int oy = ry1 - ry0;
            if (oy <= 0) continue;
            for (int c = c0; c <= c1; c++) {
                int rx1 = (c + 1) * cw < x1 ? (c + 1) * cw : x1;
                int rx0 = c * cw > x0 ? c * cw : x0;
                int ox = rx1 - rx0;
                if (ox <= 0) continue;
                if (wide ? hz_bit(g, c, r) : ascii_bit(g, c, r))
                    acc += ox * oy;
            }
        }
        return acc * 255 / (sw * sh);
    }
    /* 16px 原生 */
    return wide ? (hz_bit(g, tx, ty) ? 255 : 0)
                : (ascii_bit(g, tx, ty) ? 255 : 0);
}

static void draw_glyph(block *b, int x, int y, int slot, int wide,
                       const void *g, int cw, int ch, int bold, uint32_t fg,
                       int eight) {
    /* PF:TXT-src：字形源指针区间断言（越界只打不 abort；合法字模在 .rodata 内）。 */
    {
        extern char _bss_end[];
        uint32_t _g = (uint32_t)(uintptr_t)g;
        if (g && (_g < 0x1000000u || _g >= (uint32_t)_bss_end)) {
            ser_write("PF:TXT-src id="); ser_hex("", (uint32_t)b->id);
            ser_write(" g=");          ser_hex("", _g);
            ser_write(" ret=");        ser_hex("", (uint32_t)__builtin_return_address(0));
            ser_write("\n");
        }
    }
    for (int ty = 0; ty < ch; ty++) {
        for (int tx = 0; tx < cw; tx++) {
            int cov = cov_at(slot, wide, g, tx, ty, eight);
            if (bold && tx > 0) cov |= cov_at(slot, wide, g, tx - 1, ty, eight);
            if (cov <= 0) continue;
            int bc = blk_cov(b, x + tx, y + ty);
            cov = cov * bc / 255;
            if (cov > 0) blk_px_blend(x + tx, y + ty, fg, cov);
        }
    }
}

static void draw_line(block *b, int x0, int y, const txt_line_t *ln,
                      uint8_t fs, uint8_t sc, uint8_t bold, uint8_t tab,
                      uint32_t fg) {
    int idx = slot_idx(fs);
    const slot_t *sl = &SLOT[idx];
    int x = x0;
    int ul_pending = 0;               /* 上一码点是 `&`：下一可见字符画下划线 */
    const char *p = ln->start, *end = p + ln->len;
    while (p < end) {
        uint32_t cp;
        int len = utf8_decode(p, &cp);
        /* 加速键前缀 `&`：不绘、不进步进，只记下要给下一字符加下划线。 */
        if (cp == '&') { ul_pending = 1; p += len; continue; }
        int wide = 0;
        const void *g = glyph_src(cp, &wide);
        int eight = 0;
        if (idx == 1 && !wide) {
            uint8_t b8[16];
            if (bold) {
                f8_ascii_bold((unsigned char)cp, b8); g = b8;
                ser_write("PF:TXT-buf b8="); ser_hex("", (uint32_t)(uintptr_t)&b8[0]);
                ser_write(" b8sz=16\n");
            }
            else      { g = f8_ascii((unsigned char)cp); }
            eight = 1;
        }
        int adv = wide ? sl->ww : sl->aw;
        if (tab && is_digit_colon(cp)) adv = sl->aw;
        adv *= sc;
        int cw = (wide ? sl->ww : sl->aw) * sc;
        int ch = sl->h * sc;
        /* v2.91: sc==2 原实现把整字画 4 遍（2×2 象限各画一遍完整字形）→ 重影
         * "CCaaOOss"；改为一次缩放绘制到 cw×ch（draw_glyph 内部已按 cw/aw 放大）。 */
        draw_glyph(b, x, y, idx, wide, g, cw, ch, bold, fg, eight);
        if (ul_pending) {
            /* 下划线：贴字符底部一行，按块覆盖率混合，与文字同色。 */
            int uy = y + ch - 1;
            for (int ux = 0; ux < cw; ux++) {
                int bc = blk_cov(b, x + ux, uy);
                int cov = 255 * bc / 255;
                if (cov > 0) blk_px_blend(x + ux, uy, fg, cov);
            }
            ul_pending = 0;
        }
        x += adv;
        p += len;
    }
    if (ln->ell) {
        for (int d = 0; d < 3; d++) {
            const void *g = render_font_glyph('.');
            draw_glyph(b, x, y, idx, 0, g, sl->aw * sc, sl->h * sc, bold, fg, 0);
            x += sl->aw * sc;
        }
    }
}

void txt_draw_block_lr(block *b, uint32_t fg, int l_inset, int r_inset) {
    if (!b || !b->text) return;
    /* PF:TXT：文本块进入绘制留档（临时诊断，只打不 abort）。 */
    ser_write("PF:TXT id=");  ser_hex("", (uint32_t)b->id);
    ser_write(" kind=");      ser_hex("", (uint32_t)b->kind);
    ser_write(" fs=");        ser_hex("", b->font_size);
    ser_write("\n");
    extern volatile uint32_t g_txt_phase;
    g_txt_phase = 1;
    if (l_inset < 0) l_inset = 0;
    if (r_inset < 0) r_inset = 0;
    int avail = b->w - l_inset - r_inset;
    if (avail < 1) avail = 1;
    uint8_t sc = b->st.scale ? b->st.scale : 1;
    txt_line_t la[MAX_LINE];
    /* PF:TXT-buf：折行缓存栈地址/长度（对照崩溃 esp 与 buf 相对位置）。 */
    ser_write("PF:TXT-buf la="); ser_hex("", (uint32_t)(uintptr_t)&la[0]);
    ser_write(" lasz="); ser_hex("", (uint32_t)sizeof(la)); ser_write("\n");
    int nl = layout_core(b->text, b->font_size, sc, b->font_tabular, avail,
                         b->wrap_lines, b->ellipsis, la, MAX_LINE);
    g_txt_phase = 2;
    if (nl == 0) return;
    int lh = line_height(b->font_size, sc, b->line_h);
    int gh = txt_font_h(b->font_size, sc);
    int multi = nl > 1;
    int total = multi ? nl * lh : gh;       /* 单行沿用旧版字高几何 */
    int y0 = b->kind == BLK_BUTTON ? b->y + (b->h - total) / 2 : b->y;
    for (int l = 0; l < nl; l++) {
        int x = b->x + l_inset;
        if (b->kind == BLK_BUTTON) x = b->x + l_inset + (avail - la[l].w) / 2;
        int y = y0 + (multi ? l * lh : 0);
        draw_line(b, x, y, &la[l], b->font_size, sc,
                  b->font_bold, b->font_tabular, fg);
        g_txt_phase = 4;
    }
}

/* T-2026-12-12-07 崩前文本阶段：1=进入 2=折行完成 4=逐行绘制后 0=退出。 */
volatile uint32_t g_txt_phase;

void txt_draw_block(block *b, uint32_t fg) {
    txt_draw_block_lr(b, fg, 0, 0);
    g_txt_phase = 0;
}

/* ---- 探针导出（cap2p_text.c 经 extern 声明调用） ----------------------- */

/* 加速键：返回标签中 `&` 紧随的 ASCII 字母（小写）；无 `&` 或其后非字母返回 0。
 * 与 build_atoms / draw_line 的 `&` 口径一致：`&` 本身不计宽、不绘制。 */
int txt_accel_char(const char *s) {
    if (!s) return 0;
    const char *p = s;
    while (*p) {
        if (*p == '&' && p[1]) {
            char c = p[1];
            if (c >= 'A' && c <= 'Z') c += 32;
            if (c >= 'a' && c <= 'z') return (uint8_t)c;
            return 0;
        }
        p++;
    }
    return 0;
}

int txt_probe_layout(const char *s, uint8_t fs, uint8_t sc, uint8_t tab,
                     int max_w, uint8_t wrap, uint8_t ell, uint8_t lh,
                     txt_line_t *out, int outsz) {
    (void)lh;
    txt_line_t la[MAX_LINE];
    int nl = layout_core(s, fs, sc, tab, max_w, wrap, ell, la, MAX_LINE);
    for (int i = 0; i < nl && i < outsz; i++) out[i] = la[i];
    return nl;
}

int txt_probe_cache_hits(void) { return cache_hits; }
void txt_probe_cache_reset(void) { cache_hits = 0; }

/* B12: 语言切换时整表失效。缓存键含文本指针（非内容比较），en/zh 译文宽度
 * 不同；不清表的话旧条目会驻留到环形淘汰，按旧宽度返回陈旧行高/自然宽。 */
void txt_cache_reset(void) {
    for (int i = 0; i < CACHE_N; i++) cache[i].used = 0;
}

/* ---- weak 回落覆盖率合成（渲染包强定义落地后自动被覆盖） -------------- */
__attribute__((weak)) uint8_t blk_alpha_of(block *b) {
    uint32_t a = 255;
    for (; b; b = b->parent)
        if (b->alpha) a = a * b->alpha / 255;
    return (uint8_t)a;
}

__attribute__((weak)) uint8_t blk_cov(block *b, int x, int y) {
    (void)x; (void)y;
    return blk_alpha_of(b);
}

__attribute__((weak)) void blk_px_blend(int x, int y, uint32_t color, int cov) {
    if (cov <= 0) return;
    if (cov >= 255) { gfx24_putpx(x, y, color); return; }
    uint32_t under = gfx24_getpx(x, y);
    int ia = 255 - cov;
    int r = ((int)(under >> 16 & 0xFF) * ia + (int)(color >> 16 & 0xFF) * cov) / 255;
    int g = ((int)(under >>  8 & 0xFF) * ia + (int)(color >>  8 & 0xFF) * cov) / 255;
    int b = ((int)(under      & 0xFF) * ia + (int)(color      & 0xFF) * cov) / 255;
    gfx24_putpx(x, y, ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b);
}
