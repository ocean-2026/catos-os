/*
 * host_slot3_text_test.c -- 宿主侧复算 24px 档（slot 3）汉字字模采样表。
 *
 * 目的（T-2026-12-10-23 静态定位）：
 *   直接链接 kernel_v25/src/gui/textlayout.c 的真实绘制路径
 *   （txt_draw_block -> draw_line -> draw_glyph -> cov_at），把目标像素
 *   覆盖率截获到内存，不看 QEMU 也能验证 slot3 的采样索引是否连续、
 *   伪粗（1px 横向膨胀）是否把"空列"复制成第二份字形。
 *
 * 覆盖 weak 回落：blk_cov 恒 255（不透明），blk_px_blend 只记录 cov。
 * 另链接 render_font.c / font8.c 取真实 16x16 汉字模与 8x16 ASCII 字模。
 *
 * 输出（stdout，便于 before/after 两次构建逐字节 diff）：
 *   GLYPH <cp> fs=<n> bold=<0|1> cell=<w>x<h> blank_cols=n blank_rows=n
 *         dup_cols=n dup_rows=n ink=n
 *   MASK 之后是 1:1 位图（# = cov>=128，+ = cov>0，. = 0）。
 */
#include <stdio.h>
#include <string.h>
#include "gui/block.h"
#include "gui/tokens.h"
#include "gui_int.h"
#include "render_be.h"

#define CAP_W 96
#define CAP_H 96
static unsigned char covbuf[CAP_H][CAP_W];

/* ---- 测试桩 ---- */
static struct style stub_style;
const struct style *gui_active_style(void) { return &stub_style; }

uint8_t blk_cov(block *b, int x, int y) {
    (void)b; (void)x; (void)y;
    return 255;
}
void blk_px_blend(int x, int y, uint32_t color, int cov) {
    (void)color;
    if (x < 0 || y < 0 || x >= CAP_W || y >= CAP_H) return;
    covbuf[y][x] = (unsigned char)cov;
}
void gfx24_putpx(int x, int y, uint32_t c) { (void)x; (void)y; (void)c; }
uint32_t gfx24_getpx(int x, int y) { (void)x; (void)y; return 0; }

static void render_one(uint32_t cp, uint8_t fs, uint8_t bold) {
    char utf8[5];
    int n = 0;
    if (cp < 0x80) {
        utf8[n++] = (char)cp;
    } else if (cp < 0x800) {
        utf8[n++] = (char)(0xC0 | (cp >> 6));
        utf8[n++] = (char)(0x80 | (cp & 0x3F));
    } else {
        utf8[n++] = (char)(0xE0 | (cp >> 12));
        utf8[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        utf8[n++] = (char)(0x80 | (cp & 0x3F));
    }
    utf8[n] = 0;

    memset(covbuf, 0, sizeof(covbuf));
    block b;
    memset(&b, 0, sizeof(b));
    b.kind = BLK_TEXT;
    b.text = utf8;
    b.font_size = fs;
    b.font_bold = bold;
    b.x = 0; b.y = 0; b.w = 32; b.h = 32;
    b.st.scale = 1;
    txt_draw_block(&b, 0xFFFFFF);

    int cw = txt_font_h(fs, 1);      /* slot 高 = 宽（CJK 正方） */
    int ch = cw;
    if (fs == 1) { cw = 8; ch = 8; }          /* 8px ASCII 档 */
    if (cp >= 0x1100u && fs == 1) { cw = 8; ch = 8; }
    if (cp >= 0x1100u && fs == 3) { cw = 24; ch = 24; }
    if (cp < 0x1100u && fs == 3) { cw = 12; ch = 24; }

    int blank_cols = 0, blank_rows = 0, ink = 0;
    char colink[CAP_W];
    for (int x = 0; x < cw; x++) {
        int any = 0;
        for (int y = 0; y < ch; y++) if (covbuf[y][x]) any = 1;
        colink[x] = (char)any;
        if (!any) blank_cols++;
        for (int y = 0; y < ch; y++) if (covbuf[y][x]) ink++;
    }
    int dup_cols = 0;
    for (int x = 1; x < cw; x++) {
        int same = 1;
        for (int y = 0; y < ch; y++)
            if (covbuf[y][x] != covbuf[y][x - 1]) { same = 0; break; }
        if (same && colink[x]) dup_cols++;
    }
    for (int y = 0; y < ch; y++) {
        int any = 0;
        for (int x = 0; x < cw; x++) if (covbuf[y][x]) any = 1;
        if (!any) blank_rows++;
    }

    printf("GLYPH U+%04X fs=%u bold=%u cell=%dx%d blank_cols=%d blank_rows=%d "
           "dup_cols=%d ink=%d\n", cp, fs, bold, cw, ch, blank_cols,
           blank_rows, dup_cols, ink);
    for (int y = 0; y < ch; y++) {
        printf("M ");
        for (int x = 0; x < cw; x++)
            putchar(covbuf[y][x] >= 128 ? '#' : (covbuf[y][x] ? '+' : '.'));
        putchar('\n');
    }
    printf("\n");
}

int main(void) {
    printf("# slot3 sample probe (real textlayout.c cov_at path)\n");
    /* 24px 汉字：welcome.md H1 = 欢迎使用 CatOS（bold=1，角色 accent） */
    render_one(0x6B22, 3, 1);   /* 欢 */
    render_one(0x8FCE, 3, 1);   /* 迎 */
    render_one(0x6B22, 3, 0);   /* 欢，伪粗关：单独看空列 */
    /* 对照档位：16px 原生、8px 降采样、32px 2x —— 修 slot3 不得影响 */
    render_one(0x6B22, 0, 1);   /* 16px bold */
    render_one(0x6B22, 1, 1);   /* 8px bold */
    render_one(0x6B22, 4, 1);   /* 32px bold */
    render_one('C', 3, 1);      /* 24px ASCII bold：slot3 的 12px 宽路径 */
    return 0;
}
