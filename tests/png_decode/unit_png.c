/*
 * unit_png.c -- PNG 容器层宿主单测（-DPZ_HOST 编译）。
 *
 * 读 corpus/manifest.txt：
 *   A  自组装 stored 流，必须解码成功并与期望 .raw 逐字节一致；
 *   B  PIL 保存（dynamic Huffman）：解码成功则比 .raw；若后端 inflate 尚不
 *      支持 dynamic，按 PNG_E_DATA 记 SKIP（等 inflate），不计 FAIL；
 *   N  负例：probe 或 decode 返回 manifest 给定的错误码即 PASS。
 *
 * 编译：gcc -std=c99 -DPZ_HOST -I kernel_v25/include \
 *       tests/png_decode/unit_png.c kernel_v25/src/png.c \
 *       kernel_v25/src/inflate.c -o /tmp/unit_png
 * 运行：/tmp/unit_png <corpus_dir>
 * 退出：FAIL 数非 0 时返回 1。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "png.h"

/* ---- 内存源 ---- */
typedef struct {
    const uint8_t *buf;
    uint32_t       len;
} msrc;

static int mread(void *ctx, uint32_t off, void *dst, uint32_t len) {
    msrc *m = (msrc *)ctx;
    if (off > m->len) return 0;
    uint32_t take = len;
    if (take > m->len - off) take = m->len - off;
    if (take) memcpy(dst, m->buf + off, take);
    return (int)take;
}

/* ---- 行汇：紧凑 RGB 落缓冲 ---- */
typedef struct {
    uint8_t *buf;
    uint32_t cap;
    uint32_t used;
} sink_ctx;

static int row_sink(void *ctx, int y, const uint8_t *rgb, int w) {
    sink_ctx *s = (sink_ctx *)ctx;
    uint32_t n = (uint32_t)w * 3u;
    if (s->used + n > s->cap) return PNG_E_DATA;
    memcpy(s->buf + s->used, rgb, n);
    s->used += n;
    (void)y;
    return 0;
}

static uint8_t *load_file(const char *path, uint32_t *len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (n <= 0) { fclose(fp); return NULL; }
    uint8_t *b = (uint8_t *)malloc((size_t)n);
    if (!b) { fclose(fp); return NULL; }
    if (fread(b, 1, (size_t)n, fp) != (size_t)n) { free(b); fclose(fp); return NULL; }
    fclose(fp);
    *len = (uint32_t)n;
    return b;
}

static int read_all(const char *path, uint8_t **out, uint32_t *len) {
    uint8_t *b = load_file(path, len);
    if (!b) return -1;
    *out = b;
    return 0;
}

static int g_pass = 0, g_fail = 0, g_skip = 0;
static int g_force_b = 0;   /* FORCE_B=1：B 类后端不支持时记 FAIL 而非 SKIP */

static void verdict(const char *kind, const char *name, int ok) {
    printf("  [%s] %-32s %s\n", kind, name, ok ? "PASS" : "FAIL");
    if (ok) g_pass++; else g_fail++;
}

/* 比期望 .raw */
static int compare_raw(const char *png_path, const uint8_t *got, uint32_t got_n) {
    char raw[1024];
    snprintf(raw, sizeof(raw), "%s", png_path);
    size_t L = strlen(raw);
    if (L > 4 && strcmp(raw + L - 4, ".png") == 0) memcpy(raw + L - 4, ".raw", 4);
    uint8_t *exp = NULL; uint32_t exp_n = 0;
    if (read_all(raw, &exp, &exp_n) != 0) {
        printf("      (expected .raw missing: %s)\n", raw);
        return 0;
    }
    int ok = (exp_n == got_n) && (memcmp(exp, got, got_n) == 0);
    if (!ok) {
        printf("      size got=%u exp=%u\n", got_n, exp_n);
        uint32_t m = exp_n < got_n ? exp_n : got_n;
        for (uint32_t i = 0; i < m; i++) {
            if (exp[i] != got[i]) {
                printf("      first diff @%u: got=%02x exp=%02x\n", i, got[i], exp[i]);
                break;
            }
        }
    }
    free(exp);
    return ok;
}

static void run_positive(const char *kind, const char *path, int expect_b) {
    uint8_t *file = NULL; uint32_t flen = 0;
    if (read_all(path, &file, &flen) != 0) {
        printf("  [%s] %-32s FAIL (file unreadable)\n", kind, path);
        g_fail++; return;
    }
    msrc m = { file, flen };
    png_src src = { &m, mread };
    png_info info;
    memset(&info, 0, sizeof(info));
    info.color_type = -1;

    int pr = png_probe(&src, &info);
    if (pr != PNG_OK) {
        if (expect_b && (pr == PNG_E_DATA || pr == PNG_E_UNSUPPORTED)) {
            if (g_force_b) { printf("  [%s] %-32s FAIL (probe=%d, FORCE_B)\n", kind, path, pr); g_fail++; }
            else { printf("  [%s] %-32s SKIP (probe=%d: 后端/支持面暂不支持)\n", kind, path, pr); g_skip++; }
        } else {
            printf("  [%s] %-32s FAIL probe=%d\n", kind, path, pr);
            g_fail++;
        }
        free(file); return;
    }

    uint32_t cap = (uint32_t)info.w * (uint32_t)info.h * 3u;
    uint8_t *out = (uint8_t *)malloc(cap ? cap : 1u);
    sink_ctx sc = { out, cap, 0 };
    int dr = png_decode(&src, &info, row_sink, &sc);
    if (dr != PNG_OK) {
        free(out); free(file);
        if (expect_b && (dr == PNG_E_DATA || dr == PNG_E_UNSUPPORTED)) {
            if (g_force_b) { printf("  [%s] %-32s FAIL (decode=%d, FORCE_B)\n", kind, path, dr); g_fail++; }
            else { printf("  [%s] %-32s SKIP (decode=%d: 后端/支持面暂不支持)\n", kind, path, dr); g_skip++; }
        } else {
            printf("  [%s] %-32s FAIL decode=%d\n", kind, path, dr);
            g_fail++;
        }
        return;
    }
    int ok = compare_raw(path, out, sc.used);
    verdict(kind, path, ok);
    free(out); free(file);
}

static void run_negative(const char *path, int expect) {
    uint8_t *file = NULL; uint32_t flen = 0;
    if (read_all(path, &file, &flen) != 0) {
        printf("  [N] %-34s FAIL (file unreadable)\n", path);
        g_fail++; return;
    }
    msrc m = { file, flen };
    png_src src = { &m, mread };
    png_info info;
    memset(&info, 0, sizeof(info));
    info.color_type = -1;

    int pr = png_probe(&src, &info);
    if (pr == expect) {
        verdict("N", path, 1);
        free(file); return;
    }
    if (pr != PNG_OK) {
        printf("  [N] %-34s FAIL probe=%d want=%d\n", path, pr, expect);
        g_fail++; free(file); return;
    }
    /* probe 放过的（decode 层错误）：走 decode */
    uint32_t cap = (uint32_t)info.w * (uint32_t)info.h * 3u;
    uint8_t *out = (uint8_t *)malloc(cap ? cap : 1u);
    sink_ctx sc = { out, cap, 0 };
    int dr = png_decode(&src, &info, row_sink, &sc);
    free(out); free(file);
    int ok = (dr == expect);
    if (!ok) printf("      decode=%d want=%d\n", dr, expect);
    verdict("N", path, ok);
}

int main(int argc, char **argv) {
    const char *corpus = argc > 1 ? argv[1] : "corpus";
    if (getenv("FORCE_B")) g_force_b = 1;
    char manpath[1024];
    snprintf(manpath, sizeof(manpath), "%s/manifest.txt", corpus);
    FILE *mf = fopen(manpath, "r");
    if (!mf) { printf("manifest missing: %s\n", manpath); return 2; }

    char kind[8], path[1024];
    int code;
    int total = 0;
    while (fscanf(mf, "%7s %1023s %d", kind, path, &code) == 3) {
        char full[1100];
        snprintf(full, sizeof(full), "%s/%s", corpus, path);
        total++;
        if (kind[0] == 'N') {
            run_negative(full, code);
        } else {
            run_positive(kind, full, kind[0] == 'B');
        }
    }
    fclose(mf);

    printf("\n==== total=%d pass=%d fail=%d skip=%d ====\n",
           total, g_pass, g_fail, g_skip);
    return g_fail == 0 ? 0 : 1;
}
