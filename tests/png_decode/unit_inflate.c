/*
 * unit_inflate.c -- inflate.c 宿主侧单测（RFC 1950/1951 对拍 Python zlib）。
 *
 * 语料由 run_inflate.sh 用 Python zlib 生成到 cases.h（矩阵用例的原始字节 +
 * zlib 流）；本文件只做解压、逐字节比对、负例错误码断言。
 *
 * 构建（run_inflate.sh 内自动执行）：
 *   gcc -DPZ_HOST -I kernel_v25/include -O2 -Wall -std=c99 \
 *       tests/png_decode/unit_inflate.c kernel_v25/src/inflate.c -o /tmp/unit_inflate
 *
 * 退出码：0 全部 PASS；非 0 存在 FAIL。
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "deflate.h"
#include "cases.h"

static int g_pass = 0;
static int g_fail = 0;

static void check(const char *what, int cond) {
    printf("  %-44s %s\n", what, cond ? "PASS" : "FAIL");
    if (cond) g_pass++; else g_fail++;
}

/* ---------- 内存源 / 收集汇 ---------- */

typedef struct {
    const uint8_t *data;
    uint32_t       len;
} mem_src;

static int mem_read(void *ctx, uint32_t off, void *dst, uint32_t len) {
    mem_src *m = (mem_src *)ctx;
    uint8_t *d = (uint8_t *)dst;
    if (off >= m->len) return 0;
    uint32_t avail = m->len - off;
    if (len > avail) len = avail;
    if (len > 256u) len = 256u;   /* 强制部分读，压 512B 缓冲回灌路径 */
    for (uint32_t i = 0; i < len; i++) d[i] = m->data[off + i];
    return (int)len;
}

typedef struct {
    uint8_t *buf;
    uint32_t cap;
    uint32_t n;
    int      overflow;
} sink_ctx;

/* 负例用：不保留输出，全部接受。 */
static int discard_sink(void *ctx, const uint8_t *buf, uint32_t n) {
    (void)ctx; (void)buf; (void)n;
    return 0;
}

static int sink_cb(void *ctx, const uint8_t *buf, uint32_t n) {
    sink_ctx *c = (sink_ctx *)ctx;
    if (c->n + n > c->cap) { c->overflow = 1; return -1; }
    for (uint32_t i = 0; i < n; i++) c->buf[c->n + i] = buf[i];
    c->n += n;
    return 0;
}

static int run_stream(const uint8_t *z, uint32_t zlen,
                      const uint8_t *raw, uint32_t rawlen,
                      uint32_t cap, int expect_rc) {
    mem_src src = { z, zlen };
    dfl_src ds = { &src, mem_read, 0, zlen };
    sink_ctx sc;
    sc.cap = rawlen + 16u;
    sc.n = 0;
    sc.overflow = 0;
    sc.buf = (uint8_t *)malloc(sc.cap ? sc.cap : 1u);
    if (!sc.buf) return -99;

    int rc = dfl_inflate(&ds, sink_cb, &sc, cap);

    int ok = 1;
    if (rc != expect_rc) ok = 0;
    if (expect_rc == 0) {
        if (sc.n != rawlen) ok = 0;
        else if (memcmp(sc.buf, raw, rawlen) != 0) ok = 0;
    } else if (expect_rc == DFL_E_CAP) {
        if (sc.n > cap) ok = 0;       /* 不得写超限数据 */
    }
    free(sc.buf);
    return ok ? 1 : 0;
}

/* ---------- 矩阵用例 ---------- */

static void test_matrix(void) {
    printf("[matrix] zlib 对拍（%d 条）\n", CASE_N);
    for (int i = 0; i < CASE_N; i++) {
        const case_def *c = &CASES[i];
        int r = run_stream(c->z, c->z_len, c->raw, c->raw_len,
                           c->raw_len + 16u, DFL_OK);
        check(c->name, r);
    }
}

/* ---------- 负例 ---------- */

static void test_negatives(void) {
    const case_def *ref = &CASES[0];

    /* N1 篡改 adler：翻转流尾最后一字节 -> DFL_E_CHECK */
    {
        uint8_t *bad = (uint8_t *)malloc(ref->z_len);
        memcpy(bad, ref->z, ref->z_len);
        bad[ref->z_len - 1u] ^= 0xffu;
        mem_src src = { bad, ref->z_len };
        dfl_src ds = { &src, mem_read, 0, ref->z_len };
        int rc = dfl_inflate(&ds, discard_sink, NULL, 100000u);
        check("tampered adler -> DFL_E_CHECK", rc == DFL_E_CHECK);
        free(bad);
    }

    /* N2 截断流：level-0(stored) 截半 -> DFL_E_TRUNC */
    {
        const case_def *stored = NULL;
        for (int i = 0; i < CASE_N; i++)
            if (strcmp(CASES[i].name, "lvl0_stored") == 0) stored = &CASES[i];
        uint32_t cut = stored ? stored->z_len / 2u : 4u;
        mem_src src = { stored->z, cut };
        dfl_src ds = { &src, mem_read, 0, cut };
        int rc = dfl_inflate(&ds, discard_sink, NULL, 100000u);
        check("truncated stream -> DFL_E_TRUNC", rc == DFL_E_TRUNC);
    }

    /* N3 LEN/NLEN 不匹配（stored 块手工构造）-> DFL_E_FMT */
    {
        uint8_t st[] = { 0x78, 0x9c, 0x01, 0x00, 0x01, 0x00, 0x02, 0x00 };
        mem_src src = { st, (uint32_t)sizeof(st) };
        dfl_src ds = { &src, mem_read, 0, (uint32_t)sizeof(st) };
        int rc = dfl_inflate(&ds, discard_sink, NULL, 100000u);
        check("LEN/NLEN mismatch -> DFL_E_FMT", rc == DFL_E_FMT);
    }

    /* N4 块类型 3（reserved）-> DFL_E_FMT */
    {
        uint8_t st[] = { 0x78, 0x9c, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00 };
        mem_src src = { st, (uint32_t)sizeof(st) };
        dfl_src ds = { &src, mem_read, 0, (uint32_t)sizeof(st) };
        int rc = dfl_inflate(&ds, discard_sink, NULL, 100000u);
        check("block type 3 reserved -> DFL_E_FMT", rc == DFL_E_FMT);
    }

    /* N5 FDICT 置位（找一个 FCHECK 合法的 FLG）-> DFL_E_FMT */
    {
        uint8_t flg = 0x20u;
        for (int f = 0x20; f <= 0x3f; f++) {
            if (((0x78u * 256u) + (uint32_t)f) % 31u == 0u) { flg = (uint8_t)f; break; }
        }
        uint8_t st[] = { 0x78, flg, 0x00, 0x00, 0x00, 0x00 };
        mem_src src = { st, (uint32_t)sizeof(st) };
        dfl_src ds = { &src, mem_read, 0, (uint32_t)sizeof(st) };
        int rc = dfl_inflate(&ds, discard_sink, NULL, 100000u);
        check("FDICT set -> DFL_E_FMT", rc == DFL_E_FMT);
    }

    /* N6 FCHECK 错 -> DFL_E_FMT */
    {
        uint8_t st[] = { 0x78, 0x00, 0x00, 0x00, 0x00, 0x00 };
        mem_src src = { st, (uint32_t)sizeof(st) };
        dfl_src ds = { &src, mem_read, 0, (uint32_t)sizeof(st) };
        int rc = dfl_inflate(&ds, discard_sink, NULL, 100000u);
        check("FCHECK bad -> DFL_E_FMT", rc == DFL_E_FMT);
    }

    /* N7 out_cap 生效：小 cap -> DFL_E_CAP，且写出不超限 */
    {
        uint32_t small = ref->raw_len / 2u;
        int r = run_stream(ref->z, ref->z_len, ref->raw, ref->raw_len,
                           small, DFL_E_CAP);
        check("small out_cap -> DFL_E_CAP", r);
    }
}

int main(void) {
    printf("== inflate host unit tests ==\n");
    test_matrix();
    test_negatives();
    printf("\nRESULT: PASS=%d FAIL=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
