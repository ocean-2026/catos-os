/*
 * ldce.c -- cc-subset multi-module flat-image linker (M4-4 self-host variant
 * of tools/l3/ldce.c).  Compiled by cc.ce into ldce.ce and run inside CatOS
 * (or the host ce_sim.py harness).
 *
 * usage: ldce.ce OUT.BIN [--base 0x2000000] mod1.o32 [mod2.o32 ...]
 *
 * .o32 object layout (little-endian; mirrors as386.c write_object):
 *   magic "O32" / version u8 / 3 reserved bytes
 *   u32 code_len, u32 bss_len, u32 n_sym, u32 n_fix
 *   symtab: u32 flags u32 off u8 nlen name
 *           flags: bit0 defined, bit1 global, bit2 extern, bit3 bss
 *   reltab: u32 off u32 insn_off u32 kind u32 insn_len u8 nlen name
 *           kind: 0 rel32, 1 abs32
 *   code blob: code_len bytes
 *
 * Linking model: modules concatenated in command-line order on a 4-byte
 * boundary; padding bytes are kept as zero bytes so file offset == VMA
 * offset.  abs32 = g_base + target_off; rel32 = target - (insn start +
 * insn_len).  BSS targets land after the whole image.
 *
 * Subset notes: no stdio/stdlib/string/ctype; file I/O and heap go through
 * the vsyscall table; strings parsed locally.  cc subset cannot carry a
 * struct-array member inside another struct, so per-module symbol/fix
 * tables are flat top-level arrays indexed [mod*MAX + k].  --map / --bss
 * sidecar files are not emitted in this variant (bss printed on stdout;
 * the two-module probe has bss=0).
 */
typedef unsigned int uint32_t;
typedef unsigned char uint8_t;
typedef int int32_t;
typedef void catos_api_t;
catos_api_t *__ce_api = 0;

enum {
    MAX_MODS = 8,
    MAX_GSYM = 64,
    MAX_SYMS = 32,
    MAX_FIX = 32,
    NAME = 64,
    CHUNK = 16384
};

#define F_DEFINED 1
#define F_GLOBAL  2
#define F_EXTERN  4
#define F_BSS     8

typedef struct {
    uint32_t off;
    uint32_t flags;
    char name[NAME];
} obj_sym_t;

typedef struct {
    uint32_t off;
    uint32_t insn_off;
    uint32_t kind;
    uint32_t insn_len;
    char name[NAME];
} obj_fix_t;

/* per-module scalar state only (no nested struct arrays) */
typedef struct {
    uint8_t  *code;
    uint32_t code_len;
    uint32_t bss_len;
    int      nsym;
    int      nfix;
    uint32_t base_off;
} mod_t;

typedef struct {
    char name[NAME];
    int  mod;
    uint32_t off;
    uint32_t flags;
} gsym_t;

static mod_t g_mod[MAX_MODS];
static int g_nmod = 0;
static obj_sym_t m_sym[256];   /* MAX_MODS*MAX_SYMS = 8*32 */
static obj_fix_t m_fix[256];   /* MAX_MODS*MAX_FIX  = 8*32 */
static gsym_t g_gsym[MAX_GSYM];
static int g_ngsym = 0;
static uint32_t g_base = 0x2000000u;
static uint8_t *g_filebuf = 0;

/* ---- local string helpers --------------------------------------------- */

static int slen(char *s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

static int seq(char *a, char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (int)((unsigned char)*a - (unsigned char)*b);
}

static void smem(char *d, char *s, int n) {
    int i;
    for (i = 0; i < n; i++) d[i] = s[i];
}

static uint32_t parse_u(char *s) {
    uint32_t v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        while (*s) {
            uint32_t d;
            if (*s >= '0' && *s <= '9') d = (uint32_t)(*s - '0');
            else if (*s >= 'a' && *s <= 'f') d = (uint32_t)(*s - 'a' + 10);
            else if (*s >= 'A' && *s <= 'F') d = (uint32_t)(*s - 'A' + 10);
            else break;
            v = v * 16 + d;
            s++;
        }
    } else {
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (uint32_t)(*s - '0');
            s++;
        }
    }
    return v;
}

/* ---- object parsing (from a memory buffer) ----------------------------- */

static uint32_t rd_u32(uint8_t *buf, uint32_t *pos) {
    uint32_t p = *pos;
    uint32_t v = (uint32_t)buf[p] | ((uint32_t)buf[p + 1] << 8) |
                 ((uint32_t)buf[p + 2] << 16) | ((uint32_t)buf[p + 3] << 24);
    *pos = p + 4;
    return v;
}

static void rd_name(uint8_t *buf, uint32_t *pos, char *out) {
    uint32_t p = *pos;
    int n = (int)buf[p];
    uint32_t i;
    p++;
    if (n > NAME - 1) n = NAME - 1;
    for (i = 0; i < (uint32_t)n; i++) out[i] = (char)buf[p + i];
    out[n] = 0;
    *pos = p + (uint32_t)n;
}

/* find a global symbol by name; -1 if absent */
static int gsym_index(char *name) {
    int i;
    for (i = 0; i < g_ngsym; i++)
        if (seq(g_gsym[i].name, name) == 0) return i;
    return -1;
}

int ce_main(int argc, char **argv) {
    catos_api_t *api = __ce_api;
    char *out = 0;
    int a, i, k;
    uint32_t image_total, bss_total = 0;
    uint32_t off;
    uint8_t *blob;

    /* ---- load module objects ------------------------------------------ */
    for (a = 1; a < argc; a++) {
        if (seq(argv[a], "--base") == 0) {
            g_base = parse_u(argv[a + 1]);
            a++;
        } else if (seq(argv[a], "--map") == 0) {
            a++;                      /* sidecar not emitted in cc variant */
        } else if (seq(argv[a], "--bss") == 0) {
            a++;                      /* sidecar not emitted in cc variant */
        } else if (!out) {
            out = argv[a];
        } else {
            char *path = argv[a];
            int sz = api->fsize(path);
            uint32_t pos;
            uint32_t code_len, bss_len, nsym, nfix;
            mod_t *m;
            obj_sym_t *ms;
            obj_fix_t *mf;
            int j;
            int base;
            if (sz < 0) { api->write("ldce: cannot open object\n"); return 1; }
            if (g_nmod >= MAX_MODS) { api->write("ldce: too many modules\n"); return 1; }

            g_filebuf = (uint8_t *)api->alloc((uint32_t)sz + 1);
            if (!g_filebuf) { api->write("ldce: oom\n"); return 1; }
            {
                int n = 0;
                while (n < sz) {
                    int want = sz - n;
                    int got;
                    if (want > CHUNK) want = CHUNK;
                    got = api->file_read(path, (char *)(g_filebuf + n), want, n);
                    if (got < 0) { api->write("ldce: read error\n"); return 1; }
                    n += got;
                    if (got == 0) break;
                }
            }

            m = &g_mod[g_nmod];
            m->code = 0;
            m->code_len = 0;
            m->bss_len = 0;
            m->nsym = 0;
            m->nfix = 0;
            m->base_off = 0;
            base = g_nmod;
            ms = &m_sym[base * MAX_SYMS];
            mf = &m_fix[base * MAX_FIX];

            pos = 0;
            if (g_filebuf[0] != 'O' || g_filebuf[1] != '3' || g_filebuf[2] != '2') {
                api->write("ldce: bad object magic\n"); return 1;
            }
            if (g_filebuf[3] != 1) { api->write("ldce: unsupported version\n"); return 1; }
            pos = 8;
            code_len = rd_u32(g_filebuf, &pos);
            bss_len  = rd_u32(g_filebuf, &pos);
            nsym     = (int)rd_u32(g_filebuf, &pos);
            nfix     = (int)rd_u32(g_filebuf, &pos);
            if (nsym > MAX_SYMS || nfix > MAX_FIX) {
                api->write("ldce: table overflow\n"); return 1;
            }
            m->code_len = code_len;
            m->bss_len = bss_len;
            m->nsym = nsym;
            m->nfix = nfix;

            for (j = 0; j < nsym; j++) {
                ms[j].flags = rd_u32(g_filebuf, &pos);
                ms[j].off   = rd_u32(g_filebuf, &pos);
                rd_name(g_filebuf, &pos, ms[j].name);
            }
            for (j = 0; j < nfix; j++) {
                mf[j].off      = rd_u32(g_filebuf, &pos);
                mf[j].insn_off = rd_u32(g_filebuf, &pos);
                mf[j].kind     = rd_u32(g_filebuf, &pos);
                mf[j].insn_len = rd_u32(g_filebuf, &pos);
                rd_name(g_filebuf, &pos, mf[j].name);
            }

            m->code = (uint8_t *)api->alloc(code_len ? code_len : 1);
            if (!m->code) { api->write("ldce: oom\n"); return 1; }
            smem((char *)m->code, (char *)(g_filebuf + pos), (int)code_len);
            g_nmod++;
        }
    }

    if (!out || g_nmod == 0) {
        api->write("ldce: usage: ldce OUT.BIN [--base VMA] mod1.o32 ...\n");
        return 1;
    }

    /* layout: concatenate on 4-byte boundaries; padding stays zero */
    off = 0;
    for (i = 0; i < g_nmod; i++) {
        g_mod[i].base_off = off;
        off = (off + g_mod[i].code_len + 3u) & ~3u;
        bss_total += g_mod[i].bss_len;
    }
    image_total = off;

    /* collect global definitions; reject duplicates / undefined globals */
    for (i = 0; i < g_nmod; i++) {
        mod_t *m = &g_mod[i];
        obj_sym_t *ms = &m_sym[i * MAX_SYMS];
        for (k = 0; k < m->nsym; k++) {
            uint32_t fl = ms[k].flags;
            int g;
            gsym_t *gp;
            if (!(fl & F_GLOBAL)) continue;
            if (!(fl & F_DEFINED)) {
                api->write("ldce: global but undefined\n"); return 1;
            }
            g = gsym_index(ms[k].name);
            if (g >= 0) { api->write("ldce: duplicate global\n"); return 1; }
            if (g_ngsym >= MAX_GSYM) { api->write("ldce: global table full\n"); return 1; }
            gp = &g_gsym[g_ngsym++];
            smem(gp->name, ms[k].name, slen(ms[k].name) + 1);
            gp->mod = i;
            gp->off = ms[k].off;
            gp->flags = fl;
        }
    }

    /* output blob, zero-filled */
    blob = (uint8_t *)api->alloc(image_total ? image_total : 1);
    if (!blob) { api->write("ldce: oom\n"); return 1; }
    for (i = 0; i < (int)image_total; i++) blob[i] = 0;
    for (i = 0; i < g_nmod; i++) {
        mod_t *m = &g_mod[i];
        smem((char *)(blob + m->base_off), (char *)m->code, (int)m->code_len);
    }

    /* resolve + apply relocations */
    for (i = 0; i < g_nmod; i++) {
        mod_t *m = &g_mod[i];
        obj_sym_t *ms = &m_sym[i * MAX_SYMS];
        obj_fix_t *mf = &m_fix[i * MAX_FIX];
        for (k = 0; k < m->nfix; k++) {
            obj_fix_t *fx = &mf[k];
            uint32_t tgt = 0;
            int found = 0;
            int g;
            gsym_t *gptr;
            mod_t *gm;
            uint32_t pat;
            uint32_t j2;

            /* local definition first */
            for (j2 = 0; j2 < (uint32_t)m->nsym; j2++) {
                if ((ms[j2].flags & F_DEFINED) &&
                    seq(ms[j2].name, fx->name) == 0) {
                    tgt = (ms[j2].flags & F_BSS)
                          ? image_total + ms[j2].off
                          : m->base_off + ms[j2].off;
                    found = 1;
                    break;
                }
            }
            /* global in another module */
            if (!found) {
                g = gsym_index(fx->name);
                if (g < 0) { api->write("ldce: undefined symbol\n"); return 1; }
                gptr = &g_gsym[g];
                gm = &g_mod[gptr->mod];
                tgt = (gptr->flags & F_BSS)
                      ? image_total + gptr->off
                      : gm->base_off + gptr->off;
                found = 1;
            }
            (void)found;

            pat = m->base_off + fx->off;
            if (fx->off + 4 > m->code_len) {
                api->write("ldce: relocation out of bounds\n"); return 1;
            }
            if (fx->kind == 0) {
                /* rel32: target - (instruction start + insn_len) */
                int32_t rel = (int32_t)tgt -
                              (int32_t)(m->base_off + fx->insn_off + fx->insn_len);
                blob[pat]     = (uint8_t)(rel & 0xff);
                blob[pat + 1] = (uint8_t)((rel >> 8) & 0xff);
                blob[pat + 2] = (uint8_t)((rel >> 16) & 0xff);
                blob[pat + 3] = (uint8_t)((rel >> 24) & 0xff);
            } else {
                uint32_t v = g_base + tgt;
                blob[pat]     = (uint8_t)(v & 0xff);
                blob[pat + 1] = (uint8_t)((v >> 8) & 0xff);
                blob[pat + 2] = (uint8_t)((v >> 16) & 0xff);
                blob[pat + 3] = (uint8_t)((v >> 24) & 0xff);
            }
        }
    }

    /* write the flat image in chunks (<=16384 per file_write) */
    off = 0;
    while (off < image_total) {
        int w = (int)(image_total - off);
        if (w > CHUNK) w = CHUNK;
        api->file_write(out, (char *)(blob + off), w, off ? 1 : 0);
        off += (uint32_t)w;
    }

    api->write("ldce: ");
    api->print_int(g_nmod);
    api->write(" module(s) image=");
    api->print_int((int)image_total);
    api->write(" bss=");
    api->print_int((int)bss_total);
    api->write(" globals=");
    api->print_int(g_ngsym);
    api->putc(10);
    return 0;
}
