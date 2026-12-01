/*
 * deflate.h -- RFC 1950 (zlib) / RFC 1951 (deflate) 解压接口，CatOS 自实现。
 *
 * 契约冻结（v1，改动需同时改 png.h 与 docs/png-decode.md）：
 *  - 只支持"解压"，不提供压缩；不含任何第三方库代码（按 RFC 自写）。
 *  - 输入只经 dfl_src::read 顺序读取（off 只增不减），不假设可 mmap。
 *  - 所有大块内存（32KB 滑动窗口、Huffman 码表、输入缓冲）一律走 pz_port.h 的
 *    PZ_ALLOC/PZ_FREE（内核 = kvmalloc/kvmfree，宿主 = malloc/free），不入 .bss。
 *  - 禁止递归；单函数栈占用 <= 1KB（宿主侧 -fstack-usage 实测）。
 */
#ifndef CATOS_DEFLATE_H
#define CATOS_DEFLATE_H

#include <stdint.h>

#define DFL_OK        0
#define DFL_E_IO     -1   /* 底层 read 返回非法值 */
#define DFL_E_FMT    -2   /* 非法 zlib 头 / 非法块类型 / 非法码表 */
#define DFL_E_TRUNC  -3   /* 输入提前结束 */
#define DFL_E_NOMEM  -4   /* PZ_ALLOC 失败 */
#define DFL_E_CHECK  -5   /* adler32 与流尾不符 */
#define DFL_E_CAP    -6   /* 解压产出超过 out_cap（防御性上限） */

/* 输入源：read 返回实际读到的字节数；返回 <0 或 0 视为 IO 结束/错误。
 * base/cap 定义流的虚拟字节区间 [base, base+cap)，cap==0 表示只靠 EOF 判定。 */
typedef struct {
    void    *ctx;
    int    (*read)(void *ctx, uint32_t off, void *dst, uint32_t len);
    uint32_t base;
    uint32_t cap;
} dfl_src;

/* 输出汇：n 字节一段，段长不保证与 PNG 行对齐。返回 0 继续；
 * 返回非 0 时 dfl_inflate 原样返回该值（供 PNG 层传递自己的错误码）。 */
typedef int (*dfl_sink)(void *ctx, const uint8_t *buf, uint32_t n);

/* 解一个完整 zlib 流（2 字节头 + deflate 数据 + 4 字节 adler32）。
 * out_cap 是本函数允许写出的最大解压字节数，超出即 DFL_E_CAP 且不再写出。
 * 返回 DFL_OK 仅当 adler32 校验通过（坏校验不静默接受）。 */
int dfl_inflate(const dfl_src *src, dfl_sink sink, void *sink_ctx, uint32_t out_cap);

#endif /* CATOS_DEFLATE_H */
