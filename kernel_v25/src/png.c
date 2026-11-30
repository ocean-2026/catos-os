/*
 * png.c -- PNG 容器层（v1）：chunk 状态机 / CRC32 / IDAT 虚拟流拼接 /
 *          逐行反滤波 / 色彩转换（0/2/3/6 → 紧凑 RGB）。
 *
 * 支持面（v1 冻结，见 include/png.h）：
 *   8 位深；color type 0(灰度) / 2(RGB) / 3(调色板) / 6(RGBA)；
 *   IHDR/PLTE/IDAT/IEND；辅助 chunk（tRNS/gAMA/...）一律跳过；
 *   不做 16 位、Adam7 隔行、色彩管理，遇到返回 PNG_E_UNSUPPORTED。
 *
 * alpha 策略（契约）：直通 RGBA 直接丢弃 alpha，RGB 原样输出，等价 PIL
 *   Image.open(p).convert("RGB")。
 *
 * 内存/栈：所有 >64B 临时结构（行缓冲、上一行、调色板、CRC 表、chunk 段表、
 *   输出行）走 pz_port.h 的 PZ_ALLOC/PZ_FREE，不入 .bss；禁递归；单函数栈 ≤1KB。
 * 本文件只 include png.h / deflate.h / pz_port.h / <stdint.h> / <stddef.h>，
 *   不碰 libc、不碰其它内核头。
 */
#include "png.h"
#include "deflate.h"
#include "pz_port.h"
#include <stdint.h>
#include <stddef.h>

#define PNG_MAX_W      800u
#define PNG_MAX_H      600u
#define PNG_MAX_CHUNK  (1u << 20)   /* 单 chunk 数据上界（防御性截断） */
#define PNG_MAX_SEGS   256u         /* IDAT 段表上限 */
#define PNG_SCRATCH    512u         /* chunk 数据分块读缓冲（堆上） */

typedef struct {
    uint32_t voff;    /* 虚拟流偏移（IDAT 拼接后的字节序） */
    uint32_t foff;    /* 文件偏移（chunk 数据起点） */
    uint32_t len;
} idat_seg;

typedef struct {
    const png_src  *src;
    const png_info *info;
    png_row_sink    sink;
    void           *sink_ctx;

    int      ct;
    int      bpp;
    uint32_t stride;      /* 一行原始像素字节（不含过滤字节） */
    uint32_t rowcap;      /* stride + 1（过滤字节 + 像素） */

    uint8_t  *palette;    /* 768 B，仅 ct3 */
    uint32_t  palette_n;
    uint8_t  *cur;        /* 当前行（过滤后→反滤波后），rowcap */
    uint8_t  *prev;       /* 上一行原始像素，stride */
    uint8_t  *out;        /* 输出紧凑 RGB，w*3 */
    uint8_t  *pend;       /* 解压流残留（不足一行），rowcap */
    uint8_t  *scratch;    /* chunk 分块读，PNG_SCRATCH */
    idat_seg *segs;
    uint32_t  nseg;
    uint32_t  idat_total;

    uint32_t  y;
    uint32_t  pend_len;
    uint32_t  crc_tab[256];
} png_st;

/* ---------- 小工具（无 libc） ---------- */

static uint32_t rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] <<  8) |  (uint32_t)p[3];
}

static int src_read(const png_src *src, uint32_t off, void *dst, uint32_t len) {
    if (!len) return PNG_OK;
    int n = src->read(src->ctx, off, dst, len);
    if (n < 0) return PNG_E_IO;
    if ((uint32_t)n != len) return PNG_E_TRUNC;
    return PNG_OK;
}

/* ---------- CRC32（PNG 变体：init/fin 均 0xFFFFFFFF，poly 0xEDB88320） ---------- */

static void crc_table_init(uint32_t *tab) {
    for (uint32_t n = 0; n < 256u; n++) {
        uint32_t c = n;
        for (int k = 0; k < 8; k++) {
            c = (c & 1u) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
        }
        tab[n] = c;
    }
}

static uint32_t crc_update(const uint32_t *tab, uint32_t crc,
                            const uint8_t *p, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        crc = tab[(crc ^ p[i]) & 0xffu] ^ (crc >> 8);
    }
    return crc;
}

/* ---------- 支持面校验 ---------- */

static int ihdr_check(png_info *out, uint32_t w, uint32_t h,
                      uint8_t depth, uint8_t ct,
                      uint8_t comp, uint8_t filt, uint8_t interlace) {
    if (depth != 8u) return PNG_E_UNSUPPORTED;
    if (ct != 0u && ct != 2u && ct != 3u && ct != 6u) return PNG_E_UNSUPPORTED;
    if (comp != 0u || filt != 0u || interlace != 0u) return PNG_E_UNSUPPORTED;
    if (w == 0u || h == 0u || w > PNG_MAX_W || h > PNG_MAX_H) return PNG_E_DIM;
    out->w = (int)w;
    out->h = (int)h;
    out->color_type = (int)ct;
    out->bit_depth = 8;
    out->palette_n = 0;
    return PNG_OK;
}

/* ---------- png_probe：签名 + IHDR ---------- */

int png_probe(const png_src *src, png_info *out) {
    static const uint8_t sig[8] = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a
    };
    if (!src || !src->read || !out) return PNG_E_FMT;

    uint8_t s[8];
    int rc = src_read(src, 0u, s, 8u);
    if (rc != PNG_OK) return rc;
    for (int i = 0; i < 8; i++) {
        if (s[i] != sig[i]) return PNG_E_FMT;
    }

    uint8_t lenb[4], type[4], hdr[13], crcb[4];
    rc = src_read(src, 8u, lenb, 4u);  if (rc) return rc;
    rc = src_read(src, 12u, type, 4u); if (rc) return rc;
    uint32_t len = rd_be32(lenb);
    if (len != 13u) return PNG_E_FMT;
    if (type[0] != 'I' || type[1] != 'H' || type[2] != 'D' || type[3] != 'R') {
        return PNG_E_FMT;
    }
    rc = src_read(src, 16u, hdr, 13u); if (rc) return rc;
    rc = src_read(src, 29u, crcb, 4u); if (rc) return rc;

    uint32_t *tab = (uint32_t *)PZ_ALLOC(256u * sizeof(uint32_t));
    if (!tab) return PNG_E_NOMEM;
    crc_table_init(tab);
    uint32_t want = rd_be32(crcb);
    uint32_t got = 0xffffffffu;
    got = crc_update(tab, got, type, 4u);
    got = crc_update(tab, got, hdr, 13u);
    got ^= 0xffffffffu;
    PZ_FREE(tab);
    if (got != want) return PNG_E_CRC;

    uint32_t w = rd_be32(hdr);
    uint32_t h = rd_be32(hdr + 4);
    return ihdr_check(out, w, h, hdr[8], hdr[9], hdr[10], hdr[11], hdr[12]);
}

/* ---------- IDAT 虚拟流：段表随机读 ---------- */

static int idat_read(void *ctx, uint32_t off, void *dst, uint32_t len) {
    png_st *st = (png_st *)ctx;
    uint8_t *d = (uint8_t *)dst;
    uint32_t v = off;
    uint32_t done = 0;
    while (len) {
        if (v >= st->idat_total) break;   /* 虚拟流 EOF：返回已读字节数（短读） */
        const idat_seg *seg = NULL;
        for (uint32_t i = 0; i < st->nseg; i++) {
            if (v >= st->segs[i].voff && v < st->segs[i].voff + st->segs[i].len) {
                seg = &st->segs[i];
                break;
            }
        }
        if (!seg) return 0;   /* 虚拟流 EOF */
        uint32_t inside = v - seg->voff;
        uint32_t take = seg->len - inside;
        if (take > len) take = len;
        int n = st->src->read(st->src->ctx, seg->foff + inside, d, take);
        if (n < 0) return -1;
        if (n == 0) return 0;
        d += n; done += (uint32_t)n; len -= (uint32_t)n; v += (uint32_t)n;
        if ((uint32_t)n < take) break;   /* 底层短读：上交 EOF */
    }
    return (int)done;
}

/* ---------- chunk 遍历（状态机） ---------- */

static int walk_chunks(png_st *st) {
    uint32_t off = 8u;
    int saw_iend = 0;
    int ihdr_seen = 0;
    st->nseg = 0;
    st->idat_total = 0;

    for (;;) {
        uint8_t lenb[4], type[4];
        int rc = src_read(st->src, off, lenb, 4u);
        if (rc) return rc;
        rc = src_read(st->src, off + 4u, type, 4u);
        if (rc) return rc;
        uint32_t len = rd_be32(lenb);
        if (len > PNG_MAX_CHUNK) return PNG_E_FMT;

        uint32_t crc = 0xffffffffu;
        crc = crc_update(st->crc_tab, crc, type, 4u);

        int is_plte = (type[0]=='P'&&type[1]=='L'&&type[2]=='T'&&type[3]=='E');
        int is_idat = (type[0]=='I'&&type[1]=='D'&&type[2]=='A'&&type[3]=='T');
        int is_iend = (type[0]=='I'&&type[1]=='E'&&type[2]=='N'&&type[3]=='D');
        int is_ihdr = (type[0]=='I'&&type[1]=='H'&&type[2]=='D'&&type[3]=='R');

        if (is_ihdr) {
            if (ihdr_seen) return PNG_E_FMT;   /* 重复 IHDR 非法 */
            ihdr_seen = 1;
        }

        if (is_plte) {
            if (len % 3u != 0u) return PNG_E_FMT;
            if (st->ct == 3) {
                if (len > 768u) return PNG_E_FMT;
                rc = src_read(st->src, off + 8u, st->palette, len);
                if (rc) return rc;
                crc = crc_update(st->crc_tab, crc, st->palette, len);
                st->palette_n = len / 3u;
            } else {
                /* 非调色板图的 PLTE：v1 跳过，CRC 照算。 */
                uint32_t left = len, foff = off + 8u;
                while (left) {
                    uint32_t take = left > PNG_SCRATCH ? PNG_SCRATCH : left;
                    rc = src_read(st->src, foff, st->scratch, take);
                    if (rc) return rc;
                    crc = crc_update(st->crc_tab, crc, st->scratch, take);
                    foff += take; left -= take;
                }
            }
        } else if (is_idat) {
            if (len == 0u) return PNG_E_FMT;   /* 零长度 IDAT */
            if (st->nseg >= PNG_MAX_SEGS) return PNG_E_FMT;
            /* 分块读，边读边算 CRC；压缩数据不落地。 */
            uint32_t left = len, foff = off + 8u;
            while (left) {
                uint32_t take = left > PNG_SCRATCH ? PNG_SCRATCH : left;
                rc = src_read(st->src, foff, st->scratch, take);
                if (rc) return rc;
                crc = crc_update(st->crc_tab, crc, st->scratch, take);
                foff += take; left -= take;
            }
            st->segs[st->nseg].voff = st->idat_total;
            st->segs[st->nseg].foff = off + 8u;
            st->segs[st->nseg].len = len;
            st->nseg++;
            st->idat_total += len;
        } else {
            /* 其它 chunk（含 tRNS/gAMA/iCCP...）：v1 跳过，CRC 照算。 */
            uint32_t left = len, foff = off + 8u;
            while (left) {
                uint32_t take = left > PNG_SCRATCH ? PNG_SCRATCH : left;
                rc = src_read(st->src, foff, st->scratch, take);
                if (rc) return rc;
                crc = crc_update(st->crc_tab, crc, st->scratch, take);
                foff += take; left -= take;
            }
        }

        uint8_t crcb[4];
        rc = src_read(st->src, off + 8u + len, crcb, 4u);
        if (rc) return rc;
        crc ^= 0xffffffffu;
        if (crc != rd_be32(crcb)) return PNG_E_CRC;

        if (is_iend) { saw_iend = 1; break; }
        off += 12u + len;
    }

    if (!saw_iend) return PNG_E_TRUNC;
    if (st->nseg == 0u) return PNG_E_DATA;   /* 缺 IDAT */
    if (st->ct == 3 && st->palette_n == 0u) return PNG_E_DATA;
    return PNG_OK;
}

/* ---------- 反滤波 ---------- */

static int paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = p - a; if (pa < 0) pa = -pa;
    int pb = p - b; if (pb < 0) pb = -pb;
    int pc = p - c; if (pc < 0) pc = -pc;
    return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}

static void unfilter_row(png_st *st, int f) {
    uint32_t stride = st->stride;
    int bpp = st->bpp;
    uint8_t *c = st->cur;
    const uint8_t *p = st->prev;
    if (f == 0) return;
    for (uint32_t i = 0; i < stride; i++) {
        uint32_t a = (i >= (uint32_t)bpp) ? c[i - bpp] : 0u;
        uint32_t b = p[i];
        switch (f) {
        case 1: c[i] = (uint8_t)(c[i] + a); break;
        case 2: c[i] = (uint8_t)(c[i] + b); break;
        case 3: c[i] = (uint8_t)(c[i] + ((a + b) >> 1)); break;
        case 4: {
            uint32_t cc = (i >= (uint32_t)bpp) ? p[i - bpp] : 0u;
            int pr = paeth((int)a, (int)b, (int)cc);
            c[i] = (uint8_t)(c[i] + (uint32_t)pr);
            break;
        }
        default: break;
        }
    }
}

/* ---------- 色彩转换 → 紧凑 RGB ---------- */

static int convert_row(png_st *st) {
    int w = st->info->w;
    const uint8_t *c = st->cur;
    uint8_t *o = st->out;
    switch (st->ct) {
    case 0:
        for (int i = 0; i < w; i++) {
            uint8_t g = c[i];
            o[3*i] = g; o[3*i+1] = g; o[3*i+2] = g;
        }
        break;
    case 2:
        for (int i = 0; i < w; i++) {
            o[3*i]   = c[3*i];
            o[3*i+1] = c[3*i+1];
            o[3*i+2] = c[3*i+2];
        }
        break;
    case 3:
        for (int i = 0; i < w; i++) {
            uint32_t idx = c[i];
            if (idx >= st->palette_n) return PNG_E_DATA;
            o[3*i]   = st->palette[3*idx];
            o[3*i+1] = st->palette[3*idx+1];
            o[3*i+2] = st->palette[3*idx+2];
        }
        break;
    case 6:
        for (int i = 0; i < w; i++) {
            o[3*i]   = c[4*i];
            o[3*i+1] = c[4*i+1];
            o[3*i+2] = c[4*i+2];
            /* alpha（c[4*i+3]）按契约直通丢弃 */
        }
        break;
    default:
        return PNG_E_FMT;
    }
    return PNG_OK;
}

/* ---------- 行处理 / 解压汇 ---------- */

static int process_row(png_st *st) {
    uint8_t f = st->pend[0];
    if (f > 4u) return PNG_E_DATA;
    for (uint32_t i = 0; i < st->stride; i++) st->cur[i] = st->pend[1u + i];
    unfilter_row(st, (int)f);
    int rc = convert_row(st);
    if (rc != PNG_OK) return rc;
    if (st->y >= (uint32_t)st->info->h) return PNG_E_DATA;
    rc = st->sink(st->sink_ctx, (int)st->y, st->out, st->info->w);
    if (rc != 0) return rc;
    st->y++;
    uint8_t *t = st->prev; st->prev = st->cur; st->cur = t;
    return PNG_OK;
}

static int feed(png_st *st, const uint8_t *buf, uint32_t n) {
    while (n) {
        uint32_t need = st->rowcap - st->pend_len;
        uint32_t take = n < need ? n : need;
        for (uint32_t i = 0; i < take; i++) st->pend[st->pend_len + i] = buf[i];
        st->pend_len += take;
        buf += take; n -= take;
        if (st->pend_len == st->rowcap) {
            int rc = process_row(st);
            if (rc != PNG_OK) return rc;
            st->pend_len = 0;
        }
    }
    return PNG_OK;
}

static int feed_sink(void *ctx, const uint8_t *buf, uint32_t n) {
    return feed((png_st *)ctx, buf, n);
}

static int map_dfl(int d) {
    switch (d) {
    case DFL_OK:        return PNG_OK;
    case DFL_E_IO:      return PNG_E_IO;
    case DFL_E_FMT:     return PNG_E_DATA;
    case DFL_E_TRUNC:   return PNG_E_TRUNC;
    case DFL_E_NOMEM:   return PNG_E_NOMEM;
    case DFL_E_CHECK:   return PNG_E_DATA;
    case DFL_E_CAP:     return PNG_E_DATA;
    default:            return PNG_E_DATA;
    }
}

/* ---------- png_decode ---------- */

int png_decode(const png_src *src, const png_info *info,
               png_row_sink sink, void *ctx) {
    if (!src || !src->read || !info || !sink) return PNG_E_FMT;
    if (info->w <= 0 || info->h <= 0 ||
        info->w > (int)PNG_MAX_W || info->h > (int)PNG_MAX_H) return PNG_E_DIM;
    int ct = info->color_type;
    if (ct != 0 && ct != 2 && ct != 3 && ct != 6) return PNG_E_FMT;

    png_st *st = (png_st *)PZ_ALLOC(sizeof(png_st));
    if (!st) return PNG_E_NOMEM;
    for (uint32_t i = 0; i < sizeof(png_st); i++) ((uint8_t *)st)[i] = 0;

    st->src = src; st->info = info; st->sink = sink; st->sink_ctx = ctx;
    st->ct = ct;

    int bpp = 1;
    uint32_t stride = (uint32_t)info->w;
    if (ct == 2) { bpp = 3; stride = (uint32_t)info->w * 3u; }
    else if (ct == 6) { bpp = 4; stride = (uint32_t)info->w * 4u; }
    st->bpp = bpp;
    st->stride = stride;
    st->rowcap = stride + 1u;

    uint32_t out_rgb = (uint32_t)info->w * 3u;
    uint32_t cap_pal = 768u;
    uint32_t cap_cur = st->rowcap;
    uint32_t cap_prev = stride;
    uint32_t cap_out = out_rgb;
    uint32_t cap_pend = st->rowcap;
    uint32_t cap_scr = PNG_SCRATCH;
    uint32_t cap_seg = PNG_MAX_SEGS * sizeof(idat_seg);

    st->palette = (uint8_t  *)PZ_ALLOC(cap_pal);
    st->cur     = (uint8_t  *)PZ_ALLOC(cap_cur);
    st->prev    = (uint8_t  *)PZ_ALLOC(cap_prev);
    st->out     = (uint8_t  *)PZ_ALLOC(cap_out);
    st->pend    = (uint8_t  *)PZ_ALLOC(cap_pend);
    st->scratch = (uint8_t  *)PZ_ALLOC(cap_scr);
    st->segs    = (idat_seg *)PZ_ALLOC(cap_seg);

    if (!st->palette || !st->cur || !st->prev || !st->out ||
        !st->pend || !st->scratch || !st->segs) {
        goto nomem;
    }
    for (uint32_t i = 0; i < cap_prev; i++) st->prev[i] = 0;
    crc_table_init(st->crc_tab);

    int rc = walk_chunks(st);
    if (rc == PNG_OK) {
        dfl_src dsrc;
        dsrc.ctx = st;
        dsrc.read = idat_read;
        dsrc.base = 0u;
        dsrc.cap = st->idat_total;
        uint32_t out_cap = (uint32_t)info->h * st->rowcap;
        int drc = dfl_inflate(&dsrc, feed_sink, st, out_cap);
        rc = map_dfl(drc);
        if (rc == PNG_OK) {
            if (st->y != (uint32_t)info->h || st->pend_len != 0u) {
                rc = PNG_E_TRUNC;   /* 行数据不足 / 残留半行 */
            }
        }
    }

out:
    PZ_FREE(st->palette); PZ_FREE(st->cur); PZ_FREE(st->prev);
    PZ_FREE(st->out);     PZ_FREE(st->pend); PZ_FREE(st->scratch);
    PZ_FREE(st->segs);    PZ_FREE(st);
    return rc;

nomem:
    rc = PNG_E_NOMEM;
    goto out;
}
