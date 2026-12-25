/*
 * inflate.c -- RFC 1950 (zlib) / RFC 1951 (deflate) 解压，CatOS 自实现。
 *
 * 支持面：
 *  - zlib 头校验（CMF/FLG/FCHECK/FDICT），stored(0) / fixed(1) / dynamic(2) 块，
 *    尾部 adler32 大端校验；reserved(3) 报 DFL_E_FMT。
 *  - 32KB 滑动窗口做回绕拷贝；输入 512B 缓冲；Huffman 码表全部在堆上状态内。
 *
 * 约束（见 deflate.h / pz_port.h）：
 *  - 无递归；单函数栈 <= 1KB；大块内存一律 PZ_ALLOC，不落 .bss/全局静态。
 *  - 只 include deflate.h / pz_port.h / <stdint.h> / <stddef.h>；不用 libc，
 *    字节操作全部自己写循环，同一份源码宿主可编。
 *  - 不抄 zlib / puff / miniz：按 RFC 1951 规范自行实现。
 */
#include "deflate.h"
#include "pz_port.h"

#define IN_BUF    512u
#define CHUNK     1024u
#define SLIDE_SZ  32768u
#define MAX_BITS  15
#define MAX_LIT   288u
#define MAX_DIST  32u
#define MAX_CLEN  19u

/* RFC 1951 3.2.5 长度码：基值 + 额外位。sym 257..285 → 下标 0..28。 */
static const uint16_t LBASE[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
};
static const uint8_t LEXTRA[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
};
/* RFC 1951 3.2.5 距离码：基值 + 额外位。sym 0..29。 */
static const uint16_t DBASE[32] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97,
    129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
    4097, 6145, 8193, 12289, 16385, 24577, 0, 0
};
static const uint8_t DEXTRA[32] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 0, 0
};
/* 动态块中码长字母表的符号排列顺序（RFC 1951 3.2.7）。 */
static const uint8_t CL_ORDER[19] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
};

/* 前缀二叉树：节点 0 为根；ch0/ch1 为子节点下标（-1 缺），leaf>=0 表示叶符号。
 * 解码时按流中逐位从根向下走，与码值整数位序无关，避免 LSB/MSB 反转歧义。 */
#define MAX_NODE (2u * MAX_LIT)

typedef struct {
    int16_t  ch0[MAX_NODE];
    int16_t  ch1[MAX_NODE];
    int16_t  leaf[MAX_NODE];
    uint16_t nn;
} huff_dec;

typedef struct {
    const dfl_src *src;
    uint32_t       pos;          /* 已从流中取走的字节数（相对 base） */
    uint8_t       *buf;          /* 512B 输入缓冲 */
    uint32_t       buf_off;
    uint32_t       buf_len;
    uint32_t       buf_pos;
    /* 位缓冲（LSB 先入） */
    uint32_t       bitbuf;
    int            bitcnt;
    /* adler32 */
    uint32_t       a1, a2;
    /* 输出计数 / 防御上限 */
    uint32_t       out_n;
    uint32_t       out_cap;
    dfl_sink       sink;
    void          *sink_ctx;
    /* 32KB 滑动窗口（环形）+ 输出攒批缓冲 */
    uint8_t       *slide;
    uint32_t       slide_pos;    /* 已写入窗口的累计字节数 */
    uint8_t       *chunk;
    uint32_t       chunk_len;
    /* Huffman 表 */
    huff_dec       lit;
    huff_dec       dist;
    huff_dec       clen;
} dfl_st;

/* ---------- 位 / 字节读取 ---------- */

static int next_byte(dfl_st *s, uint8_t *out) {
    if (s->buf_pos >= s->buf_len) {
        if (s->src->cap && s->pos >= s->src->cap) return DFL_E_TRUNC;
        int n = s->src->read(s->src->ctx, s->src->base + s->pos,
                             s->buf, IN_BUF);
        if (n == 0) return DFL_E_TRUNC;
        if (n < 0)  return DFL_E_IO;
        s->buf_off = s->pos;
        s->buf_len = (uint32_t)n;
        s->buf_pos = 0;
    }
    *out = s->buf[s->buf_pos++];
    s->pos++;
    return DFL_OK;
}

static int bits(dfl_st *s, int need, uint32_t *out) {
    while (s->bitcnt < need) {
        uint8_t b = 0;
        int rc = next_byte(s, &b);
        if (rc != DFL_OK) return rc;
        s->bitbuf |= (uint32_t)b << s->bitcnt;
        s->bitcnt += 8;
    }
    *out = s->bitbuf & ((1u << need) - 1u);
    s->bitbuf >>= need;
    s->bitcnt -= need;
    return DFL_OK;
}

static void align_byte(dfl_st *s) {
    s->bitbuf = 0;
    s->bitcnt = 0;
}

/* ---------- 输出：攒批 + 窗口 + adler ---------- */

static int flush_chunk(dfl_st *s) {
    uint32_t n = s->chunk_len;
    if (n == 0) return DFL_OK;
    if (s->out_n + n > s->out_cap) return DFL_E_CAP;
    s->out_n += n;
    s->chunk_len = 0;
    if (s->sink) {
        int rc = s->sink(s->sink_ctx, s->chunk, n);
        if (rc != 0) return rc;
    }
    return DFL_OK;
}

static int emit_byte(dfl_st *s, uint8_t b) {
    if (s->out_n + 1u > s->out_cap) return DFL_E_CAP;
    s->slide[s->slide_pos & (SLIDE_SZ - 1u)] = b;
    s->slide_pos++;
    s->a1 = (s->a1 + b) % 65521u;
    s->a2 = (s->a2 + s->a1) % 65521u;
    s->chunk[s->chunk_len++] = b;
    if (s->chunk_len == CHUNK) return flush_chunk(s);
    return DFL_OK;
}

/* ---------- Huffman 规范码构建 / 解码 ---------- */

static int huff_new_node(huff_dec *h) {
    if (h->nn >= MAX_NODE) return -1;
    uint16_t i = h->nn++;
    h->ch0[i] = -1;
    h->ch1[i] = -1;
    h->leaf[i] = -1;
    return (int)i;
}

static int huff_build(huff_dec *h, const uint8_t *lengths, uint16_t n) {
    uint16_t bl[MAX_BITS + 1];
    uint32_t next[MAX_BITS + 1];
    uint32_t code = 0;
    for (int l = 0; l <= MAX_BITS; l++) { bl[l] = 0; next[l] = 0; }

    for (uint16_t i = 0; i < n; i++) {
        if (lengths[i] > MAX_BITS) return DFL_E_FMT;
        bl[lengths[i]]++;
    }
    bl[0] = 0;
    for (int l = 1; l <= MAX_BITS; l++) {
        code = (code + bl[l - 1]) << 1;
        next[l] = code;
    }
    if (code + bl[MAX_BITS] > (1u << MAX_BITS)) return DFL_E_FMT; /* 码树超订 */

    h->nn = 1;
    h->ch0[0] = -1; h->ch1[0] = -1; h->leaf[0] = -1;

    for (uint16_t sym = 0; sym < n; sym++) {
        uint8_t l = lengths[sym];
        if (l == 0u) continue;
        uint32_t c = next[l]++;
        uint16_t node = 0;
        for (int pos = l - 1; pos >= 0; pos--) {
            uint32_t edge = (c >> pos) & 1u;
            int16_t *ch = edge ? &h->ch1[node] : &h->ch0[node];
            if (*ch < 0) {
                int nw = huff_new_node(h);
                if (nw < 0) return DFL_E_FMT;
                *ch = (int16_t)nw;
            }
            node = (uint16_t)*ch;
        }
        h->leaf[node] = (int16_t)sym;
    }
    return DFL_OK;
}

static int huff_read(dfl_st *s, huff_dec *h, uint16_t *sym) {
    uint16_t node = 0;
    for (int depth = 0; depth < MAX_BITS; depth++) {
        uint32_t b = 0;
        int rc = bits(s, 1, &b);
        if (rc != DFL_OK) return rc;
        int16_t nxt = b ? h->ch1[node] : h->ch0[node];
        if (nxt < 0) return DFL_E_FMT;
        node = (uint16_t)nxt;
        if (h->leaf[node] >= 0) { *sym = (uint16_t)h->leaf[node]; return DFL_OK; }
    }
    return DFL_E_FMT;
}

/* ---------- fixed 块码表 ---------- */

static int build_fixed(dfl_st *s) {
    uint8_t ll[MAX_LIT];
    uint8_t dd[MAX_DIST];
    for (uint16_t i = 0; i < MAX_LIT; i++) {
        if (i < 144u)       ll[i] = 8;
        else if (i < 256u)  ll[i] = 9;
        else if (i < 280u)  ll[i] = 7;
        else                ll[i] = 8;
    }
    for (uint16_t i = 0; i < MAX_DIST; i++) dd[i] = 5;
    int rc = huff_build(&s->lit, ll, MAX_LIT);
    if (rc != DFL_OK) return rc;
    return huff_build(&s->dist, dd, MAX_DIST);
}

/* ---------- 数据块解码（fixed / dynamic 共用） ---------- */

static int decode_data(dfl_st *s, int dist_single) {
    for (;;) {
        uint16_t sym = 0;
        int rc = huff_read(s, &s->lit, &sym);
        if (rc != DFL_OK) return rc;

        if (sym < 256u) {
            rc = emit_byte(s, (uint8_t)sym);
            if (rc != DFL_OK) return rc;
            continue;
        }
        if (sym == 256u) return DFL_OK;                 /* 块结束 */
        if (sym > 285u) return DFL_E_FMT;

        /* 长度 */
        uint16_t li = (uint16_t)(sym - 257u);
        uint32_t extra = 0;
        rc = bits(s, LEXTRA[li], &extra);
        if (rc != DFL_OK) return rc;
        uint32_t match_len = (uint32_t)LBASE[li] + extra;

        /* 距离：单距离码时按 RFC 用 1 个固定 0 位表示 */
        uint16_t di = 0;
        if (dist_single) {
            uint32_t z = 0;
            rc = bits(s, 1, &z);
            if (rc != DFL_OK) return rc;
        } else {
            rc = huff_read(s, &s->dist, &di);
            if (rc != DFL_OK) return rc;
            if (di >= MAX_DIST) return DFL_E_FMT;
        }
        uint32_t dextra = 0;
        rc = bits(s, DEXTRA[di], &dextra);
        if (rc != DFL_OK) return rc;
        uint32_t back = (uint32_t)DBASE[di] + dextra;

        if (back == 0u || back > s->slide_pos) return DFL_E_FMT;

        for (uint32_t k = 0; k < match_len; k++) {
            uint8_t b = s->slide[(s->slide_pos - back) & (SLIDE_SZ - 1u)];
            rc = emit_byte(s, b);
            if (rc != DFL_OK) return rc;
        }
    }
}

/* ---------- dynamic 块 ---------- */

static int read_lengths(dfl_st *s, uint8_t *out, uint16_t total) {
    uint16_t prev = 0;
    uint16_t k = 0;
    while (k < total) {
        uint16_t sym = 0;
        int rc = huff_read(s, &s->clen, &sym);
        if (rc != DFL_OK) return rc;
        if (sym < 16u) {
            out[k++] = (uint8_t)sym;
            prev = sym;
        } else if (sym == 16u) {
            uint32_t rep = 0;
            rc = bits(s, 2, &rep);
            if (rc != DFL_OK) return rc;
            rep += 3u;
            if (k == 0u || rep > total - k) return DFL_E_FMT;
            for (uint32_t r = 0; r < rep; r++) out[k++] = (uint8_t)prev;
        } else if (sym == 17u) {
            uint32_t rep = 0;
            rc = bits(s, 3, &rep);
            if (rc != DFL_OK) return rc;
            rep += 3u;
            if (rep > total - k) return DFL_E_FMT;
            for (uint32_t r = 0; r < rep; r++) out[k++] = 0;
            prev = 0;
        } else if (sym == 18u) {
            uint32_t rep = 0;
            rc = bits(s, 7, &rep);
            if (rc != DFL_OK) return rc;
            rep += 11u;
            if (rep > total - k) return DFL_E_FMT;
            for (uint32_t r = 0; r < rep; r++) out[k++] = 0;
            prev = 0;
        } else {
            return DFL_E_FMT;
        }
    }
    return DFL_OK;
}

static int dyn_block(dfl_st *s) {
    uint32_t hlit = 0, hdist = 0, hclen = 0;
    int rc = bits(s, 5, &hlit);  if (rc != DFL_OK) return rc;
    rc = bits(s, 5, &hdist);     if (rc != DFL_OK) return rc;
    rc = bits(s, 4, &hclen);     if (rc != DFL_OK) return rc;
    hlit  += 257u;
    hdist += 1u;
    hclen += 4u;
    if (hlit > MAX_LIT || hdist > MAX_DIST) return DFL_E_FMT;

    uint8_t clen_len[MAX_CLEN];
    for (uint16_t i = 0; i < MAX_CLEN; i++) clen_len[i] = 0;
    for (uint32_t i = 0; i < hclen; i++) {
        uint32_t v = 0;
        rc = bits(s, 3, &v);
        if (rc != DFL_OK) return rc;
        clen_len[CL_ORDER[i]] = (uint8_t)v;
    }
    rc = huff_build(&s->clen, clen_len, MAX_CLEN);
    if (rc != DFL_OK) return rc;

    uint8_t lit_len[MAX_LIT];
    uint8_t dist_len[MAX_DIST];
    rc = read_lengths(s, lit_len, (uint16_t)hlit);
    if (rc != DFL_OK) return rc;
    rc = read_lengths(s, dist_len, (uint16_t)hdist);
    if (rc != DFL_OK) return rc;

    if (lit_len[256u] == 0u) return DFL_E_FMT;   /* 缺结束符码 */

    rc = huff_build(&s->lit, lit_len, (uint16_t)hlit);
    if (rc != DFL_OK) return rc;
    rc = huff_build(&s->dist, dist_len, (uint16_t)hdist);
    if (rc != DFL_OK) return rc;

    return decode_data(s, hdist == 1u);
}

/* ---------- stored 块 ---------- */

static int stored_block(dfl_st *s) {
    uint32_t len = 0, nlen = 0;
    for (int i = 0; i < 16; i += 8) {
        uint32_t v = 0;
        int rc = bits(s, 8, &v);
        if (rc != DFL_OK) return rc;
        len |= v << i;
    }
    for (int i = 0; i < 16; i += 8) {
        uint32_t v = 0;
        int rc = bits(s, 8, &v);
        if (rc != DFL_OK) return rc;
        nlen |= v << i;
    }
    if ((len ^ 0xffffu) != nlen) return DFL_E_FMT;

    while (len) {
        uint8_t b = 0;
        int rc = next_byte(s, &b);
        if (rc != DFL_OK) return rc;
        rc = emit_byte(s, b);
        if (rc != DFL_OK) return rc;
        len--;
    }
    return DFL_OK;
}

/* ---------- 入口 ---------- */

int dfl_inflate(const dfl_src *src, dfl_sink sink, void *sink_ctx, uint32_t out_cap) {
    if (!src || !src->read) return DFL_E_IO;

    dfl_st *s = (dfl_st *)PZ_ALLOC(sizeof(dfl_st));
    if (!s) return DFL_E_NOMEM;
    s->buf   = (uint8_t *)PZ_ALLOC(IN_BUF);
    s->slide = (uint8_t *)PZ_ALLOC(SLIDE_SZ);
    s->chunk = (uint8_t *)PZ_ALLOC(CHUNK);
    if (!s->buf || !s->slide || !s->chunk) {
        if (s->buf)   PZ_FREE(s->buf);
        if (s->slide) PZ_FREE(s->slide);
        if (s->chunk) PZ_FREE(s->chunk);
        PZ_FREE(s);
        return DFL_E_NOMEM;
    }

    s->src = src;
    s->pos = 0; s->buf_len = 0; s->buf_pos = 0;
    s->bitbuf = 0; s->bitcnt = 0;
    s->a1 = 1; s->a2 = 0;
    s->out_n = 0; s->out_cap = out_cap;
    s->sink = sink; s->sink_ctx = sink_ctx;
    s->slide_pos = 0; s->chunk_len = 0;

    int rc = DFL_OK;

    /* zlib 头：CM=8, CINFO<=7, FCHECK 满足 %31==0, FDICT=0 */
    uint8_t cmf = 0, flg = 0;
    rc = next_byte(s, &cmf); if (rc) goto out;
    rc = next_byte(s, &flg); if (rc) goto out;
    if ((cmf & 0x0fu) != 8u || (cmf >> 4) > 7u) { rc = DFL_E_FMT; goto out; }
    if (((uint32_t)cmf * 256u + flg) % 31u != 0u) { rc = DFL_E_FMT; goto out; }
    if (flg & 0x20u) { rc = DFL_E_FMT; goto out; }   /* 预设字典：不支持 */

    for (;;) {
        uint32_t final = 0, type = 0;
        rc = bits(s, 1, &final); if (rc) goto out;
        rc = bits(s, 2, &type);  if (rc) goto out;

        if (type == 0u) {
            align_byte(s);
            rc = stored_block(s);
        } else if (type == 1u) {
            rc = build_fixed(s);
            if (rc == DFL_OK) rc = decode_data(s, 0);
        } else if (type == 2u) {
            rc = dyn_block(s);
        } else {
            rc = DFL_E_FMT;                          /* reserved */
        }
        if (rc != DFL_OK) goto out;
        if (final) break;
    }

    /* 尾部 adler32（大端 4 字节） */
    align_byte(s);
    {
        uint32_t want = 0;
        for (int i = 0; i < 4; i++) {
            uint8_t b = 0;
            rc = next_byte(s, &b);
            if (rc) goto out;
            want = (want << 8) | b;
        }
        uint32_t got = (s->a2 << 16) | (s->a1 & 0xffffu);
        if (want != got) { rc = DFL_E_CHECK; goto out; }
    }
    rc = flush_chunk(s);

out:
    /* v2.94: flush any partially held output chunk before returning, so a
     * tolerable trailer error (gzip CRC/ISIZE instead of adler32, truncated
     * stream) still reaches the caller's sink instead of being dropped. */
    if (s->chunk_len) flush_chunk(s);
    if (s->buf)   PZ_FREE(s->buf);
    if (s->slide) PZ_FREE(s->slide);
    if (s->chunk) PZ_FREE(s->chunk);
    PZ_FREE(s);
    return rc;
}
