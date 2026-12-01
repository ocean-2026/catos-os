/*
 * dump_png.c -- 独立复验用宿主 harness（-DPZ_HOST）：读 PNG 文件，probe+decode，
 * 把紧凑 RGB 逐行写到指定 .raw 文件。供 verify_independent.py 与 PIL 逐字节比对。
 *
 * 编译: gcc -std=c99 -DPZ_HOST -Wall -O2 -I kernel_v25/include -I kernel_v25/src \
 *           tests/png_decode/dump_png.c kernel_v25/src/png.c kernel_v25/src/inflate.c \
 *           -o /tmp/verify_independent/dump_png
 * 运行: dump_png <in.png> <out.raw>
 * 退出: 0 解码成功；非 0 为解码器错误码（取负）或 harness 错误。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "png.h"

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

typedef struct {
    FILE    *fp;
    uint32_t w;
    uint32_t bytes;
} sink_ctx;

static int row_sink(void *ctx, int y, const uint8_t *rgb, int w) {
    sink_ctx *s = (sink_ctx *)ctx;
    (void)y;
    uint32_t n = (uint32_t)w * 3u;
    if (fwrite(rgb, 1, n, s->fp) != n) return PNG_E_IO;
    s->bytes += n;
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

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: dump_png <in.png> <out.raw>\n"); return 2; }
    uint32_t flen = 0;
    uint8_t *file = load_file(argv[1], &flen);
    if (!file) { fprintf(stderr, "LOAD_FAIL\n"); return 2; }

    msrc m = { file, flen };
    png_src src = { &m, mread };
    png_info info;
    memset(&info, 0, sizeof(info));
    info.color_type = -1;

    int pr = png_probe(&src, &info);
    if (pr != PNG_OK) {
        fprintf(stderr, "probe=%d\n", pr);
        free(file);
        return -pr;
    }

    FILE *out = fopen(argv[2], "wb");
    if (!out) { fprintf(stderr, "OUT_OPEN_FAIL\n"); free(file); return 2; }
    sink_ctx sc = { out, (uint32_t)info.w, 0 };
    int dr = png_decode(&src, &info, row_sink, &sc);
    fclose(out);
    free(file);
    if (dr != PNG_OK) { fprintf(stderr, "decode=%d\n", dr); return -dr; }
    printf("w=%d h=%d bytes=%u\n", info.w, info.h, sc.bytes);
    return 0;
}
