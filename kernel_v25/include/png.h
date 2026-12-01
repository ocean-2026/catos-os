/*
 * png.h -- PNG 解码接口（CatOS 组件级原生解码，v1）。
 *
 * 支持面（v1 冻结）：8 位深；color type 0(灰度) / 2(RGB) / 3(调色板) / 6(RGBA)；
 * CRITICAL chunk：IHDR/PLTE/IDAT/IEND，辅助 chunk 一律跳过（tRNS 忽略 v1）；
 * 不做 16 位、不做 Adam7 隔行、不做 gAMA/iCCP 色彩管理、APT 块不校验仅跳过。
 *
 * alpha 策略（契约，测试依据见 docs/png-decode.md）：
 *   直通（straight, 非预乘）RGBA -> 直接丢弃 alpha 通道、RGB 原样输出，
 *   等价于 PIL `Image.open(p).convert("RGB")`。选择理由：与既有 BMP 32bpp
 *   "丢 alpha 按不透明" 口径一致，且逐像素可对 PIL 做字节级比对。
 *
 * 内存/栈：临时内存走 pz_port.h 的 PZ_ALLOC；解码逐行回调，不整图驻留；
 * 禁止递归；单函数栈 <= 1KB。
 */
#ifndef CATOS_PNG_H
#define CATOS_PNG_H

#include <stdint.h>

#define PNG_OK           0
#define PNG_E_IO        -1   /* 底层 read 失败 */
#define PNG_E_FMT       -2   /* 非 PNG / chunk 结构非法 / 块类型非法 */
#define PNG_E_UNSUPPORTED -3 /* 位深/色彩类型/隔行不在 v1 支持面 */
#define PNG_E_CRC       -4   /* chunk CRC 不符 */
#define PNG_E_DIM       -5   /* 尺寸超限（W<=800, H<=600, W*H>0） */
#define PNG_E_NOMEM     -6
#define PNG_E_TRUNC     -7   /* 文件被截断 / 缺少 IEND */
#define PNG_E_DATA      -8   /* deflate 流坏 / 过滤器数据坏 */

typedef struct {
    void *ctx;
    int (*read)(void *ctx, uint32_t off, void *dst, uint32_t len);
} png_src;

typedef struct {
    int w;
    int h;
    int color_type;      /* 0 / 2 / 3 / 6 */
    int bit_depth;       /* v1 恒为 8 */
    int palette_n;       /* 仅 color_type==3 有意义 */
} png_info;

/* 逐行输出：y 为自顶向下行号，rgb 为 w*3 字节，紧凑无 padding。
 * 返回非 0 时 png_decode 原样返回该值。 */
typedef int (*png_row_sink)(void *ctx, int y, const uint8_t *rgb, int w);

/* 只读签名 + IHDR，完成支持性/尺寸/CRC 校验，不做像素解码。
 * 调用方据此决定是否分配位图，再调 png_decode。 */
int png_probe(const png_src *src, png_info *out);

/* 解码整图，逐行回调 sink。info 必须来自 png_probe 且已被调用方校验过尺寸。
 * 行序固定自顶向下（Adam7 不支持，故无交错行序问题）。 */
int png_decode(const png_src *src, const png_info *info,
               png_row_sink sink, void *ctx);

#endif /* CATOS_PNG_H */
