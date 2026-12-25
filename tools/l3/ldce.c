/*
 * ldce.c - M4-3 multi-module flat-image linker for the L3 toolchain.
 *
 * Consumes one or more .o32 object modules emitted by as386 --obj and
 * produces a resolved CE01-ready flat binary (code + data blob) plus a
 * symbol map and the total BSS size for packce.
 *
 * .o32 object layout (little-endian; mirrors tools/l3/as386.c write_object):
 *   magic "O32" / version u8 / 3 reserved bytes
 *   u32 code_len, u32 bss_len, u32 n_sym, u32 n_fix
 *   symtab: u32 flags u32 off u8 nlen name
 *           flags: bit0 defined, bit1 global, bit2 extern, bit3 bss
 *   reltab: u32 off u32 kind u32 insn_len u8 nlen name
 *           kind: 0 rel32, 1 abs32
 *   code blob: code_len bytes
 *
 * Linking model:
 *   modules are concatenated in command-line order, each on a 4-byte
 *   boundary; absolute addresses are BASE + target_off (BASE default
 *   0x2000000, the CE_LOAD_BASE); rel32 deltas are image-relative so the
 *   base cancels.  BSS symbols land after the whole image:
 *   target_off = image_total + bss_off.
 *
 * Errors: undefined symbol, duplicate global definition, relocation out
 * of range are fatal with a diagnostic.
 *
 * Host build: gcc -O2 -std=c99 ldce.c -o ldce
 * Self-host target: kept to a cc-subset-friendly C89-ish subset; the same
 * file is later ported to the cc subset if the budget allows (M4-4).
 *
 * usage: ldce out.bin [--base 0x2000000] [--map out.map] [--bss n]
 *                   mod1.o32 [mod2.o32 ...]
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_MODS 32
#define MAX_GSYM 1024
#define MAX_SYMS 512
#define MAX_FIX  512

#define F_DEFINED 1
#define F_GLOBAL  2
#define F_EXTERN  4
#define F_BSS     8

typedef struct {
    uint32_t off;
    uint32_t flags;
    char name[64];
} obj_sym_t;

typedef struct {
    uint32_t off;
    uint32_t insn_off;
    uint32_t kind;
    uint32_t insn_len;
    char name[64];
} obj_fix_t;

typedef struct {
    uint8_t  *code;
    uint32_t code_len;
    uint32_t bss_len;
    obj_sym_t sym[MAX_SYMS];
    int       nsym;
    obj_fix_t fix[MAX_FIX];
    int       nfix;
    uint32_t  base_off;       /* image offset where this module starts */
} mod_t;

typedef struct {
    char name[64];
    int  mod;
    uint32_t off;
    uint32_t flags;
} gsym_t;

static mod_t    g_mod[MAX_MODS];
static int      g_nmod = 0;
static gsym_t   g_gsym[MAX_GSYM];
static int      g_ngsym = 0;
static uint32_t g_base = 0x2000000u;

static void die(const char *msg) { fprintf(stderr, "ldce: %s\n", msg); exit(1); }

static uint32_t rd_u32(FILE *f) {
    int b0 = fgetc(f), b1 = fgetc(f), b2 = fgetc(f), b3 = fgetc(f);
    if (b0 < 0 || b1 < 0 || b2 < 0 || b3 < 0) die("object truncated");
    return (uint32_t)b0 | ((uint32_t)b1 << 8) |
           ((uint32_t)b2 << 16) | ((uint32_t)b3 << 24);
}

static int rd_name(FILE *f, char *out, int cap) {
    int n = fgetc(f), i;
    if (n < 0) die("object truncated");
    if (n >= cap) n = cap - 1;
    for (i = 0; i < n; i++) {
        int c = fgetc(f);
        if (c < 0) die("object truncated");
        out[i] = (char)c;
    }
    out[n] = 0;
    return n;
}

static int load_object(const char *path) {
    FILE *f = fopen(path, "rb");
    int i;
    if (!f) { fprintf(stderr, "ldce: cannot open '%s'\n", path); return -1; }
    if (g_nmod >= MAX_MODS) die("too many modules");
    mod_t *m = &g_mod[g_nmod];
    memset(m, 0, sizeof(*m));

    char magic[3];
    if (fread(magic, 1, 3, f) != 3 || memcmp(magic, "O32", 3) != 0)
        die("bad object magic (not an .o32)");
    if (fgetc(f) != 1) die("unsupported .o32 version");
    fgetc(f); fgetc(f); fgetc(f); fgetc(f);   /* reserved */

    m->code_len = rd_u32(f);
    m->bss_len  = rd_u32(f);
    m->nsym     = (int)rd_u32(f);
    m->nfix     = (int)rd_u32(f);
    if (m->nsym > MAX_SYMS || m->nfix > MAX_FIX) die("object table overflow");

    for (i = 0; i < m->nsym; i++) {
        m->sym[i].flags = rd_u32(f);
        m->sym[i].off   = rd_u32(f);
        rd_name(f, m->sym[i].name, sizeof(m->sym[i].name));
    }
    for (i = 0; i < m->nfix; i++) {
        m->fix[i].off      = rd_u32(f);
        m->fix[i].insn_off = rd_u32(f);
        m->fix[i].kind     = rd_u32(f);
        m->fix[i].insn_len = rd_u32(f);
        rd_name(f, m->fix[i].name, sizeof(m->fix[i].name));
    }
    m->code = (uint8_t *)malloc(m->code_len ? m->code_len : 1);
    if (!m->code) die("oom");
    if (m->code_len && fread(m->code, 1, m->code_len, f) != m->code_len)
        die("object code blob truncated");
    fclose(f);
    g_nmod++;
    return 0;
}

/* find a global symbol by name; -1 if absent */
static int gsym_index(const char *name) {
    int i;
    for (i = 0; i < g_ngsym; i++)
        if (!strcmp(g_gsym[i].name, name)) return i;
    return -1;
}

/* resolve a reference to an image-relative target_off; bss targets are
 * image_total + bss_off.  Returns 0 on success, -1 on undefined. */
static int resolve(int mod, const char *name, uint32_t image_total,
                   uint32_t *out_off, uint32_t *out_flags) {
    mod_t *m = &g_mod[mod];
    int i;
    /* local definition first */
    for (i = 0; i < m->nsym; i++) {
        if (m->sym[i].flags & F_DEFINED && !strcmp(m->sym[i].name, name)) {
            *out_off = (m->sym[i].flags & F_BSS)
                       ? image_total + m->sym[i].off
                       : m->base_off + m->sym[i].off;
            *out_flags = m->sym[i].flags;
            return 0;
        }
    }
    /* global definition in another module */
    int g = gsym_index(name);
    if (g >= 0) {
        gsym_t *gptr = &g_gsym[g];
        mod_t *gm = &g_mod[gptr->mod];
        *out_off = (gptr->flags & F_BSS)
                   ? image_total + gptr->off
                   : gm->base_off + gptr->off;
        *out_flags = gptr->flags;
        return 0;
    }
    return -1;
}

int main(int argc, char **argv) {
    const char *out = 0, *mapout = 0, *bssout = 0;
    int i, a;
    uint32_t image_total = 0;
    uint32_t bss_total = 0;

    for (a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--base")) g_base = (uint32_t)strtoul(argv[++a], 0, 0);
        else if (!strcmp(argv[a], "--map")) mapout = argv[++a];
        else if (!strcmp(argv[a], "--bss")) bssout = argv[++a];
        else if (!out) out = argv[a];
        else if (load_object(argv[a]) != 0) return 1;
    }
    if (!out || g_nmod == 0) {
        fprintf(stderr, "usage: ldce out.bin [--base VMA] [--map f.map] "
                "[--bss f.txt] mod1.o32 [mod2.o32 ...]\n");
        return 1;
    }

    /* layout: concatenate modules on 4-byte boundaries; the padding bytes
     * are kept as zero bytes in the flat blob so file offset == VMA offset. */
    uint32_t off = 0;
    for (i = 0; i < g_nmod; i++) {
        g_mod[i].base_off = off;
        off = (off + g_mod[i].code_len + 3u) & ~3u;
        bss_total += g_mod[i].bss_len;
    }
    image_total = off;   /* rounded end of the last module = blob size */

    /* collect global definitions; reject duplicates */
    for (i = 0; i < g_nmod; i++) {
        mod_t *m = &g_mod[i];
        int k;
        for (k = 0; k < m->nsym; k++) {
            if (!(m->sym[k].flags & F_GLOBAL)) continue;
            if (!(m->sym[k].flags & F_DEFINED)) {
                fprintf(stderr, "ldce: '%s' declared global but undefined\n",
                        m->sym[k].name);
                return 1;
            }
            int g = gsym_index(m->sym[k].name);
            if (g >= 0) {
                fprintf(stderr, "ldce: duplicate global symbol '%s'\n",
                        m->sym[k].name);
                return 1;
            }
            if (g_ngsym >= MAX_GSYM) die("global symbol table full");
            gsym_t *gp = &g_gsym[g_ngsym++];
            strncpy(gp->name, m->sym[k].name, 63);
            gp->mod = i; gp->off = m->sym[k].off; gp->flags = m->sym[k].flags;
        }
    }

    /* output blob: total image bytes (last module already rounded up only
     * for placement; the file holds exactly the code bytes) */
    uint8_t *blob = (uint8_t *)malloc(image_total ? image_total : 1);
    if (!blob) die("oom");
    memset(blob, 0, image_total);
    for (i = 0; i < g_nmod; i++) {
        memcpy(blob + g_mod[i].base_off, g_mod[i].code, g_mod[i].code_len);
    }

    /* apply relocations */
    for (i = 0; i < g_nmod; i++) {
        mod_t *m = &g_mod[i];
        int k;
        for (k = 0; k < m->nfix; k++) {
            obj_fix_t *fx = &m->fix[k];
            uint32_t tgt, flags;
            if (resolve(i, fx->name, image_total, &tgt, &flags) != 0) {
                fprintf(stderr, "ldce: undefined symbol '%s'\n", fx->name);
                return 1;
            }
            uint32_t pat = m->base_off + fx->off;
            if (fx->off + 4 > m->code_len) {
                fprintf(stderr, "ldce: relocation '%s' out of module bounds\n",
                        fx->name);
                return 1;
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

    FILE *o = fopen(out, "wb");
    if (!o) die("cannot write output");
    fwrite(blob, 1, image_total, o);
    fclose(o);

    if (mapout) {
        FILE *mf = fopen(mapout, "w");
        int g;
        if (!mf) die("cannot write map");
        for (g = 0; g < g_ngsym; g++) {
            mod_t *gm = &g_mod[g_gsym[g].mod];
            uint32_t off = (g_gsym[g].flags & F_BSS)
                           ? image_total + g_gsym[g].off
                           : gm->base_off + g_gsym[g].off;
            fprintf(mf, "%s %u %u\n", g_gsym[g].name, off, g_gsym[g].flags);
        }
        fclose(mf);
    }
    if (bssout) {
        FILE *bf = fopen(bssout, "w");
        if (!bf) die("cannot write bss file");
        fprintf(bf, "%u\n", bss_total);
        fclose(bf);
    }

    printf("ldce: %d module(s) image=%u bytes bss=%u globals=%d\n",
           g_nmod, image_total, bss_total, g_ngsym);
    return 0;
}
