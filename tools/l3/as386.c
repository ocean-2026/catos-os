/*
 * as386.c - L3 MVP i386 flat-image assembler (subset of the L3 spec §2.1).
 *
 * Two-pass assembler producing a CE01 flat binary image (no ELF/PE).
 * Target subset:
 *   mov r32,r32 / r32,imm32 / r32,[mem] / [mem],r32
 *   lea r32,[mem]
 *   push r32 / push imm32(label), pop r32
 *   add/sub/imul/and/or/xor/cmp r32,r32 / r32,imm32
 *   neg/not r32
 *   jmp label, jcc label, call label, call [mem], ret
 *   db/dw/dd (numbers, double-quoted strings, labels)
 *   labels, comments (; # //), decimal / hex literals.
 *
 * The flat image is laid out at CE_LOAD_BASE (0x2000000) like ce.ld;
 * absolute memory operands and push-of-label emit VMA = base + offset.
 *
 * Host build (M4-1):  gcc -O2 -std=c99 as386.c -o as386
 * Self-host target: kept to a cc-subset-friendly C89-ish subset; no libc
 * beyond stdio/stdlib/string, no VLAs, no struct literals.
 *
 * usage: as386 in.s out.bin [--base 0x2000000] [--sym out.sym]
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define MAX_LINES 4096
#define MAX_SYMS  512
#define MAX_BUF   (1u << 20)
#define OPN_MAX   8

typedef struct {
    char name[64];
    int32_t off;
    int defined;
    int global;          /* 1: exported (visible to the linker) */
    int ext;            /* 1: referenced but defined elsewhere (extern) */
    int bss;            /* 1: lives in BSS (zeroed after the image) */
} sym_t;

typedef struct {
    int kind;            /* 0 instruction, 1 data, -1 empty */
    char label[64];
    char mnem[16];
    char op[OPN_MAX][64];
    int nop;
    int len;             /* encoded/data length, pass 1 */
} line_t;

static sym_t g_sym[MAX_SYMS];
static int g_nsym = 0;

static line_t g_lines[MAX_LINES];
static int g_nlines = 0;

static uint8_t g_out[MAX_BUF];
static uint32_t g_outlen = 0;

static uint32_t g_base = 0x2000000u;

/* M4-3 object-module mode: when set, undefined refs are recorded as extern
 * relocations and an .o32 object (symbol table + fixup table + code blob)
 * is written instead of a resolved flat image. */
static int g_obj = 0;
static const char *g_objout = 0;
static uint32_t g_bss_len = 0;
#define O32_MAGIC "O32"
#define O32_VERSION 1

/* ---- fixups ---------------------------------------------------------- */
typedef struct {
    uint32_t off;        /* patch offset inside g_out */
    int kind;            /* 0 rel32, 1 abs32 */
    char sym[64];
    uint32_t insn_off;   /* instruction start (for rel32) */
    int insn_len;
} fix_t;

#define MAX_FIX 512
static fix_t g_fix[MAX_FIX];
static int g_nfix = 0;

static int reg_no(const char *s) {
    if (!strcmp(s, "eax")) return 0;
    if (!strcmp(s, "ecx")) return 1;
    if (!strcmp(s, "edx")) return 2;
    if (!strcmp(s, "ebx")) return 3;
    if (!strcmp(s, "esp")) return 4;
    if (!strcmp(s, "ebp")) return 5;
    if (!strcmp(s, "esi")) return 6;
    if (!strcmp(s, "edi")) return 7;
    return -1;
}

static int is_reg(const char *s) { return reg_no(s) >= 0; }

static int32_t parse_num(const char *s) {
    char *e = 0;
    long v;
    if (*s == '$') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) v = strtol(s + 2, &e, 16);
    else if (s[strlen(s) - 1] == 'h' || s[strlen(s) - 1] == 'H') {
        char t[64]; int n = (int)strlen(s) - 1;
        memcpy(t, s, n); t[n] = 0;
        v = strtol(t, &e, 16);
    } else v = strtol(s, &e, 10);
    return (int32_t)v;
}

static int is_number(const char *s) {
    if (!s || !*s) return 0;
    if (*s == '$') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    if (s[strlen(s) - 1] == 'h' || s[strlen(s) - 1] == 'H') return 1;
    if (*s == '-' || *s == '+') s++;
    while (*s) { if (*s < '0' || *s > '9') return 0; s++; }
    return 1;
}

static int is_label_name(const char *s) {
    if (!s || !*s) return 0;
    if (!(isalpha((unsigned char)*s) || *s == '_')) return 0;
    while (*s) {
        if (!(isalnum((unsigned char)*s) || *s == '_' || *s == '.')) return 0;
        s++;
    }
    return 1;
}

/* ---- memory operand parse ------------------------------------------- */
typedef struct {
    int basereg;         /* -1: none (absolute) */
    int32_t disp;
    char disp_sym[64];   /* non-empty: displacement is a label */
    int abs;
} mem_t;

static void parse_mem(const char *op, mem_t *m) {
    char inner[96];
    int n = (int)strlen(op), i, j = 0;
    memset(m, 0, sizeof(*m));
    m->basereg = -1;
    if (op[0] != '[' || op[n - 1] != ']') { m->abs = -1; return; }
    for (i = 1; i < n - 1; i++) inner[j++] = op[i];
    inner[j] = 0;
    /* split on '+' */
    char *plus = strchr(inner, '+');
    if (plus) *plus = 0;
    char *a = inner;
    char *b = plus ? plus + 1 : 0;
    if (is_reg(a)) {
        m->basereg = reg_no(a);
    } else if (b && is_reg(b)) {
        m->basereg = reg_no(b);
        b = a; a = 0;
    } else {
        /* absolute */
        m->abs = 1;
        if (is_number(a)) m->disp = parse_num(a);
        else strncpy(m->disp_sym, a, 63);
        return;
    }
    if (b) {
        if (is_number(b)) m->disp = parse_num(b);
        else strncpy(m->disp_sym, b, 63);
    }
}

/* ---- line parsing ----------------------------------------------------- */
static char *strip_comment(char *s) {
    char *p;
    p = strchr(s, ';'); if (p) *p = 0;
    p = strstr(s, "//"); if (p) *p = 0;
    p = strchr(s, '#'); if (p) *p = 0;
    return s;
}

static void trim(char *s) {
    char *p = s;
    int n;
    while (*p == ' ' || *p == '\t') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    n = (int)strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
                    s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = 0;
    }
}

static int split_ops(char *line, char ops[OPN_MAX][64]) {
    int nop = 0;
    char *p = line;
    while (*p && nop < OPN_MAX) {
        char *c = p;
        int instr = 0;
        while (*c) {
            if (*c == '"') instr = !instr;
            if (*c == ',' && !instr) break;
            c++;
        }
        int n = (int)(c - p);
        if (n >= 64) n = 63;
        memcpy(ops[nop], p, n); ops[nop][n] = 0;
        trim(ops[nop]);
        nop++;
        if (*c == ',') c++;
        p = c;
    }
    return nop;
}

/* ---- sizing (pass 1) -------------------------------------------------- */
static int mem_enc_len(const char *op) {
    mem_t m; parse_mem(op, &m);
    if (m.abs) return 5;                 /* modrm(1) + disp32(4) */
    if (m.basereg < 0) return 5;
    if (m.disp_sym[0] || m.disp) {
        if (m.disp >= -128 && m.disp <= 127 && !m.disp_sym[0]) return 2;
        return 5;
    }
    return 1;
}

static int inst_len(line_t *L) {
    char *m = L->mnem;
    if (!strcmp(m, "ret")) return 1;
    if (!strcmp(m, "jmp") || !strcmp(m, "call")) {
        if (L->nop >= 1 && L->op[0][0] == '[') return 1 + mem_enc_len(L->op[0]);
        return 5;                       /* rel32 */
    }
    /* conditional jumps (any j* other than jmp) */
    if (m[0] == 'j' && strcmp(m, "jmp") != 0) return 6;
    if (!strcmp(m, "push")) {
        if (L->nop >= 1 && is_reg(L->op[0])) return 1;
        return 5;
    }
    if (!strcmp(m, "pop")) return 1;

    /* two-operand ops */
    if (L->nop >= 2) {
        int second_mem = L->op[1][0] == '[';
        int first_mem = L->op[0][0] == '[';
        if (!strcmp(m, "mov") || !strcmp(m, "lea")) {
            if (second_mem) return 1 + mem_enc_len(L->op[1]);
            if (first_mem) return 1 + mem_enc_len(L->op[0]);
            if (is_reg(L->op[0]) && is_reg(L->op[1])) return 2;
            if (is_number(L->op[1]) || is_label_name(L->op[1])) return 5;
            return 2;
        }
        if (first_mem) return 1 + mem_enc_len(L->op[0]);
        if (!strcmp(m, "imul")) return 3;   /* 0F AF /r */
        if (is_reg(L->op[0]) && is_reg(L->op[1])) return 2;
        if (is_number(L->op[1]) || is_label_name(L->op[1])) return 6;
        return 2;
    }
    /* one-operand: neg/not */
    return 2;
}

static int data_len(line_t *L) {
    int i, w = 1;
    if (!strcmp(L->mnem, "dw")) w = 2;
    if (!strcmp(L->mnem, "dd")) w = 4;
    int n = 0;
    for (i = 0; i < L->nop; i++) {
        char *o = L->op[i];
        if (o[0] == '"') {
            int k = 1;
            while (o[k] && o[k] != '"') k++;
            n += k - 1;
        } else n += w;
    }
    return n;
}

/* ---- symbol table ----------------------------------------------------- */
static sym_t *sym_find(const char *name) {
    int i;
    for (i = 0; i < g_nsym; i++)
        if (!strcmp(g_sym[i].name, name)) return &g_sym[i];
    return 0;
}

static sym_t *sym_add(const char *name) {
    sym_t *s = sym_find(name);
    if (s) return s;
    if (g_nsym >= MAX_SYMS) { fprintf(stderr, "as386: sym table full\n"); exit(1); }
    s = &g_sym[g_nsym++];
    strncpy(s->name, name, 63);
    s->off = 0; s->defined = 0; s->global = 0; s->ext = 0;
    return s;
}

static int32_t sym_value(const char *name) {
    sym_t *s = sym_find(name);
    if (!s || !s->defined) {
        if (g_obj) {
            /* object mode: defer to the linker; mark the symbol extern. */
            if (!s) s = sym_add(name);
            s->ext = 1;
            return 0;
        }
        fprintf(stderr, "as386: undefined symbol '%s'\n", name); exit(1);
    }
    return g_base + s->off;
}

/* ---- emit helpers ----------------------------------------------------- */
static void ob8(uint8_t b) {
    if (g_outlen >= MAX_BUF) { fprintf(stderr, "as386: image too big\n"); exit(1); }
    g_out[g_outlen++] = b;
}
static void ob16(uint16_t v) { ob8(v & 0xff); ob8(v >> 8); }
static void ob32(uint32_t v) {
    ob8(v & 0xff); ob8((v >> 8) & 0xff);
    ob8((v >> 16) & 0xff); ob8((v >> 24) & 0xff);
}

static void add_fix(uint32_t off, int kind, const char *sym,
                    uint32_t insn_off, int insn_len) {
    if (g_nfix >= MAX_FIX) { fprintf(stderr, "as386: fixup table full\n"); exit(1); }
    g_fix[g_nfix].off = off; g_fix[g_nfix].kind = kind;
    strncpy(g_fix[g_nfix].sym, sym, 63);
    g_fix[g_nfix].insn_off = insn_off; g_fix[g_nfix].insn_len = insn_len;
    g_nfix++;
}

/* modrm byte: mod=3 reg=X rm=R */
static uint8_t modrm_reg(int regfield, int rm) {
    return (uint8_t)(0xC0 | ((regfield & 7) << 3) | (rm & 7));
}

/* emit a modrm + displacement for memory operand; returns nothing. */
static void emit_mem(const char *op, int regfield) {
    mem_t m; parse_mem(op, &m);
    if (m.abs) {
        ob8((uint8_t)(0x00 | ((regfield & 7) << 3) | 5));   /* rm=5 disp32 */
        if (m.disp_sym[0]) add_fix(g_outlen, 1, m.disp_sym, g_outlen, 4);
        ob32(m.abs ? sym_value(m.disp_sym) : m.disp);
        return;
    }
    int rb = m.basereg;
    int has_disp = m.disp_sym[0] || m.disp;
    if (!has_disp) {
        ob8((uint8_t)(0xC0 & 0x3F) | ((regfield & 7) << 3) | rb);
        /* mod=00, rm=rb; note: rm=4(esp) and rm=5(ebp) need SIB/disp,
         * MVP sample does not use those forms. */
        return;
    }
    if (m.disp_sym[0] || m.disp < -128 || m.disp > 127) {
        ob8((uint8_t)(0x80 | ((regfield & 7) << 3) | rb));
        if (m.disp_sym[0]) add_fix(g_outlen, 1, m.disp_sym, g_outlen, 4);
        ob32(m.disp_sym[0] ? sym_value(m.disp_sym) : (uint32_t)m.disp);
    } else {
        ob8((uint8_t)(0x40 | ((regfield & 7) << 3) | rb));
        ob8((uint8_t)(m.disp & 0xff));
    }
}

/* ---- instruction encoding -------------------------------------------- */
static int cc_jcc(const char *m) {
    if (!strcmp(m, "je") || !strcmp(m, "jz")) return 4;
    if (!strcmp(m, "jne") || !strcmp(m, "jnz")) return 5;
    if (!strcmp(m, "jb") || !strcmp(m, "jc") || !strcmp(m, "jnae")) return 2;
    if (!strcmp(m, "ja") || !strcmp(m, "jnbe")) return 7;
    if (!strcmp(m, "jbe") || !strcmp(m, "jna")) return 6;
    if (!strcmp(m, "jae") || !strcmp(m, "jnb") || !strcmp(m, "jnc")) return 3;
    if (!strcmp(m, "jl") || !strcmp(m, "jnge")) return 0xC;
    if (!strcmp(m, "jg") || !strcmp(m, "jnle")) return 0xF;
    if (!strcmp(m, "jle") || !strcmp(m, "jng")) return 0xE;
    if (!strcmp(m, "jge") || !strcmp(m, "jnl")) return 0xD;
    if (!strcmp(m, "js")) return 8;
    if (!strcmp(m, "jns")) return 9;
    return -1;
}

static void emit_inst(line_t *L) {
    char *m = L->mnem;
    uint32_t insn_off = g_outlen;

    if (!strcmp(m, "ret")) { ob8(0xC3); return; }

    if (!strcmp(m, "jmp")) {
        if (L->op[0][0] == '[') {          /* indirect: jmp [mem] */
            ob8(0xFF); emit_mem(L->op[0], 4); return;
        }
        ob8(0xE9);
        add_fix(g_outlen, 0, L->op[0], insn_off, 5);
        ob32(0); return;
    }
    if (!strcmp(m, "call")) {
        if (L->op[0][0] == '[') {          /* call [mem]: FF /2 */
            ob8(0xFF); emit_mem(L->op[0], 2); return;
        }
        ob8(0xE8);
        add_fix(g_outlen, 0, L->op[0], insn_off, 5);
        ob32(0); return;
    }
    if (m[0] == 'j' && strcmp(m, "jmp") != 0) {
        int cc = cc_jcc(m);
        if (cc < 0) { fprintf(stderr, "as386: bad jcc '%s'\n", m); exit(1); }
        ob8(0x0F); ob8((uint8_t)(0x80 | cc));
        add_fix(g_outlen, 0, L->op[0], insn_off, 6);
        ob32(0); return;
    }

    if (!strcmp(m, "push")) {
        if (is_reg(L->op[0])) { ob8((uint8_t)(0x50 | reg_no(L->op[0]))); return; }
        ob8(0x68);
        if (is_label_name(L->op[0])) add_fix(g_outlen, 1, L->op[0], insn_off, 5);
        ob32(is_label_name(L->op[0]) ? sym_value(L->op[0]) : (uint32_t)parse_num(L->op[0]));
        return;
    }
    if (!strcmp(m, "pop")) { ob8((uint8_t)(0x58 | reg_no(L->op[0]))); return; }

    if (!strcmp(m, "neg")) { ob8(0xF7); ob8(modrm_reg(3, reg_no(L->op[0]))); return; }
    if (!strcmp(m, "not")) { ob8(0xF7); ob8(modrm_reg(2, reg_no(L->op[0]))); return; }

    /* two-operand binary ops */
    if (L->nop >= 2) {
        int r0 = is_reg(L->op[0]) ? reg_no(L->op[0]) : -1;
        int r1 = is_reg(L->op[1]) ? reg_no(L->op[1]) : -1;
        int o1_mem = L->op[1][0] == '[';
        int o0_mem = L->op[0][0] == '[';

        if (!strcmp(m, "mov")) {
            if (o1_mem) {                    /* mov r, [mem] */
                ob8(0x8B); emit_mem(L->op[1], r0); return;
            }
            if (o0_mem) {                   /* mov [mem], r */
                ob8(0x89); emit_mem(L->op[0], r1); return;
            }
            if (r1 >= 0) {                  /* mov r, r */
                ob8(0x8B); ob8(modrm_reg(r0, r1)); return;
            }
            /* mov r, imm32 */
            ob8((uint8_t)(0xB8 | r0));
            if (is_label_name(L->op[1])) add_fix(g_outlen, 1, L->op[1], insn_off, 5);
            ob32(is_label_name(L->op[1]) ? sym_value(L->op[1]) : (uint32_t)parse_num(L->op[1]));
            return;
        }
        if (!strcmp(m, "lea")) { ob8(0x8D); emit_mem(L->op[1], r0); return; }

        /* group opcodes: reg,r */
        struct { const char *m; uint8_t op; } bin[] = {
            { "add", 0x03 }, { "sub", 0x2B }, { "and", 0x23 },
            { "or",  0x0B }, { "xor", 0x33 }, { "cmp", 0x3B },
        };
        int g = -1, k;
        for (k = 0; k < 6; k++) if (!strcmp(m, bin[k].m)) { g = k; break; }
        if (g >= 0 && r1 >= 0 && !o1_mem) {
            ob8(bin[g].op); ob8(modrm_reg(r0, r1)); return;
        }
        if (!strcmp(m, "imul") && r1 >= 0) {
            ob8(0x0F); ob8(0xAF); ob8(modrm_reg(r0, r1)); return;
        }
        /* reg, imm32: 81 /op */
        if (r0 >= 0 && (is_number(L->op[1]) || is_label_name(L->op[1]))) {
            uint8_t sub;
            if (!strcmp(m, "add")) sub = 0;
            else if (!strcmp(m, "sub")) sub = 5;
            else if (!strcmp(m, "and")) sub = 4;
            else if (!strcmp(m, "or"))  sub = 1;
            else if (!strcmp(m, "xor")) sub = 6;
            else if (!strcmp(m, "cmp")) sub = 7;
            else { fprintf(stderr, "as386: bad imm op '%s'\n", m); exit(1); }
            ob8(0x81); ob8(modrm_reg(sub, r0));
            if (is_label_name(L->op[1])) add_fix(g_outlen, 1, L->op[1], insn_off, 4);
            ob32(is_label_name(L->op[1]) ? sym_value(L->op[1]) : (uint32_t)parse_num(L->op[1]));
            return;
        }
        fprintf(stderr, "as386: unsupported form '%s %s, %s'\n",
                m, L->op[0], L->op[1]);
        exit(1);
    }
    fprintf(stderr, "as386: unsupported '%s'\n", m);
    exit(1);
}

/* ---- data emission ----------------------------------------------------- */
static void emit_data(line_t *L) {
    int i;
    int w = 1;
    if (!strcmp(L->mnem, "dw")) w = 2;
    if (!strcmp(L->mnem, "dd")) w = 4;
    for (i = 0; i < L->nop; i++) {
        char *o = L->op[i];
        if (o[0] == '"') {
            int k = 1;
            while (o[k] && o[k] != '"') { ob8((uint8_t)o[k]); k++; }
        } else if (w == 1) {
            ob8((uint8_t)parse_num(o));
        } else if (w == 2) {
            ob16((uint16_t)parse_num(o));
        } else {
            if (is_label_name(o)) add_fix(g_outlen, 1, o, g_outlen, 4);
            ob32(is_label_name(o) ? sym_value(o) : (uint32_t)parse_num(o));
        }
    }
}

/* ---- M4-3 object module writer ---------------------------------------- */
static void w_u32(FILE *o, uint32_t v) {
    fputc((int)(v & 0xff), o);
    fputc((int)((v >> 8) & 0xff), o);
    fputc((int)((v >> 16) & 0xff), o);
    fputc((int)((v >> 24) & 0xff), o);
}

static void write_object(const char *path) {
    FILE *o = fopen(path, "wb");
    int i;
    if (!o) { fprintf(stderr, "as386: cannot write '%s'\n", path); exit(1); }
    fwrite(O32_MAGIC, 1, 3, o);
    fputc(O32_VERSION, o);
    fputc(0, o); fputc(0, o); fputc(0, o); fputc(0, o);
    w_u32(o, g_outlen);
    w_u32(o, g_bss_len);
    w_u32(o, (uint32_t)g_nsym);
    w_u32(o, (uint32_t)g_nfix);
    for (i = 0; i < g_nsym; i++) {
        sym_t *s = &g_sym[i];
        uint32_t flags = (uint32_t)(s->defined ? 1 : 0) |
                         (uint32_t)(s->global ? 2 : 0) |
                         (uint32_t)(s->ext ? 4 : 0) |
                         (uint32_t)(s->bss ? 8 : 0);
        w_u32(o, flags);
        w_u32(o, (uint32_t)s->off);
        fputc((int)strlen(s->name), o);
        fwrite(s->name, 1, strlen(s->name), o);
    }
    for (i = 0; i < g_nfix; i++) {
        fix_t *fx = &g_fix[i];
        w_u32(o, fx->off);
        w_u32(o, fx->insn_off);
        w_u32(o, (uint32_t)fx->kind);
        w_u32(o, (uint32_t)fx->insn_len);
        fputc((int)strlen(fx->sym), o);
        fwrite(fx->sym, 1, strlen(fx->sym), o);
    }
    fwrite(g_out, 1, g_outlen, o);
    fclose(o);
}

/* ---- main -------------------------------------------------------------- */
int main(int argc, char **argv) {
    const char *in = 0, *out = 0, *symout = 0;
    int i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--base")) g_base = (uint32_t)strtoul(argv[++i], 0, 0);
        else if (!strcmp(argv[i], "--sym")) symout = argv[++i];
        else if (!strcmp(argv[i], "--obj")) { g_obj = 1; g_objout = argv[++i]; }
        else if (!in) in = argv[i];
        else out = argv[i];
    }
    if (!in || (!g_obj && !out)) {
        fprintf(stderr, "usage: as386 in.s out.bin [--base VMA] [--sym f.sym]\n");
        fprintf(stderr, "       as386 in.s --obj mod.o32 [--base VMA]\n");
        return 1;
    }

    /* read source, parse each line into g_lines */
    FILE *f = fopen(in, "r");
    char line[256];
    if (!f) { fprintf(stderr, "as386: cannot open '%s'\n", in); return 1; }
    while (fgets(line, sizeof(line), f)) {
        char buf[256];
        strncpy(buf, line, 255); buf[255] = 0;
        strip_comment(buf); trim(buf);
        if (!*buf) continue;
        if (g_nlines >= MAX_LINES) { fprintf(stderr, "as386: line limit\n"); return 1; }
        line_t *L = &g_lines[g_nlines];
        memset(L, 0, sizeof(*L));
        /* label */
        char *colon = strchr(buf, ':');
        if (colon) {
            int ok = 1, k;
            for (k = 0; k < colon - buf; k++)
                if (buf[k] == ' ' || buf[k] == '\t') { ok = 0; break; }
            if (ok) {
                int nl = (int)(colon - buf);
                memcpy(L->label, buf, nl); L->label[nl] = 0;
                memmove(buf, colon + 1, strlen(colon + 1) + 1);
                trim(buf);
            }
        }
        if (!*buf) { L->kind = 0; g_nlines++; continue; }
        char *sp = buf;
        while (*sp && *sp != ' ' && *sp != '\t') sp++;
        char save = *sp; *sp = 0;
        strncpy(L->mnem, buf, 15); L->mnem[15] = 0;
        if (save) {
            *sp = save;
            char *rest = sp + 1; trim(rest);
            L->nop = split_ops(rest, L->op);
        }
        L->kind = (!strcmp(L->mnem, "db") || !strcmp(L->mnem, "dw") ||
                   !strcmp(L->mnem, "dd")) ? 1 : 0;
        g_nlines++;
    }
    fclose(f);

    /* pass 1: symbol offsets */
    int32_t off = 0;
    int32_t boff = 0;
    for (i = 0; i < g_nlines; i++) {
        line_t *L = &g_lines[i];
        if (!strcmp(L->mnem, "global") || !strcmp(L->mnem, "extern")) {
            int isglob = !strcmp(L->mnem, "global");
            sym_t *s = sym_add(L->op[0]);
            if (isglob) s->global = 1; else s->ext = 1;
            L->len = 0;
            continue;
        }
        if (!strcmp(L->mnem, "resb")) {
            int n = parse_num(L->op[0]);
            if (L->label[0]) {
                sym_t *s = sym_add(L->label);
                s->off = boff; s->defined = 1; s->ext = 0;
                s->global = 0; s->bss = 1;
            }
            boff += n;
            L->len = g_obj ? 0 : n;   /* flat mode: zero-pad the image */
            continue;
        }
        if (L->label[0]) {
            sym_t *s = sym_add(L->label);
            s->off = off; s->defined = 1;
        }
        if (L->kind == 1) L->len = data_len(L);
        else if (L->mnem[0]) L->len = inst_len(L);
        off += L->len;
    }
    g_bss_len = (uint32_t)boff;

    /* pass 2: emit */
    for (i = 0; i < g_nlines; i++) {
        line_t *L = &g_lines[i];
        if (!strcmp(L->mnem, "global") || !strcmp(L->mnem, "extern")) continue;
        if (!strcmp(L->mnem, "resb")) {
            int n = parse_num(L->op[0]);
            int k;
            for (k = 0; k < n && !g_obj; k++) ob8(0);
            continue;
        }
        if (L->kind == 1) emit_data(L);
        else if (L->mnem[0]) emit_inst(L);
    }

    if (g_obj) {
        write_object(g_objout);
        printf("as386: object=%s code=%d bytes bss=%d syms=%d fixups=%d\n",
               g_objout, g_outlen, g_bss_len, g_nsym, g_nfix);
        return 0;
    }

    /* resolve fixups */
    for (i = 0; i < g_nfix; i++) {
        fix_t *fx = &g_fix[i];
        int32_t v = sym_value(fx->sym);
        if (fx->kind == 0) {
            int32_t rel = v - (g_base + fx->insn_off + fx->insn_len);
            g_out[fx->off]   = (uint8_t)(rel & 0xff);
            g_out[fx->off+1] = (uint8_t)((rel >> 8) & 0xff);
            g_out[fx->off+2] = (uint8_t)((rel >> 16) & 0xff);
            g_out[fx->off+3] = (uint8_t)((rel >> 24) & 0xff);
        } else {
            g_out[fx->off]   = (uint8_t)(v & 0xff);
            g_out[fx->off+1] = (uint8_t)((v >> 8) & 0xff);
            g_out[fx->off+2] = (uint8_t)((v >> 16) & 0xff);
            g_out[fx->off+3] = (uint8_t)((v >> 24) & 0xff);
        }
    }

    FILE *o = fopen(out, "wb");
    if (!o) { fprintf(stderr, "as386: cannot write '%s'\n", out); return 1; }
    fwrite(g_out, 1, g_outlen, o);
    fclose(o);

    if (symout) {
        FILE *sf = fopen(symout, "w");
        for (i = 0; i < g_nsym; i++)
            fprintf(sf, "%s %d\n", g_sym[i].name, g_sym[i].off);
        fclose(sf);
    }
    printf("as386: image=%d bytes, syms=%d, fixups=%d\n", g_outlen, g_nsym, g_nfix);
    return 0;
}
