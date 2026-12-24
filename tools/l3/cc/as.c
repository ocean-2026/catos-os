/*
 * as.c -- cc-subset i386 flat-image assembler (M4-4 self-host variant of
 * tools/l3/as386.c).  Compiled by cc.ce into /bin/as.ce and run inside
 * CatOS (or the host ce_sim.py harness).
 *
 * usage: as.ce IN.S OUT.BIN [--base 0x2000000]
 *
 * Same instruction subset as the host as386: mov/lea/push/pop,
 * add/sub/imul/and/or/xor/cmp, neg/not, jmp/jcc/call/ret, db/dw/dd,
 * labels, comments, dec/hex literals.  Output is a resolved flat image
 * (single module); the M4-3 multi-module object/link path lives in the host
 * ldce tool and is not ported here.
 *
 * Subset notes: no stdio/stdlib/string/ctype; source read and image write
 * go through the vsyscall table; all helpers are implemented locally.
 * 2-D arrays are avoided (cc subset flattens them into one flat array).
 */
typedef unsigned int uint32_t;
typedef unsigned short uint16_t;
typedef unsigned char uint8_t;
typedef int int32_t;
typedef void catos_api_t;
catos_api_t *__ce_api = 0;

enum {
    MAX_LINES = 256,
    MAX_SYMS = 128,
    MAX_FIX = 128,
    OPN_MAX = 8,
    NAME = 64,
    MAX_BUF = 262144,
    SRC_MAX = 262144,
    CHUNK = 16384
};

typedef struct {
    char name[NAME];
    int32_t off;
    int defined;
} sym_t;
typedef struct {
    uint32_t off;
    int kind;
    char sym[NAME];
    uint32_t insn_off;
    int insn_len;
} fix_t;
typedef struct {
    char label[NAME];
    char mnem[16];
    char op[512];
    int nop;
    int len;
    int kind;
} line_t;
typedef struct {
    int basereg;
    int32_t disp;
    char disp_sym[NAME];
    int abs;
} mem_t;

static sym_t g_sym[MAX_SYMS];
static int g_nsym = 0;
static fix_t g_fix[MAX_FIX];
static int g_nfix = 0;
static line_t *g_lines = 0;
static int g_nlines = 0;
static uint8_t *g_out = 0;
static uint32_t g_outlen = 0;
static char *g_src = 0;
static uint32_t g_base = 0x2000000u;

/* ---- local string / ctype helpers ------------------------------------- */
static int slen(char *s) { int n = 0; while (s[n]) n++; return n; }

static int seq(char *a, char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (int)((unsigned char)*a - (unsigned char)*b);
}

static void smem(char *d, char *s, int n) {
    int i;
    for (i = 0; i < n; i++) d[i] = s[i];
}

static char *schr(char *s, int c) {
    while (*s) { if (*s == (char)c) return s; s++; }
    return 0;
}

static int is_digit(char c) { return c >= '0' && c <= '9'; }
static int is_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static int is_alnum(char c) { return is_alpha(c) || is_digit(c); }

static int reg_no(char *s) {
    if (seq(s, "eax") == 0) return 0;
    if (seq(s, "ecx") == 0) return 1;
    if (seq(s, "edx") == 0) return 2;
    if (seq(s, "ebx") == 0) return 3;
    if (seq(s, "esp") == 0) return 4;
    if (seq(s, "ebp") == 0) return 5;
    if (seq(s, "esi") == 0) return 6;
    if (seq(s, "edi") == 0) return 7;
    return -1;
}
static int is_reg(char *s) { return reg_no(s) >= 0; }

static int32_t parse_num(char *s) {
    char *e = s;
    int32_t v = 0;
    int neg = 0;
    if (*s == '$') s++;
    if (*s == '-') { neg = 1; s++; }
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        while (*s) {
            int d;
            if (is_digit(*s)) d = *s - '0';
            else if (*s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
            else if (*s >= 'A' && *s <= 'F') d = *s - 'A' + 10;
            else break;
            v = v * 16 + d;
            s++;
        }
    } else if (slen(s) > 0 && (s[slen(s) - 1] == 'h' || s[slen(s) - 1] == 'H')) {
        int n = slen(s) - 1;
        while (n > 0) {
            int d;
            if (is_digit(s[0])) d = s[0] - '0';
            else if (s[0] >= 'a' && s[0] <= 'f') d = s[0] - 'a' + 10;
            else d = s[0] - 'A' + 10;
            v = v * 16 + d;
            s++; n--;
        }
    } else {
        while (is_digit(*s)) { v = v * 10 + (*s - '0'); s++; }
    }
    if (neg) v = -v;
    (void)e;
    return v;
}

static int is_number(char *s) {
    if (!s || !*s) return 0;
    if (*s == '$') s++;
    if (*s == '-' || *s == '+') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return 1;
    if (slen(s) > 0 && (s[slen(s) - 1] == 'h' || s[slen(s) - 1] == 'H')) return 1;
    while (*s) { if (!is_digit(*s)) return 0; s++; }
    return 1;
}

static int is_label_name(char *s) {
    int i;
    if (!s || !*s) return 0;
    if (!is_alpha(*s)) return 0;
    for (i = 0; s[i]; i++)
        if (!is_alnum(s[i]) && s[i] != '.' && s[i] != '_') return 0;
    return 1;
}

static char *opr(line_t *L, int i) { return L->op + i * NAME; }

/* ---- memory operand parse -------------------------------------------- */

static void parse_mem(char *op, mem_t *m) {
    char inner[96];
    int n = slen(op), i, j = 0, k;
    char *plus;
    char *a;
    char *b;
    for (k = 0; k < NAME; k++) m->disp_sym[k] = 0;
    m->basereg = -1; m->disp = 0; m->abs = 0;
    if (op[0] != '[' || op[n - 1] != ']') { m->abs = -1; return; }
    for (i = 1; i < n - 1; i++) inner[j++] = op[i];
    inner[j] = 0;
    plus = schr(inner, '+');
    if (plus) *plus = 0;
    a = inner; b = plus ? plus + 1 : 0;
    if (is_reg(a)) {
        m->basereg = reg_no(a);
    } else if (b && is_reg(b)) {
        m->basereg = reg_no(b);
        b = a; a = 0;
    } else {
        m->abs = 1;
        if (is_number(a)) m->disp = parse_num(a);
        else smem(m->disp_sym, a, slen(a) < NAME ? slen(a) : NAME - 1);
        return;
    }
    if (b) {
        if (is_number(b)) m->disp = parse_num(b);
        else smem(m->disp_sym, b, slen(b) < NAME ? slen(b) : NAME - 1);
    }
}

/* ---- symbol table ----------------------------------------------------- */
static sym_t *sym_find(char *name) {
    int i;
    for (i = 0; i < g_nsym; i++)
        if (seq(g_sym[i].name, name) == 0) return &g_sym[i];
    return 0;
}

static sym_t *sym_add(char *name) {
    sym_t *s = sym_find(name);
    if (s) return s;
    if (g_nsym >= MAX_SYMS) { return 0; }
    s = &g_sym[g_nsym++];
    smem(s->name, name, slen(name) < NAME ? slen(name) : NAME - 1);
    s->name[NAME - 1] = 0;
    s->off = 0; s->defined = 0;
    return s;
}

static int32_t sym_value(catos_api_t *api, char *name) {
    sym_t *s = sym_find(name);
    if (!s || !s->defined) {
        api->write("as: undefined symbol '"); api->write(name); api->write("'\n");
        api->exit(1);
    }
    return g_base + s->off;
}

/* ---- emit helpers ----------------------------------------------------- */
static void ob8(uint8_t b) { g_out[g_outlen++] = b; }
static void ob16(uint16_t v) { ob8(v & 0xff); ob8((v >> 8) & 0xff); }
static void ob32(uint32_t v) {
    ob8(v & 0xff); ob8((v >> 8) & 0xff);
    ob8((v >> 16) & 0xff); ob8((v >> 24) & 0xff);
}

static void add_fix(uint32_t off, int kind, char *sym,
                    uint32_t insn_off, int insn_len) {
    fix_t *fx;
    if (g_nfix >= MAX_FIX) return;
    fx = &g_fix[g_nfix++];
    fx->off = off; fx->kind = kind;
    smem(fx->sym, sym, slen(sym) < NAME ? slen(sym) : NAME - 1);
    fx->sym[NAME - 1] = 0;
    fx->insn_off = insn_off; fx->insn_len = insn_len;
}

static uint8_t modrm_reg(int regfield, int rm) {
    return (uint8_t)(0xC0 | ((regfield & 7) << 3) | (rm & 7));
}

/* ---- sizing (pass 1) -------------------------------------------------- */
static int mem_enc_len(char *op) {
    mem_t m; parse_mem(op, &m);
    if (m.abs == 1) return 5;
    if (m.basereg < 0) return 5;
    if (m.disp_sym[0] || m.disp) {
        if (m.disp >= -128 && m.disp <= 127 && !m.disp_sym[0]) return 2;
        return 5;
    }
    return 1;
}

static int inst_len(line_t *L) {
    char *m = L->mnem;
    char *o0 = opr(L, 0);
    if (seq(m, "ret") == 0) return 1;
    if (seq(m, "jmp") == 0 || seq(m, "call") == 0) {
        if (L->nop >= 1 && o0[0] == '[') return 1 + mem_enc_len(o0);
        return 5;
    }
    if (m[0] == 'j' && seq(m, "jmp") != 0) return 6;
    if (seq(m, "push") == 0) {
        if (L->nop >= 1 && is_reg(o0)) return 1;
        return 5;
    }
    if (seq(m, "pop") == 0) return 1;
    if (L->nop >= 2) {
        char *o1 = opr(L, 1);
        int second_mem = o1[0] == '[';
        int first_mem = o0[0] == '[';
        if (seq(m, "mov") == 0 || seq(m, "lea") == 0) {
            if (second_mem) return 1 + mem_enc_len(o1);
            if (first_mem) return 1 + mem_enc_len(o0);
            if (is_reg(o0) && is_reg(o1)) return 2;
            if (is_number(o1) || is_label_name(o1)) return 5;
            return 2;
        }
        if (first_mem) return 1 + mem_enc_len(o0);
        if (seq(m, "imul") == 0) return 3;
        if (is_reg(o0) && is_reg(o1)) return 2;
        if (is_number(o1) || is_label_name(o1)) return 6;
        return 2;
    }
    return 2;
}

static int data_len(line_t *L) {
    int i, w = 1, n = 0;
    char *m = L->mnem;
    if (seq(m, "dw") == 0) w = 2;
    if (seq(m, "dd") == 0) w = 4;
    for (i = 0; i < L->nop; i++) {
        char *o = opr(L, i);
        if (o[0] == '"') {
            int k = 1;
            while (o[k] && o[k] != '"') k++;
            n += k - 1;
        } else n += w;
    }
    return n;
}

/* ---- instruction encoding -------------------------------------------- */
static int cc_jcc(char *m) {
    if (seq(m, "je") == 0 || seq(m, "jz") == 0) return 4;
    if (seq(m, "jne") == 0 || seq(m, "jnz") == 0) return 5;
    if (seq(m, "jb") == 0 || seq(m, "jc") == 0 || seq(m, "jnae") == 0) return 2;
    if (seq(m, "ja") == 0 || seq(m, "jnbe") == 0) return 7;
    if (seq(m, "jbe") == 0 || seq(m, "jna") == 0) return 6;
    if (seq(m, "jae") == 0 || seq(m, "jnb") == 0 || seq(m, "jnc") == 0) return 3;
    if (seq(m, "jl") == 0 || seq(m, "jnge") == 0) return 0xC;
    if (seq(m, "jg") == 0 || seq(m, "jnle") == 0) return 0xF;
    if (seq(m, "jle") == 0 || seq(m, "jng") == 0) return 0xE;
    if (seq(m, "jge") == 0 || seq(m, "jnl") == 0) return 0xD;
    if (seq(m, "js") == 0) return 8;
    if (seq(m, "jns") == 0) return 9;
    return -1;
}

static void emit_mem(catos_api_t *api, char *op, int regfield) {
    mem_t m; parse_mem(op, &m);
    if (m.abs == 1) {
        ob8((uint8_t)(0x00 | ((regfield & 7) << 3) | 5));
        if (m.disp_sym[0]) add_fix(g_outlen, 1, m.disp_sym, g_outlen, 4);
        ob32(m.abs == 1 ? (uint32_t)sym_value(api, m.disp_sym) : (uint32_t)m.disp);
        return;
    }
    int rb = m.basereg;
    int has_disp = m.disp_sym[0] || m.disp;
    if (!has_disp) {
        ob8((uint8_t)(0xC0 & 0x3F) | ((regfield & 7) << 3) | rb);
        return;
    }
    if (m.disp_sym[0] || m.disp < -128 || m.disp > 127) {
        ob8((uint8_t)(0x80 | ((regfield & 7) << 3) | rb));
        if (m.disp_sym[0]) add_fix(g_outlen, 1, m.disp_sym, g_outlen, 4);
        ob32(m.disp_sym[0] ? (uint32_t)sym_value(api, m.disp_sym)
                            : (uint32_t)m.disp);
    } else {
        ob8((uint8_t)(0x40 | ((regfield & 7) << 3) | rb));
        ob8((uint8_t)(m.disp & 0xff));
    }
}

static void emit_inst(catos_api_t *api, line_t *L) {
    char *m = L->mnem;
    char *o0 = opr(L, 0);
    uint32_t insn_off = g_outlen;
    int r0, r1, o1_mem, o0_mem;
    char *o1 = opr(L, 1);

    if (seq(m, "ret") == 0) { ob8(0xC3); return; }

    if (seq(m, "jmp") == 0) {
        if (o0[0] == '[') { ob8(0xFF); emit_mem(api, o0, 4); return; }
        ob8(0xE9);
        add_fix(g_outlen, 0, o0, insn_off, 5);
        ob32(0); return;
    }
    if (seq(m, "call") == 0) {
        if (o0[0] == '[') { ob8(0xFF); emit_mem(api, o0, 2); return; }
        ob8(0xE8);
        add_fix(g_outlen, 0, o0, insn_off, 5);
        ob32(0); return;
    }
    if (m[0] == 'j' && seq(m, "jmp") != 0) {
        int cc = cc_jcc(m);
        ob8(0x0F); ob8((uint8_t)(0x80 | cc));
        add_fix(g_outlen, 0, o0, insn_off, 6);
        ob32(0); return;
    }

    if (seq(m, "push") == 0) {
        if (is_reg(o0)) { ob8((uint8_t)(0x50 | reg_no(o0))); return; }
        ob8(0x68);
        if (is_label_name(o0)) add_fix(g_outlen, 1, o0, insn_off, 5);
        ob32(is_label_name(o0) ? (uint32_t)sym_value(api, o0)
                               : (uint32_t)parse_num(o0));
        return;
    }
    if (seq(m, "pop") == 0) { ob8((uint8_t)(0x58 | reg_no(o0))); return; }

    if (seq(m, "neg") == 0) { ob8(0xF7); ob8(modrm_reg(3, reg_no(o0))); return; }
    if (seq(m, "not") == 0) { ob8(0xF7); ob8(modrm_reg(2, reg_no(o0))); return; }

    if (L->nop >= 2) {
        r0 = is_reg(o0) ? reg_no(o0) : -1;
        r1 = is_reg(o1) ? reg_no(o1) : -1;
        o1_mem = o1[0] == '[';
        o0_mem = o0[0] == '[';

        if (seq(m, "mov") == 0) {
            if (o1_mem) { ob8(0x8B); emit_mem(api, o1, r0); return; }
            if (o0_mem) { ob8(0x89); emit_mem(api, o0, r1); return; }
            if (r1 >= 0) { ob8(0x8B); ob8(modrm_reg(r0, r1)); return; }
            ob8((uint8_t)(0xB8 | r0));
            if (is_label_name(o1)) add_fix(g_outlen, 1, o1, insn_off, 5);
            ob32(is_label_name(o1) ? (uint32_t)sym_value(api, o1)
                                   : (uint32_t)parse_num(o1));
            return;
        }
        if (seq(m, "lea") == 0) { ob8(0x8D); emit_mem(api, o1, r0); return; }

        if (seq(m, "add") == 0) { if (r1 >= 0) { ob8(0x03); ob8(modrm_reg(r0, r1)); return; } }
        else if (seq(m, "sub") == 0) { if (r1 >= 0) { ob8(0x2B); ob8(modrm_reg(r0, r1)); return; } }
        else if (seq(m, "and") == 0) { if (r1 >= 0) { ob8(0x23); ob8(modrm_reg(r0, r1)); return; } }
        else if (seq(m, "or") == 0) { if (r1 >= 0) { ob8(0x0B); ob8(modrm_reg(r0, r1)); return; } }
        else if (seq(m, "xor") == 0) { if (r1 >= 0) { ob8(0x33); ob8(modrm_reg(r0, r1)); return; } }
        else if (seq(m, "cmp") == 0) { if (r1 >= 0) { ob8(0x3B); ob8(modrm_reg(r0, r1)); return; } }
        if (seq(m, "imul") == 0 && r1 >= 0) {
            ob8(0x0F); ob8(0xAF); ob8(modrm_reg(r0, r1)); return;
        }
        if (r0 >= 0 && (is_number(o1) || is_label_name(o1))) {
            uint8_t sub;
            if (seq(m, "add") == 0) sub = 0;
            else if (seq(m, "sub") == 0) sub = 5;
            else if (seq(m, "and") == 0) sub = 4;
            else if (seq(m, "or") == 0) sub = 1;
            else if (seq(m, "xor") == 0) sub = 6;
            else if (seq(m, "cmp") == 0) sub = 7;
            else { api->write("as: bad imm op\n"); api->exit(1); return; }
            ob8(0x81); ob8(modrm_reg(sub, r0));
            if (is_label_name(o1)) add_fix(g_outlen, 1, o1, insn_off, 4);
            ob32(is_label_name(o1) ? (uint32_t)sym_value(api, o1)
                                   : (uint32_t)parse_num(o1));
            return;
        }
        api->write("as: unsupported form\n"); api->exit(1);
    }
    api->write("as: unsupported\n"); api->exit(1);
}

static void emit_data(catos_api_t *api, line_t *L) {
    int i, w = 1;
    char *m = L->mnem;
    if (seq(m, "dw") == 0) w = 2;
    if (seq(m, "dd") == 0) w = 4;
    for (i = 0; i < L->nop; i++) {
        char *o = opr(L, i);
        if (o[0] == '"') {
            int k = 1;
            while (o[k] && o[k] != '"') { ob8((uint8_t)o[k]); k++; }
        } else if (w == 1) {
            ob8((uint8_t)parse_num(o));
        } else if (w == 2) {
            ob16((uint16_t)parse_num(o));
        } else {
            if (is_label_name(o)) add_fix(g_outlen, 1, o, g_outlen, 4);
            ob32(is_label_name(o) ? (uint32_t)sym_value(api, o)
                                  : (uint32_t)parse_num(o));
        }
    }
}

/* ---- source line parsing --------------------------------------------- */
static void trim(char *s) {
    char *p = s;
    int n;
    while (*p == ' ' || *p == '\t') p++;
    if (p != s) smem(s, p, slen(p) + 1);
    n = slen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
                     s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = 0;
    }
}

static int split_ops(char *line, char ops[512]) {
    int nop = 0;
    char *p = line;
    while (*p && nop < OPN_MAX) {
        char *c = p;
        int instr = 0;
        int n, k;
        char *dst = ops + nop * NAME;
        while (*c) {
            if (*c == '"') instr = !instr;
            if (*c == ',' && !instr) break;
            c++;
        }
        n = (int)(c - p);
        if (n >= NAME) n = NAME - 1;
        smem(dst, p, n); dst[n] = 0;
        trim(dst);
        nop++;
        if (*c == ',') c++;
        p = c;
    }
    return nop;
}

int ce_main(int argc, char **argv) {
    catos_api_t *api = __ce_api;
    char *in = argv[1];
    char *out = argv[2];
    int i, a;
    int32_t off;

    g_base = 0x2000000u;
    for (a = 3; a < argc; a++) {
        if (seq(argv[a], "--base") == 0) g_base = (uint32_t)parse_num(argv[a + 1]);
    }

    int sz = api->fsize(in);
    if (sz < 0) { api->write("as: cannot open input\n"); return 1; }
    g_src = (char *)api->alloc((uint32_t)sz + 1);
    g_out = (uint8_t *)api->alloc(MAX_BUF);
    g_lines = (line_t *)api->alloc(MAX_LINES * sizeof(line_t));
    if (!g_src || !g_out || !g_lines) { api->write("as: oom\n"); return 1; }

    int n = 0;
    while (n < sz) {
        int want = sz - n;
        if (want > CHUNK) want = CHUNK;
        int got = api->file_read(in, g_src + n, want, n);
        if (got < 0) { api->write("as: read error\n"); return 1; }
        n += got;
        if (got == 0) break;
    }
    g_src[n] = 0;

    /* split source into lines */
    char *p = g_src;
    while (*p && g_nlines < MAX_LINES) {
        char line[256];
        char *e = schr(p, '\n');
        int len, k;
        line_t *L;
        if (e) { len = (int)(e - p); smem(line, p, len); line[len] = 0; p = e + 1; }
        else { len = slen(p); smem(line, p, len); line[len] = 0; p = p + len; }
        /* strip comments */
        {
            char *c = schr(line, ';'); if (c) *c = 0;
            c = schr(line, '#'); if (c) *c = 0;
        }
        trim(line);
        if (!*line) continue;
        L = &g_lines[g_nlines];
        for (k = 0; k < NAME; k++) { L->label[k] = 0; L->op[k] = 0; }
        L->mnem[0] = 0; L->nop = 0; L->len = 0; L->kind = 0;

        char *colon = schr(line, ':');
        if (colon) {
            int ok = 1, k2;
            for (k2 = 0; k2 < (colon - line); k2++)
                if (line[k2] == ' ' || line[k2] == '\t') { ok = 0; break; }
            if (ok) {
                int nl = (int)(colon - line);
                smem(L->label, line, nl); L->label[nl] = 0;
                smem(line, colon + 1, slen(colon + 1) + 1);
                trim(line);
            }
        }
        if (!*line) { g_nlines++; continue; }
        char *sp = line;
        while (*sp && *sp != ' ' && *sp != '\t') sp++;
        char save = *sp; *sp = 0;
        smem(L->mnem, line, slen(line) < 15 ? slen(line) : 15);
        L->mnem[15] = 0;
        if (save) {
            *sp = save;
            char *rest = sp + 1; trim(rest);
            L->nop = split_ops(rest, L->op);
        }
        L->kind = (seq(L->mnem, "db") == 0 || seq(L->mnem, "dw") == 0 ||
                   seq(L->mnem, "dd") == 0) ? 1 : 0;
        g_nlines++;
    }

    /* pass 1: symbol offsets */
    off = 0;
    for (i = 0; i < g_nlines; i++) {
        line_t *L = &g_lines[i];
        if (L->label[0]) {
            sym_t *s = sym_add(L->label);
            if (s) { s->off = off; s->defined = 1; }
        }
        if (L->kind == 1) L->len = data_len(L);
        else if (L->mnem[0]) L->len = inst_len(L);
        off += L->len;
    }

    /* pass 2: emit */
    for (i = 0; i < g_nlines; i++) {
        line_t *L = &g_lines[i];
        if (L->kind == 1) emit_data(api, L);
        else if (L->mnem[0]) emit_inst(api, L);
    }

    /* resolve fixups */
    for (i = 0; i < g_nfix; i++) {
        fix_t *fx = &g_fix[i];
        int32_t v = sym_value(api, fx->sym);
        if (fx->kind == 0) {
            int32_t rel = v - (g_base + fx->insn_off + fx->insn_len);
            g_out[fx->off]     = (uint8_t)(rel & 0xff);
            g_out[fx->off + 1] = (uint8_t)((rel >> 8) & 0xff);
            g_out[fx->off + 2] = (uint8_t)((rel >> 16) & 0xff);
            g_out[fx->off + 3] = (uint8_t)((rel >> 24) & 0xff);
        } else {
            g_out[fx->off]     = (uint8_t)(v & 0xff);
            g_out[fx->off + 1] = (uint8_t)((v >> 8) & 0xff);
            g_out[fx->off + 2] = (uint8_t)((v >> 16) & 0xff);
            g_out[fx->off + 3] = (uint8_t)((v >> 24) & 0xff);
        }
    }

    /* write image in chunks (<=16384 per file_write) */
    api->file_write(out, (char *)g_out, g_outlen > CHUNK ? CHUNK : (int)g_outlen, 0);
    uint32_t woff = g_outlen > CHUNK ? CHUNK : g_outlen;
    while (woff < g_outlen) {
        int w = (int)(g_outlen - woff);
        if (w > CHUNK) w = CHUNK;
        api->file_write(out, (char *)(g_out + woff), w, 1);
        woff += (uint32_t)w;
    }

    api->write("as: image=");
    api->print_int((int)g_outlen);
    api->write(" syms="); api->print_int(g_nsym);
    api->write(" fixups="); api->print_int(g_nfix);
    api->putc(10);
    return 0;
}
