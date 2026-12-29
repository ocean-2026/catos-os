/*
 * cc.ce -- CatOS tiny C compiler (target one, task #19).
 *     run /bin/cc.ce /SRC/HELLO.C /BIN/OUT.CE
 * Compiles a C subset straight to a CatOS Executable (.ce): a flat i386
 * image with the CE01 header, loaded at 0x02000000, system-call table
 * reachable through the __ce_api slot.
 * Supported subset
 *   types   int / char / void, pointers, 1-D arrays
 *   decls   globals with constant init, locals, string literals
 *   funcs   parameters, recursion, forward calls, return
 *   stmts   blocks, if/else, while, for, break, continue, return
 *   exprs   = += -= *= /= , ?:, || && | ^ & == != < > <= >= << >>
 *           + - * / % , unary - ! ~ * & , calls, indexing
 *   api     `api->write("x");` lowers to a call through the table
 * Codegen: stack machine over EAX/ECX.  Every expression leaves its
 * value in EAX; binary operators push the left side, evaluate the right,
 * pop the left into ECX.  Calls are cdecl like the MinGW-built apps.
 * Two passes: pass 1 records function address slots (all instructions are
 * emitted in one buffer; call sites are patched at the end), pass 2 emits.
 * Build: sh extapp/build_ce.sh cc.c   -> extapp/bin/cc.ce
 *
 * This file (cc_self.c) is the SELF-HOSTING variant of cc.c: with CC_HOST
 * defined MinGW builds it like cc.c (tests/host_shim.c); without it the
 * source only uses the subset cc itself compiles, so a stage-1 cc can
 * compile it again (the bootstrap ring).  Working buffers are heap-backed
 * through cc_alloc with small static fallbacks -- the budgets in the enum
 * below are sized for compiling cc_self.c, not small user programs.
 */

#ifdef CC_HOST
#include "ce_abi.h"

catos_api_t *__ce_api __attribute__((section(".ce_api"))) = (catos_api_t *)0;
#else
/* subset type shims: no stdint, no API struct, no attributes */
typedef unsigned int  uint32_t;
typedef unsigned char uint8_t;
typedef void catos_api_t;
catos_api_t *__ce_api = 0;
#endif
/* constants formerly #define-d */
enum {
    OB_MAX = 262144, CE_LOAD_BASE = 33554432, SRC_MAX = 262144,
    TOK_MAX = 60000,
    /* TOK_HEAP: how many tokens are actually requested from the heap.
     *
     * The self-hosting source draws NINE working sets from the per-task heap
     * (cc_alloc() below).  v2.92.9 raises the heap to 2.75 MiB
     * (USER_HEAP_MAX = 0x2C0000); usable arena payload is
     * USER_HEAP_MAX - heap reservation = 2,878,400 B.  i386
     * struct sizes: token_t 24 B, sym_t 124 B, stdef_t 3,116 B:
     *
     *   OB_MAX                        262,144  (256 KiB; was 192 KiB, +64 KiB
     *                                  for post-M1b syntax/image growth)
     *   SRC_MAX                        262,144  (256 KiB; source ~211 KB)
     *   g_pp scratch (SRC_MAX)         262,144  (ninth set, R8)
     *   TOK_HEAP * sizeof(token_t)   1,440,000  (60,000 * 24; source ~42.6K)
     *   DATA_MAX                      204,800  (200 KiB; string pool ~103 KB)
     *   SYM_MAX * sizeof(sym_t)       223,200  (1,800 * 124; v298-cc3 widened
     *                                  name 28 -> NAME_MAX 64)
     *   STRUCT_MAX * sizeof(stdef_t)   49,856  (16 * 3,116; member name 16 ->
     *                                  MEM_NAME 32)
     *   2 * REL_MAX * sizeof(int)      16,384  (2,048 * 2 * 4)
     *   2 * CALLMAX * sizeof(int)      24,576  (3,072 * 2 * 4; cc.c now >2K calls)
     *   PP_MAC_MAX * sizeof(pp_macro_t) 50,176  (128 * 392; v298-cc2, moved from .bss)
     *                                  ---------
     *                                 2,795,424  <= 2,878,400 (heap slack ~81 KiB)
     *
     * Static BSS reservations (zeroed by the loader, NOT drawn from the heap
     * arena above; booked here so the table closes against actual sizeof):
     *   CONST_MAX * sizeof(const_t)     6,528  (96 * 68; name[NAME_MAX] + int)
     *   TALIAS_MAX * sizeof(alias_t)    6,656  (64 * 104; v298-toolchain widened
     *                                  alias name TAG_MAX 32 -> NAME_MAX 64)
     *   LBL_MAX * NAME_MAX              3,072  (48 * 64; goto label flat names)
     *
     * The #include read/expand buffers (PP_INC_BUF, 64 KiB each) are drawn
     * per recursion frame and freed once the header is copied out, so they
     * are transient and do not count against the retained heap table above.
     *
     * TOK_HEAP equals the TOK_MAX compile-time ceiling; the token set has
     * ~17K slots of head-room instead of the old 1.4K.
     */
    TOK_HEAP = 60000,
    /* SYM_MAX: globals + every block-scoped local count; 1,800 leaves
     * several cuts of new locals legal (158,400 B from the heap slack). */
    SYM_MAX = 1800, LOC_MAX = 128, REL_MAX = 2048,
    CALLMAX = 3072, APIREF_MAX = 256, DREL_MAX = 64, STRUCT_MAX = 16,
    SMEM_MAX = 48, TAG_MAX = 32, TALIAS_MAX = 64, CONST_MAX = 96,
    NAME_MAX = 64,            /* symbol / typedef / enum identifier buffer */
    MEM_NAME = 32,            /* struct member name buffer (flat per member) */
    MAXDIM = 3,               /* array dimensions carried per symbol */
    MAXSTRIDE = 4,            /* MAXDIM+1: decayed-parameter stride chain */
    BRK_MAX = 64, LBL_MAX = 48,
    DATA_MAX = 204800
};

/* ---- runtime-initialised tables (brace init cannot take strings) ---- */
static char *g_punct[46];
static char *g_apin[65];   /* 64 slots + NULL sentinel */

static void init_tables(void) {
    g_punct[0] = "<<=";  g_punct[1] = ">>=";  g_punct[2] = "==";
    g_punct[3] = "!=";   g_punct[4] = "<=";   g_punct[5] = ">=";
    g_punct[6] = "&&";   g_punct[7] = "||";   g_punct[8] = "++";
    g_punct[9] = "--";   g_punct[10] = "+=";  g_punct[11] = "-=";
    g_punct[12] = "*=";  g_punct[13] = "/=";  g_punct[14] = "%=";
    g_punct[15] = "&=";  g_punct[16] = "|=";  g_punct[17] = "^=";
    g_punct[18] = "->";  g_punct[19] = "<<";  g_punct[20] = ">>";
    g_punct[21] = "(";   g_punct[22] = ")";   g_punct[23] = "{";
    g_punct[24] = "}";   g_punct[25] = "[";   g_punct[26] = "]";
    g_punct[27] = ";";   g_punct[28] = ",";   g_punct[29] = ".";
    g_punct[30] = "?";   g_punct[31] = ":";   g_punct[32] = "=";
    g_punct[33] = "+";   g_punct[34] = "-";   g_punct[35] = "*";
    g_punct[36] = "/";   g_punct[37] = "%";   g_punct[38] = "<";
    g_punct[39] = ">";   g_punct[40] = "!";   g_punct[41] = "~";
    g_punct[42] = "&";   g_punct[43] = "|";   g_punct[44] = "^";
    g_punct[45] = 0;

    g_apin[0] = "write";       g_apin[1] = "putc";      g_apin[2] = "cls";
    g_apin[3] = "readline";    g_apin[4] = "time_str";  g_apin[5] = "fs_ready";
    g_apin[6] = "ls";          g_apin[7] = "touch";     g_apin[8] = "mkdir";
    g_apin[9] = "cat";         g_apin[10] = "save";     g_apin[11] = "alloc";
    g_apin[12] = "free";       g_apin[13] = "exit";     g_apin[14] = "print_int";
    g_apin[15] = "print_hex";  g_apin[16] = "set_fg";   g_apin[17] = "delay";
    g_apin[18] = "atoi";       g_apin[19] = "strlen";   g_apin[20] = "strcmp";
    g_apin[21] = "strcpy";     g_apin[22] = "getch";    g_apin[23] = "file_exists";
    g_apin[24] = "fsize";      g_apin[25] = "net_init"; g_apin[26] = "net_up";
    g_apin[27] = "http_get";   g_apin[28] = "net_dns";  g_apin[29] = "net_udp_send";
    g_apin[30] = "net_udp_recv"; g_apin[31] = "net_ping"; g_apin[32] = "net_ip";
    g_apin[33] = "getuid";     g_apin[34] = "gettid";   g_apin[35] = "kill";
    g_apin[36] = "yield";      g_apin[37] = "hw_num";   g_apin[38] = "hw_str";
    g_apin[39] = "file_read";  g_apin[40] = "file_write";
    g_apin[41] = "file_delete"; g_apin[42] = "pipe_create";
    g_apin[43] = "pipe_write"; g_apin[44] = "pipe_read";
    g_apin[45] = "pipe_close"; g_apin[46] = "spawn";    g_apin[47] = "wait";
    /* v2.7..v2.10 (slots 49..56; slot 48 = brk stays unnamed here) */
    g_apin[48] = "brk";
    g_apin[49] = "display_mode"; g_apin[50] = "display_info";
    g_apin[51] = "set_style";  g_apin[52] = "set_style_rgb";
    g_apin[53] = "set_palette"; g_apin[54] = "palette";
    g_apin[55] = "mmap";       g_apin[56] = "munmap";
    /* v2.11 SB16 + v2.12 24bpp drawing (slots 57..63). */
    g_apin[57] = "snd_info";   g_apin[58] = "snd_play";
    g_apin[59] = "snd_stop";   g_apin[60] = "snd_tone";
    g_apin[61] = "gfx_info";   g_apin[62] = "gfx_rect";
    g_apin[63] = "gfx_blit";
}

/* zero n bytes through a char* (replaces ((unsigned char*)p)[i] = 0) */
static void memzero(char *p, int n) {
    int i;
    for (i = 0; i < n; i++) p[i] = 0;
}

/* ====================================================================
 * helpers
 * ================================================================== */
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void sncpy(char *d, const char *s, int n) {
    /* indexed form: the generic *p = v path has no type info and stores
     * dwords, which corrupts char buffers */
    int i = 0;
    while (i < n && s[i]) { d[i] = s[i]; i++; }
    d[i] = 0;
}
static int is_digit(int c) { return c >= '0' && c <= '9'; }
static int is_alpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int is_alnum(int c) { return is_alpha(c) || is_digit(c); }
static int is_space(int c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static int name_eqn(const char *a, const char *b, int nb);

static int  g_err;
static char g_msg[64];
static char g_fname[128];      /* input source file for diagnostics */
static int  g_ti;            /* current token index; declared here because err_set snapshots it */
static int  g_err_ti = -1;   /* token index at the moment the first error fired */
static void err_set(const char *m) {
    if (g_err) return;
    g_err = 1;
    g_err_ti = g_ti;
    sncpy(g_msg, m, (int)sizeof(g_msg) - 1);
}

/* ====================================================================
 * memory budget
 *
 * A CE program's address space puts the image and its bss inside ONE
 * 512 KiB window (USER_IMAGE_BASE .. USER_VSYSCALL), so every static byte
 * spent on buffers steals from the code budget.  The compiler's working
 * sets (source text, token stream, output image) are therefore taken
 * from the per-task heap via api->alloc(), which lives in a separate
 * 256 KiB window (USER_HEAP_BASE).  If the heap cannot serve a request we
 * fall back to the small static buffers so the compiler still runs on a
 * minimal kernel.
 *
 * The nine heap requests are reconciled with the 2 MiB budget by the
 * TOK_HEAP constant in the enum above; see its comment for the table.
 * ================================================================== */
/* Heap working-set sizes.  USER_HEAP_MAX is 2.75 MiB total (v2.92.9),
 * shared with anything else the compiler allocates; see the nine-set table
 * in the enum above. */
/* kernel loads the CE image at this base (include/ce.h CE_LOAD_BASE);
 * cc.c references it for absolute fixups so define it locally to stay
 * compilable against minimal headers. */
static uint8_t  g_ob_static[4096];
static uint32_t g_ob_cap = 8192;
static uint8_t *g_ob;             /* set to the fallback in ce_main */
static int g_iso646;               /* set when <iso646.h> is included */
static int g_align;                /* alignas/_Alignas required alignment for next decl */

/* Draw a working set from the heap, falling back to a static buffer.
 *
 * `fallback_cap` is the REAL capacity of `fallback` in BYTES.  It is
 * written to *cap when the heap request fails.
 *
 * Why that matters: the callers derive an element count from *cap
 * (g_tok_cap = cap / sizeof(token_t), and so on).  The old version
 * left *cap untouched on the failure path, so it stayed 0 and the
 * derived element count became 0 -- and the lexer then rejected EVERY
 * source with "source too complex" (0 >= 0 - 1).  A graceful fallback
 * must report the capacity it actually has.
 */
static void *cc_alloc(catos_api_t *api, uint32_t n, void *fallback,
                      uint32_t fallback_cap, uint32_t *cap) {
    void *p = api->alloc(n);
    if (p) { *cap = n; return p; }
    *cap = fallback_cap;
    return fallback;
}

/* ---- code output buffer (heap-backed, see cc_alloc) ---- */
static uint32_t g_olen;

static int g_ob_ovf;   /* R16: ob8 hit g_ob_cap (was silent) */
static void ob8(uint32_t v) {
    if (g_olen < g_ob_cap) g_ob[g_olen++] = (uint8_t)v; else g_ob_ovf = 1;
}
static void ob32(uint32_t v) { ob8(v); ob8(v >> 8); ob8(v >> 16); ob8(v >> 24); }
static uint32_t ob_at(void) { return g_olen; }
static void ob_patch(uint32_t at, uint32_t v) {
    if (at + 4 > g_olen) return;
    g_ob[at] = (uint8_t)v; g_ob[at+1] = (uint8_t)(v>>8);
    g_ob[at+2] = (uint8_t)(v>>16); g_ob[at+3] = (uint8_t)(v>>24);
}

/* ====================================================================
 * tokens
 * ================================================================== */
/* source text: heap preferred, small static fallback */
/* 256 KiB source buffer (v2.92.9; was 232 KiB).  Source is ~211 KB, so
 * this leaves ~45 KiB before the next self-hosting cut hits the cap.  NOTE:
 * keep this a separate block comment -- a multi-line comment trailing a
 * #define body breaks the self-hosted preprocessor. */
#define SRC_MAX (256 * 1024)
static char   g_src_static[8192];
static char  *g_src;              /* set to the fallback in ce_main */
static char   g_src_dir[64];      /* directory of argv[1] for "local" includes */
static uint32_t g_src_cap = 8192;
static uint32_t g_slen;
/* expanded-source buffer written by the preprocessor before tokenize() */
static char   g_pp_static[4096];
static char  *g_pp;
static uint32_t g_pp_cap = 8192;

enum { TK_EOF = 0, TK_ID, TK_NUM, TK_STR, TK_CHR, TK_PUNCT };

typedef struct { int kind, num, op, len, line; const char *sp; } token_t;
/* TOK_MAX (compile-time ceiling) and TOK_HEAP (heap-backed count) live in
 * the enum at the top of this file -- they used to be two separate
 * #defines here, which shadowed each other.  The heap-backed count is
 * TOK_HEAP; see the enum for the budget table. */
static token_t  g_tok_static[256];
static token_t *g_tok;            /* set to the fallback in ce_main */
static int      g_tok_cap = 512;
static int g_ntok;

/* The diagnostic used to print g_tok[g_ti] *after* the failing site had
 * already advanced g_ti (cc_program's "unsupported type" path does g_ti++
 * before returning), so the bracketed token was the one AFTER the real
 * offender -- e.g. "SRC_MAX [token: id 'typedef']" pointed at a typedef
 * that had nothing to do with the failure.  g_err_ti pins the true one. */
static token_t *err_tok(void) {
    int i = g_err_ti;
    if (i < 0 || i > g_ntok) i = g_ti;
    return &g_tok[i];
}

/* Unified diagnostic:
 *   cc: <file>:<line>: <message> [token: <seen>]
 *   | <one-line source snippet, width capped at 60>
 * `et` is the offending token (may be NULL when no token was captured). */
static void diag_emit(catos_api_t *api, token_t *et) {
    api->write("cc: ");
    api->write(g_fname);
    api->write(":");
    if (et) api->print_int(et->line); else api->write("0");
    api->write(": ");
    api->write(g_msg);
    api->write(" [token: ");
    if (!et) {
        api->write("none");
    } else if (et->kind == TK_ID) {
        char tmp[64]; int n = et->len; if (n > 62) n = 62;
        int q; for (q = 0; q < n; q++) tmp[q] = et->sp[q]; tmp[n] = 0;
        api->write("id '"); api->write(tmp); api->write("'");
    } else if (et->kind == TK_PUNCT) {
        api->write("punct "); api->write(g_punct[et->op]);
    } else {
        api->write("kind "); api->print_int(et->kind);
    }
    api->write("]\n");
    if (et && et->sp && g_src) {
        const char *s = et->sp;
        const char *a = s;
        while (a > g_src && a[-1] != '\n') a--;
        const char *b = s;
        while (*b && *b != '\n') b++;
        char line[64]; int w = 0; const char *q;
        for (q = a; q < b && w < 60; q++) line[w++] = *q;
        line[w] = 0;
        api->write("  | "); api->write(line); api->write("\n");
    }
}

/* g_punct moved to the runtime-initialised g_punct[] above */
/* token op == index into g_punct; stable names for code */
enum {
    OP_SHLASG = 0, OP_SHRASG, OP_EQ, OP_NE, OP_LE, OP_GE, OP_ANDAND, OP_OROR,
    OP_INC, OP_DEC, OP_PLUSASG, OP_MINUSASG, OP_MULASG, OP_DIVASG, OP_MODASG,
    OP_ANDASG, OP_ORASG, OP_XORASG, OP_ARROW, OP_SHL, OP_SHR,
    OP_LP, OP_RP, OP_LB, OP_RB, OP_LSB, OP_RSB, OP_SEMI, OP_COMMA, OP_DOT,
    OP_QMARK, OP_COLON, OP_ASG, OP_PLUS, OP_MINUS, OP_STAR, OP_SLASH,
    OP_PERCENT, OP_LT, OP_GT, OP_NOT, OP_TILDE, OP_AMP, OP_PIPE, OP_CARET
};

static int tok_op(void) { return g_tok[g_ti].op; }
static int at_op(int op) { return g_tok[g_ti].kind == TK_PUNCT && g_tok[g_ti].op == op; }
static int accept_op(int op) { if (at_op(op)) { g_ti++; return 1; } return 0; }
static token_t *cur(void) { return &g_tok[g_ti]; }
static token_t *peek(int n) { int i = g_ti + n; if (i > g_ntok) i = g_ntok; return &g_tok[i]; }
static int peek_op(int n, int op) { token_t *t = peek(n); return t->kind == TK_PUNCT && t->op == op; }
static int t_eq(token_t *t, const char *kw) {
    int n = slen(kw);
    if (t->kind != TK_ID || t->len != n) return 0;
    for (int i = 0; i < n; i++) if (t->sp[i] != kw[i]) return 0;
    return 1;
}
static int at_kw(const char *kw) { return t_eq(cur(), kw); }
static int accept_kw(const char *kw) { if (at_kw(kw)) { g_ti++; return 1; } return 0; }

/* iso646.h alternative spellings -> standard punct op, resolved at the lexer
 * (the header can't rely on macro expansion in this first cut).  `and`/`or`/
 * `not` are not otherwise reserved.  Returns -1 when not an alias. */
static int iso_alias_op(const char *s, int len) {
    if (!g_iso646) return -1;
    if (name_eqn("and", s, len)) return OP_ANDAND;
    if (name_eqn("or", s, len)) return OP_OROR;
    if (name_eqn("not", s, len)) return OP_NOT;
    if (name_eqn("and_eq", s, len)) return OP_ANDASG;
    if (name_eqn("or_eq", s, len)) return OP_ORASG;
    if (name_eqn("xor_eq", s, len)) return OP_XORASG;
    if (name_eqn("not_eq", s, len)) return OP_NE;
    if (name_eqn("bitand", s, len)) return OP_AMP;
    if (name_eqn("bitor", s, len)) return OP_PIPE;
    if (name_eqn("xor", s, len)) return OP_CARET;
    if (name_eqn("compl", s, len)) return OP_TILDE;
    return -1;
}

/* ====================================================================
 * M1b: floating-literal folding (integer-only, 32-bit safe)
 *
 * cc compiles itself, so the literal parser may not use the host FPU or
 * 64-bit integers: values are kept as four 16-bit limbs (non-negative
 * ints) so every intermediate stays inside the signed 32-bit range cc
 * supports.  A 59-bit mantissa (6 guard bits) with round-half-up at each
 * step keeps typical constants within ~1 ulp; final conversion rounds to
 * nearest-even.
 * ================================================================== */
static int fp_sign(void) { return -2147483647 - 1; }   /* 0x80000000 bit pattern */

static void m64_zero(int *m) { m[0]=0; m[1]=0; m[2]=0; m[3]=0; }
static int m64_bitlen(int *m) {
    int i;
    for (i = 3; i >= 0; i--) {
        if (m[i]) { int b = 0, v = m[i]; while (v) { b++; v >>= 1; } return i * 16 + b; }
    }
    return 0;
}
static void m64_mul(int *m, int k) {
    int i, carry = 0;
    for (i = 0; i < 4; i++) { int t = m[i] * k + carry; m[i] = t & 0xFFFF; carry = t >> 16; }
}
static void m64_add(int *m, int v) {
    int i, carry = v;
    for (i = 0; i < 4 && carry; i++) { int t = m[i] + carry; m[i] = t & 0xFFFF; carry = t >> 16; }
}
static void m64_shl(int *m, int s) {
    int i, q;
    if (s <= 0) return;
    q = s >> 4;
    if (q >= 4) { m[0] = 0; m[1] = 0; m[2] = 0; m[3] = 0; return; }
    if (q > 0) {
        for (i = 3; i >= q; i--) m[i] = m[i-q];
        for (i = 0; i < q; i++) m[i] = 0;
        s = s & 15;
    }
    if (!s) return;
    for (i = 3; i >= 0; i--) {
        int lo = (i > 0) ? m[i-1] : 0, hi = m[i];
        m[i] = ((hi << s) | (lo >> (16 - s))) & 0xFFFF;
    }
}
static void m64_shr(int *m, int s) {
    int i, q, r, rb = 0;
    if (s <= 0) return;
    if (s - 1 < 64) rb = (m[(s - 1) >> 4] >> ((s - 1) & 15)) & 1;
    q = s >> 4; r = s & 15;
    if (q >= 4) { m[0] = 0; m[1] = 0; m[2] = 0; m[3] = 0; return; }
    if (q > 0) {
        for (i = 0; i < 4 - q; i++) m[i] = m[i+q];
        for (i = 4 - q; i < 4; i++) m[i] = 0;
    }
    if (r > 0) {
        for (i = 0; i < 4; i++) {
            int lo = m[i], hi = (i + 1 < 4) ? m[i+1] : 0;
            m[i] = ((lo >> r) | ((hi & ((1 << r) - 1)) << (16 - r))) & 0xFFFF;
        }
    }
    if (rb) m64_add(m, 1);
}
static void m64_div10(int *m) {
    int i, rem = 0;
    for (i = 3; i >= 0; i--) { int cur = rem * 65536 + m[i]; m[i] = cur / 10; rem = cur % 10; }
}
static int fp_hi_from_m(int *m) { return m[2] | (m[3] << 16); }
static int fp_lo_from_m(int *m) { return m[0] | (m[1] << 16); }

/* decimal text -> IEEE-754 binary64 bits (lo, hi) */
static void fp_parse_double(const char *sp, int len, int *olo, int *ohi) {
    int m[4], i = 0, e10 = 0, frac = 0, dot = 0, neg = 0, ndig = 0;
    int nd_int = 0, first_sig = -1, dexp;
    m64_zero(m);
    if (i < len && (sp[i] == '+' || sp[i] == '-')) { neg = (sp[i] == '-'); i++; }
    for (; i < len; i++) {
        char c = sp[i];
        if (c == '.') { dot = 1; continue; }
        if (c == 'e' || c == 'E') break;
        if (c < '0' || c > '9') break;
        if (dot) frac++; else nd_int++;
        if (first_sig < 0 && c != '0') first_sig = nd_int + frac - 1;
        if (ndig < 19) { m64_mul(m, 10); m64_add(m, c - '0'); ndig++; }
        else e10++;
    }
    e10 -= frac;
    dexp = nd_int - 1 - first_sig;
    if (first_sig < 0) dexp = 0;
    if (i < len && (sp[i] == 'e' || sp[i] == 'E')) {
        int es = 1, ev = 0;
        i++;
        if (i < len && (sp[i] == '+' || sp[i] == '-')) { if (sp[i] == '-') es = -1; i++; }
        while (i < len && sp[i] >= '0' && sp[i] <= '9') {
            if (ev < 9999) ev = ev * 10 + (sp[i] - '0');
            i++;
        }
        e10 += es * ev;
        dexp += es * ev;
    }
    if (m64_bitlen(m) == 0) { *olo = 0; *ohi = neg ? fp_sign() : 0; return; }
    if (e10 > 400) { *olo = 0; *ohi = 0x7FF00000 | (neg ? fp_sign() : 0); return; }
    if (e10 < -400) { *olo = 0; *ohi = neg ? fp_sign() : 0; return; }
    {
        int p = m64_bitlen(m), sh = 59 - p, e, E, s;
        if (sh > 0) m64_shl(m, sh);
        else if (sh < 0) m64_shr(m, -sh);
        e = -sh;                                  /* value = m * 2^e, m in [2^58, 2^59) */
        if (e10 > 0) {
            for (i = 0; i < e10; i++) {
                m64_mul(m, 10);
                s = m64_bitlen(m) - 59;
                if (s > 0) { m64_shr(m, s); e += s; }
                if (m64_bitlen(m) >= 60) { m64_shr(m, 1); e++; }
            }
        } else if (e10 < 0) {
            for (i = 0; i < -e10; i++) {
                m64_mul(m, 8); m64_add(m, 5); m64_div10(m);
                e -= 3;
                while (m64_bitlen(m) < 59) { m64_shl(m, 1); e--; }
                if (m64_bitlen(m) >= 60) { m64_shr(m, 1); e++; }
            }
        }
        s = m64_bitlen(m) - 53;
        if (s > 0) { m64_shr(m, s); e += s; }
        if (m64_bitlen(m) > 53) { m64_shr(m, 1); e++; }
        E = e + 52 + 1023;
        {
            int rhi = fp_hi_from_m(m), rlo = fp_lo_from_m(m), hi, lo;
            if (E >= 2047) {
                /* clamp near-threshold literals to DBL_MAX: accumulated
                 * guard-bit rounding can push 1.797...e308 one ulp over */
                if (dexp <= 308) { hi = 0x7FEFFFFF; lo = -1; }
                else { hi = 0x7FF00000; lo = 0; }
            }
            else if (E <= 0) {
                int sh2 = 1 - E;
                if (sh2 >= 54) { hi = 0; lo = 0; }
                else {
                    m64_shr(m, sh2);
                    rhi = fp_hi_from_m(m); rlo = fp_lo_from_m(m);
                    if (rhi >= (1 << 20)) { E = 1; rhi = 0; rlo = 0; }
                    else E = 0;
                    hi = (E << 20) | (rhi & 0xFFFFF);
                    lo = rlo;
                }
            } else {
                hi = (E << 20) | (rhi & 0xFFFFF);
                lo = rlo;
            }
            if (neg) hi = hi | fp_sign();
            *olo = lo; *ohi = hi;
        }
    }
}

/* double bits -> float bits (round to nearest even; tiny values flush to 0) */
static int f64_to_f32(int hi, int lo) {
    int sign = hi & fp_sign();
    int h = hi & 0x7FFFFFFF;
    int e = h >> 20;
    int m, rb, sticky, E;
    if (e == 0x7FF) return sign | 0x7F800000 | ((h & 0xFFFFF) || lo ? 0x400000 : 0);
    if (e == 0) return sign;
    m = ((h & 0xFFFFF) << 3) | ((lo >> 29) & 7);
    rb = (lo >> 28) & 1;
    sticky = (lo & 0x0FFFFFFF) != 0;
    E = e - 1023 + 127;
    if (E >= 255) return sign | 0x7F800000;
    if (E <= 0) {
        /* subnormal (or rounds up to the smallest normal): shift the 53-bit
         * significand right by 30-E with round-half-up on 16-bit limbs */
        int mm[4], sh = 30 - E, full_hi = (1 << 20) | (h & 0xFFFFF), F;
        if (sh >= 54) return sign;
        mm[0] = lo & 0xFFFF; mm[1] = (lo >> 16) & 0xFFFF;
        mm[2] = full_hi & 0xFFFF; mm[3] = (full_hi >> 16) & 0xFFFF;
        m64_shr(mm, sh);
        F = mm[0] | (mm[1] << 16);
        if (F >= (1 << 23)) return sign | (1 << 23);
        return sign | F;
    }
    if (rb && (sticky || (m & 1))) m++;
    if (m >= (1 << 23)) { m = 0; E++; if (E >= 255) return sign | 0x7F800000; }
    return sign | (E << 23) | m;
}

/* float bits -> double bits */
static void f32_to_f64(int f, int *olo, int *ohi) {
    int sign = f & fp_sign();
    int e = (f >> 23) & 0xFF;
    int m = f & 0x7FFFFF;
    if (e == 0xFF) { *ohi = sign | 0x7FF00000 | (m ? 0x80000 : 0); *olo = 0; return; }
    if (e == 0) {
        int ex = -126;
        if (m == 0) { *ohi = sign; *olo = 0; return; }
        while (!(m & 0x800000)) { m <<= 1; ex--; }
        m = m & 0x7FFFFF;
        *ohi = sign | ((ex + 1023) << 20) | (m >> 3);
        *olo = (m & 7) << 29;
        return;
    }
    *ohi = sign | ((e - 127 + 1023) << 20) | (m >> 3);
    *olo = (m & 7) << 29;
}

/* fold one TK_NUM floating token (t->op: 1=float, 2=double) to bits */
static void fp_tok_bits(token_t *t, int *olo, int *ohi) {
    int dlo, dhi;
    fp_parse_double(t->sp, t->len, &dlo, &dhi);
    if (t->op == 1) { *olo = f64_to_f32(dhi, dlo); *ohi = 0; }
    else { *olo = dlo; *ohi = dhi; }
}

static int fp_is_tok(token_t *t) { return t->kind == TK_NUM && t->op >= 1 && t->op <= 2; }

/* constant floating initialiser at the cursor (optional unary minus), folded
 * to the requested floating kind (want: 1=float, 2=double).  Returns 1 and
 * writes little-endian bits; advances the cursor on success. */
static int fp_const_at(int want, int *olo, int *ohi) {
    int neg = 0, lo, hi, kind;
    if (at_op(OP_MINUS) && fp_is_tok(peek(1))) { neg = 1; g_ti++; }
    if (!fp_is_tok(cur())) return 0;
    kind = cur()->op;
    fp_tok_bits(cur(), &lo, &hi);
    g_ti++;
    if (want == 1 && kind == 2) lo = f64_to_f32(hi, lo);
    else if (want == 2 && kind == 1) { int tl, th; f32_to_f64(lo, &tl, &th); lo = tl; hi = th; }
    if (want == 1) { if (neg) lo = lo | fp_sign(); *olo = lo; *ohi = 0; }
    else { if (neg) hi = hi | fp_sign(); *olo = lo; *ohi = hi; }
    return 1;
}

/* P1: fold a signed 32-bit integer constant into IEEE bits (want 1=float,
 * 2=double) at compile time, so global `double g = 5;` and
 * `double a[2] = {1, 2};` match the local initialiser semantics.  Pure
 * 32-bit integer arithmetic: magnitude -> 4x16-bit limbs, normalise to a
 * 53-bit mantissa, then round to float through f64_to_f32. */
static void fp_int_bits(int v, int want, int *olo, int *ohi) {
    int m[4], sign = 0, k, lo, hi;
    uint32_t mag;
    if (v < 0) { sign = 1; mag = (uint32_t)(-v); }
    else mag = (uint32_t)v;
    if (mag == 0) { *olo = 0; *ohi = 0; return; }
    m[0] = (int)(mag & 0xFFFFu);
    m[1] = (int)((mag >> 16) & 0xFFFFu);
    m[2] = 0; m[3] = 0;
    k = m64_bitlen(m);                 /* 1..32 significant bits */
    m64_shl(m, 53 - k);                /* leading bit -> bit 52 (implicit) */
    lo = m[0] | (m[1] << 16);
    hi = (m[2] | ((m[3] & 0xF) << 16)) & 0xFFFFF;
    hi = hi | ((1023 + k - 1) << 20);
    if (sign) hi = hi | fp_sign();
    if (want == 1) { *olo = f64_to_f32(hi, lo); *ohi = 0; }
    else { *olo = lo; *ohi = hi; }
}

static int g_cond_depth, g_cond_skip;   /* #ifdef state for the lexer */

static int tokenize(void) {
    uint32_t i = 0;
    int line = 1;
    g_ntok = 0;
    while (i < g_slen) {
        int c = g_src[i];
        if (c == '\n') { line++; i++; continue; }
        if (c == '#') {
            /* minimal conditional compilation (stage 4): #ifdef NAME /
             * #else / #endif select which lines reach the parser.  The
             * self-hosted build never defines CC_HOST, so host-only
             * blocks disappear.  Every '#' line is skipped as text. */
            i++;
            while (i < g_slen && (g_src[i] == ' ' || g_src[i] == '\t')) i++;
            int dw = i;
            while (dw < g_slen && is_alnum(g_src[dw])) dw++;
            int dl = (int)(dw - i);
            if (dl == 5 && g_src[i]=='i' && g_src[i+1]=='f' && g_src[i+2]=='d' &&
                g_src[i+3]=='e' && g_src[i+4]=='f') {
                g_cond_depth++;
                if (!g_cond_skip) g_cond_skip = 1;   /* CC_HOST: undefined here */
            } else if (dl == 4 && g_src[i]=='e' && g_src[i+1]=='l' &&
                       g_src[i+2]=='s' && g_src[i+3]=='e') {
                if (g_cond_depth == 1) g_cond_skip = !g_cond_skip;
            } else if (dl == 5 && g_src[i]=='e' && g_src[i+1]=='n' &&
                       g_src[i+2]=='d' && g_src[i+3]=='i' && g_src[i+4]=='f') {
                if (g_cond_depth) { g_cond_depth--; if (!g_cond_depth) g_cond_skip = 0; }
            }
            while (i < g_slen && g_src[i] != '\n') i++;
            continue;
        }
        if (g_cond_skip) {                        /* inside a false branch */
            while (i < g_slen && g_src[i] != '\n') i++;
            continue;
        }
        if (is_space(c)) { i++; continue; }
        if (c == '/' && i + 1 < g_slen && g_src[i+1] == '/') {
            while (i < g_slen && g_src[i] != '\n') i++;
            continue;
        }
        if (c == '/' && i + 1 < g_slen && g_src[i+1] == '*') {
            i += 2;
            while (i + 1 < g_slen && !(g_src[i] == '*' && g_src[i+1] == '/')) {
                if (g_src[i] == '\n') line++;
                i++;
            }
            i += 2;
            continue;
        }
        if (g_ntok >= g_tok_cap - 1) { err_set("source too complex"); return 0; }
        token_t *t = &g_tok[g_ntok];
        t->line = line; t->len = 0; t->num = 0; t->op = -1;
        if (is_alpha(c)) {
            uint32_t s = i;
            while (i < g_slen && is_alnum(g_src[i])) i++;
            t->kind = TK_ID; t->sp = &g_src[s]; t->len = (int)(i - s);
            int ao = iso_alias_op(g_src + s, t->len);
            if (ao >= 0) { t->kind = TK_PUNCT; t->op = ao; }
            g_ntok++; continue;
        }
        if (is_digit(c) || (c == '.' && i + 1 < g_slen && is_digit((unsigned char)g_src[i+1]))) {
            /* M1b: real floating literals.  A number token with a `.`, an
             * exponent e/E or an f/F suffix is a floating constant; `op`
             * carries the kind (1=float, 2=double), `sp/len` keep the raw
             * text so fp_parse_lit() can fold it to IEEE-754 bits. */
            uint32_t s0 = i;
            int v = 0, isfp = 0, isf = 0, isuns = 0;
            if (c == '0' && i + 1 < g_slen && (g_src[i+1] == 'x' || g_src[i+1] == 'X')) {
                i += 2;
                for (;;) {
                    int d = g_src[i], nv = -1;
                    if (i >= g_slen) break;
                    if (d >= '0' && d <= '9') nv = d - '0';
                    else if (d >= 'a' && d <= 'f') nv = d - 'a' + 10;
                    else if (d >= 'A' && d <= 'F') nv = d - 'A' + 10;
                    if (nv < 0) break;
                    v = v * 16 + nv; i++;
                }
            } else {
                if (c == '.') { isfp = 1; i++; }
                else {
                    while (i < g_slen && is_digit((unsigned char)g_src[i]))
                        v = v * 10 + (g_src[i++] - '0');
                    if (i < g_slen && g_src[i] == '.') { isfp = 1; i++; }
                }
                while (i < g_slen && is_digit((unsigned char)g_src[i])) i++;
                if (i < g_slen && (g_src[i] == 'e' || g_src[i] == 'E')) {
                    uint32_t j = i + 1;
                    if (j < g_slen && (g_src[j] == '+' || g_src[j] == '-')) j++;
                    if (j < g_slen && is_digit((unsigned char)g_src[j])) {
                        isfp = 1; i = j;
                        while (i < g_slen && is_digit((unsigned char)g_src[i])) i++;
                    }
                }
            }
            /* integer/float suffixes: 15u, 100L, 1.0f ... */
            while (i < g_slen && (g_src[i] == 'u' || g_src[i] == 'U' ||
                                  g_src[i] == 'l' || g_src[i] == 'L' ||
                                  g_src[i] == 'f' || g_src[i] == 'F')) {
                if (g_src[i] == 'f' || g_src[i] == 'F') { isfp = 1; isf = 1; }
                if (g_src[i] == 'u' || g_src[i] == 'U') isuns = 1;
                i++;
            }
            t->kind = TK_NUM; t->num = v;
            t->sp = &g_src[s0]; t->len = (int)(i - s0);
            /* integer token op: -1 signed, -2 unsigned suffix (U/u) */
            t->op = isfp ? (isf ? 1 : 2) : (isuns ? -2 : -1);
            g_ntok++; continue;
        }
        if (c == '\'') {
            int v = 0;
            i++;
            if (i < g_slen && g_src[i] == '\\') {
                i++;
                int e = g_src[i++];
                switch (e) {
                case 'n': v = '\n'; break;
                case 't': v = '\t'; break;
                case 'r': v = '\r'; break;
                case '0': v = 0; break;
                case '\\': v = '\\'; break;
                case '\'': v = '\''; break;
                default: v = e; break;
                }
            } else if (i < g_slen) v = (unsigned char)g_src[i++];
            while (i < g_slen && g_src[i] != '\'') i++;
            if (i < g_slen) i++;
            t->kind = TK_CHR; t->num = v; g_ntok++; continue;
        }
        if (c == '"') {
            uint32_t s = ++i;
            /* C89 3.1.4: adjacent string literals concatenate.  The gap
             * between them is overwritten with '"' so that str_decode() (which
             * drops quote bytes) sees one continuous body; only the bytes
             * inside the merged token are touched, no earlier token points
             * there. */
            for (;;) {
                uint32_t j;
                while (i < g_slen && g_src[i] != '"') {
                    if (g_src[i] == '\\' && i + 1 < g_slen) i++;
                    i++;
                }
                if (i >= g_slen) break;
                for (j = i + 1; j < g_slen && g_src[j] != '"' &&
                     (g_src[j] == ' ' || g_src[j] == '\t' || g_src[j] == '\n' ||
                      g_src[j] == '\r'); j++) ;
                if (j >= g_slen || g_src[j] != '"') break;
                while (++i < j) g_src[i] = '"';
                i = j + 1;
            }
            t->kind = TK_STR; t->sp = &g_src[s]; t->len = (int)(i - s);
            if (i < g_slen) i++;
            g_ntok++; continue;
        }
        {
            int best = -1, bn = 0;
            for (int n = 3; n >= 1; n--) {
                if (i + (uint32_t)n > g_slen) continue;
                for (int k = 0; g_punct[k]; k++) {
                    int L = slen(g_punct[k]);
                    if (L != n) continue;
                    int m = 0;
                    while (m < n && g_punct[k][m] == g_src[i + m]) m++;
                    if (m == n) { best = k; bn = n; break; }
                }
                if (best >= 0) break;
            }
            if (best < 0) { err_set("bad character"); return 0; }
            t->kind = TK_PUNCT; t->op = best; t->len = bn;
            i += bn; g_ntok++; continue;
        }
    }
    g_tok[g_ntok].kind = TK_EOF;
    g_tok[g_ntok].op = -1;
    g_tok[g_ntok].num = 0;
    g_tok[g_ntok].len = 0;
    g_tok[g_ntok].sp = &g_src[g_slen];
    g_tok[g_ntok].line = line;
    return 1;
}

/* ====================================================================
 * preprocessor (B3 batch 2): object-like macros, conditional compilation,
 * #include.  A text pre-pass over g_src runs BEFORE tokenize(): it resolves
 * directives and expands object macros, so the existing lexer/parser only see
 * plain C.  Function-like macros are expanded by argument substitution plus
 * one rescan (stringize `#x` supported); token pasting `##` is recognised and
 * explicitly reported unsupported -- never silently swallowed.
 * ================================================================== */
#define PP_MAC_MAX 128
#define PP_MAC_FALLBACK 16
#define PP_INC_MAX 16
#define PP_INC_DEPTH 8
#define PP_NAME 32
#define PP_REPL 160
#define PP_PARAM_MAX 8      /* parameters per function-like macro          */
#define PP_PARAM_LEN 24     /* stored FLAT: struct members cannot be 2-D   */
#define PP_EXP 384          /* one expansion / argument-substitution body  */
#define PP_PN 192           /* PP_PARAM_MAX * PP_PARAM_LEN, spelled out     */
#define PP_TMPBUF 385       /* PP_EXP + 1; array dims cannot be expressions */
#define PP_INC_BUF (64 * 1024)  /* #include file + processed scratch, heap-backed */

typedef struct {
    char name[PP_NAME];
    char repl[PP_REPL];
    char pn[PP_PN];
    int  fn;        /* 1 = function-like: pn[0..argc-1] hold the names   */
    int  argc;
} pp_macro_t;
static pp_macro_t g_mac_static[PP_MAC_FALLBACK];
static pp_macro_t *g_mac;
static int g_nmac, g_mac_cap;
static char g_inc_buf_static[4096];
static uint32_t g_inc_buf_cap;
static char g_inc_out_static[4096];
static uint32_t g_inc_out_cap;

static char g_inc_vis[PP_INC_MAX][128];
static int g_nvis;

typedef struct { int skip; int taken; } pp_cond_t;
static pp_cond_t g_pcond[16];
static int g_pcdepth;

static pp_macro_t *pp_mac_find(const char *n, int len) {
    int i;
    for (i = 0; i < g_nmac; i++)
        if (name_eqn(g_mac[i].name, n, len)) return &g_mac[i];
    return 0;
}

static int pp_ident(int c) { return is_alnum(c) || c == '_'; }

static int pp_cmp(const char *a, const char *b, int n) {
    int i;
    for (i = 0; i < n; i++) if (a[i] != b[i]) return 1;
    return 0;
}

static int pp_is_dir(const char *in, int ds, int dl, const char *name) {
    return dl == (int)slen(name) && !pp_cmp(in + ds, name, dl);
}

static int pp_cond_skip(void) {
    int i;
    for (i = 0; i < g_pcdepth; i++) if (g_pcond[i].skip) return 1;
    return 0;
}

/* ---- integer constant expression evaluator (for #if / #elif) ---- */
typedef struct { const char *s; int n; int i; } pp_lex_t;

static int pp_e_or(pp_lex_t *L);
static int pp_e_and(pp_lex_t *L);
static int pp_e_bor(pp_lex_t *L);
static int pp_e_bxor(pp_lex_t *L);
static int pp_e_band(pp_lex_t *L);
static int pp_e_eq(pp_lex_t *L);
static int pp_e_rel(pp_lex_t *L);
static int pp_e_shift(pp_lex_t *L);
static int pp_e_add(pp_lex_t *L);
static int pp_e_mul(pp_lex_t *L);
static int pp_e_unary(pp_lex_t *L);
static int pp_e_primary(pp_lex_t *L);

static void pp_lx_skip(pp_lex_t *L) {
    while (L->i < L->n && (L->s[L->i] == ' ' || L->s[L->i] == '\t')) L->i++;
}

static int pp_e_or(pp_lex_t *L) {
    int v = pp_e_and(L);
    for (;;) { pp_lx_skip(L);
        if (L->i+1 < L->n && L->s[L->i]=='|' && L->s[L->i+1]=='|') { L->i+=2; int r=pp_e_and(L); v=v||r; }
        else break; }
    return v;
}
static int pp_e_and(pp_lex_t *L) {
    int v = pp_e_bor(L);
    for (;;) { pp_lx_skip(L);
        if (L->i+1 < L->n && L->s[L->i]=='&' && L->s[L->i+1]=='&') { L->i+=2; int r=pp_e_bor(L); v=v&&r; }
        else break; }
    return v;
}
static int pp_e_bor(pp_lex_t *L) {
    int v = pp_e_bxor(L);
    for (;;) { pp_lx_skip(L); if (L->s[L->i]=='|') { L->i++; v|=pp_e_bxor(L); } else break; }
    return v;
}
static int pp_e_bxor(pp_lex_t *L) {
    int v = pp_e_band(L);
    for (;;) { pp_lx_skip(L); if (L->s[L->i]=='^') { L->i++; v^=pp_e_band(L); } else break; }
    return v;
}
static int pp_e_band(pp_lex_t *L) {
    int v = pp_e_eq(L);
    for (;;) { pp_lx_skip(L); if (L->s[L->i]=='&') { L->i++; v&=pp_e_eq(L); } else break; }
    return v;
}
static int pp_e_eq(pp_lex_t *L) {
    int v = pp_e_rel(L);
    for (;;) { pp_lx_skip(L);
        if (L->i+1<L->n && L->s[L->i]=='=' && L->s[L->i+1]=='=') { L->i+=2; int r=pp_e_rel(L); v=(v==r); }
        else if (L->i+1<L->n && L->s[L->i]=='!' && L->s[L->i+1]=='=') { L->i+=2; int r=pp_e_rel(L); v=(v!=r); }
        else break; }
    return v;
}
static int pp_e_rel(pp_lex_t *L) {
    int v = pp_e_shift(L);
    for (;;) { pp_lx_skip(L);
        if (L->i+1<L->n && L->s[L->i]=='<' && L->s[L->i+1]=='=') { L->i+=2; int r=pp_e_shift(L); v=(v<=r); }
        else if (L->i+1<L->n && L->s[L->i]=='>' && L->s[L->i+1]=='=') { L->i+=2; int r=pp_e_shift(L); v=(v>=r); }
        else if (L->s[L->i]=='<') { L->i++; int r=pp_e_shift(L); v=(v<r); }
        else if (L->s[L->i]=='>') { L->i++; int r=pp_e_shift(L); v=(v>r); }
        else break; }
    return v;
}
static int pp_e_shift(pp_lex_t *L) {
    int v = pp_e_add(L);
    for (;;) { pp_lx_skip(L);
        if (L->i+1<L->n && L->s[L->i]=='<' && L->s[L->i+1]=='<') { L->i+=2; int r=pp_e_add(L); v<<=r; }
        else if (L->i+1<L->n && L->s[L->i]=='>' && L->s[L->i+1]=='>') { L->i+=2; int r=pp_e_add(L); v>>=r; }
        else break; }
    return v;
}
static int pp_e_add(pp_lex_t *L) {
    int v = pp_e_mul(L);
    for (;;) { pp_lx_skip(L);
        if (L->s[L->i]=='+') { L->i++; v+=pp_e_mul(L); }
        else if (L->s[L->i]=='-') { L->i++; v-=pp_e_mul(L); }
        else break; }
    return v;
}
static int pp_e_mul(pp_lex_t *L) {
    int v = pp_e_unary(L);
    for (;;) { pp_lx_skip(L);
        if (L->s[L->i]=='*') { L->i++; v*=pp_e_unary(L); }
        else if (L->s[L->i]=='/') { L->i++; int r=pp_e_unary(L); v = r? v/r : 0; }
        else if (L->s[L->i]=='%') { L->i++; int r=pp_e_unary(L); v = r? v%r : 0; }
        else break; }
    return v;
}
static int pp_e_unary(pp_lex_t *L) {
    pp_lx_skip(L);
    if (L->s[L->i]=='-') { L->i++; return -pp_e_unary(L); }
    if (L->s[L->i]=='!') { L->i++; return !pp_e_unary(L); }
    if (L->s[L->i]=='~') { L->i++; return ~pp_e_unary(L); }
    return pp_e_primary(L);
}
static int pp_e_primary(pp_lex_t *L) {
    pp_lx_skip(L);
    if (L->s[L->i]=='(') { L->i++; int v=pp_e_or(L); pp_lx_skip(L); if (L->s[L->i]==')') L->i++; return v; }
    if (is_digit((unsigned char)L->s[L->i])) {
        int v=0;
        if (L->s[L->i]=='0' && L->i+1<L->n && (L->s[L->i+1]=='x'||L->s[L->i+1]=='X')) {
            L->i+=2;
            while (L->i<L->n) {
                char d=L->s[L->i]; int nv=-1;
                if(d>='0'&&d<='9') nv=d-'0';
                else if(d>='a'&&d<='f') nv=d-'a'+10;
                else if(d>='A'&&d<='F') nv=d-'A'+10;
                if(nv<0) break; v=v*16+nv; L->i++;
            }
        } else {
            while (L->i<L->n && is_digit((unsigned char)L->s[L->i])) v=v*10+(L->s[L->i++]-'0');
        }
        return v;
    }
    if (pp_ident(L->s[L->i])) {
        int s=L->i;
        while (L->i<L->n && pp_ident(L->s[L->i])) L->i++;
        int nl=L->i-s;
        if (nl==7 && !pp_cmp(L->s+s,"defined",7)) {
            pp_lx_skip(L);
            int par=0;
            if (L->s[L->i]=='(') { par=1; L->i++; pp_lx_skip(L); }
            int xs=L->i; while (L->i<L->n && pp_ident(L->s[L->i])) L->i++;
            char nm[PP_NAME]; int q, l2=L->i-xs; if(l2>PP_NAME-1)l2=PP_NAME-1;
            for(q=0;q<l2;q++) nm[q]=L->s[xs+q]; nm[l2]=0;
            if (par && L->s[L->i]==')') L->i++;
            return pp_mac_find(nm,l2) ? 1 : 0;
        }
        pp_macro_t *m = pp_mac_find(L->s+s, nl);
        if (m && !m->fn) {
            pp_lex_t R; R.s=m->repl; R.n=slen(m->repl); R.i=0;
            return pp_e_or(&R);
        }
        return 0;   /* undeclared identifier -> 0 */
    }
    return 0;
}

static int pp_eval(const char *expr) {
    pp_lex_t L; L.s=expr; L.n=slen(expr); L.i=0;
    return pp_e_or(&L) ? 1 : 0;
}

/* ---- file helpers ---- */
static int pp_load_file(catos_api_t *api, const char *path, char *buf, int cap) {
    int n=0, got;
    for (;;) {
        int want=cap-1-n;
        if (want<=0) break;
        if (want>cap) want=cap;
        got=api->file_read(path, buf+n, want, n);
        if (got<0) return n>0 ? n : -1;
        if (got==0) break;
        n+=got;
        if (got<want) break;
    }
    return n;
}

static int pp_resolve(catos_api_t *api, const char *h, char *out, int cap) {
    char cand[160];
    int d;
    if (g_src_dir[0]) {
        int dl=slen(g_src_dir), hl=slen(h), k;
        if (dl+hl < (int)sizeof(cand)-1) {
            for (k=0;k<dl;k++) cand[k]=g_src_dir[k];
            for (k=0;k<hl;k++) cand[dl+k]=h[k];
            cand[dl+hl]=0;
            char probe[4];
            if (api->file_read(cand, probe, sizeof(probe), 0) >= 0) {
                sncpy(out, cand, cap-1); return 1;
            }
        }
    }
    {
    static const char *dirs[] = { "include/cc_std/", "", "/SRC/", 0 };
    for (d=0; dirs[d]; d++) {
        int dl=slen(dirs[d]), hl=slen(h);
        if (dl+hl >= (int)sizeof(cand)-1) continue;
        int k;
        for (k=0;k<dl;k++) cand[k]=dirs[d][k];
        for (k=0;k<hl;k++) cand[dl+k]=h[k];
        cand[dl+hl]=0;
        char probe[4];
        if (api->file_read(cand, probe, sizeof(probe), 0) >= 0) {
            sncpy(out, cand, cap-1); return 1;
        }
    }
    }
    return 0;
}

/* expand one plain line; output buffer guarded by cap */
static void pp_putc(char c, char *out, uint32_t *o, uint32_t cap) {
    if (*o >= cap) { err_set("preprocess buffer full"); return; }
    out[*o] = (char)c;
    (*o)++;
}

/* ---- function-like macro expansion (v2.86-rc2) ----------------------
 * `#define ADD(a,b) ((a)+(b))` used to be a hard error ("function-like
 * macro not supported"), which left 1/300 of the B5 conformance suite red.
 * Substitution is textual and then rescanned once, so nested macros such as
 * F(x) -> G(x) keep working.  Stringize (#x) is supported; token pasting
 * (##) stays an explicit error -- silently dropping it would corrupt code.
 */
static int pp_depth;      /* macro expansion recursion guard */

static char *pp_pname(pp_macro_t *m, int k) {
    return m->pn + k * PP_PARAM_LEN;
}

static int pp_parm_idx(pp_macro_t *m, const char *s, int n) {
    int k;
    for (k = 0; k < m->argc; k++)
        if (name_eqn(pp_pname(m, k), s, n)) return k;
    return -1;
}

static void pp_copy_range(const char *src, char *out, uint32_t *o, uint32_t cap,
                          int s, int e) {
    int i;
    for (i = s; i < e; i++) pp_putc(src[i], out, o, cap);
}

static void pp_expand_line(const char *line, int len, char *out, uint32_t *o,
                           uint32_t cap);

static void pp_expand_body(pp_macro_t *m, const char *a, int an,
                           char *out, uint32_t *o, uint32_t cap);

/* one plain line: object macros expand in place, function-like macros read
 * their argument list from the call site */
static void pp_expand_body(pp_macro_t *m, const char *a, int an,
                           char *out, uint32_t *o, uint32_t cap) {
    int as[PP_PARAM_MAX], ae[PP_PARAM_MAX];
    int na = 0, i, d = 0, st = 0, k, blen;
    char tmp[PP_TMPBUF];
    uint32_t to = 0;
    const char *b = m->repl;

    /* split top-level commas, honouring "..." / '...' and nesting */
    for (i = 0; i <= an; i++) {
        char c = (i < an) ? a[i] : ',';
        if (i < an && (c == '"' || c == '\'')) {
            char q = c;
            i++;
            while (i < an && a[i] != q) { if (a[i] == '\\') i++; i++; }
            continue;
        }
        if (i < an && (c == '(' || c == '[' || c == '{')) d++;
        else if (i < an && (c == ')' || c == ']' || c == '}')) d--;
        else if (c == ',' && d == 0) {
            int s0 = st, e0 = i;
            while (s0 < e0 && (a[s0] == ' ' || a[s0] == '\t')) s0++;
            while (e0 > s0 && (a[e0-1] == ' ' || a[e0-1] == '\t')) e0--;
            if (na < PP_PARAM_MAX) { as[na] = s0; ae[na] = e0; na++; }
            st = i + 1;
        }
    }
    if (an == 0 && m->argc == 0) na = 0;      /* F() of a 0-parameter macro */
    if (na != m->argc) {
        err_set("macro argument count mismatch");
        return;
    }

    blen = slen(b);
    i = 0;
    int paste = 0;                          /* 1 = next token pasted via `##` */
    while (i < blen) {
        char c = b[i];
        if (paste) {                         /* drop blanks around the paste */
            while (i < blen && (b[i] == ' ' || b[i] == '\t')) i++;
            if (i < blen) c = b[i];
        }
        if (c == '"' || c == '\'') {
            char q = c;
            pp_putc(b[i++], tmp, &to, PP_EXP);
            while (i < blen && b[i] != q) {
                if (b[i] == '\\' && i + 1 < blen) pp_putc(b[i++], tmp, &to, PP_EXP);
                pp_putc(b[i++], tmp, &to, PP_EXP);
            }
            if (i < blen) pp_putc(b[i++], tmp, &to, PP_EXP);
            paste = 0;
            continue;
        }
        if (c == '#' && i + 1 < blen && b[i+1] == '#') {
            i += 2; paste = 1;               /* token pasting: join neighbors */
            continue;
        }
        if (c == '#') {
            int s2 = i + 1, e2 = s2;
            while (e2 < blen && (b[e2] == ' ' || b[e2] == '\t')) e2++;
            s2 = e2;
            while (e2 < blen && pp_ident(b[e2])) e2++;
            k = pp_parm_idx(m, b + s2, e2 - s2);
            if (k >= 0) {                       /* stringize: #x -> "x"  */
                int q;
                pp_putc('"', tmp, &to, PP_EXP);
                for (q = as[k]; q < ae[k]; q++) {
                    char ac = a[q];
                    if (ac == '"' || ac == '\\') pp_putc('\\', tmp, &to, PP_EXP);
                    pp_putc(ac, tmp, &to, PP_EXP);
                }
                pp_putc('"', tmp, &to, PP_EXP);
                i = e2; paste = 0;
                continue;
            }
        }
        if (pp_ident(c)) {
            int s2 = i, e2 = i;
            while (e2 < blen && pp_ident(b[e2])) e2++;
            k = pp_parm_idx(m, b + s2, e2 - s2);
            if (k >= 0) pp_copy_range(a, tmp, &to, PP_EXP, as[k], ae[k]);
            else        pp_copy_range(b, tmp, &to, PP_EXP, s2, e2);
            i = e2; paste = 0;
            continue;
        }
        pp_putc(c, tmp, &to, PP_EXP);
        i++; paste = 0;
    }
    tmp[to] = 0;
    if (pp_depth < 8) {                         /* rescan nested macros  */
        pp_depth++;
        pp_expand_line(tmp, (int)to, out, o, cap);
        pp_depth--;
    } else {
        pp_copy_range(tmp, out, o, cap, 0, (int)to);
    }
}

static void pp_expand_line(const char *line, int len, char *out, uint32_t *o, uint32_t cap) {
    int i=0;
    while (i<len) {
        int c=line[i];
        if (c=='"') { pp_putc(line[i++],out,o,cap);
            while (i<len && line[i]!='"') { if(line[i]=='\\'&&i+1<len) pp_putc(line[i++],out,o,cap); pp_putc(line[i++],out,o,cap); }
            if(i<len) pp_putc(line[i++],out,o,cap);
            continue; }
        if (c=='\'') { pp_putc(line[i++],out,o,cap);
            while (i<len && line[i]!='\'') { if(line[i]=='\\'&&i+1<len) pp_putc(line[i++],out,o,cap); pp_putc(line[i++],out,o,cap); }
            if(i<len) pp_putc(line[i++],out,o,cap);
            continue; }
        if (pp_ident(c)) {
            int s=i;
            while (i<len && pp_ident(line[i])) i++;
            int nl=i-s;
            pp_macro_t *m=pp_mac_find(line+s,nl);
            if (m) {
                if (m->fn) {
                    int j=i;
                    while (j<len && (line[j]==' '||line[j]=='\t')) j++;
                    if (j<len && line[j]=='(') {
                        int as=j+1, ae=as, d=1;
                        while (ae<len && d>0) {
                            char c2=line[ae];
                            if (c2=='"'||c2=='\'') { char q=c2; ae++;
                                while (ae<len && line[ae]!=q) { if(line[ae]=='\\') ae++; ae++; } }
                            else if (c2=='(') d++;
                            else if (c2==')') { d--; if(d==0) break; }
                            ae++;
                        }
                        pp_expand_body(m, line+as, ae-as, out, o, cap);
                        i = (ae<len) ? ae+1 : len;
                        continue;
                    }
                    { int k2; for(k2=0;k2<nl;k2++) pp_putc(line[s+k2],out,o,cap); }
                } else {
                    /* object-like: route through the same body pass so `##`
                     * pasting and `#` stringizing in the repl are honoured. */
                    pp_expand_body(m, "", 0, out, o, cap);
                }
            } else {
                int k; for(k=0;k<nl;k++) pp_putc(line[s+k],out,o,cap);
            }
            continue;
        }
        pp_putc(line[i++],out,o,cap);
    }
}

static int pp_process(catos_api_t *api, const char *in, char *out,
                      uint32_t *olen, int depth, uint32_t ocap) {
    uint32_t o=0;
    int n=slen(in), i=0;
    if (depth > PP_INC_DEPTH) { err_set("include depth exceeded"); return 0; }
    while (i<n) {
        int e=i;
        while (e<n && in[e]!='\n') e++;
        int k=i;
        while (k<e && (in[k]==' '||in[k]=='\t')) k++;
        if (k<e && in[k]=='#') {
            int di=k+1;
            while (di<e && (in[di]==' '||in[di]=='\t')) di++;
            int ds=di;
            while (di<e && pp_ident(in[di])) di++;
            int dl=di-ds;
            if (pp_is_dir(in,ds,dl,"ifdef") || pp_is_dir(in,ds,dl,"ifndef")) {
                int xs=di; while(xs<e&&(in[xs]==' '||in[xs]=='\t'))xs++;
                int xe=xs; while(xe<e&&pp_ident(in[xe]))xe++;
                char nm[PP_NAME]; int nl=xe-xs, q; if(nl>PP_NAME-1)nl=PP_NAME-1;
                for(q=0;q<nl;q++)nm[q]=in[xs+q]; nm[nl]=0;
                int def=pp_mac_find(nm,nl)?1:0;
                int taken = pp_is_dir(in,ds,dl,"ifndef") ? !def : def;
                if (g_pcdepth<16) { g_pcond[g_pcdepth].skip=!taken; g_pcond[g_pcdepth].taken=taken; g_pcdepth++; }
            } else if (pp_is_dir(in,ds,dl,"if") || pp_is_dir(in,ds,dl,"elif")) {
                char expr[128]; int el=e-di; if(el>127)el=127; int q;
                for(q=0;q<el;q++)expr[q]=in[di+q]; expr[el]=0;
                int v=pp_eval(expr);
                if (pp_is_dir(in,ds,dl,"if")) {
                    if (g_pcdepth<16) { g_pcond[g_pcdepth].skip=!v; g_pcond[g_pcdepth].taken=v?1:0; g_pcdepth++; }
                } else if (g_pcdepth>0) {
                    pp_cond_t *c=&g_pcond[g_pcdepth-1];
                    if (c->taken) c->skip=1;
                    else { c->skip=!v; c->taken=v?1:0; }
                }
            } else if (pp_is_dir(in,ds,dl,"else")) {
                if (g_pcdepth>0) { pp_cond_t *c=&g_pcond[g_pcdepth-1]; c->skip=c->taken; }
            } else if (pp_is_dir(in,ds,dl,"endif")) {
                if (g_pcdepth>0) g_pcdepth--;
            } else if (pp_is_dir(in,ds,dl,"include")) {
                if (!pp_cond_skip()) {
                    int hs=di; while(hs<e&&(in[hs]==' '||in[hs]=='\t'))hs++;
                    char qq=in[hs];
                    if (qq=='<'||qq=='"') {
                        char close=qq=='<'?'>':'"';
                        int he=hs+1;
                        while(he<e&&in[he]!=close)he++;
                        int hl=he-hs-1, z;
                        char h[128]; if(hl>127)hl=127;
                        for(z=0;z<hl;z++)h[z]=in[hs+1+z]; h[hl]=0;
                        char path[128];
                        if (pp_resolve(api,h,path,sizeof(path))) {
                            if (name_eqn("iso646.h", h, hl)) g_iso646 = 1;
                            int vis=0, v;
                            for(v=0;v<g_nvis;v++) if(!pp_cmp(g_inc_vis[v],path,slen(path))){vis=1;break;}
                            if (!vis) {
                                if (g_nvis<PP_INC_MAX) { sncpy(g_inc_vis[g_nvis],path,127); g_nvis++; }
                                /* Per-call heap scratch: the parent level's read
                                 * buffer must survive a nested include, so the
                                 * buffers are per recursion frame (heap, not stack).
                                 * Freed once the included header is copied out. */
                                char *hbuf = (char *)cc_alloc(api, PP_INC_BUF,
                                        g_inc_buf_static, (uint32_t)sizeof(g_inc_buf_static),
                                        &g_inc_buf_cap);
                                char *hout = (char *)cc_alloc(api, PP_INC_BUF,
                                        g_inc_out_static, (uint32_t)sizeof(g_inc_out_static),
                                        &g_inc_out_cap);
                                int hn = pp_load_file(api,path,hbuf,(int)g_inc_buf_cap-1);
                                if (hn>=0) {
                                    uint32_t ho=0;
                                    hbuf[hn]=0;   /* M1b: was unterminated; multi-include
                                                   * read stale stack (no guards) */
                                    if (!pp_process(api,hbuf,hout,&ho,depth+1,
                                                    g_inc_out_cap)) {
                                        api->free(hbuf); api->free(hout); return 0;
                                    }
                                    if (o + ho > ocap) { err_set("include overflow");
                                        api->free(hbuf); api->free(hout); return 0; }
                                    uint32_t k=0;
                                    for (k=0;k<ho;k++) out[o+k]=hout[k];
                                    o+=ho;
                                }
                                api->free(hbuf); api->free(hout);
                            }
                        } else { err_set("include not found"); return 0; }
                    }
                }
            } else if (pp_is_dir(in,ds,dl,"define")) {
                if (!pp_cond_skip()) {
                int xs=di; while(xs<e&&(in[xs]==' '||in[xs]=='\t'))xs++;
                int ns=xs; while(xs<e&&pp_ident(in[xs]))xs++;
                char name[PP_NAME]; int nl=xs-ns, z; if(nl>PP_NAME-1)nl=PP_NAME-1;
                for(z=0;z<nl;z++)name[z]=in[ns+z]; name[nl]=0;
                int argc=0, fn=0;
                char pnm[PP_PN];
                int z0; for (z0=0; z0<PP_PN; z0++) pnm[z0]=0;
                if (xs<e && in[xs]=='(') {
                    fn=1; xs++;
                    while(xs<e && in[xs]!=')') {
                        /* skip blanks FIRST: "#define F(a, b)" put the space
                         * in front of `b`, and the old scan then skipped the
                         * whole identifier (argc came out 1). */
                        while(xs<e && (in[xs]==' '||in[xs]=='\t')) xs++;
                        if (pp_ident(in[xs])) {
                            int ps=xs, pl, c2;
                            while(xs<e && pp_ident(in[xs])) xs++;
                            pl=xs-ps;
                            if (argc<PP_PARAM_MAX) {
                                if (pl>PP_PARAM_LEN-1) pl=PP_PARAM_LEN-1;
                                for (c2=0;c2<pl;c2++) pnm[argc*PP_PARAM_LEN+c2]=in[ps+c2];
                                pnm[argc*PP_PARAM_LEN+pl]=0;
                                argc++;
                            }
                        }
                        while(xs<e && in[xs]!=',' && in[xs]!=')') xs++;
                        if (xs<e && in[xs]==',') xs++;
                    }
                    if (xs<e) xs++;
                }
                int bs=xs; while(bs<e&&(in[bs]==' '||in[bs]=='\t'))bs++;
                char repl[PP_REPL]; int bl=e-bs; if(bl>PP_REPL-1)bl=PP_REPL-1;
                for(z=0;z<bl;z++)repl[z]=in[bs+z]; repl[bl]=0;
                /* Strip comments from the macro body: a trailing block or
                 * line comment is not a replacement token.  Without this the
                 * comment text is carried into every expansion and can merge
                 * with a comment at the use site (R10 lexical desync). */
                {
                    int w = 0, i2 = 0; char rb[PP_REPL];
                    while (i2 < bl) {
                        if (repl[i2] == '/' && i2 + 1 < bl && repl[i2+1] == '*') {
                            int j = i2 + 2;
                            while (j < bl && !(repl[j] == '*' && j + 1 < bl && repl[j+1] == '/')) j++;
                            i2 = j + 2;
                        } else if (repl[i2] == '/' && i2 + 1 < bl && repl[i2+1] == '/') {
                            break;
                        } else { rb[w++] = repl[i2++]; }
                    }
                    while (w > 0 && (rb[w-1] == ' ' || rb[w-1] == '\t')) rb[--w] = 0;
                    rb[w] = 0;
                    sncpy(repl, rb, PP_REPL - 1);
                }
                pp_macro_t *m=pp_mac_find(name,nl);
                if (!m) {
                    if (g_nmac>=g_mac_cap) { err_set("too many macros"); return 0; }
                    m=&g_mac[g_nmac++];
                }
                sncpy(m->name,name,PP_NAME-1);
                sncpy(m->repl,repl,PP_REPL-1);
                {
                    int q2;
                    for (q2=0; q2<PP_PN; q2++) m->pn[q2]=pnm[q2];
                }
                m->fn=fn; m->argc=argc;
                }
            } else if (pp_is_dir(in,ds,dl,"undef")) {
                if (!pp_cond_skip()) {
                int xs=di; while(xs<e&&(in[xs]==' '||in[xs]=='\t'))xs++;
                int xe=xs; while(xe<e&&pp_ident(in[xe]))xe++;
                int nl=xe-xs, j;
                for (j=0;j<g_nmac;j++) {
                    if (name_eqn(g_mac[j].name, in+xs, nl)) {
                        g_nmac--; g_mac[j]=g_mac[g_nmac]; break;
                    }
                }
                }
            }
            i=e+1;
            continue;
        }
        if (pp_cond_skip()) { i=e+1; continue; }
        pp_expand_line(in+i, e-i, out, &o, ocap);
        pp_putc('\n', out, &o, ocap);
        i=e+1;
    }
    *olen=o;
    return 1;
}

/* ====================================================================
 * symbols
 * ================================================================== */
/* SYM_MAX: locals never recycle their slots.  Raised to 1,800 in v2.92.9
 * (was 1,400) to leave several cuts worth of new locals legal. */
#define SYM_MAX 1800
#define LOC_MAX 128          /* for-int decls accumulate */

enum { SY_FUNC = 1, SY_GVAR, SY_LVAR, SY_FPTR };

typedef struct {
    char name[NAME_MAX];
    int  kind, off, sz, is_ptr, is_arr, ndim;
    int  addr, nparams, stidx;   /* stidx: index into g_st when typed over a struct */
    int  uns;                    /* 1 = unsigned type (drives byte load movzx/movsx) */
    int  is_fp;                  /* floating type: 0=int/ptr, 1=float(4B), 2=double(8B)
                                  * (on a pointer: the pointee's floating kind) */
    int  is_const;               /* 1 = const-qualified: assignment must be diagnosed */
    int  dim[MAXDIM];            /* array dims, dim[0] outermost; on a pointer
                                  * (ndim>0) it is a decayed array parameter,
                                  * i.e. `int m[2][3]` -> int (*m)[3] */
} sym_t;

static sym_t   g_sym_static[24];
static sym_t  *g_sym;
static uint32_t g_sym_cap = 64;
static int   g_nsym;
static sym_t *g_loc[LOC_MAX];
static int    g_nloc;
static int    g_frame;

/* data section (strings + globals), copied in after code.  Heap-backed
 * like g_ob/g_src: when the compiler builds ITSELF its own globals need
 * ~90 KB of data, beyond any static buffer this image could carry. */
static uint8_t  g_data_static[4096];
static uint8_t *g_data;
static uint32_t g_data_cap = 8192;
static uint32_t g_dlen;

/* relocations in the code: 32-bit immediates holding a data offset */
#define REL_MAX 2048         /* string literals / static reloc refs */
static int  g_rel_static[64];    /* 32 at + 32 off */
static int *g_rel_at;
static int *g_rel_off;
static uint32_t g_rel_cap = 32;
static int g_nrel;

/* call sites: absolute address of the callee resolved at the end */
#define CALLMAX 3072
static int  g_call_static[64];   /* 32 at + 32 sym */
static int *g_call_at;
static int *g_call_sym;
static uint32_t g_call_cap = 32;
static int    g_ncall;

/* function-address relocations: mov eax, imm32 holding a function's absolute
 * entry address (used when a function name appears as an rvalue, e.g. assigned
 * to a function-pointer variable). */
#define FNREL_MAX 64
static int g_fnrel_at[FNREL_MAX];
static int g_fnrel_sym[FNREL_MAX];
static int g_nfnrel;

/* api slot loads to patch: mov eax,[imm32] with the api offset */
#define APIREF_MAX 256
static int g_apiref[APIREF_MAX];
static int g_napiref;

/* data-to-data relocations: global pointer slots that hold the absolute
 * address of a string inside the data section (patched in fixup_code,
 * once the final code size -- and therefore the data base -- is known) */
static int g_drel_at[DREL_MAX];
static int g_drel_off[DREL_MAX];
static int g_drel_n;

static int name_eqn(const char *a, const char *b, int nb) {
    int k = 0;
    while (k < nb && a[k] && a[k] == b[k]) k++;
    return k == nb && a[k] == 0;
}
static sym_t *gfind(const char *n, int len) {
    for (int i = 0; i < g_nsym; i++)
        if (name_eqn(g_sym[i].name, n, len)) return &g_sym[i];
    return 0;
}
static sym_t *lfind(const char *n, int len) {
    for (int i = g_nloc - 1; i >= 0; i--)
        if (name_eqn(g_loc[i]->name, n, len)) return g_loc[i];
    return 0;
}
/* local-first lookup, then globals; shared by all identifier sites. */
static sym_t *sym_lookup(const char *n, int len) {
    sym_t *s = lfind(n, len);
    if (!s) s = gfind(n, len);
    return s;
}
static sym_t *sym_new(const char *n, int len, int kind) {
    if (g_nsym >= (int)g_sym_cap) { err_set("too many symbols"); return 0; }
    sym_t *s = &g_sym[g_nsym++];
    memzero((char *)s, (int)sizeof(*s));
    if (len >= NAME_MAX) err_set("identifier too long");   /* N1: >63 chars */
    if (len > NAME_MAX - 1) len = NAME_MAX - 1;
    sncpy(s->name, n, len);
    s->kind = kind;
    s->sz = 4;
    return s;
}

/* ---- struct definitions (stage 1) ---- */
typedef struct {
    char tag[TAG_MAX];
    int size, nmemb;
    int is_union;                 /* 1 = union: every member at offset 0 */
    int m_off[SMEM_MAX];
    int m_sz[SMEM_MAX];     /* 1=char, 4=int/ptr */
    int m_ptr[SMEM_MAX];    /* member is a pointer */
    int m_arr[SMEM_MAX];    /* member is an array */
    int m_asz[SMEM_MAX];    /* array size when m_arr */
    int m_uns[SMEM_MAX];    /* member is unsigned (byte load zero-extend) */
    int m_fp[SMEM_MAX];     /* member floating kind: 0=int, 1=float, 2=double */
    int m_st[SMEM_MAX];     /* member's own struct index, -1 if not a struct
                             * (nested struct member access needs the chain) */
    char m_name[SMEM_MAX * MEM_NAME]; /* flat: SMEM_MAX entries x MEM_NAME bytes */
} stdef_t;
static stdef_t  g_st_static[4];
static stdef_t *g_st;
static uint32_t g_st_cap = 4;
static int g_nst;

static stdef_t *st_find(const char *n, int len) {
    for (int i = 0; i < g_nst; i++)
        if (name_eqn(g_st[i].tag, n, len)) return &g_st[i];
    return 0;
}
/* resolve a member by name; returns byte offset or -1; fills out params */
static int st_member(stdef_t *d, const char *n, int len,
                     int *osz, int *optr, int *oarr, int *ouns, int *ost, int *ofp) {
    for (int i = 0; i < d->nmemb; i++)
        if (name_eqn(&d->m_name[i * MEM_NAME], n, len)) {
            if (osz)  *osz  = d->m_sz[i];
            if (optr) *optr = d->m_ptr[i];
            if (oarr) *oarr = d->m_arr[i];
            if (ouns) *ouns = d->m_uns[i];
            if (ost)  *ost  = d->m_st[i];
            if (ofp)  *ofp  = d->m_fp[i];
            return d->m_off[i];
        }
    return -1;
}

/* ---- typedef aliases (stage 1) ---- */
static int dimprod(int *d, int from, int n);
typedef struct {
    char name[NAME_MAX];
    int sz;        /* base element size (1/4/struct-size) */
    int ptr;       /* is a pointer typedef */
    int stidx;     /* >=0 when aliases a struct type */
    int fp;        /* floating kind of the aliased base type (0/1/2) */
    int arr;       /* 1 = alias names an array type */
    int ndim;      /* array dimension count */
    int dim[MAXDIM];
    int asize;     /* total array bytes (arr=1) */
} alias_t;
static alias_t g_alias[TALIAS_MAX];
static int g_nalias;
static alias_t *al_find(const char *n, int len) {
    for (int i = 0; i < g_nalias; i++)
        if (name_eqn(g_alias[i].name, n, len)) return &g_alias[i];
    return 0;
}
static int g_last_fp;            /* floating kind of the type parse_type just read */
static void add_alias(const char *sp, int len, int sz, int ptr, int stidx,
                       int arr, int ndim, const int *dim, int fp) {
    if (g_nalias >= TALIAS_MAX) { err_set("too many typedefs"); return; }
    alias_t *a = &g_alias[g_nalias++];
    memzero((char *)a, (int)sizeof(*a));
    if (len >= NAME_MAX) err_set("identifier too long");   /* N1: >63 chars */
    if (len > NAME_MAX - 1) len = NAME_MAX - 1;
    sncpy(a->name, sp, len); a->name[len] = 0;
    a->sz = sz; a->ptr = ptr; a->stidx = stidx; a->fp = fp;
    a->arr = arr; a->ndim = ndim;
    for (int i = 0; i < ndim; i++) a->dim[i] = dim[i];
    a->asize = arr ? sz * dimprod(dim, 0, ndim) : sz;
}

/* ---- enum constants (stage 1) ---- */
typedef struct { char name[NAME_MAX]; int val; } const_t;
static const_t g_const[CONST_MAX];
static int g_nconst;
static const_t *c_find(const char *n, int len) {
    for (int i = 0; i < g_nconst; i++)
        if (name_eqn(g_const[i].name, n, len)) return &g_const[i];
    return 0;
}

/* size used by an lvalue chain for store/load (set by gen_lvalue) */
static int g_lv_sz = 4;
/* #58: pointee element size of the expression just emitted (0 = not a
 * pointer).  gen_binary uses it to scale `ptr +/- int` and to divide
 * `ptr - ptr`; the subset compiler previously emitted both raw. */
static int g_ex_psz;
static int g_ex_uns;   /* pointee unsigned flag published beside g_ex_psz */
static int g_ex_fp;    /* expression result floating kind: 0=int, 1=float, 2=double */
static int g_ex_pfp;   /* pointee/base floating kind published beside g_ex_psz */
static int g_ex_pdepth;/* pointer depth of the expression result (0 = not a pointer) */
static int g_ex_bsz;   /* ultimate pointee base size (for multi-level deref) */
static int g_lv_fp;    /* floating kind of the object gen_lvalue just addressed */
static int g_ret_fp;   /* floating kind of the function being compiled's return type */
static int g_ret_st = -1; /* struct type index of current fn return; -1 = scalar/void */
static int g_lv_step = 1;   /* ++/-- step: pointee size when the lvalue is a pointer */
static int g_star_no_load;  /* one-shot: outermost '*' in an assignment target keeps the address */

/* g_apin moved to the runtime-initialised g_apin[] above */
static int api_slot(token_t *t) {
    int i;
    for (i = 0; g_apin[i]; i++)
        if (name_eqn(g_apin[i], t->sp, t->len)) return i;
    return -1;
}

/* ====================================================================
 * x86 emitter
 * ================================================================== */
static void e_mov_eax(int v) { ob8(0xB8); ob32((uint32_t)v); }
static void e_lea_eax_ebp(int off) { ob8(0x8D); ob8(0x85); ob32((uint32_t)off); }
static void e_mov_eax_ebp(int off) { ob8(0x8B); ob8(0x85); ob32((uint32_t)off); }
/* mov [ebp+off], eax  -- store a 32-bit value into a local/parameter slot. */
static void e_mov_local_ebp(int off) { ob8(0x89); ob8(0x85); ob32((uint32_t)off); }
/* add eax, imm8 (sign-extended); used by va_arg pointer advance. */
static void e_add_eax_imm8(int v) { ob8(0x83); ob8(0xC0); ob8((uint32_t)(uint8_t)v); }
static void e_movsx_eax_ebp(int off) { ob8(0x0F); ob8(0xBE); ob8(0x85); ob32((uint32_t)off); }
static void e_movzx_eax_ebp(int off) { ob8(0x0F); ob8(0xB6); ob8(0x85); ob32((uint32_t)off); }
static void e_ld_eax_ptr(void) { ob8(0x8B); ob8(0x00); }
static void e_ldsx_eax_ptr(void) { ob8(0x0F); ob8(0xBE); ob8(0x00); }
static void e_ldzx_eax_ptr(void) { ob8(0x0F); ob8(0xB6); ob8(0x00); }
static void e_ldsx16_eax_ptr(void) { ob8(0x0F); ob8(0xBF); ob8(0x00); }  /* movsx eax, word [eax] */
static void e_ldzx16_eax_ptr(void) { ob8(0x0F); ob8(0xB7); ob8(0x00); }  /* movzx eax, word [eax] */
static void e_st_eax_ptr(void) { ob8(0x89); ob8(0x08); }     /* mov [eax],ecx */
static void e_st8_eax_ptr(void) { ob8(0x88); ob8(0x08); }    /* mov [eax],cl  */
static void e_store_sz(int sz) { if (sz == 1) e_st8_eax_ptr(); else e_st_eax_ptr(); }
static void e_push_eax(void) { ob8(0x50); }
static void e_push_ecx(void) { ob8(0x51); }
static void e_pop_eax(void) { ob8(0x58); }
static void e_pop_ecx(void) { ob8(0x59); }
static void e_mov_eax_ecx(void) { ob8(0x89); ob8(0xC8); }
static void e_mov_ecx_eax(void) { ob8(0x89); ob8(0xC1); }
static void e_test_eax(void) { ob8(0x85); ob8(0xC0); }
static void e_neg_eax(void) { ob8(0xF7); ob8(0xD8); }
static void e_not_eax(void) { ob8(0xF7); ob8(0xD0); }
static void e_setcc(int cc) {
    ob8(0x0F); ob8(0x90 | cc); ob8(0xC0);
    ob8(0x0F); ob8(0xB6); ob8(0xC0);
}
static void e_test_setcc(int cc) { e_test_eax(); e_setcc(cc); }
static void e_add_esp(int n) { if (n) { ob8(0x81); ob8(0xC4); ob32((uint32_t)n); } }
static void e_bin_eax_ecx(int op) { ob8(op); ob8(0xC8); }   /* op eax, ecx */
static void e_bin_ecx(int op) { ob8(op); ob8(0xC1); e_mov_eax_ecx(); }  /* op ecx, eax */
static void e_imul_ecx(void) { ob8(0x0F); ob8(0xAF); ob8(0xC1); }
static void e_mov_eax_sp(void) { ob8(0x8B); ob8(0x04); ob8(0x24); }
static void e_mov_ecx_sp(void) { ob8(0x8B); ob8(0x0C); ob8(0x24); }
static void e_cmp_eax_ecx(void) { ob8(0x39); ob8(0xC1); }   /* cmp ecx,eax */

/* compound assignment: eax=right operand, ecx=old value; emit the binary op.
 * Shared by the parenthesized-deref, single-star and identifier compound paths. */
static void e_compound(int op) {
    switch (op) {
    case OP_PLUSASG:  e_bin_eax_ecx(0x01); break;
    case OP_MINUSASG: e_bin_ecx(0x29); break;
    case OP_MULASG:   e_imul_ecx(); break;
    case OP_DIVASG:   ob8(0x87); ob8(0xC8); ob8(0x99); ob8(0xF7); ob8(0xF9); break;
    case OP_MODASG:   ob8(0x87); ob8(0xC8); ob8(0x99); ob8(0xF7); ob8(0xF9);
                      ob8(0x89); ob8(0xD0); break;
    case OP_ANDASG:   e_bin_ecx(0x21); break;
    case OP_ORASG:    e_bin_ecx(0x09); break;
    case OP_XORASG:   e_bin_ecx(0x31); break;
    case OP_SHLASG:   ob8(0x87); ob8(0xC8); ob8(0xD3); ob8(0xE0); break;
    case OP_SHRASG:   ob8(0x87); ob8(0xC8); ob8(0xD3); ob8(0xF8); break;
    default: err_set("bad compound"); break;
    }
}

/* ---- M1b floating-point codegen helpers (x87, value model) ----
 * Expression values: float bits live in EAX (4 B), double bits in EDX:EAX
 * (low:high, 8 B).  The integer paths keep using EAX/ECX; x87 is used only
 * inside these helpers so the accumulator model stays intact.  x87 stack is
 * always balanced across an operation. */
static void e_mov_edx(int v) { ob8(0xBA); ob32((uint32_t)v); }
static void e_mov_edx_ebp(int off) { ob8(0x8B); ob8(0x95); ob32((uint32_t)off); }
static void e_mov_local_edx(int off) { ob8(0x89); ob8(0x95); ob32((uint32_t)off); }
static void e_sub_esp(int n) { if (n) { ob8(0x83); ob8(0xEC); ob8((uint32_t)n); } }
static int fp_common(int a, int b) {
    if (a == 2 || b == 2) return 2;
    if (a == 1 || b == 1) return 1;
    return 0;
}
/* save/flush a typed value on the stack with [esp] = little-endian low byte */
static void e_save_val(int fp) {
    if (fp == 2) { ob8(0x52); ob8(0x50); }      /* push edx; push eax */
    else e_push_eax();
}
static void e_restore_val(int fp) {
    if (fp == 2) { ob8(0x58); ob8(0x5A); }      /* pop eax; pop edx */
    else e_pop_eax();
}
/* push a function argument dword sequence (RTL push: high dword first so the
 * low dword lands at the block's lowest slot, matching the gcc -m32 layout) */
static void e_push_arg_val(int fp) {
    if (fp == 2) { ob8(0x52); ob8(0x50); }      /* push edx; push eax */
    else e_push_eax();
}

/* convert the value in progress from floating kind `from` to `to`.
 * 0=int/pointer, 1=float, 2=double.  Uses a small stack scratch and x87. */
static void e_fp_conv(int from, int to) {
    if (from == to) return;
    if (from == 0 && to == 1) {                 /* int -> float */
        ob8(0x50); ob8(0xDF); ob8(0x04); ob8(0x24);   /* push eax; fild dword [esp] */
        ob8(0xD9); ob8(0x1C); ob8(0x24); ob8(0x58);   /* fstp dword [esp]; pop eax */
        return;
    }
    if (from == 0 && to == 2) {                 /* int -> double */
        ob8(0x50); ob8(0xDF); ob8(0x04); ob8(0x24);   /* push eax; fild dword [esp] */
        e_sub_esp(4); ob8(0xDD); ob8(0x1C); ob8(0x24);/* sub esp,4; fstp qword [esp] */
        ob8(0x58); ob8(0x5A);                         /* pop eax; pop edx */
        return;
    }
    if (from == 1 && to == 2) {                 /* float -> double */
        ob8(0x50); e_sub_esp(4);
        ob8(0xD9); ob8(0x44); ob8(0x24); ob8(0x04);   /* fld dword [esp+4] */
        ob8(0xDD); ob8(0x1C); ob8(0x24);              /* fstp qword [esp] */
        ob8(0x58); ob8(0x5A);
        return;
    }
    if (from == 2 && to == 1) {                 /* double -> float */
        ob8(0x52); ob8(0x50);                         /* push edx; push eax */
        ob8(0xDD); ob8(0x04); ob8(0x24);              /* fld qword [esp] */
        ob8(0xD9); ob8(0x1C); ob8(0x24);              /* fstp dword [esp] */
        ob8(0x58); ob8(0x5A);
        return;
    }
    if (from == 1 && to == 0) {                 /* float -> int (trunc) */
        ob8(0x50); e_sub_esp(8);
        ob8(0xD9); ob8(0x44); ob8(0x24); ob8(0x08);   /* fld dword [esp+8] */
        ob8(0xD9); ob8(0x7C); ob8(0x24); ob8(0x02);   /* fnstcw [esp+2] */
        ob8(0x8A); ob8(0x44); ob8(0x24); ob8(0x02);   /* mov al,[esp+2] */
        ob8(0x88); ob8(0x44); ob8(0x24); ob8(0x04);   /* mov [esp+4],al */
        ob8(0x8A); ob8(0x44); ob8(0x24); ob8(0x03);   /* mov al,[esp+3] */
        ob8(0x0C); ob8(0x0C);                         /* or al,0x0C (truncate) */
        ob8(0x88); ob8(0x44); ob8(0x24); ob8(0x05);   /* mov [esp+5],al */
        ob8(0xD9); ob8(0x6C); ob8(0x24); ob8(0x04);   /* fldcw [esp+4] */
        ob8(0xDB); ob8(0x5C); ob8(0x24); ob8(0x00);   /* fistp dword [esp] */
        ob8(0xD9); ob8(0x6C); ob8(0x24); ob8(0x02);   /* fldcw [esp+2] */
        ob8(0x8B); ob8(0x04); ob8(0x24);              /* mov eax,[esp] */
        e_add_esp(12);
        return;
    }
    if (from == 2 && to == 0) {                 /* double -> int (trunc) */
        ob8(0x52); ob8(0x50);
        ob8(0xDD); ob8(0x04); ob8(0x24);              /* fld qword [esp] */
        e_sub_esp(8);
        ob8(0xD9); ob8(0x7C); ob8(0x24); ob8(0x02);
        ob8(0x8A); ob8(0x44); ob8(0x24); ob8(0x02);   /* mov al,[esp+2] */
        ob8(0x88); ob8(0x44); ob8(0x24); ob8(0x04);   /* mov [esp+4],al */
        ob8(0x8A); ob8(0x44); ob8(0x24); ob8(0x03);   /* mov al,[esp+3] */
        ob8(0x0C); ob8(0x0C);                         /* or al,0x0C (truncate) */
        ob8(0x88); ob8(0x44); ob8(0x24); ob8(0x05);   /* mov [esp+5],al */
        ob8(0xD9); ob8(0x6C); ob8(0x24); ob8(0x04);
        ob8(0xDB); ob8(0x5C); ob8(0x24); ob8(0x00);
        ob8(0xD9); ob8(0x6C); ob8(0x24); ob8(0x02);
        ob8(0x8B); ob8(0x04); ob8(0x24);
        ob8(0x81); ob8(0xC4); ob32(16);
        return;
    }
    err_set("bad fp conversion");
}

/* test the expression in progress for truth (sets ZF like test: 1 if zero) */
static void e_test_cond(void) {
    if (g_ex_fp == 1) { ob8(0x25); ob32(0x7FFFFFFF); }          /* and eax,mask */
    else if (g_ex_fp == 2) {
        ob8(0x81); ob8(0xE2); ob32(0x7FFFFFFF);                 /* and edx,mask */
        ob8(0x09); ob8(0xD0);                                    /* or eax,edx */
    } else e_test_eax();
}

/* binary FP arithmetic: left was saved with e_save_val(lfp); right sits in
 * regs as rfp.  Pops the saved left, computes in x87 (common type), leaves
 * the result in regs and returns the result floating kind. */
static int e_fp_bin(int op, int lfp, int rfp) {
    int common;
    if (op == OP_PLUSASG) op = OP_PLUS;
    else if (op == OP_MINUSASG) op = OP_MINUS;
    else if (op == OP_MULASG) op = OP_STAR;
    else if (op == OP_DIVASG) op = OP_SLASH;
    common = fp_common(lfp, rfp);
    if (rfp != common) e_fp_conv(rfp, common);
    e_mov_ecx_eax();
    if (common == 2) { ob8(0x89); ob8(0xD3); }       /* mov ebx,edx */
    e_restore_val(lfp);
    if (lfp != common) e_fp_conv(lfp, common);
    if (common == 2) {                               /* left -> x87 */
        e_sub_esp(8);
        ob8(0x89); ob8(0x04); ob8(0x24);             /* mov [esp],eax */
        ob8(0x89); ob8(0x54); ob8(0x24); ob8(0x04);  /* mov [esp+4],edx */
        ob8(0xDD); ob8(0x04); ob8(0x24);             /* fld qword [esp] */
        e_add_esp(8);
        e_sub_esp(8);                                /* right (ecx:ebx) -> x87 */
        ob8(0x89); ob8(0x0C); ob8(0x24);             /* mov [esp],ecx */
        ob8(0x89); ob8(0x5C); ob8(0x24); ob8(0x04);  /* mov [esp+4],ebx */
        ob8(0xDD); ob8(0x04); ob8(0x24);
        e_add_esp(8);
    } else {
        ob8(0x50); ob8(0xD9); ob8(0x04); ob8(0x24);  /* push eax; fld dword [esp] */
        e_add_esp(4);
        ob8(0x51); ob8(0xD9); ob8(0x04); ob8(0x24);  /* push ecx; fld dword [esp] */
        e_add_esp(4);
    }
    if (op == OP_PLUS)       { ob8(0xDE); ob8(0xC1); }   /* faddp st1,st0 */
    else if (op == OP_MINUS) { ob8(0xDE); ob8(0xE9); }   /* fsubp st1,st0 */
    else if (op == OP_STAR)  { ob8(0xDE); ob8(0xC9); }   /* fmulp st1,st0 */
    else if (op == OP_SLASH) { ob8(0xDE); ob8(0xF9); }   /* fdivp st1,st0 */
    else err_set("bad fp operator");
    if (common == 2) {
        e_sub_esp(8); ob8(0xDD); ob8(0x1C); ob8(0x24);   /* fstp qword [esp] */
        ob8(0x58); ob8(0x5A);
    } else {
        e_sub_esp(4); ob8(0xD9); ob8(0x1C); ob8(0x24);   /* fstp dword [esp] */
        ob8(0x58);
    }
    return common;
}

/* binary FP comparison (same operand protocol as e_fp_bin); leaves 0/1 in eax */
static void e_fp_cmp(int op, int lfp, int rfp) {
    int common = fp_common(lfp, rfp);
    if (rfp != common) e_fp_conv(rfp, common);
    e_mov_ecx_eax();
    if (common == 2) { ob8(0x89); ob8(0xD3); }
    e_restore_val(lfp);
    if (lfp != common) e_fp_conv(lfp, common);
    if (common == 2) {
        e_sub_esp(8);
        ob8(0x89); ob8(0x04); ob8(0x24);
        ob8(0x89); ob8(0x54); ob8(0x24); ob8(0x04);
        ob8(0xDD); ob8(0x04); ob8(0x24);
        e_add_esp(8);
        e_sub_esp(8);
        ob8(0x89); ob8(0x0C); ob8(0x24);
        ob8(0x89); ob8(0x5C); ob8(0x24); ob8(0x04);
        ob8(0xDD); ob8(0x04); ob8(0x24);
        e_add_esp(8);
    } else {
        ob8(0x50); ob8(0xD9); ob8(0x04); ob8(0x24); e_add_esp(4);
        ob8(0x51); ob8(0xD9); ob8(0x04); ob8(0x24); e_add_esp(4);
    }
    ob8(0xD9); ob8(0xC9);                       /* fxch st1 (st0=left, st1=right) */
    ob8(0xDF); ob8(0xE9);                       /* fcomip st0,st1 */
    ob8(0xDD); ob8(0xD8);                       /* fstp st0 (drop right) */
    /* i386 fcomip flags on NaN/unordered: ZF=PF=CF=1.  EQ/LT/LE must
     * also require PF=0; NE must also accept PF=1 (nan != nan is true).
     * GT/GE use seta/setae whose CF=0 requirement already excludes NaN. */
    if (op == OP_EQ) {                       /* sete al; setnp dl; and al,dl */
        ob8(0x0F); ob8(0x94); ob8(0xC0);
        ob8(0x0F); ob8(0x9B); ob8(0xC2);
        ob8(0x20); ob8(0xD0);
        ob8(0x0F); ob8(0xB6); ob8(0xC0);
    } else if (op == OP_NE) {                /* setne al; setp dl; or al,dl */
        ob8(0x0F); ob8(0x95); ob8(0xC0);
        ob8(0x0F); ob8(0x9A); ob8(0xC2);
        ob8(0x08); ob8(0xD0);
        ob8(0x0F); ob8(0xB6); ob8(0xC0);
    } else if (op == OP_LT) {                /* setb al; setnp dl; and */
        ob8(0x0F); ob8(0x92); ob8(0xC0);
        ob8(0x0F); ob8(0x9B); ob8(0xC2);
        ob8(0x20); ob8(0xD0);
        ob8(0x0F); ob8(0xB6); ob8(0xC0);
    } else if (op == OP_GT) e_setcc(0x7);    /* seta (false on unordered) */
    else if (op == OP_LE) {                  /* setbe al; setnp dl; and */
        ob8(0x0F); ob8(0x96); ob8(0xC0);
        ob8(0x0F); ob8(0x9B); ob8(0xC2);
        ob8(0x20); ob8(0xD0);
        ob8(0x0F); ob8(0xB6); ob8(0xC0);
    } else if (op == OP_GE) e_setcc(0x3);    /* setae (false on unordered) */
    else err_set("bad fp compare");
}

/* store the value in regs (kind fp, es bytes) to the address held in ECX;
 * result stays in regs */
static void e_store_val_ecx(int es, int fp) {
    if (es == 1) { ob8(0x88); ob8(0x01); return; }   /* mov [ecx],al */
    ob8(0x89); ob8(0x01);                       /* mov [ecx],eax */
    if (es == 8 || fp == 2) { ob8(0x89); ob8(0x51); ob8(0x04); }  /* mov [ecx+4],edx */
}

/* load the value (kind fp, es bytes) from address in EAX into regs */
static void e_load_val_eax(int es, int fp) {
    if (es == 8 || fp == 2) {
        ob8(0x8B); ob8(0x50); ob8(0x04);        /* mov edx,[eax+4] */
        ob8(0x8B); ob8(0x00);                   /* mov eax,[eax] */
    } else if (es == 1) { e_ldsx_eax_ptr(); }
    else { ob8(0x8B); ob8(0x00); }              /* mov eax,[eax] */
}

/* forward jumps */
static int e_jmp_fwd(void)  { ob8(0xE9); int a = (int)ob_at(); ob32(0); return a; }
static int e_jz_fwd(void)   { ob8(0x0F); ob8(0x84); int a = (int)ob_at(); ob32(0); return a; }
static int e_jnz_fwd(void)  { ob8(0x0F); ob8(0x85); int a = (int)ob_at(); ob32(0); return a; }
static void e_patch_here(int at) { ob_patch((uint32_t)at, ob_at() - (uint32_t)at - 4); }
/* #57: patch a batch of forward jump slots to the current offset. */
static void e_patch_list(int *list, int n) {
    int i;
    for (i = 0; i < n; i++) e_patch_here(list[i]);
}
static void e_jmp_back(int target) { ob8(0xE9); ob32((uint32_t)(target - (int)ob_at() - 4)); }

/* ====================================================================
 * expression codegen
 * ================================================================== */
static void gen_expr(void);
static void gen_assign_expr(void);
static int parse_type(int *sz, int *is_ptr, int *stidx, int *uns, int *is_const);
static stdef_t *parse_struct_def(void);   /* forward: inline struct/union body in parse_type */
static void enum_body(void);               /* forward: shared enum member body */
static void do_incdec(int kind, int prefix);
static int gen_compound_literal(void);   /* forward: (type){...} in gen_postfix */
static void gen_unary(void);           /* forward: cast in gen_postfix calls it */
static int is_type_kw_at(token_t *t);  /* forward: sizeof type-keyword check */

/* product of d[from .. from+n-1]; 1 when n<=0.  (No &array[i] in this
 * compiler's own dialect, so pass the base pointer and a start index.) */
static int dimprod(int *d, int from, int n) {
    int p = 1;
    for (int i = 0; i < n; i++) p *= d[from + i];
    return p;
}

static sym_t *local_new(const char *n, int len, int sz, int is_ptr, int is_arr,
                        int *dim, int ndim, int stidx, int uns, int fp, int is_const) {
    if (g_nloc >= LOC_MAX) { err_set("too many locals"); return 0; }
    sym_t *s = sym_new(n, len, SY_LVAR);
    if (!s) return 0;
    int unit = is_ptr ? 4 : sz;
    int bytes = is_arr ? unit * dimprod(dim, 0, ndim)
                       : (is_ptr ? 4 : (sz > 4 ? sz : 4));
    if (bytes < 4) bytes = 4;
    if (!is_ptr && fp == 2) g_frame = (g_frame + 7) & ~7;      /* 8-byte align doubles */
    else if (g_align > 1) g_frame = (g_frame + g_align - 1) & ~(g_align - 1);
    g_frame += bytes;
    s->off = -g_frame;
    s->sz = sz;
    s->is_ptr = is_ptr;
    s->is_arr = is_arr;
    s->ndim = ndim;
    for (int i = 0; i < ndim; i++) s->dim[i] = dim[i];
    s->stidx = stidx;
    s->uns = uns;
    s->is_fp = fp;
    s->is_const = is_const;
    g_loc[g_nloc++] = s;
    return s;
}

/* helper: emit `mov eax, imm32` with a relocation to a data offset */
static void e_data_addr(int data_off) {
    ob8(0xB8); ob32(0);
    if ((uint32_t)g_nrel < g_rel_cap) { g_rel_at[g_nrel] = (int)ob_at() - 4; g_rel_off[g_nrel] = data_off; g_nrel++; }
    else err_set("too many relocs");
}

/* load variable value / address */
static void gen_load(sym_t *s, int want_addr) {
    if (s->kind == SY_LVAR) {
        if (want_addr) { e_lea_eax_ebp(s->off); return; }
        if (s->is_arr) { e_lea_eax_ebp(s->off); return; }
        if (s->is_ptr) { e_mov_eax_ebp(s->off); return; }
        if (s->sz == 1) {
            if (s->uns) e_movzx_eax_ebp(s->off); else e_movsx_eax_ebp(s->off);
        } else if (s->sz == 8) {
            e_mov_edx_ebp(s->off + 4); e_mov_eax_ebp(s->off);
        } else e_mov_eax_ebp(s->off);
        return;
    }
    if (want_addr || s->is_arr) { e_data_addr(s->addr); return; }
    if (s->is_ptr) { e_data_addr(s->addr); e_ld_eax_ptr(); return; }  /* pointer value */
    e_data_addr(s->addr);
    if (s->sz == 1) {
        if (s->uns) e_ldzx_eax_ptr(); else e_ldsx_eax_ptr();
    } else if (s->sz == 8) {
        ob8(0x8B); ob8(0x50); ob8(0x04);       /* mov edx,[eax+4] */
        ob8(0x8B); ob8(0x00);                  /* mov eax,[eax] */
    } else e_ld_eax_ptr();
}

/* push args right-to-left: we evaluate left-to-right and reverse.
 * A double argument occupies two dwords (little-endian low word pushed
 * first, high word second); n counts total dwords. */
/* cdecl arguments are pushed right-to-left.  The token stream is scanned once
 * (depth-aware) to split top-level comma-separated argument ranges, then each
 * range is evaluated and pushed from rightmost to leftmost, so no post-hoc
 * dword/block reversal is needed.  (Struct-by-value block push and sret are a
 * follow-up: see cc-结构体值传递-缺口诊断-2026-12-24.md.) */
static int push_args(void) {
    int starts[32], ends[32], k = 0;
    if (!at_op(OP_RP)) {
        int start = g_ti, depth = 0;
        for (;;) {
            token_t *x = cur();
            if (x->kind == TK_EOF) break;
            if (x->op == OP_LP || x->op == OP_LSB) depth++;
            else if (x->op == OP_RP || x->op == OP_RSB) {
                if (depth == 0) break;
                depth--;
            } else if (x->op == OP_COMMA && depth == 0) {
                ends[k] = g_ti; starts[k] = start; k++;
                start = g_ti + 1;
            }
            g_ti++;
            if (at_op(OP_RP) && depth == 0) break;
        }
        starts[k] = start; ends[k] = g_ti; k++;
    }
    int rp_idx = g_ti;
    int n = 0;
    for (int a = k - 1; a >= 0; --a) {
        g_ti = starts[a];
        sym_t *ps = 0;
        int one_tok = (ends[a] - starts[a]) == 1;
        token_t *tk = &g_tok[starts[a]];
        if (one_tok && tk->kind == TK_ID) ps = sym_lookup(tk->sp, tk->len);
        int bs = (ps && !ps->is_ptr && !ps->is_arr && ps->stidx >= 0)
                 ? g_st[ps->stidx].size : 0;
        if (bs > 0) {
            /* by-value struct argument: push the whole block, high dword first
             * so the low dword lands in the lowest callee slot.  Guarded
             * strictly to non-pointer, non-array struct symbols; cc.c itself
             * passes every struct by pointer, so this branch never fires on
             * the self-compile fixed point. */
            int dw = (bs + 3) >> 2;
            gen_load(ps, 1);                 /* eax = struct address */
            e_mov_ecx_eax();
            for (int i = dw - 1; i >= 0; --i) {
                ob8(0x8B); ob8(0x51); ob8((uint8_t)(4 * i));  /* mov edx,[ecx+4i] */
                ob8(0x52);                                   /* push edx */
            }
            n += dw;
            g_ti = ends[a];                  /* skip the bare-identifier argument */
        } else {
            gen_assign_expr();
            if (g_ex_fp == 2) { e_push_arg_val(2); n += 2; }
            else { e_push_eax(); n++; }
        }
    }
    g_ti = rp_idx;
    if (!accept_op(OP_RP)) err_set("expected )");
    return n;
}

/* decode a string literal's raw source text (sp[0..len)) into dst, up to
 * max bytes; returns bytes written (no NUL appended -- callers terminate).
 * Shared by the local and the global string-initialiser paths so escapes
 * (\n \t \r \0 \\ \") decode identically everywhere. */
static int str_decode(char *dst, int max, const char *sp, int len) {
    int k = 0;
    for (int i = 0; i < len && k < max; i++) {
        char c = sp[i];
        if (c == '\\' && i + 1 < len) {
            char e = sp[++i];
            switch (e) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case '0': c = 0; break;
            case '\\': c = '\\'; break;
            case '"': c = '"'; break;
            default: c = e; break;
            }
        }
        if (c == '"') continue;      /* adjacent-literal gap filler (lexer) */
        dst[k++] = c;
    }
    return k;
}

/* postfix expression: literal / name / call / index */
/* Emit the address of an lvalue (name already consumed).  Applies an optional
 * postfix chain of [index], .member and ->member; when do_load is set the
 * final scalar/pointer value is loaded from the resulting address (array
 * lvalues decay to their address instead).  g_lv_sz receives the element size
 * for a subsequent store. */
static void gen_lvalue(sym_t *s, int do_load) {
    int esize, obj_st, obj_ptr, obj_arr, obj_sz, obj_uns, obj_fp, base_fp;
    int indexed = 0;
    int pdepth = 0;      /* pointer depth of the current object */
    int ptreis = 0;      /* indexing the current object yields a pointer */
    int base_sz = s->sz; /* ultimate base size (char=1, struct=sizeof) */
    int strides[MAXSTRIDE], nst = 0, stk = 0, chain = 0;
    obj_uns = s->uns;
    base_fp = s->is_fp;
    obj_fp = base_fp;
    if (s->kind == SY_LVAR) e_lea_eax_ebp(s->off);
    else if (s->kind == SY_FPTR && s->off != 0) e_lea_eax_ebp(s->off);
    else                    e_data_addr(s->addr);

    {
        int unit = s->is_ptr ? 4 : s->sz;
        if (s->is_arr && !s->is_ptr) {
            for (int k = 0; k < s->ndim; k++)
                strides[nst++] = unit * dimprod(s->dim, k + 1, s->ndim - k - 1);
            chain = 1;
        } else if (s->is_ptr && !s->is_arr && s->ndim > 0) {
            for (int k = 0; k <= s->ndim; k++)
                strides[nst++] = unit * dimprod(s->dim, k, s->ndim - k);
            chain = 2;
        }
    }

    if (s->is_arr) {
        obj_arr = 1;
        int unit = s->is_ptr ? 4 : s->sz;
        esize = chain ? strides[0] : unit;
        if (s->is_ptr)            { obj_ptr = 0; obj_st = s->stidx; esize = 4; pdepth = 1; ptreis = 1; obj_sz = 4; base_fp = 0; obj_fp = 0; }
        else if (s->stidx >= 0)   { obj_ptr = 0; obj_st = s->stidx; obj_sz = s->sz; obj_fp = base_fp; }
        else                      { obj_ptr = 0; obj_st = -1;        obj_sz = s->sz; obj_fp = base_fp; }
    } else if (s->is_ptr) {
        obj_ptr = 1; obj_st = s->stidx; obj_arr = 0; obj_sz = 4;
        pdepth = s->is_ptr;
        ptreis = (pdepth >= 2) ? 1 : 0;
        esize = (pdepth >= 2) ? 4 : base_sz;
        if (chain == 2) { esize = strides[0]; ptreis = 0; }
        obj_fp = 0;       /* the pointer value itself is not a floating scalar */
    } else {
        obj_ptr = 0; obj_st = s->stidx; obj_arr = 0; obj_sz = s->sz; esize = s->sz;
        obj_fp = base_fp;
    }

    for (;;) {
        if (at_op(OP_LSB)) {
            indexed = 1;
            g_ti++;
            if (obj_ptr && !obj_arr) e_ld_eax_ptr();
            if (chain == 2) chain = 1;         /* needle is now an array row */
            e_push_eax();
            gen_expr();
            if (esize != 1) { ob8(0x69); ob8(0xC0); ob32((uint32_t)esize); }
            e_pop_ecx();
            ob8(0x01); ob8(0xC1);              /* add ecx,eax */
            e_mov_eax_ecx();
            if (!accept_op(OP_RSB)) { err_set("expected ]"); return; }
            if (chain)            { obj_ptr = 0; obj_st = s->stidx; obj_sz = esize; stk++;
                                    esize = (stk < nst) ? strides[stk] : base_sz; pdepth = 0; ptreis = 0;
                                    obj_fp = base_fp; }
            else if (ptreis)      { obj_ptr = 1; obj_st = s->stidx; obj_sz = 4; pdepth -= 1;
                                    ptreis = (pdepth >= 2) ? 1 : 0;
                                    esize = (pdepth >= 2) ? 4 : base_sz;
                                    obj_fp = (pdepth >= 1) ? 0 : base_fp; }
            else                  { obj_ptr = 0; obj_st = s->stidx; obj_sz = esize; esize = base_sz;
                                    pdepth = 0; obj_fp = base_fp; }
            obj_arr = 0;
            continue;
        }
        if (at_op(OP_DOT) || at_op(OP_ARROW)) {
            int arrow = at_op(OP_ARROW);
            indexed = 1;
            g_ti++;
            token_t *mn = cur();
            if (mn->kind != TK_ID) { err_set("member name expected"); return; }
            if (obj_st < 0) { err_set("member access on non-struct"); g_ti++; return; }
            stdef_t *d = &g_st[obj_st];
            int msz = 4, mptr = 0, marr = 0, muns = 0, mst = -1, mfp = 0;
            int moff = st_member(d, mn->sp, mn->len, &msz, &mptr, &marr, &muns,
                                 &mst, &mfp);
            g_ti++;
            if (moff < 0) { err_set("no such member"); return; }
            obj_uns = muns;
            if (arrow) e_ld_eax_ptr();          /* -> : deref the pointer slot */
            if (moff) { ob8(0x81); ob8(0xC0); ob32((uint32_t)moff); }  /* add eax,imm */
            base_fp = mfp;
            if (mptr)      {
                /* mptr>=2: second-or-deeper pointer level (e.g. `Node **p`);
                 * the pointee is a pointer, not a struct, so the struct index
                 * must not leak into the member-chain guard (v298-toolchain M5). */
                obj_ptr = 1; obj_st = (mptr >= 2) ? -1 : mst; obj_arr = 0; obj_sz = 4;
                pdepth = mptr; base_sz = msz;
                ptreis = (mptr >= 2) ? 1 : 0;
                esize = (mptr >= 2) ? 4 : msz;
                obj_fp = 0;
            }
            else if (marr) { obj_arr = 1; obj_ptr = 0; obj_st = -1; obj_sz = msz; esize = msz; pdepth = 0; ptreis = 0; obj_fp = mfp; }
            else           { obj_arr = 0; obj_ptr = 0; obj_st = mst; obj_sz = msz; esize = msz; pdepth = 0; ptreis = 0; obj_fp = mfp; }
            continue;
        }
        break;
    }

    g_lv_sz = obj_sz;
    g_lv_fp = obj_fp;
    if (pdepth > 0)               { g_ex_psz = (pdepth >= 2) ? 4 : base_sz; g_ex_pfp = base_fp; }
    else if (obj_arr && !indexed) { g_ex_psz = esize; g_ex_pfp = base_fp; }
    else                          { g_ex_psz = 0; g_ex_pfp = 0; }
    g_ex_pdepth = pdepth;
    g_ex_bsz = base_sz;
    g_ex_uns = obj_uns;   /* scalar unsigned drives unsigned ops/promotions */
    g_lv_step = 1;
    if (!indexed && s->is_ptr && !s->is_arr) {
        g_lv_step = (s->is_ptr >= 2) ? 4
                  : ((s->stidx >= 0) ? g_st[s->stidx].size : s->sz);
        if (g_lv_step < 1) g_lv_step = 1;
    }
    if (at_op(OP_INC) || at_op(OP_DEC)) {       /* postfix ++/-- */
        int kind = at_op(OP_INC) ? OP_INC : OP_DEC;
        g_ti++;
        do_incdec(kind, 0);
        return;
    }
    if (do_load && !obj_arr) {
        if (obj_ptr) { e_ld_eax_ptr(); g_ex_fp = 0; }
        else if (obj_fp && obj_sz == (obj_fp == 2 ? 8 : 4)) {
            e_load_val_eax(obj_sz, obj_fp);
            g_ex_fp = obj_fp;
        } else if (obj_sz == 1) {
            if (obj_uns) e_ldzx_eax_ptr(); else e_ldsx_eax_ptr();
            g_ex_fp = 0;
        } else if (obj_sz == 2) {
            /* short / unsigned short: 16-bit load, sign/zero-extend to eax. */
            if (obj_uns) e_ldzx16_eax_ptr(); else e_ldsx16_eax_ptr();
            g_ex_fp = 0;
        } else { e_ld_eax_ptr(); g_ex_fp = 0; }
    } else {
        g_ex_fp = 0;
    }
}

static void gen_postfix(void) {
    token_t *t = cur();
    g_ex_psz = 0;                 /* #58: only the lvalue path re-publishes */
    g_ex_uns = 0;
    g_ex_fp = 0;
    g_ex_pfp = 0;
    g_ex_pdepth = 0;
    g_ex_bsz = 0;
    if (t->kind == TK_NUM && fp_is_tok(t)) {
        int lo, hi;
        fp_tok_bits(t, &lo, &hi);
        e_mov_eax(lo);
        if (t->op == 2) e_mov_edx(hi);
        g_ex_fp = t->op;
        g_ti++;
        return;
    }
    if (t->kind == TK_NUM || t->kind == TK_CHR) {
        e_mov_eax(t->num);
        if (t->kind == TK_NUM && t->op == -2) g_ex_uns = 1;
        g_ti++;
        return;
    }
    if (t->kind == TK_STR) {
        if (g_dlen + (uint32_t)t->len + 1 > g_data_cap) {
            err_set("data section full"); g_ti++; return;
        }
        int o = (int)g_dlen;
        int w = str_decode((char *)&g_data[g_dlen], (int)g_data_cap - 1 - (int)g_dlen,
                           t->sp, t->len);
        g_dlen += (uint32_t)w;
        if (g_dlen < g_data_cap) g_data[g_dlen++] = 0;
        e_data_addr(o);
        g_ti++;
        return;
    }
    if (accept_op(OP_LP)) {
        /* compound literal: ( type [*] [N] ) { ... }, matched before the
         * plain cast / parenthesized expression paths. */
        if (gen_compound_literal()) return;
        /* C cast: ( type [*]* ) unary.  Lookahead so (expr) still works:
         * the token after '(' must start a type and be followed by stars
         * and ')' -- a variable name never matches. */
        {
            int j = 0, istype = 0, star = 0, ischar = 0, castfp = 0, castptr = 0, castuns = 0;
            token_t *x = peek(0);
            /* optional const qualifier inside a cast: (const char *) */
            if (t_eq(x, "const")) j = 1;
            x = peek(j);
            /* token text is NOT NUL-terminated: compare by length */
            if (x->kind == TK_ID) {
                if (t_eq(x, "char"))            { istype = 1; ischar = 1; j++; }
                else if (t_eq(x, "float"))      { istype = 1; castfp = 1; j++; }
                else if (t_eq(x, "double"))     { istype = 1; castfp = 2; j++; }
                else if (t_eq(x, "int") || t_eq(x, "void") || t_eq(x, "unsigned") ||
                         t_eq(x, "long") || t_eq(x, "short") || t_eq(x, "signed")) {
                    istype = 1; j++;
                    if (t_eq(x, "unsigned")) castuns = 1;
                    /* optional trailing width word(s): int | signed | short | char |
                     * long | long long.  On the i386 ILP32 target long/short land on
                     * the 32-bit int cast path; long long is recognized syntactically. */
                    for (;;) {
                        token_t *w = peek(j);
                        if (w->kind != TK_ID) break;
                        if (t_eq(w, "int") || t_eq(w, "signed") || t_eq(w, "short")) { j++; continue; }
                        if (t_eq(w, "char")) { ischar = 1; j++; continue; }
                        if (t_eq(w, "long")) {
                            j++;
                            token_t *w2 = peek(j);
                            if (w2->kind == TK_ID && t_eq(w2, "long")) j++; /* long long */
                            continue;
                        }
                        break;
                    }
                }
                else if (al_find(x->sp, x->len)) {
                    alias_t *ca = al_find(x->sp, x->len);
                    istype = 1; j++;
                    if (ca->ptr) castptr = 1; else castfp = ca->fp;
                }
            } else if (x->kind == TK_PUNCT && x->op == OP_LP) {
                /* ( struct name [*] ) */
                token_t *s1 = peek(j + 1);
                if (t_eq(s1, "struct") && peek(j + 2)->kind == TK_ID) { istype = 1; j += 3; }
            }
            while (istype) {
                token_t *y = peek(j);
                if (y->kind == TK_PUNCT && y->op == OP_STAR) { star = 1; ischar = 0; j++; continue; }
                if (y->kind == TK_PUNCT && y->op == OP_RP) break;
                istype = 0;
            }
            if (istype) {
                g_ti += j + 1;                  /* type tokens + ')' */
                gen_unary();
                if (star) { castfp = 0; castptr = 1; ischar = 0; castuns = 0; }
                if (!castptr) {
                    if (g_ex_fp != castfp) e_fp_conv(g_ex_fp, castfp);
                    if (ischar) { ob8(0x0F); ob8(0xB6); ob8(0xC0); }  /* movzx eax,al */
                    g_ex_fp = castfp;
                    g_ex_uns = castuns;
                } else { g_ex_fp = 0; g_ex_uns = 0; }
                g_ex_psz = 0;             /* #58: cast target is a scalar here */
                g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
                return;
            }
        }
        /* Parenthesized dereference lvalue: (*id) [++/-- | =v | op=v].
         * The parens must NOT decay the lvalue to its loaded pointee:
         * produce the pointee ADDRESS in EAX and hand it to the existing
         * incdec / assignment paths, exactly like a bare *id target. */
        if (cur()->kind == TK_PUNCT && cur()->op == OP_STAR &&
            peek(1)->kind == TK_ID &&
            peek_op(2, OP_RP)) {
            token_t *id = peek(1);
            sym_t *s = sym_lookup(id->sp, id->len);
            if (s && s->kind != SY_FUNC) {
                token_t *ox = peek(3);
                int outer = (ox->kind == TK_PUNCT) ? ox->op : 0;
                g_ti += 3;                  /* * id ) */
                g_lv_sz = (s->is_ptr >= 2) ? 4
                        : ((s->stidx >= 0) ? g_st[s->stidx].size : s->sz);
                if (g_lv_sz < 1) g_lv_sz = 4;
                g_lv_fp = (s->is_ptr >= 2) ? 0 : s->is_fp;
                g_lv_step = 1;
                if (s->kind == SY_FPTR && outer == OP_LP) {
                    /* (*fp)(args): parenthesized dereference of a function
                     * pointer is the indirect-call form of `fp(args)`; the
                     * slot value itself is the call target — do NOT load the
                     * pointee through it. */
                    g_ti++;                 /* outer '(' */
                    int n = push_args();
                    gen_lvalue(s, 1);
                    ob8(0xFF); ob8(0xD0);       /* call eax */
                    e_add_esp(n * 4);
                    g_ex_fp = s->is_fp;
                    g_ex_psz = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
                    return;
                }
                gen_load(s, 0);             /* eax = pointer value = pointee address */
                if (outer == OP_LSB) {
                    /* (*pp)[i]: trailing index over a computed pointer. Reach the
                     * one-level pointer first (two-star base), then scale the index
                     * by element width; leave the element address in EAX and refresh
                     * the trailing op for the asg/incdec/rvalue dispatch below. */
                    int esz = (s->stidx >= 0) ? g_st[s->stidx].size : s->sz;
                    if (esz < 1) esz = 4;
                    if (s->is_ptr >= 2) e_ld_eax_ptr();
                    g_ti++;                     /* '[' */
                    e_push_eax();
                    gen_expr();
                    if (esz != 1) { ob8(0x69); ob8(0xC0); ob32((uint32_t)esz); }
                    e_pop_ecx();
                    ob8(0x01); ob8(0xC1);
                    e_mov_eax_ecx();
                    if (!accept_op(OP_RSB)) { err_set("expected ]"); return; }
                    g_lv_sz = esz;
                    g_lv_fp = s->is_fp;
                    g_lv_step = 1;
                    outer = (cur()->kind == TK_PUNCT) ? cur()->op : 0;
                }
                if (outer == OP_INC || outer == OP_DEC) {
                    g_ti++;
                    do_incdec(outer, 0);
                    return;
                }
                if (outer == OP_ASG || outer == OP_PLUSASG || outer == OP_MINUSASG ||
                    outer == OP_MULASG || outer == OP_DIVASG || outer == OP_MODASG ||
                    outer == OP_ANDASG || outer == OP_ORASG || outer == OP_XORASG) {
                    e_push_eax();           /* keep lvalue address */
                    if (outer == OP_ASG) {
                        g_ti++;
                        gen_assign_expr();
                        if (g_ex_fp != g_lv_fp) e_fp_conv(g_ex_fp, g_lv_fp);
                        e_pop_ecx();
                        e_store_val_ecx(g_lv_sz, g_lv_fp);
                        g_ex_fp = g_lv_fp;
                        return;
                    }
                    if (g_lv_fp) {              /* floating compound assignment */
                        e_mov_eax_sp();         /* eax = address */
                        if (g_lv_fp == 2) { ob8(0x8B); ob8(0x50); ob8(0x04); ob8(0x8B); ob8(0x00); }
                        else { ob8(0x8B); ob8(0x00); }
                        e_save_val(g_lv_fp);
                        g_ti++;
                        gen_assign_expr();
                        { int cm = e_fp_bin(outer, g_lv_fp, g_ex_fp);
                          if (cm != g_lv_fp) e_fp_conv(cm, g_lv_fp); }
                        e_pop_ecx();
                        e_store_val_ecx(g_lv_sz, g_lv_fp);
                        g_ex_fp = g_lv_fp;
                        return;
                    }
                    /* compound: old = [addr]; compute; store (mirror deref path) */
                    e_mov_eax_sp(); /* eax=[esp]=addr */
                    e_ld_eax_ptr();
                    e_mov_ecx_eax();
                    e_push_ecx();
                    g_ti++;
                    gen_assign_expr();          /* eax = rhs */
                    e_pop_ecx();                /* ecx = old */
                    e_compound(outer);
                    e_pop_ecx();                /* ecx = address */
                    e_push_eax();               /* result */
                    e_mov_eax_ecx();            /* eax = address */
                    e_mov_ecx_sp(); /* ecx=[esp]=result */
                    e_store_sz(g_lv_sz);
                    e_pop_eax();
                    return;
                }
                /* plain rvalue (*id): load the pointee through the address */
                if (g_lv_fp == 2) { ob8(0x8B); ob8(0x50); ob8(0x04); ob8(0x8B); ob8(0x00); g_ex_fp = 2; }
                else if (g_lv_fp == 1) { ob8(0x8B); ob8(0x00); g_ex_fp = 1; }
                else { e_ld_eax_ptr(); g_ex_fp = 0; }
                return;
            }
        }
        gen_expr();
        if (!accept_op(OP_RP)) err_set("expected )");
        return;
    }
    if (t->kind != TK_ID) { err_set("expression expected"); return; }

    /* builtin variadic calls: va_start / va_arg / va_end (real stack offsets,
     * no placeholder 0).  va_list is a char* local slot; va_start points it at
     * the next argument slot after the last named parameter; va_arg reads the
     * slot and advances the pointer by the type size. */
    if (name_eqn("va_start", t->sp, t->len) ||
        name_eqn("va_arg", t->sp, t->len) ||
        name_eqn("va_end", t->sp, t->len)) {
        int is_start = name_eqn("va_start", t->sp, t->len);
        g_ti++;
        if (!accept_op(OP_LP)) { err_set("expected ("); return; }
        token_t *ap_t = cur();
        if (ap_t->kind != TK_ID) { err_set("expected identifier"); return; }
        g_ti++;
        sym_t *ap = sym_lookup(ap_t->sp, ap_t->len);
        if (!ap) { err_set("undeclared name"); return; }
        if (name_eqn("va_end", t->sp, t->len)) {
            accept_op(OP_RP);
            e_mov_eax(0);
            return;
        }
        if (!accept_op(OP_COMMA)) { err_set("expected ,"); return; }
        if (is_start) {
            token_t *lp = cur();
            if (lp->kind != TK_ID) { err_set("expected identifier"); return; }
            g_ti++;
            sym_t *last = sym_lookup(lp->sp, lp->len);
            if (!last) { err_set("undeclared name"); return; }
            accept_op(OP_RP);
            /* ap = (char*)&last + sizeof(last) */
            e_lea_eax_ebp(last->off);
            e_add_eax_imm8(4);
            e_mov_local_ebp(ap->off);
            e_mov_eax(0);
            return;
        }
        /* va_arg(ap, T) */
        int asz = 4, aptr = 0, ast = -1, auns = 0, aconst = 0;
        if (!parse_type(&asz, &aptr, &ast, &auns, &aconst)) {
            err_set("va_arg type expected"); return;
        }
        accept_op(OP_RP);
        int step = aptr ? 4 : asz; if (step < 1) step = 4;  /* pointer slot is 4 bytes (G-VA-1) */
        e_mov_eax_ebp(ap->off);   /* eax = ap pointer */
        e_push_eax();
        e_ld_eax_ptr();           /* eax = *(T*)ap (value) */
        e_mov_ecx_eax();          /* ecx = value */
        e_pop_eax();              /* eax = ap pointer */
        e_add_eax_imm8(step);     /* ap += sizeof(T) */
        e_mov_local_ebp(ap->off);
        e_mov_eax_ecx();          /* eax = value */
        return;
    }

    /* api -> name ( ... ) */
    if (peek(0)->kind == TK_ID && name_eqn("api", t->sp, t->len) &&
        peek_op(1, OP_ARROW)) {
        int slot = api_slot(peek(2));
        if (slot < 0) { err_set("unknown api function"); return; }
        g_ti += 3;
        if (!accept_op(OP_LP)) { err_set("expected ("); return; }
        int n = push_args();
        ob8(0xA1); ob32(0);                    /* mov eax,[api_slot] */
        if (g_napiref < APIREF_MAX) g_apiref[g_napiref++] = (int)ob_at() - 4;
        else err_set("too many api calls");
        if (slot * 4 > 127) { ob8(0xFF); ob8(0x90); ob32((uint32_t)(slot * 4)); }
        else { ob8(0xFF); ob8(0x50); ob8((uint32_t)(slot * 4)); }
        e_add_esp(n * 4);
        g_ex_fp = 0; g_ex_psz = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
        return;
    }

    sym_t *s = sym_lookup(t->sp, t->len);
    if (!s) {
        const_t *c = c_find(t->sp, t->len);
        if (c) { e_mov_eax(c->val); g_ti++; return; }
        err_set("undeclared name");
        return;
    }
    g_ti++;

    if (s->kind == SY_FUNC && at_op(OP_LP)) {
        int sret = (s->stidx >= 0 && !s->is_ptr && !s->is_arr);
        int temp_off = 0;
        if (sret) {
            /* caller-side hidden sret slot: a temp object in this frame, its
             * address passed as the leftmost (last-pushed) argument.  The
             * slot lives in the caller frame and is reclaimed on return. */
            int tsz = g_st[s->stidx].size;
            int tdw = (tsz + 3) >> 2;
            g_frame += tdw * 4;
            temp_off = -g_frame;
        }
        g_ti++;                                   /* ( */
        int n = push_args();
        if (sret) {
            e_lea_eax_ebp(temp_off);              /* eax = &temp slot */
            e_push_eax();                         /* hidden sret arg, pushed last */
        }
        ob8(0xE8); ob32(0);
        if ((uint32_t)g_ncall < g_call_cap) {
            g_call_at[g_ncall] = (int)ob_at() - 4;
            g_call_sym[g_ncall] = (int)(s - g_sym);
            g_ncall++;
        } else err_set("too many calls");
        e_add_esp((n + (sret ? 1 : 0)) * 4);
        g_ex_fp = s->is_fp ? s->is_fp : 0;   /* M1b: floating return value */
        g_ex_pdepth = 0; g_ex_pfp = 0; g_ex_bsz = 0;
        /* postfix ->member on a call result: peek(n)->kind etc.  The
         * function's declared return type (a struct pointer) supplies the
         * member offsets. */
        int first_arrow = 1;
        int cur_st = s->stidx;
        for (;;) {
            if (sret && at_op(OP_DOT)) {
                /* by-value struct return: eax holds the current struct object
                 * base.  Follow the member chain: nested struct/union members
                 * keep the base address; only a scalar leaf loads the value. */
                g_ti++;
                token_t *mn = cur();
                if (mn->kind != TK_ID) { err_set("member name expected"); return; }
                stdef_t *d = &g_st[cur_st];
                int msz = 4, mptr = 0, marr = 0, muns = 0, mst = -1, mfp = 0;
                int moff = st_member(d, mn->sp, mn->len, &msz, &mptr, &marr,
                                      &muns, &mst, &mfp);
                g_ti++;
                if (moff < 0) { err_set("no such member"); return; }
                if (moff) { ob8(0x81); ob8(0xC0); ob32((uint32_t)moff); }
                if (mptr) { e_ld_eax_ptr(); cur_st = -1; g_ex_fp = 0; }
                else if (marr) { cur_st = -1; g_ex_fp = 0; }
                else if (mst >= 0) { cur_st = mst; g_ex_fp = 0; }
                else { e_ld_eax_ptr(); g_ex_fp = mfp; }
                first_arrow = 0;
                continue;
            }
            if (at_op(OP_ARROW) && s->stidx >= 0) {
                g_ti++;
                token_t *mn = cur();
                if (mn->kind != TK_ID) { err_set("member name expected"); return; }
                stdef_t *d = &g_st[s->stidx];
                int msz = 4, mptr = 0, marr = 0;
                int moff = st_member(d, mn->sp, mn->len, &msz, &mptr, &marr, 0, 0, 0);
                g_ti++;
                if (moff < 0) { err_set("no such member"); return; }
                /* call result is already the struct pointer; a by-value return is not */
                if (!first_arrow || !s->is_ptr) e_ld_eax_ptr();
                if (moff) { ob8(0x81); ob8(0xC0); ob32((uint32_t)moff); }
                if (!mptr || !at_op(OP_ARROW)) e_ld_eax_ptr();   /* value at chain end */
                g_ex_fp = 0;
                first_arrow = 0;
                continue;
            }
            break;
        }
        return;
    }
    if (s->kind == SY_FUNC) {
        /* function name used as an rvalue (not called): yield its entry address */
        e_mov_eax(0);
        if (g_nfnrel < FNREL_MAX) {
            g_fnrel_at[g_nfnrel] = (int)ob_at() - 4;
            g_fnrel_sym[g_nfnrel] = (int)(s - g_sym);
            g_nfnrel++;
        } else err_set("too many function addresses");
        return;
    }
    /* SY_FPTR slot, or a pointer-typed local/global used directly as a
     * callee (`fp = add; fp(1,2);`): indirect call through the slot value. */
    if (s->kind == SY_FPTR || (s->kind == SY_LVAR && s->is_ptr)) {
        int idx = -1;
        if (s->kind == SY_FPTR && s->off != 0 && at_op(OP_LSB)) {
            token_t *ix = peek(1);
            if (ix->kind == TK_NUM && peek_op(2, OP_RSB) && peek_op(3, OP_LP)) {
                idx = ix->num;
                g_ti++; g_ti++; g_ti++;
            }
        }
        if (idx >= 0) {
            if (at_op(OP_LP)) {
                g_ti++;                               /* ( */
                int n = push_args();
                e_mov_eax_ebp(s->off + idx * 4);
                ob8(0xFF); ob8(0xD0);                 /* call eax */
                e_add_esp(n * 4);
                g_ex_psz = 0;            /* call result is a scalar, not a pointer */
                g_ex_fp = (s->kind == SY_FPTR) ? s->is_fp : 0;
                g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
                return;
            }
        } else if (at_op(OP_LSB) && peek_op(2, OP_RSB) && peek_op(3, OP_LP)) {
            /* variable / non-constant index into an fptr array: fa[i](...).
             * Walk the chain to the element address, save it across argument
             * evaluation, reload the fptr and indirect-call through it.
             * Plain `p[i]` rvalues (no trailing call) keep the shared tail. */
            gen_lvalue(s, 0);
            g_ti++;                                   /* ( */
            ob8(0x89); ob8(0xC2);                     /* edx = element address */
            int n = push_args();
            ob8(0x89); ob8(0xD0);                     /* eax = element address */
            e_ld_eax_ptr();                           /* eax = fptr target */
            ob8(0xFF); ob8(0xD0);                     /* call eax */
            e_add_esp(n * 4);
            g_ex_psz = 0;
            g_ex_fp = (s->kind == SY_FPTR) ? s->is_fp : 0;
            g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
            return;
        }
        if (at_op(OP_LP)) {
            g_ti++;                                   /* ( */
            int n = push_args();
            gen_lvalue(s, 1);                    /* eax = function pointer */
            ob8(0xFF); ob8(0xD0);                     /* call eax */
            e_add_esp(n * 4);
            g_ex_psz = 0;            /* call result is a scalar, not a pointer */
            g_ex_fp = (s->kind == SY_FPTR) ? s->is_fp : 0;
            g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
            return;
        }
    }
    /* member/arrow fptr tail call: b.fp(...) / bp->fp(...).  Lookahead over the
     * .member/->member suffix confirms a trailing '('; walk the chain to the
     * slot address, hold it in edx (free across argument evaluation), eval
     * args, reload the address, load the fptr, indirect call.  Balanced:
     * args dropped by add esp; no extra stack slot. */
    {
        int mc = 0;
        token_t *p = peek(0);
        if (p->kind == TK_PUNCT && (p->op == OP_DOT || p->op == OP_ARROW) &&
            peek(1)->kind == TK_ID && peek_op(2, OP_LP)) mc = 1;
        if (mc) {
            gen_lvalue(s, 0);            /* walk chain, eax = slot address */
            if (!at_op(OP_LP)) { err_set("expected ("); return; }
            g_ti++;
            ob8(0x89); ob8(0xC2);       /* edx = slot address (free reg across args) */
            int n = push_args();
            ob8(0x89); ob8(0xD0);       /* eax = slot address */
            e_ld_eax_ptr();             /* eax = fptr target */
            ob8(0xFF); ob8(0xD0);       /* call eax */
            e_add_esp(n * 4);           /* drop args */
            g_ex_psz = 0; g_ex_uns = 0; g_ex_fp = 0;
            g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
            return;
        }
    }
    gen_lvalue(s, 1);
}

static void gen_unary(void) {
    if (at_kw("sizeof")) {
        g_ti++;
        if (!accept_op(OP_LP)) { err_set("expected ("); return; }
        int deref = 0;
        if (accept_op(OP_STAR)) deref = 1;
        int sz = 4, esz = 4;
        token_t *tt = cur();
        if (at_op(OP_AMP)) {
            /* sizeof(&x): the address of any object is a plain pointer */
            g_ti++;
            if (cur()->kind != TK_ID) { err_set("sizeof expects expression"); return; }
            g_ti++;
            deref = 0;
        } else if (tt->kind == TK_ID && !is_type_kw_at(tt)) {
            alias_t *a = al_find(tt->sp, tt->len);
            sym_t *vs = sym_lookup(tt->sp, tt->len);
            if (a) {
                g_ti++;
                sz = a->ptr ? 4 : (a->stidx >= 0 ? g_st[a->stidx].size : a->asize);
                esz = a->ptr ? (a->ptr >= 2 ? 4 : a->asize) : (a->stidx >= 0 ? g_st[a->stidx].size : a->asize);
                if (deref) sz = (a->ptr >= 2) ? 4 : (a->stidx >= 0 ? g_st[a->stidx].size : a->asize);
            } else if (vs) {
                g_ti++;
                esz = vs->is_ptr ? (vs->is_ptr >= 2 ? 4 : vs->sz) : vs->sz;
                if (deref)      sz = (vs->stidx >= 0) ? g_st[vs->stidx].size
                                   : (vs->is_ptr >= 2 ? 4 : vs->sz);
                else if (vs->is_arr) sz = dimprod(vs->dim, 0, vs->ndim) * (vs->is_ptr ? 4 : vs->sz);
                else            sz = vs->is_ptr ? 4 : vs->sz;
            } else { err_set("sizeof expects type"); return; }
        } else {
            int tsz = 4, tp = 0, tst = -1;
            if (!parse_type(&tsz, &tp, &tst, 0, 0)) { err_set("sizeof expects type"); return; }
            sz = (tp > 0) ? 4 : ((tst >= 0) ? g_st[tst].size : tsz);
            esz = (tp > 0) ? (tp >= 2 ? 4 : tsz) : ((tst >= 0) ? g_st[tst].size : tsz);
            if (deref) sz = (tp >= 2) ? 4 : ((tst >= 0) ? g_st[tst].size : tsz);
        }
        /* sizeof(expression): walk the postfix chain and take the size of the
         * object it names -- `a[0]` yields the element size, `s.m` a member. */
        for (;;) {
            if (at_op(OP_LSB)) {
                g_ti++;
                int d = 1;
                while (cur()->kind != TK_EOF && d) {
                    if (at_op(OP_LSB)) d++;
                    else if (at_op(OP_RSB)) d--;
                    if (g_tok[g_ti].kind != TK_EOF) g_ti++;
                }
                sz = esz;
            } else if (at_op(OP_DOT) || at_op(OP_ARROW)) {
                g_ti++;
                if (cur()->kind == TK_ID) g_ti++;
                sz = esz;                  /* member width: scalars in practice */
            } else break;
        }
        if (!accept_op(OP_RP)) { err_set("expected )"); return; }
        e_mov_eax(sz);
        g_ex_psz = 0;                 /* #58: sizeof is never a pointer */
        g_ex_fp = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
        return;
    }
    /* _Alignof / alignof(类型): i386 默认对齐要求（char 1，short 2，
     * 其余标量/指针/结构体 4；double 按 i386 默认 4）。 */
    if (at_kw("_Alignof")) {
        g_ti++;
        if (!accept_op(OP_LP)) { err_set("alignof expects ("); return; }
        int asz = 4, apt = 0, ast = -1, auns = 0, ac = 0;
        if (!parse_type(&asz, &apt, &ast, &auns, &ac)) {
            err_set("alignof expects type"); return;
        }
        if (!accept_op(OP_RP)) { err_set("expected )"); return; }
        int align = 4;
        if (apt) align = 4;
        else if (ast >= 0) align = 4;
        else if (asz == 1) align = 1;
        else if (asz == 2) align = 2;
        e_mov_eax(align);
        g_ex_psz = 0; g_ex_fp = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
        return;
    }
    int o = tok_op();
    if (g_tok[g_ti].kind == TK_PUNCT) {
        if (o == OP_NOT)   {
            g_ti++; gen_unary();
            if (g_ex_fp) { e_test_cond(); e_setcc(0x4); g_ex_fp = 0; }
            else e_test_setcc(0x4);
            g_ex_psz = 0; g_ex_fp = g_ex_fp; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
            return;
        }
        if (o == OP_MINUS) {
            g_ti++; gen_unary();
            if (g_ex_fp == 1) { ob8(0x35); ob32(0x80000000); }          /* xor eax,sign */
            else if (g_ex_fp == 2) { ob8(0x81); ob8(0xF2); ob32(0x80000000); } /* xor edx,sign */
            else e_neg_eax();
            g_ex_psz = 0;
            return;
        }
        if (o == OP_TILDE) { g_ti++; gen_unary(); e_not_eax(); g_ex_psz = 0; g_ex_fp = 0; return; }
        if (o == OP_AMP)   {
            g_ti++;
            token_t *a = cur();
            if (a->kind == TK_ID) {
                sym_t *as = sym_lookup(a->sp, a->len);
                if (as && as->kind != SY_FUNC) {
                    g_ti++;
                    gen_lvalue(as, 0);
                    g_ex_psz = g_lv_sz;   /* #58: &x points at an object of size g_lv_sz */
                    g_ex_pfp = g_lv_fp;
                    g_ex_pdepth = 1;
                    g_ex_bsz = g_lv_sz;
                    g_ex_fp = 0;
                    return;
                }
            }
            /* B-3/d62: `&*X` cancels one adjacent address-of/deref pair;
             * the removed '*' is dropped and the remainder X evaluates
             * normally (so `&**pp` ≡ `*pp`, only the outer pair cancels). */
            if (at_op(OP_STAR)) {
                g_ti++;                       /* canceling '*' */
                gen_unary();
                g_ex_psz = g_lv_sz;
                g_ex_pfp = g_lv_fp;
                g_ex_pdepth = 1;
                g_ex_bsz = g_lv_sz;
                g_ex_fp = 0;
                return;
            }
            gen_unary();
            g_ex_psz = 0;
            g_ex_fp = 0;
            return;
        }   /* address-of */
        if (o == OP_STAR)  {
            g_ti++;
            gen_unary();
            /* inner deref of a multi-star assignment target still walks one
             * level; only the outermost star (consumed by the assign branch)
             * keeps the address.  The flag is reset there after the walk. */
            if (g_star_no_load) g_star_no_load = 0;
            if (g_ex_pdepth >= 2) {
                e_ld_eax_ptr();
                g_ex_pdepth -= 1;
                g_ex_psz = (g_ex_pdepth >= 2) ? 4 : g_ex_bsz;
                g_ex_fp = 0;
                g_ex_uns = 0;
                return;
            }
            if (g_ex_pfp == 2 && g_ex_psz == 8) {
                e_load_val_eax(8, 2); g_ex_fp = 2;
                g_ex_psz = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0; g_ex_uns = 0;
                return;
            }
            if (g_ex_pfp == 1 && g_ex_psz == 4) {
                e_load_val_eax(4, 1); g_ex_fp = 1;
                g_ex_psz = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0; g_ex_uns = 0;
                return;
            }
            if (g_ex_psz == 1) { if (g_ex_uns) e_ldzx_eax_ptr(); else e_ldsx_eax_ptr(); }
            else                e_ld_eax_ptr();
            g_ex_psz = 0; g_ex_uns = 0;   /* #58: deref result is a scalar here */
            g_ex_fp = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
            return;
        }
        if (o == OP_PLUS)  { g_ti++; gen_unary(); return; }
        if (o == OP_INC || o == OP_DEC) {       /* prefix ++/-- */
            g_ti++;
            token_t *op = cur();
            if (op->kind == TK_ID) {
                sym_t *vs = sym_lookup(op->sp, op->len);
                if (vs && vs->kind != SY_FUNC) {
                    g_ti++;
                    gen_lvalue(vs, 0);
                    do_incdec(o, 1);
                    g_ex_psz = 0;
                    return;
                }
            }
            err_set("bad prefix ++");
            return;
        }
    }
    gen_postfix();
}

static int binop_prec(void) {
    if (g_tok[g_ti].kind != TK_PUNCT) return -1;
    switch (g_tok[g_ti].op) {
    case OP_OROR:    return 2;
    case OP_ANDAND:  return 3;
    case OP_PIPE:    return 4;
    case OP_CARET:   return 5;
    case OP_AMP:     return 6;
    case OP_EQ: case OP_NE: return 7;
    case OP_LT: case OP_GT: case OP_LE: case OP_GE: return 8;
    case OP_SHL: case OP_SHR: return 9;
    case OP_PLUS: case OP_MINUS: return 10;
    case OP_STAR: case OP_SLASH: case OP_PERCENT: return 11;
    default: return -1;
    }
}

static void gen_binary(int minprec) {
    int lpsz, luns, lfp, lpfp, lpdepth, lbsz;
    int runs = 0;
    gen_unary();
    lpsz = g_ex_psz;                      /* #58: left operand pointee size */
    luns = g_ex_uns;
    lfp = g_ex_fp;                        /* M1b: left floating kind */
    lpfp = g_ex_pfp; lpdepth = g_ex_pdepth; lbsz = g_ex_bsz;
    for (;;) {
        int prec = binop_prec();
        if (prec < minprec) break;
        int op = g_tok[g_ti].op;
        g_ti++;
        if (op == OP_ANDAND) {
            g_ex_fp = lfp; e_test_cond(); g_ex_fp = 0;
            int j = e_jz_fwd();
            gen_binary(prec + 1);
            if (g_ex_fp) { e_test_cond(); g_ex_fp = 0; e_setcc(0x5); }  /* setne */
            else e_test_setcc(0x5);
            int e = e_jmp_fwd();
            e_patch_here(j);
            e_mov_eax(0);
            e_patch_here(e);
            lfp = 0; lpsz = 0; luns = 0; lpfp = 0; lpdepth = 0; lbsz = 0;
            g_ex_fp = 0; g_ex_psz = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0; g_ex_uns = 0;
            continue;
        }
        if (op == OP_OROR) {
            g_ex_fp = lfp; e_test_cond(); g_ex_fp = 0;
            int j = e_jnz_fwd();
            gen_binary(prec + 1);
            if (g_ex_fp) { e_test_cond(); g_ex_fp = 0; e_setcc(0x5); }
            else e_test_setcc(0x5);
            int e = e_jmp_fwd();
            e_patch_here(j);
            e_mov_eax(1);
            e_patch_here(e);
            lfp = 0; lpsz = 0; luns = 0; lpfp = 0; lpdepth = 0; lbsz = 0;
            g_ex_fp = 0; g_ex_psz = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0; g_ex_uns = 0;
            continue;
        }
        if (lfp == 2) e_save_val(2);       /* left value, [esp] = low dword */
        else e_push_eax();
        gen_binary(prec + 1);
        {
            int rfp = g_ex_fp;
            runs = g_ex_uns;
            int is_cmp = (op == OP_EQ || op == OP_NE || op == OP_LT ||
                          op == OP_GT || op == OP_LE || op == OP_GE);
            int is_arith = (op == OP_PLUS || op == OP_MINUS ||
                            op == OP_STAR || op == OP_SLASH);
            if ((lfp || rfp) && (is_cmp || is_arith)) {
                g_ex_psz = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0; g_ex_uns = 0;
                if (is_cmp) {
                    e_fp_cmp(op, lfp, rfp);
                    lfp = 0; lpsz = 0; luns = 0; lpfp = 0; lpdepth = 0; lbsz = 0;
                    g_ex_fp = 0;
                } else {
                    int cm = e_fp_bin(op, lfp, rfp);
                    lfp = cm; lpsz = 0; luns = 0; lpfp = 0; lpdepth = 0; lbsz = 0;
                    g_ex_fp = cm;
                }
                continue;
            }
            if (lfp || rfp) { err_set("bad operator on floating operand"); return; }
        }
        e_pop_ecx();                        /* ecx = left, eax = right */
        /* #58: pointer arithmetic used to be emitted raw, so `p + i`
         * advanced one byte and `q - p` yielded a byte count.  Scale the
         * integer side by the pointee size (ecx=left is preserved). */
        if (lpsz > 1 && g_ex_psz == 0 &&
            (op == OP_PLUS || op == OP_MINUS)) {
            ob8(0x69); ob8(0xC0); ob32((uint32_t)lpsz);   /* imul eax,eax,imm */
        }
        g_ex_fp = 0;
        g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
        switch (op) {
        case OP_PLUS:
            e_bin_eax_ecx(0x01);
            if (lpsz > 0) {
                g_ex_psz = lpsz; g_ex_uns = luns;              /* ptr+int keeps pointee */
                g_ex_pfp = lpfp; g_ex_pdepth = lpdepth; g_ex_bsz = lbsz;
            } else { g_ex_psz = 0; g_ex_uns = 0; }
            break;
        case OP_MINUS:
            e_bin_ecx(0x29);                /* sub ecx,eax */
            if (lpsz > 1 && g_ex_psz > 0) {
                /* pointer difference: byte count -> element count */
                ob8(0x99);                                /* cdq */
                ob8(0xB9); ob32((uint32_t)lpsz);          /* mov ecx,imm */
                ob8(0xF7); ob8(0xF9);                     /* idiv ecx */
            }
            g_ex_psz = 0; g_ex_uns = 0;
            break;
        case OP_STAR:    e_imul_ecx(); g_ex_psz = 0; g_ex_uns = 0; break;  /* imul eax,ecx */
        /* left is in ecx, right in eax: xchg puts the right side in ecx */
        case OP_SLASH:   ob8(0x87); ob8(0xC8);
                         if (luns || runs) { ob8(0x31); ob8(0xD2); } /* xor edx,edx */
                         else ob8(0x99);                              /* cdq */
                         ob8(0xF7); ob8(0xF9); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_PERCENT: ob8(0x87); ob8(0xC8);
                         if (luns || runs) { ob8(0x31); ob8(0xD2); }
                         else ob8(0x99);
                         ob8(0xF7); ob8(0xF9);
                         ob8(0x89); ob8(0xD0); g_ex_psz = 0; g_ex_uns = 0; break; /* mov eax,edx */
        case OP_AMP:     e_bin_eax_ecx(0x21); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_PIPE:    e_bin_eax_ecx(0x09); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_CARET:   e_bin_eax_ecx(0x31); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_SHL:     ob8(0x87); ob8(0xC8); ob8(0xD3); ob8(0xE0); g_ex_psz = 0; g_ex_uns = 0; break; /* xchg eax,ecx; shl eax,cl */
        case OP_SHR:     ob8(0x87); ob8(0xC8); ob8(0xD3);
                         if (luns || runs) ob8(0xE8);              /* shr eax,cl */
                         else ob8(0xF8);                           /* sar eax,cl */
                         g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_EQ: e_cmp_eax_ecx(); e_setcc(0x4); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_NE: e_cmp_eax_ecx(); e_setcc(0x5); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_LT: e_cmp_eax_ecx(); e_setcc((luns || runs) ? 0x2 : 0xC); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_GT: e_cmp_eax_ecx(); e_setcc((luns || runs) ? 0x7 : 0xF); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_LE: e_cmp_eax_ecx(); e_setcc((luns || runs) ? 0x6 : 0xE); g_ex_psz = 0; g_ex_uns = 0; break;
        case OP_GE: e_cmp_eax_ecx(); e_setcc((luns || runs) ? 0x3 : 0xD); g_ex_psz = 0; g_ex_uns = 0; break;
        default: err_set("bad operator"); return;
        }
        lfp = 0; lpfp = 0; lpdepth = 0; lbsz = 0;
        if (op == OP_PLUS && lpsz > 0) { lfp = 0; lpfp = g_ex_pfp; lpdepth = g_ex_pdepth; lbsz = g_ex_bsz; }
    }
}

/* assignment: `lvalue OP= rhs`; lvalue may carry [index] / .member / ->member */
static void gen_assign_expr(void) {
    token_t *t = cur();
    if (t->kind == TK_PUNCT && t->op == OP_STAR) {
        /* *expr = v / *expr op= v : deref assignment (single-star target).
         * Lookahead walks the unary chain (with nesting and postfix ++/--),
         * looking for an assignment operator at depth 0. */
        int j = 1, pl = 0, hit = 0;
        for (;;) {
            token_t *x = peek(j);
            if (x->kind == TK_EOF) break;
            if (x->kind == TK_PUNCT && (x->op == OP_LP || x->op == OP_LSB)) { pl++; j++; continue; }
            if (x->kind == TK_PUNCT && (x->op == OP_RP || x->op == OP_RSB)) { pl--; j++; continue; }
            if (x->kind == TK_PUNCT && (x->op == OP_INC || x->op == OP_DEC)) { j++; continue; }
            /* inner unary '*' derefs belong to the lvalue (`**pp = ..`); skip
             * them instead of treating the first depth-0 punct as a stop. */
            if (x->kind == TK_PUNCT && x->op == OP_STAR) { j++; continue; }
            if (pl == 0 && x->kind == TK_PUNCT) {
                int o = x->op;
                if (o == OP_ASG || o == OP_PLUSASG || o == OP_MINUSASG ||
                    o == OP_MULASG || o == OP_DIVASG || o == OP_MODASG ||
                    o == OP_ANDASG || o == OP_ORASG || o == OP_XORASG) hit = 1;
                break;
            }
            j++;
        }
        if (hit) {
            int o = peek(j)->op;
            int tdepth, tsz, tfp, tl;
            g_star_no_load = 1;
            g_ti++;                          /* consume '*' */
            gen_unary();                     /* eax = target address */
            g_star_no_load = 0;              /* one-shot: must not leak into the next '*' */
            tdepth = g_ex_pdepth;
            tfp = (tdepth >= 2) ? 0 : g_ex_pfp;
            tsz = (tdepth >= 2) ? 4 : (g_ex_psz ? g_ex_psz : 4);
            tl = tfp;
            e_push_eax();
            if (o == OP_ASG) {
                g_ti++;                      /* consume op */
                gen_assign_expr();           /* rhs -> eax */
                if (g_ex_fp != tfp) e_fp_conv(g_ex_fp, tfp);
                e_pop_ecx();
                e_store_val_ecx(tsz, tfp);
                g_ex_fp = tfp;
                return;
            }
            if (tfp) {                       /* floating compound store */
                e_mov_eax_sp();              /* eax = address */
                if (tfp == 2) { ob8(0x8B); ob8(0x50); ob8(0x04); ob8(0x8B); ob8(0x00); }
                else { ob8(0x8B); ob8(0x00); }
                e_save_val(tfp);
                g_ti++;
                gen_assign_expr();
                { int cm = e_fp_bin(o, tfp, g_ex_fp);
                  if (cm != tfp) e_fp_conv(cm, tfp); }
                e_pop_ecx();
                e_store_val_ecx(tsz, tfp);
                g_ex_fp = tfp;
                return;
            }
            e_mov_eax_sp(); /* eax=[esp]=addr */
            e_ld_eax_ptr();                  /* eax = old */
            e_mov_ecx_eax();
            e_push_ecx();
            g_ti++;                          /* consume op */
            gen_assign_expr();               /* eax = rhs */
            e_pop_ecx();                     /* ecx = old */
            e_compound(o);
            e_pop_ecx();                     /* ecx = address */
            e_push_eax();
            e_mov_eax_ecx();
            e_mov_ecx_sp(); /* ecx=[esp]=result */
            e_st_eax_ptr();
            e_pop_eax();
            return;
        }
    }
    if (t->kind == TK_ID) {
        /* look past an optional postfix chain to find the assignment operator */
        int la = 1;
        for (;;) {
            token_t *x = peek(la);
            if (x->kind == TK_PUNCT && x->op == OP_LSB) {
                int depth = 1; la++;
                while (peek(la)->kind != TK_EOF && depth) {
                    if (peek_op(la, OP_LSB)) depth++;
                    else if (peek_op(la, OP_RSB)) depth--;
                    la++;
                }
            } else if (x->kind == TK_PUNCT && (x->op == OP_DOT || x->op == OP_ARROW)) {
                la++;
                if (peek(la)->kind == TK_ID) la++;
            } else break;
        }
        token_t *nx = peek(la);
        if (nx->kind == TK_PUNCT) {
            int o = nx->op;
            if (o == OP_ASG || o == OP_PLUSASG || o == OP_MINUSASG ||
                o == OP_MULASG || o == OP_DIVASG || o == OP_MODASG ||
                o == OP_ANDASG || o == OP_ORASG || o == OP_XORASG ||
                o == OP_SHLASG || o == OP_SHRASG) {
                sym_t *s = sym_lookup(t->sp, t->len);
                if (s && s->kind != SY_FUNC) {
                    if (s->is_const) { err_set("assignment to const object"); return; }
                    g_ti++;                       /* consume the NAME */
                    /* whole-struct assignment: lhs and rhs are both non-pointer,
                     * non-array struct/union objects.  Guarded strictly so cc.c's
                     * own pointer/array/scalar assignments keep the scalar path. */
                    if (o == OP_ASG && s->stidx >= 0 && !s->is_ptr && !s->is_arr) {
                        token_t *rt = peek(1);
                        token_t *rt2 = peek(2);
                        sym_t *rs = (rt->kind == TK_ID) ? sym_lookup(rt->sp, rt->len) : 0;
                        int call_sret = (rt && rt->kind == TK_ID && rt2 && rt2->op == OP_LP &&
                                         rs && rs->kind == SY_FUNC && rs->stidx >= 0 &&
                                         !rs->is_ptr && !rs->is_arr);
                        int bare_id = 0;
                        if (rs && rs->stidx >= 0 && !rs->is_ptr && !rs->is_arr) {
                            int follow = (rt2 && rt2->kind == TK_PUNCT) ? rt2->op : 0;
                            bare_id = !(follow == OP_DOT || follow == OP_ARROW ||
                                        follow == OP_LSB || follow == OP_LP);
                        }
                        /* chained struct assignment: `r = q = p` parses right-
                         * associatively as `r = (q = p)`.  Compile the inner
                         * assignment first, then block-copy the inner result
                         * object q into r.  dst is saved across the inner expr. */
                        int chained = (rs && rs->stidx >= 0 && !rs->is_ptr &&
                                       !rs->is_arr && rt2 && rt2->kind == TK_PUNCT &&
                                       rt2->op == OP_ASG);
                        if (chained) {
                            int sz = g_st[s->stidx].size;
                            int dw = (sz + 3) >> 2;
                            gen_lvalue(s, 0);          /* eax = lhs dst addr */
                            e_push_eax();              /* save dst across inner */
                            g_ti++;                    /* consume outer '=' */
                            gen_assign_expr();         /* inner `q = p`; q = p */
                            e_pop_ecx();               /* ecx = dst */
                            gen_load(rs, 1);           /* eax = inner result obj */
                            ob8(0x89); ob8(0xC6);      /* mov esi,eax (src base) */
                            for (int i = 0; i < dw; ++i) {
                                ob8(0x8B); ob8(0x56); ob8((uint8_t)(4 * i)); /* mov edx,[esi+4i] */
                                ob8(0x89); ob8(0x51); ob8((uint8_t)(4 * i)); /* mov [ecx+4i],edx */
                            }
                            g_lv_sz = sz; g_ex_fp = 0;
                            return;
                        }
                        if (bare_id) {
                            int sz = g_st[s->stidx].size;
                            int dw = (sz + 3) >> 2;
                            gen_lvalue(s, 0);          /* eax = lhs address */
                            e_mov_ecx_eax();           /* ecx = dst */
                            gen_load(rs, 1);           /* eax = rhs address */
                            ob8(0x89); ob8(0xC6);      /* mov esi,eax (src base) */
                            for (int i = 0; i < dw; ++i) {
                                ob8(0x8B); ob8(0x56); ob8((uint8_t)(4 * i)); /* mov edx,[esi+4i] */
                                ob8(0x89); ob8(0x51); ob8((uint8_t)(4 * i)); /* mov [ecx+4i],edx */
                            }
                            g_ti += 2;                 /* consume '=' and rhs identifier */
                            g_lv_sz = sz; g_ex_fp = 0;
                            return;
                        }
                        if (call_sret) {
                            /* rhs = struct-returning call: compile it (sret temp slot
                             * address lands in eax), then block-copy temp -> lhs.
                             * dst must be saved across the call: callee trashes ecx. */
                            int sz = g_st[s->stidx].size;
                            int dw = (sz + 3) >> 2;
                            gen_lvalue(s, 0);          /* eax = lhs address */
                            e_push_eax();              /* save dst across the call */
                            g_ti++;                    /* consume '=' */
                            gen_assign_expr();         /* call; eax = sret temp slot addr */
                            ob8(0x89); ob8(0xC6);      /* mov esi,eax (src base) */
                            e_pop_ecx();               /* ecx = dst */
                            for (int i = 0; i < dw; ++i) {
                                ob8(0x8B); ob8(0x56); ob8((uint8_t)(4 * i)); /* mov edx,[esi+4i] */
                                ob8(0x89); ob8(0x51); ob8((uint8_t)(4 * i)); /* mov [ecx+4i],edx */
                            }
                            g_lv_sz = sz; g_ex_fp = 0;
                            return;
                        }
                    }
                    gen_lvalue(s, 0);            /* eax = lvalue address */
                    int es = g_lv_sz;
                    int lvfp = g_lv_fp;
                    int pstep = g_ex_psz;       /* B-2: lhs pointee size (0 = not a pointer) */
                    e_push_eax();                 /* keep lvalue address */
                    if (o == OP_ASG) {
                        g_ti++;
                        gen_assign_expr();        /* rhs -> eax */
                        if (g_ex_fp != lvfp) e_fp_conv(g_ex_fp, lvfp);
                        e_pop_ecx();
                        e_store_val_ecx(es, lvfp);
                        g_ex_fp = lvfp;
                        return;
                    }
                    if (lvfp) {                   /* floating compound assignment */
                        e_mov_eax_sp();           /* eax = address */
                        if (lvfp == 2) { ob8(0x8B); ob8(0x50); ob8(0x04); ob8(0x8B); ob8(0x00); }
                        else { ob8(0x8B); ob8(0x00); }
                        e_save_val(lvfp);
                        g_ti++;
                        gen_assign_expr();
                        { int cm = e_fp_bin(o, lvfp, g_ex_fp);
                          if (cm != lvfp) e_fp_conv(cm, lvfp); }
                        e_pop_ecx();
                        e_store_val_ecx(es, lvfp);
                        g_ex_fp = lvfp;
                        return;
                    }
                    /* compound: old = [addr]; compute; store */
                    e_mov_eax_sp(); /* mov eax,[esp] : address */
                    if (es == 1) e_ldsx_eax_ptr(); else e_ld_eax_ptr();
                    e_mov_ecx_eax();                 /* ecx = old */
                    e_push_ecx();
                    g_ti++;
                    gen_assign_expr();               /* eax = rhs */
                    e_pop_ecx();                     /* ecx = old */
                    /* B-2: pointer compound +=/-= scales the index by the
                     * pointee size, same as plain `p = p + n`. */
                    if ((o == OP_PLUSASG || o == OP_MINUSASG) && pstep > 1) {
                        ob8(0x69); ob8(0xC0); ob32((uint32_t)pstep);
                    }
                    e_compound(o);
                    e_pop_ecx();                     /* ecx = address */
                    e_push_eax();                    /* result */
                    e_mov_eax_ecx();                 /* eax = address */
                    e_mov_ecx_sp(); /* mov ecx,[esp] : result */
                    e_store_sz(es);
                    e_pop_eax();                     /* result */
                    g_ex_fp = 0;
                    return;
                }
            }
        }
    }
    gen_binary(1);
    if (at_op(OP_QMARK)) {                 /* ternary: a ? b : c */
        int bfp;
        g_ti++;
        { int cfp = g_ex_fp; e_test_cond(); g_ex_fp = 0; (void)cfp; }
        int j = e_jz_fwd();
        gen_assign_expr();
        bfp = g_ex_fp;
        int e = e_jmp_fwd();
        e_patch_here(j);
        if (!accept_op(OP_COLON)) err_set("expected :");
        gen_assign_expr();
        if (g_ex_fp != bfp && (g_ex_fp == 0 || bfp == 0)) {
            /* mixed int/float ternary: convert the false arm; the true arm
             * was already emitted with its own type (documented gap) */
        }
        if (bfp > g_ex_fp) g_ex_fp = bfp;
        e_patch_here(e);
    }
}

static void gen_expr(void) {
    gen_assign_expr();
    while (at_op(OP_COMMA)) { g_ti++; gen_assign_expr(); }
    /* expression statement result type is irrelevant; keep g_ex_fp for callers */
}

/* ====================================================================
 * statements
 * ================================================================== */
static int g_brk[BRK_MAX];   static int g_nbrk;
static int g_cont[BRK_MAX];  static int g_ncont;
static int g_brk_base, g_cont_base;

/* goto labels (stage 3) */
static char g_lbl_name[LBL_MAX * NAME_MAX];  /* LBL_MAX x NAME_MAX, flat */
static int  g_lbl_off[LBL_MAX];      /* code offset of definition; -1 if forward */
static int  g_nlbl;
static int  g_goto_at[LBL_MAX];      /* unresolved forward goto jump site */
static int  g_goto_lbl[LBL_MAX];
static int  g_ngoto;
static int  lbl_decl(const char *sp, int len) {
    for (int i = 0; i < g_nlbl; i++)
        if (name_eqn(&g_lbl_name[i * NAME_MAX], sp, len)) return i;
    if (g_nlbl >= LBL_MAX) { err_set("too many labels"); return 0; }
    int idx = g_nlbl++;
    int k; for (k = 0; k < NAME_MAX; k++) g_lbl_name[idx * NAME_MAX + k] = 0;
    if (len >= NAME_MAX) err_set("identifier too long");   /* N1: >63 chars */
    int L = len > NAME_MAX - 1 ? NAME_MAX - 1 : len;
    sncpy(&g_lbl_name[idx * NAME_MAX], sp, L); g_lbl_off[idx] = -1;
    return idx;
}

/* increment/decrement an lvalue whose address is in EAX; uses g_lv_sz.
 * kind=OP_INC/OP_DEC; prefix=1 gives new value, 0 gives old value. */
/* value in regs -> value +/- 1.0 in regs (x87, stack balanced) */
static void e_fp_step(int fp, int is_inc) {
    if (fp == 2) {
        ob8(0x52); ob8(0x50);                    /* push edx; push eax */
        ob8(0xDD); ob8(0x04); ob8(0x24); e_add_esp(8);   /* fld qword of value */
        ob8(0x68); ob32(0x3FF00000); ob8(0x68); ob32(0); /* push 1.0 (hi,lo) */
        ob8(0xDD); ob8(0x04); ob8(0x24); e_add_esp(8);   /* fld qword 1.0 */
        ob8(0xD9); ob8(0xC9);                    /* fxch st1: st0=value, st1=1.0 */
        if (is_inc) { ob8(0xDE); ob8(0xC1); } else { ob8(0xDE); ob8(0xE9); }
        e_sub_esp(8); ob8(0xDD); ob8(0x1C); ob8(0x24);   /* fstp qword [esp] */
        ob8(0x58); ob8(0x5A);
    } else {
        ob8(0x50); ob8(0xD9); ob8(0x04); ob8(0x24); e_add_esp(4); /* fld dword val */
        ob8(0x68); ob32(0x3F800000); ob8(0xD9); ob8(0x04); ob8(0x24); e_add_esp(4); /* fld 1.0f */
        ob8(0xD9); ob8(0xC9);
        if (is_inc) { ob8(0xDE); ob8(0xC1); } else { ob8(0xDE); ob8(0xE9); }
        e_sub_esp(4); ob8(0xD9); ob8(0x1C); ob8(0x24);
        ob8(0x58);
    }
}
static void do_incdec(int kind, int prefix) {
    int es = g_lv_sz;
    int step = g_lv_step;                      /* pointer: element size */
    if (step < 1) step = 1;
    if (g_lv_fp) {
        int fp = g_lv_fp;
        e_mov_ecx_eax();                         /* ecx = address */
        if (fp == 2) { ob8(0x8B); ob8(0x50); ob8(0x04); ob8(0x8B); ob8(0x00); }
        else { ob8(0x8B); ob8(0x00); }           /* load old into regs */
        if (!prefix) e_save_val(fp);             /* keep old for postfix result */
        e_fp_step(fp, kind == OP_INC);
        e_store_val_ecx(es, fp);                 /* ecx preserved by e_fp_step */
        if (!prefix) e_restore_val(fp);
        g_ex_fp = fp;
        g_ex_psz = 0; g_ex_pfp = 0; g_ex_pdepth = 0; g_ex_bsz = 0;
        return;
    }
    e_push_eax();                              /* [esp]=addr */
    e_mov_eax_sp();           /* eax=[esp]=addr */
    if (es == 1) e_ldsx_eax_ptr(); else e_ld_eax_ptr();   /* eax=old */
    e_push_eax();                              /* [esp]=addr,[esp+4]=old */
    if (kind == OP_INC) { ob8(0x05); ob32((uint32_t)step); } /* add eax,step */
    else                { ob8(0x2D); ob32((uint32_t)step); } /* sub eax,step */
    ob8(0x8B); ob8(0x4C); ob8(0x24); ob8(4);  /* ecx=[esp+4]=addr */
    if (es == 1) { ob8(0x88); ob8(0x01); }    /* mov [ecx],al */
    else         { ob8(0x89); ob8(0x01); }    /* mov [ecx],eax */
    if (prefix) {
        /* result already in eax (new) */
    } else {
        e_mov_eax_sp();      /* eax=[esp]=old */
    }
    e_add_esp(8);
}

/* builtin variadic type: va_list is a char* (4-B pointer slot). */
static int is_va_list_tok(token_t *t) {
    return t_eq(t, "va_list");
}

static int is_type_kw(void) {
    if (is_va_list_tok(cur())) return 1;
    if (at_kw("static") || at_kw("const") || at_kw("signed") || at_kw("unsigned")) return 1;
    if (at_kw("_Noreturn")) return 1;
    if (at_kw("_Alignas")) return 1;
    if (at_kw("int") || at_kw("char") || at_kw("void") || at_kw("short") ||
        at_kw("long") || at_kw("struct") || at_kw("union") ||
        at_kw("enum") ||
        at_kw("float") || at_kw("double")) return 1;
    token_t *t = cur();
    if (t->kind == TK_ID) {
        for (int i = 0; i < g_nalias; i++)
            if (name_eqn(g_alias[i].name, t->sp, t->len)) return 1;
    }
    return 0;
}

/* length-based type-keyword test for a token (text is not NUL-terminated) */
static int is_type_kw_at(token_t *t) {
    if (is_va_list_tok(t)) return 1;
    if (t->kind != TK_ID) return 0;
    if (name_eqn("int", t->sp, t->len) || name_eqn("char", t->sp, t->len) ||
        name_eqn("void", t->sp, t->len) || name_eqn("unsigned", t->sp, t->len) ||
        name_eqn("struct", t->sp, t->len) || name_eqn("union", t->sp, t->len) ||
        name_eqn("short", t->sp, t->len) || name_eqn("long", t->sp, t->len) ||
        name_eqn("float", t->sp, t->len) || name_eqn("double", t->sp, t->len) ||
        name_eqn("signed", t->sp, t->len) || name_eqn("const", t->sp, t->len)) return 1;
    for (int i = 0; i < g_nalias; i++)
        if (name_eqn(g_alias[i].name, t->sp, t->len)) return 1;
    return 0;
}

/* parse a type.  *stidx receives the struct index (>=0) when the type is a
 * struct or a typedef over a struct; pass NULL when unneeded.
 * *uns = 1 for unsigned types; *is_const = 1 for const-qualified. */
static int parse_type(int *sz, int *is_ptr, int *stidx, int *uns, int *is_const) {
    *sz = 4; *is_ptr = 0;
    g_last_fp = 0;
    if (stidx) *stidx = -1;
    if (uns) *uns = 0;
    if (is_const) *is_const = 0;
    int seen_short = 0, seen_long = 0, seen_signed = 0;
    for (;;) {
        if (accept_kw("static")) continue;                 /* storage class: accepted, ignored */
        if (accept_kw("const"))  { if (is_const) *is_const = 1; continue; }
        if (accept_kw("_Noreturn")) continue;              /* C11 noreturn: annotation only; the
                                                            * `noreturn` alias now comes from
                                                            * <stdnoreturn.h> as a macro (M1b) */
        if (accept_kw("signed"))  { if (uns) *uns = 0; seen_signed = 1; continue; }
        if (accept_kw("unsigned")) { if (uns) *uns = 1; continue; }
        if (accept_kw("short"))  { seen_short = 1; continue; }
        if (accept_kw("long")) {
            if (accept_kw("long")) seen_long = 2;  /* long long: 8-B slot (S1) */
            else seen_long = 1;
            continue;
        }
        break;
    }
    accept_kw("static");
    if (is_va_list_tok(cur())) { g_ti++; *sz = 4; *is_ptr = 1; }
    else if (accept_kw("char")) *sz = 1;
    else if (accept_kw("int")) *sz = 4;
    else if (accept_kw("void")) *sz = 4;
    else if (accept_kw("float"))  { *sz = 4; g_last_fp = 1; }   /* IEEE-754 binary32 (M1b) */
    else if (accept_kw("double")) { *sz = 8; g_last_fp = 2; }   /* IEEE-754 binary64 (M1b) */
    else if (accept_kw("enum")) {
        if (cur()->kind == TK_ID) g_ti++;          /* tag ignored */
        if (accept_op(OP_LB)) enum_body();         /* anon enum body, local/global */
        *sz = 4;
    }
    else if (at_kw("struct") || at_kw("union")) {
        /* `struct/union tag v` (tag lookup) or an inline body
         * `union u { ... } v` / `union { ... } v` (parsed here so a local
         * or global declaration can carry its own definition). */
        int anon = 0;
        if (peek_op(1, OP_LB)) anon = 1;
        else if (peek(1)->kind == TK_ID && peek(2)->kind == TK_PUNCT &&
                 peek(2)->op == OP_LB) anon = 1;
        if (anon) {
            stdef_t *d = parse_struct_def();
            if (!d) { err_set("struct/union body expected"); return 0; }
            *sz = d->size;
            if (stidx) *stidx = (int)(d - g_st);
        } else {
            g_ti++;                            /* 'struct' / 'union' keyword */
            token_t *t = cur();
            if (t->kind != TK_ID) { err_set("struct/union tag expected"); return 0; }
            stdef_t *d = st_find(t->sp, t->len);
            if (!d) { err_set("undefined struct"); return 0; }
            g_ti++;
            *sz = d->size;
            if (stidx) *stidx = (int)(d - g_st);
        }
        g_last_fp = 0;
    }
    else if (seen_short || seen_long || seen_signed || (uns && *uns)) {
        /* `short` / `long` / `signed` / `unsigned` with no explicit `int`:
         * int is implied; leave the declarator token in place. */
    }
    else {
        token_t *t = cur();
        if (t->kind != TK_ID) return 0;
        alias_t *a = al_find(t->sp, t->len);
        if (!a) return 0;
        g_ti++;
        *sz = a->sz;
        *is_ptr = a->ptr;
        g_last_fp = a->fp;
        if (stidx) *stidx = a->stidx;
        if (uns) *uns = 0;   /* typedef aliases carry no unsigned flag yet */
    }
    if (seen_short) *sz = 2;
    else if (seen_long == 2) *sz = 8;   /* long long / unsigned long long: 8-B slot */
    else if (seen_long) *sz = 4;   /* i386 ILP32: long is 32-bit */
    for (;;) {
        if (!accept_op(OP_STAR)) break;
        int d = *is_ptr;
        d = d + 1;
        *is_ptr = d;
        accept_kw("const");   /* `char * const p`: const on the pointer itself: consume */
    }
    return 1;
}

static int cexpr_or(void);
static int const_size(void) {
    /* array dimension: a constant expression (literal, enum id, parens or
     * arithmetic such as `OPN_MAX * NAME`), folded with the same cexpr
     * parser used by global/static initialisers.  Anything else (empty [])
     * is an unsized array: return 0 silently. */
    token_t *t = cur();
    if (t->kind != TK_NUM && t->kind != TK_CHR && t->kind != TK_ID &&
        !at_op(OP_MINUS) && !at_op(OP_LP))
        return 0;
    return cexpr_or();
}

/* ---- integer constant expression over the token stream (global/static
 * initialisers: -MAX-1, 1 + 2, bitwise / comparisons, parens, enum ids).
 * Emits no code; returns the folded value. */
static int cexpr_primary(void);
static int cexpr_unary(void);
static int cexpr_mul(void);
static int cexpr_add(void);
static int cexpr_shift(void);
static int cexpr_cmp(void);
static int cexpr_eq(void);
static int cexpr_and(void);
static int cexpr_xor(void);
static int cexpr_or(void);

static int cexpr_primary(void) {
    if (at_op(OP_LP)) { g_ti++; int v=cexpr_or(); accept_op(OP_RP); return v; }
    if (cur()->kind == TK_NUM) { int v=cur()->num; g_ti++; return v; }
    if (cur()->kind == TK_CHR) { int v=cur()->num; g_ti++; return v; }
    if (at_kw("sizeof")) {
        g_ti++;
        if (!accept_op(OP_LP)) { err_set("sizeof expects ("); return 0; }
        int tsz=4, tp=0, tst=-1;
        token_t *tt = cur();
        if (tt->kind == TK_ID && !is_type_kw_at(tt)) {
            alias_t *a = al_find(tt->sp, tt->len);
            sym_t *vs = sym_lookup(tt->sp, tt->len);
            if (a) {
                g_ti++;
                tsz = a->stidx >= 0 ? g_st[a->stidx].size : a->asize;
            }
            else if (vs) { g_ti++; tsz = vs->sz; }
            else { err_set("sizeof expects type"); return 0; }
        } else {
            if (!parse_type(&tsz, &tp, &tst, 0, 0)) { err_set("sizeof expects type"); return 0; }
            tsz = (tst >= 0) ? g_st[tst].size : tsz;
        }
        accept_op(OP_RP);
        return tsz;
    }
    if (cur()->kind == TK_ID) {
        const_t *c = c_find(cur()->sp, cur()->len);
        if (c) { g_ti++; return c->val; }
        err_set("undeclared identifier"); return 0;
    }
    err_set("bad constant expression"); return 0;
}
static int cexpr_unary(void) {
    if (accept_op(OP_MINUS)) return -cexpr_unary();
    if (accept_op(OP_NOT))   return !cexpr_unary();
    if (accept_op(OP_TILDE)) return ~cexpr_unary();
    return cexpr_primary();
}
static int cexpr_mul(void) {
    int v=cexpr_unary();
    for (;;) {
        if (at_op(OP_STAR))      { g_ti++; int r=cexpr_unary(); v*=r; }
        else if (at_op(OP_SLASH)){ g_ti++; int r=cexpr_unary(); v = r? v/r : 0; }
        else if (at_op(OP_PERCENT)){ g_ti++; int r=cexpr_unary(); v = r? v%r : 0; }
        else break;
    }
    return v;
}
static int cexpr_add(void) {
    int v=cexpr_mul();
    for (;;) {
        if (at_op(OP_PLUS))  { g_ti++; v+=cexpr_mul(); }
        else if (at_op(OP_MINUS)){ g_ti++; v-=cexpr_mul(); }
        else break;
    }
    return v;
}
static int cexpr_shift(void) {
    int v=cexpr_add();
    for (;;) {
        if (at_op(OP_SHL)) { g_ti++; int r=cexpr_add(); v<<=r; }
        else if (at_op(OP_SHR)) { g_ti++; int r=cexpr_add(); v>>=r; }
        else break;
    }
    return v;
}
static int cexpr_cmp(void) {
    int v=cexpr_shift();
    for (;;) {
        if (at_op(OP_LT)){ g_ti++; int r=cexpr_shift(); v=v<r; }
        else if (at_op(OP_GT)){ g_ti++; int r=cexpr_shift(); v=v>r; }
        else if (at_op(OP_LE)){ g_ti++; int r=cexpr_shift(); v=v<=r; }
        else if (at_op(OP_GE)){ g_ti++; int r=cexpr_shift(); v=v>=r; }
        else break;
    }
    return v;
}
static int cexpr_eq(void) {
    int v=cexpr_cmp();
    for (;;) {
        if (at_op(OP_EQ)){ g_ti++; int r=cexpr_cmp(); v=(v==r); }
        else if (at_op(OP_NE)){ g_ti++; int r=cexpr_cmp(); v=(v!=r); }
        else break;
    }
    return v;
}
static int cexpr_and(void) {
    int v=cexpr_eq();
    for (;;) { if (at_op(OP_AMP)) { g_ti++; v&=cexpr_eq(); } else break; }
    return v;
}
static int cexpr_xor(void) {
    int v=cexpr_and();
    for (;;) { if (at_op(OP_CARET)) { g_ti++; v^=cexpr_and(); } else break; }
    return v;
}
static int cexpr_or(void) {
    int v=cexpr_xor();
    for (;;) { if (at_op(OP_PIPE)) { g_ti++; v|=cexpr_xor(); } else break; }
    return v;
}
static int cexpr_value(void) { return cexpr_or(); }

/* parse a function-pointer declarator `(*name)(params)` after the return type
 * has been consumed; returns 0 if the cursor is not at `(*`.  The parameters
 * are skipped (arity is not checked in this first cut).  An optional `[N]`
 * between the name and `)` declares an array of function pointers,
 * `(*name[N])(params)`; each slot is one 4-byte pointer. */
static sym_t *parse_fptr_local(int rsz, int rptr, int rst, int uns, int is_const, int rfp) {
    if (!accept_op(OP_LP)) return 0;
    if (!accept_op(OP_STAR)) { err_set("function pointer: expected *"); return 0; }
    token_t *nm = cur();
    if (nm->kind != TK_ID) { err_set("function pointer name expected"); return 0; }
    g_ti++;
    int is_arr = 0, ndim = 0, dim[MAXDIM];
    if (accept_op(OP_LSB)) {
        int d = const_size();
        if (!d) d = 16;
        if (!accept_op(OP_RSB)) err_set("expected ]");
        dim[ndim++] = d;
        is_arr = 1;
    }
    if (!accept_op(OP_RP)) { err_set("function pointer: expected )"); return 0; }
    int np = 0;
    if (accept_op(OP_LP)) {
        if (!at_op(OP_RP)) {
            for (;;) {
                int psz = 4, pp = 0, pst = -1, puns = 0, pconst = 0;
                if (!parse_type(&psz, &pp, &pst, &puns, &pconst)) {
                    err_set("unsupported fptr parameter type"); return 0;
                }
                if (cur()->kind == TK_ID) g_ti++;   /* param name optional */
                while (at_op(OP_LSB)) {
                    g_ti++; const_size(); accept_op(OP_RSB);
                }
                np++;
                if (accept_op(OP_COMMA)) continue;
                break;
            }
        }
        if (!accept_op(OP_RP)) { err_set("function pointer: expected )"); return 0; }
    }
    sym_t *s = local_new(nm->sp, nm->len, 4, 1, is_arr, dim, ndim, rst,
                         uns, 0, is_const);
    if (s) { s->kind = SY_FPTR; s->sz = rsz; s->is_ptr = rptr ? rptr : 1; s->nparams = np;
             s->is_fp = rptr ? 0 : rfp; }   /* is_fp here: return type for indirect calls */
    return s;
}

/* One element of a local brace initialiser: 1-D `int a[N]`, 2-D
 * `int a[R][C] = { {..}, {..} }`, or scalar `int x = { 5 }` (C89 allows
 * the braces).  `off` is the byte offset from ebp, `unit` the element
 * size, `ptr` non-zero when the slot holds a pointer (string literals
 * then store their reloc'd data address).
 * Note: the old inline copy emitted e_mov_eax() BEFORE negating, so
 * `{ -5 }` stored +5; here the value is negated first. */
static int init_elem(sym_t *s, int off, uint32_t unit, int ptr, int fp) {
    if (fp && fp_is_tok(cur()) && unit == (uint32_t)(fp == 2 ? 8 : 4)) {
        int lo, hi;
        if (!fp_const_at(fp, &lo, &hi)) return 0;
        e_mov_eax(lo);
        if (fp == 2) e_mov_edx(hi);
        if (fp == 2) { e_mov_local_ebp(s->off + off); e_mov_local_edx(s->off + off + 4); }
        else e_mov_local_ebp(s->off + off);
        return 1;
    }
    if (cur()->kind == TK_STR && ptr) {
        token_t *st;
        int o, w;
        st = cur();
        if (g_dlen + (uint32_t)st->len + 1 > g_data_cap) { err_set("data section full"); return 0; }
        o = (int)g_dlen;
        w = str_decode((char *)&g_data[g_dlen], (int)g_data_cap - 1 - (int)g_dlen,
                       st->sp, st->len);
        g_dlen += (uint32_t)w;
        if (g_dlen < g_data_cap) g_data[g_dlen++] = 0;
        e_data_addr(o);
        g_ti++;
    } else {
        int v = cexpr_value();
        if (g_err) return 0;
        e_mov_eax(v);
        if (fp) { g_ex_fp = 0; e_fp_conv(0, fp); }
    }
    if (fp == 2) { e_mov_local_ebp(s->off + off); e_mov_local_edx(s->off + off + 4); return 1; }
    if (fp == 1) { e_mov_local_ebp(s->off + off); return 1; }
    e_push_eax();
    e_lea_eax_ebp(s->off + off);
    e_pop_ecx();
    e_store_sz(unit);
    return 1;
}

/* Designated / positional brace initialiser for a local struct object:
 *   struct D d = { .b = 2, .a = 3 };
 *   struct E e = { 1, 2 };                       (positional fallback)
 * Each designator picks the member by name; an anonymous element fills the
 * next member in declaration order.  Members are scalar/pointer in this cut. */
static void init_struct_design(sym_t *s, int base_off) {
    stdef_t *sd = &g_st[s->stidx];
    int mi = 0;
    while (!at_op(OP_RB) && cur()->kind != TK_EOF && !g_err) {
        int moff, msz = 4, mptr = 0, marr = 0, muns = 0, mst = -1, mfp = 0;
        if (at_op(OP_DOT)) {
            g_ti++;
            token_t *mn = cur();
            if (mn->kind != TK_ID) { err_set("member name expected"); return; }
            g_ti++;
            moff = st_member(sd, mn->sp, mn->len, &msz, &mptr, &marr,
                             &muns, &mst, &mfp);
            if (moff < 0) { err_set("no such member"); return; }
            if (!accept_op(OP_ASG)) { err_set("expected ="); return; }
            int k;
            for (k = 0; k < sd->nmemb; k++)
                if (name_eqn(&sd->m_name[k * MEM_NAME], mn->sp, mn->len)) break;
            mi = k + 1;
        } else {
            if (mi >= sd->nmemb) { err_set("too many initialisers"); return; }
            moff = sd->m_off[mi];
            msz  = sd->m_sz[mi]; mptr = sd->m_ptr[mi]; marr = sd->m_arr[mi];
            muns = sd->m_uns[mi]; mst = sd->m_st[mi]; mfp = sd->m_fp[mi];
            mi++;
        }
        if (!init_elem(s, base_off + moff, msz, mptr, mfp)) return;
        accept_op(OP_COMMA);
    }
    accept_op(OP_RB);
}

/* compound literal: ( type [*] [N] ) { ... }
 * The anonymous object is laid out in the data section (its initialiser is a
 * compile-time constant in this cut); the object's address lands in EAX.
 * Returns 1 when the parenthesized form was a compound literal and fully
 * consumed; 0 when the cursor did not match (tokens rolled back to the '(').
 * Supported: 1-D scalar/pointer arrays and scalar/pointer struct members;
 * nested brace blocks fall through to the flat fill. */
static int gen_compound_literal(void) {
    int save = g_ti;
    int sz = 4, ptr = 0, st = -1, uns = 0, cnst = 0;
    int is_arr = 0, dim = 0;
    if (!parse_type(&sz, &ptr, &st, &uns, &cnst)) { g_ti = save; return 0; }
    if (accept_op(OP_LSB)) {
        dim = const_size();
        if (!accept_op(OP_RSB)) { g_ti = save; return 0; }
        is_arr = 1;
    }
    if (!accept_op(OP_RP)) { g_ti = save; return 0; }
    if (!at_op(OP_LB)) { g_ti = save; return 0; }
    g_ti++;                                   /* '{' */
    uint32_t unit = ptr ? 4 : sz;
    int off = g_dlen;
    if (st >= 0) {
        stdef_t *sd = &g_st[st];
        int bytes = sd->size;
        if (g_dlen + (uint32_t)bytes > g_data_cap) { err_set("data section full"); return 0; }
        for (int i = 0; i < bytes; i++) g_data[g_dlen++] = 0;
        int mi = 0;
        while (!at_op(OP_RB) && cur()->kind != TK_EOF && !g_err) {
            int moff, msz = 4, mptr = 0, marr = 0, muns = 0, mst = -1, mfp = 0;
            if (at_op(OP_DOT)) {
                g_ti++;
                token_t *mn = cur();
                if (mn->kind != TK_ID) { err_set("member name expected"); return 0; }
                g_ti++;
                moff = st_member(sd, mn->sp, mn->len, &msz, &mptr, &marr,
                                 &muns, &mst, &mfp);
                if (moff < 0) { err_set("no such member"); return 0; }
                if (!accept_op(OP_ASG)) { err_set("expected ="); return 0; }
                int k;
                for (k = 0; k < sd->nmemb; k++)
                    if (name_eqn(&sd->m_name[k * MEM_NAME], mn->sp, mn->len)) break;
                mi = k + 1;
            } else {
                if (mi >= sd->nmemb) { err_set("too many initialisers"); return 0; }
                moff = sd->m_off[mi];
                msz  = sd->m_sz[mi]; mptr = sd->m_ptr[mi]; marr = sd->m_arr[mi];
                muns = sd->m_uns[mi]; mst = sd->m_st[mi]; mfp = sd->m_fp[mi];
                mi++;
            }
            uint32_t b = (uint32_t)off + (uint32_t)moff;
            if (mfp) {
                /* N3: FP member packed at compile time (IEEE bits), no runtime FP. */
                int lo, hi;
                if (fp_is_tok(cur()) || (at_op(OP_MINUS) && fp_is_tok(peek(1)))) {
                    if (!fp_const_at(mfp, &lo, &hi)) { err_set("bad floating initialiser"); return 0; }
                } else {
                    int v = cexpr_value();
                    if (g_err) return 0;
                    fp_int_bits(v, mfp, &lo, &hi);
                }
                g_data[b]     = (uint8_t)lo;
                g_data[b+1] = (uint8_t)(lo >> 8);
                g_data[b+2] = (uint8_t)(lo >> 16);
                g_data[b+3] = (uint8_t)(lo >> 24);
                if (mfp == 2) {
                    g_data[b+4] = (uint8_t)hi;
                    g_data[b+5] = (uint8_t)(hi >> 8);
                    g_data[b+6] = (uint8_t)(hi >> 16);
                    g_data[b+7] = (uint8_t)(hi >> 24);
                }
            } else {
                int v = cexpr_value();
                if (g_err) return 0;
                g_data[b] = (uint8_t)v;
                if (msz >= 2) g_data[b+1] = (uint8_t)(v >> 8);
                if (msz >= 3) g_data[b+2] = (uint8_t)(v >> 16);
                if (msz >= 4) g_data[b+3] = (uint8_t)(v >> 24);
            }
 accept_op(OP_COMMA);
        }
        accept_op(OP_RB);
    } else {
        int idx = 0;
        while (!at_op(OP_RB) && cur()->kind != TK_EOF && !g_err) {
            int elem = idx;
            if (at_op(OP_LSB)) {
                g_ti++;
                elem = const_size();
                if (!accept_op(OP_RSB)) { err_set("expected ]"); return 0; }
                if (!accept_op(OP_ASG)) { err_set("expected ="); return 0; }
            }
            int v = cexpr_value();
            if (g_err) return 0;
            uint32_t b = (uint32_t)off + (uint32_t)(elem * (int)unit);
            if (b + 4 > g_data_cap) { err_set("data section full"); return 0; }
            if ((uint32_t)g_dlen < b + 4) g_dlen = b + 4;
            g_data[b] = (uint8_t)v;
            g_data[b+1] = (uint8_t)(v >> 8);
            g_data[b+2] = (uint8_t)(v >> 16);
            g_data[b+3] = (uint8_t)(v >> 24);
            idx = elem + 1;
            accept_op(OP_COMMA);
        }
        accept_op(OP_RB);
    }
    e_data_addr(off);
    g_ex_psz = unit; g_ex_pdepth = 1; g_ex_pfp = 0; g_ex_bsz = (ptr ? 4 : sz);
    g_ex_fp = 0; g_ex_uns = uns;
    return 1;
}

/* swallow an `alignas ( constant )` / `_Alignas ( constant )` attribute
 * prefix; alignment enforcement is not implemented yet (M1b), the slot
 * keeps the default 4-B alignment.  Only a single constant operand is
 * skipped; nested parens are not expected in this placeholder cut. */
static void parse_alignas(void) {
    g_align = 0;
    /* 仅保留 C11 关键字 `_Alignas`；`alignas` 拼写由 <stdalign.h> 宏引入，
     * 未含头时是普通标识符，不得在此吞掉（负向对照）。 */
    if (!at_kw("_Alignas")) return;
    g_ti++;
    accept_op(OP_LP);
    if (cur()->kind == TK_NUM) {
        g_align = cur()->num; g_ti++;
        if (g_align <= 0 || (g_align & (g_align - 1)) != 0) err_set("bad alignment");
    } else {
        err_set("bad alignment");
    }
    accept_op(OP_RP);
}

static void gen_local_decl(int need_semi) {
    int sz, ptr, st = -1, uns = 0, is_const = 0, fp = 0;
    int is_arr = 0, ndim = 0, dim[MAXDIM];
    alias_t *ta = 0;
    if (cur()->kind == TK_ID) {
        alias_t *q = al_find(cur()->sp, cur()->len);
        if (q) ta = q;
    }
    parse_alignas();
    if (!parse_type(&sz, &ptr, &st, &uns, &is_const)) { err_set("type expected"); return; }
    fp = g_last_fp;
    for (;;) {
        sym_t *s;
        is_arr = 0; ndim = 0;
        if (at_op(OP_LP)) {
            s = parse_fptr_local(sz, ptr, st, uns, is_const, fp);
            if (!s) return;
        } else {
            while (at_op(OP_STAR)) g_ti++;     /* per-declarator `*` in `char *a, *b;` */
            token_t *nm = cur();
            if (nm->kind != TK_ID) { err_set("name expected"); return; }
            g_ti++;
            if (accept_op(OP_LSB)) {                 /* up to MAXDIM dimensions */
                for (;;) {
                    int d = const_size();
                    if (!d) d = 16;
                    if (!accept_op(OP_RSB)) err_set("expected ]");
                    if (ndim >= MAXDIM) { err_set("too many array dimensions"); return; }
                    dim[ndim++] = d;
                    if (!at_op(OP_LSB)) break;
                    g_ti++;
                }
                is_arr = 1;
                if (ptr && ndim > 1) { err_set("array of pointers: only 1 dimension"); return; }
            }
            if (ta && ta->arr) {
                ndim = ta->ndim;
                for (int k = 0; k < ndim; k++) dim[k] = ta->dim[k];
                sz = ta->sz;
                if (!ptr) is_arr = 1;
            }
            s = local_new(nm->sp, nm->len, sz, ptr, is_arr, dim, ndim, st,
                                 uns, fp, ptr ? 0 : is_const);  /* ditto: see globals */
            if (!s) return;
        }
        if (accept_op(OP_ASG)) {
            if (at_op(OP_LB) && !is_arr && !ptr && s->stidx >= 0) {
                /* struct brace: designated .m = v with positional fallback. */
                g_ti++;
                init_struct_design(s, 0);
            } else if (at_op(OP_LB)) {
                /* Brace initialiser, one element at a time via init_elem():
                 *   scalar int x = { 5 };
                 *   1-D    int a[4]     = { 0, 0, 0, 0 };
                 *   2-D    int a[2][3]  = { {1,2,3}, {4,5,6} };  (or flat)
                 *   3-D    int a[2][2][2] = { 1,2,3,4,5,6,7,8 }; (flat only)
                 */
                g_ti++;
                uint32_t unit = ptr ? 4 : sz;
                int total = is_arr ? dimprod(s->dim, 0, s->ndim) : 1;
                int cols = (s->ndim > 1) ? s->dim[s->ndim - 1] : 1;
                int rows = (s->ndim > 1 && cols > 0) ? total / cols : 1;
                int ridx = 0, cidx = 0, n = 0;
                if (rows < 1) rows = 1;
                for (;;) {
                    if (at_op(OP_RB) || cur()->kind == TK_EOF) break;
                    if (is_arr && s->ndim == 2 && at_op(OP_LB)) {
                        /* nested row: { a, b, ... } */
                        if (ridx >= rows) { err_set("too many initialisers"); return; }
                        g_ti++;
                        cidx = 0;
                        while (!at_op(OP_RB) && cur()->kind != TK_EOF) {
                            if (cidx >= cols) { err_set("too many row initialisers"); return; }
                            if (!init_elem(s, (int)((ridx * cols + cidx) * (int)unit), unit, ptr, fp)) return;
                            cidx++; n++;
                            if (accept_op(OP_COMMA)) continue;
                            break;
                        }
                        if (!accept_op(OP_RB)) { err_set("expected }"); return; }
                        ridx++;
                    } else {
                        int elem = n;
                        if (at_op(OP_LSB)) {
                            /* array designator: [ k ] = v */
                            g_ti++;
                            elem = const_size();
                            if (!accept_op(OP_RSB)) { err_set("expected ]"); return; }
                            if (!accept_op(OP_ASG)) { err_set("expected ="); return; }
                        }
                        if (elem >= total) { err_set("too many initialisers"); return; }
                        if (s->stidx >= 0 && at_op(OP_LB)) {
                            /* array of structs: element brace { .m = v, ... } */
                            g_ti++;
                            init_struct_design(s, (int)(elem * (int)unit));
                        } else {
                            if (at_op(OP_LB)) { err_set("nested initialiser: >2 dimensions unsupported"); return; }
                            if (!init_elem(s, (int)(elem * (int)unit), unit, ptr, fp)) return;
                        }
                        n = elem + 1;
                    }
                    if (accept_op(OP_COMMA)) continue;
                    break;
                }
                if (!accept_op(OP_RB)) { err_set("expected }"); return; }
                if (n == 0) { err_set("empty initialiser"); return; }
            } else if (is_arr && sz == 1 && !ptr && cur()->kind == TK_STR) {
            /* local char array = "str": copy decoded bytes onto the stack
             * slot.  The old path stored the data-section address as a 4-B
             * word, so the char bytes read back were garbage (mirrors the
             * global FIND-03 fix). */
            token_t *st = cur();
            char scratch[256];
            int cap = dimprod(s->dim, 0, s->ndim);
            if (cap > 255) cap = 255;
            int w = str_decode(scratch, cap, st->sp, st->len);
            for (int i = 0; i < w; i++) {
                e_mov_eax((uint8_t)scratch[i]);
                e_push_eax();
                e_lea_eax_ebp(s->off + i);
                e_pop_ecx();
                e_st8_eax_ptr();
            }
            if (w < cap) {
                e_mov_eax(0);
                e_push_eax();
                e_lea_eax_ebp(s->off + w);
                e_pop_ecx();
                e_st8_eax_ptr();
            }
            g_ti++;
            } else if (!is_arr && !ptr && s->stidx >= 0) {
            /* struct object initialised by value: copy another struct object
             * or a struct-returning call result onto the stack slot (mirrors
             * the assignment struct-copy path in gen_assign_expr). */
            token_t *rt = cur();
            token_t *rt2 = peek(1);
            sym_t *rs = (rt->kind == TK_ID) ? sym_lookup(rt->sp, rt->len) : 0;
            int call_sret = (rt && rt->kind == TK_ID && rt2 && rt2->kind == TK_PUNCT &&
                             rt2->op == OP_LP && rs && rs->kind == SY_FUNC &&
                             rs->stidx >= 0 && !rs->is_ptr && !rs->is_arr);
            int bare_id = 0;
            if (rs && rs->stidx >= 0 && !rs->is_ptr && !rs->is_arr) {
                int follow = (rt2 && rt2->kind == TK_PUNCT) ? rt2->op : 0;
                bare_id = !(follow == OP_DOT || follow == OP_ARROW ||
                            follow == OP_LSB || follow == OP_LP);
            }
            {
                int bsz = g_st[s->stidx].size;
                int dw = (bsz + 3) >> 2;
                if (bare_id) {
                    e_lea_eax_ebp(s->off); e_mov_ecx_eax();  /* ecx = dst slot */
                    gen_load(rs, 1);             /* eax = src object addr */
                    ob8(0x89); ob8(0xC6);        /* mov esi,eax (src base) */
                    for (int i = 0; i < dw; ++i) {
                        ob8(0x8B); ob8(0x56); ob8((uint8_t)(4 * i));
                        ob8(0x89); ob8(0x51); ob8((uint8_t)(4 * i));
                    }
                    g_ti++;                      /* consume rhs identifier */
                } else if (call_sret) {
                    e_lea_eax_ebp(s->off); e_push_eax();  /* save dst slot */
                    gen_assign_expr();           /* eax = sret temp slot addr */
                    ob8(0x89); ob8(0xC6);        /* mov esi,eax (src base) */
                    e_pop_ecx();                 /* ecx = dst */
                    for (int i = 0; i < dw; ++i) {
                        ob8(0x8B); ob8(0x56); ob8((uint8_t)(4 * i));
                        ob8(0x89); ob8(0x51); ob8((uint8_t)(4 * i));
                    }
                } else {
                    err_set("bad struct initialiser"); return;
                }
            }
            } else {
            /* zero the array, or store the scalar */
            gen_assign_expr();
            if (!is_arr && !ptr && fp) {
                if (g_ex_fp != fp) e_fp_conv(g_ex_fp, fp);
                if (fp == 2) { e_mov_local_ebp(s->off); e_mov_local_edx(s->off + 4); }
                else e_mov_local_ebp(s->off);
                g_ex_fp = 0;
            } else {
                e_push_eax();
                e_lea_eax_ebp(s->off);
                e_pop_ecx();
                if (!is_arr && !ptr && sz == 1) e_st8_eax_ptr(); else e_st_eax_ptr();
            }
            }
        }
        if (!accept_op(OP_COMMA)) break;
    }
    if (need_semi && !accept_op(OP_SEMI)) { err_set("expected ;"); return; }
}

static void gen_stmt(void) {
    if (g_err) return;
    if (at_op(OP_LB)) { g_ti++; while (!at_op(OP_RB) && cur()->kind != TK_EOF && !g_err) { if (accept_op(OP_SEMI)) continue; gen_stmt(); } g_ti++; return; }
    if (accept_op(OP_SEMI)) return;

    if (accept_kw("return")) {
        if (g_ret_st >= 0) {
            /* struct/union by-value return via hidden sret pointer at [ebp+8].
             * Copy the result object into the caller-supplied slot; return the
             * slot pointer in eax.  Guarded: only fires for a struct-returning
             * function, which cc.c itself never defines. */
            int sz = g_st[g_ret_st].size;
            int dw = (sz + 3) >> 2;
            if (!at_op(OP_SEMI)) {
                token_t *rs = cur();
                token_t *rs2 = peek(1);
                sym_t *rsym = (rs->kind == TK_ID) ? sym_lookup(rs->sp, rs->len) : 0;
                int ret_bare = 0;
                if (rsym && rsym->stidx >= 0 && !rsym->is_ptr && !rsym->is_arr) {
                    int follow = (rs2 && rs2->kind == TK_PUNCT) ? rs2->op : 0;
                    ret_bare = !(follow == OP_DOT || follow == OP_ARROW ||
                                 follow == OP_LSB || follow == OP_LP);
                }
                if (ret_bare) {
                    gen_load(rsym, 1);              /* eax = source object addr */
                    ob8(0x89); ob8(0xC6);           /* esi = src base */
                    ob8(0x8B); ob8(0x4D); ob8(0x08);/* ecx = [ebp+8] sret slot */
                    for (int i = 0; i < dw; ++i) {
                        ob8(0x8B); ob8(0x56); ob8((uint8_t)(4 * i));
                        ob8(0x89); ob8(0x51); ob8((uint8_t)(4 * i));
                    }
                    g_ti++;                         /* consume source identifier */
                } else {
                    gen_expr();                     /* nested call / other: not wired */
                }
            }
            ob8(0x8B); ob8(0x45); ob8(0x08);    /* mov eax,[ebp+8] */
            if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
            ob8(0x89); ob8(0xEC); ob8(0x5D); ob8(0xC3);
            return;
        }
        if (!at_op(OP_SEMI)) {
            gen_expr();
            if (g_ex_fp != g_ret_fp) e_fp_conv(g_ex_fp, g_ret_fp);
        } else {
            e_mov_eax(0);
            if (g_ret_fp == 2) e_mov_edx(0);
        }
    if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
        ob8(0x89); ob8(0xEC); ob8(0x5D); ob8(0xC3);      /* mov esp,ebp; pop ebp; ret */
        return;
    }
    if (accept_kw("if")) {
        if (!accept_op(OP_LP)) { err_set("expected ("); return; }
        gen_expr();
        if (!accept_op(OP_RP)) { err_set("expected )"); return; }
        e_test_cond(); g_ex_fp = 0;
        int j = e_jz_fwd();
        gen_stmt();
        if (accept_kw("else")) {
            int e = e_jmp_fwd();
            e_patch_here(j);
            gen_stmt();
            e_patch_here(e);
        } else e_patch_here(j);
        return;
    }
    if (accept_kw("while")) {
        int top = (int)ob_at();
        if (!accept_op(OP_LP)) { err_set("expected ("); return; }
        gen_expr();
        if (!accept_op(OP_RP)) { err_set("expected )"); return; }
        e_test_cond(); g_ex_fp = 0;
        int j = e_jz_fwd();
        int bb = g_nbrk, cb = g_ncont;
        gen_stmt();
        e_jmp_back(top);
        e_patch_here(j);
        for (int i = bb; i < g_nbrk; i++) e_patch_here(g_brk[i]);
        g_nbrk = bb;
        for (int i = cb; i < g_ncont; i++) { ob_patch((uint32_t)g_cont[i], (uint32_t)(top - g_cont[i] - 4)); }
        g_ncont = cb;
        return;
    }
    if (accept_kw("do")) {
        int top = (int)ob_at();
        int bb = g_nbrk, cb = g_ncont;
        gen_stmt();
        if (!accept_kw("while")) { err_set("expected while"); return; }
        if (!accept_op(OP_LP)) { err_set("expected ("); return; }
        gen_expr();
        if (!accept_op(OP_RP)) { err_set("expected )"); return; }
        accept_op(OP_SEMI);
        e_test_cond(); g_ex_fp = 0;
        ob8(0x0F); ob8(0x85); ob32(0);   /* jnz rel32 -> top */
        ob_patch((uint32_t)(ob_at() - 4), (uint32_t)((int)top - (int)ob_at()));
        for (int i = bb; i < g_nbrk; i++) e_patch_here(g_brk[i]);
        g_nbrk = bb;
        for (int i = cb; i < g_ncont; i++) { ob_patch((uint32_t)g_cont[i], (uint32_t)(top - g_cont[i] - 4)); }
        g_ncont = cb;
        return;
    }
    if (accept_kw("for")) {
        if (!accept_op(OP_LP)) { err_set("expected ("); return; }
        if (is_type_kw()) gen_local_decl(0);
        else if (!at_op(OP_SEMI)) gen_expr();
        if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
        int top = (int)ob_at();
        int jz = -1;
        if (!at_op(OP_SEMI)) { gen_expr(); e_test_cond(); g_ex_fp = 0; jz = e_jz_fwd(); }
        if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
        /* The step clause is written before the body but must execute
         * after it.  Emit it first and jump over it from `top`; the body
         * then falls through to the step; the step jumps back to `top`:
         *   top: cond / jz end / jmp body
         *   body: <body> / jmp step
         *   step: <step code> / jmp top
         *   end: */
        int has_step = !at_op(OP_RP);
        int jbody = -1;
        if (has_step) jbody = e_jmp_fwd();      /* top -> body */
        int step_pos = (int)ob_at();
        int bb = g_nbrk, cb = g_ncont;
        if (has_step) gen_expr();               /* step code (cursor ends at ')') */
        if (has_step) e_jmp_back(top);          /* step -> cond */
        if (!accept_op(OP_RP)) { err_set("expected )"); return; }
        if (jbody >= 0) e_patch_here(jbody);    /* body starts here */
        gen_stmt();                             /* body */
        /* body -> step; with no step clause the body loops straight back
         * to the condition (top) so the condition is re-evaluated */
        e_jmp_back(has_step ? step_pos : top);
        if (jz >= 0) e_patch_here(jz);
        for (int i = bb; i < g_nbrk; i++) e_patch_here(g_brk[i]);
        g_nbrk = bb;
        /* continue must jump to the step (or to the condition when there
         * is no step clause); leaving the E9 placeholder unpatched made
         * `continue` fall through in the body and skip the step */
        for (int i = cb; i < g_ncont; i++)
            ob_patch((uint32_t)g_cont[i], (uint32_t)((has_step ? step_pos : top) - g_cont[i] - 4));
        g_ncont = cb;
        return;
    }
    if (accept_kw("switch")) {
        if (!accept_op(OP_LP)) { err_set("expected ("); return; }
        gen_expr();
        if (!accept_op(OP_RP)) { err_set("expected )"); return; }
        e_push_eax();                          /* save switch value */
        if (!accept_op(OP_LB)) { err_set("expected {"); return; }
        int bb = g_nbrk;
        /* #57: label bookkeeping for one switch.
         *   sw_je[]: `je body` slots of labels whose body has not started
         *            yet (a run of empty `case A: case B:` falls through to
         *            the next group's body, so they must all land there);
         *   sw_jn[]: `jmp next test` slots of labels, patched to the next
         *            label test (or to the default body).
         * Before #57 the code emitted `cmp; jne after_body` and relied on
         * the body being non-empty; with an empty body `after_body` equals
         * the next test, so every label except the last one of a group was
         * dead (binop_prec lost +, *, /, <<, <, >, <= and ==). */
        int sw_je[16], sw_jn[16], nje = 0, njn = 0;
        /* emit statements until break / next label / '}' */
        for (;;) {
            if (at_op(OP_RB) || cur()->kind == TK_EOF) break;
            if (accept_op(OP_SEMI)) continue;
            if (accept_kw("break")) {
                if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
                if (g_nbrk < BRK_MAX) g_brk[g_nbrk++] = e_jmp_fwd();
                continue;                     /* break out of case body */
            }
            if (accept_kw("default")) {
                if (!accept_op(OP_COLON)) { err_set("expected :"); return; }
                if (njn) { e_patch_list(sw_jn, njn); njn = 0; }
                /* default body: run statements until next label / rb */
                while (!at_op(OP_RB) && cur()->kind != TK_EOF && !g_err) {
                    if (accept_op(OP_SEMI)) continue;
                    if (accept_kw("case") || accept_kw("default")) { err_set("stray label"); return; }
                    if (accept_kw("break")) {
                        if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
                        if (g_nbrk < BRK_MAX) g_brk[g_nbrk++] = e_jmp_fwd();
                        break;
                    }
                    if (nje) { e_patch_list(sw_je, nje); nje = 0; }
                    gen_stmt();
                }
                continue;
            }
            if (accept_kw("case")) {
                int v = 0;
                if (accept_op(OP_MINUS)) v = -1;
                if (cur()->kind == TK_NUM || cur()->kind == TK_CHR) {
                    int base = cur()->num; g_ti++;
                    v = (v == -1) ? -base : base;
                } else {
                    const_t *cf = c_find(cur()->sp, cur()->len);
                    if (cf) { v = cf->val; g_ti++; }
                    else { err_set("case constant expected"); return; }
                }
                if (!accept_op(OP_COLON)) { err_set("expected :"); return; }
                if (njn) { e_patch_list(sw_jn, njn); njn = 0; }
                e_mov_eax_sp();    /* mov eax,[esp] */
                ob8(0x3D); ob32((uint32_t)v);        /* cmp eax,imm32 */
                if (nje < 16) sw_je[nje++] = e_jz_fwd();    /* je  body  */
                if (njn < 16) sw_jn[njn++] = e_jmp_fwd();   /* jmp next  */
                /* case body: statements until break / next label / rb */
                while (!at_op(OP_RB) && cur()->kind != TK_EOF && !g_err) {
                    if (accept_op(OP_SEMI)) continue;
                    if (at_kw("case") || at_kw("default")) break;
                    if (accept_kw("break")) {
                        if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
                        if (g_nbrk < BRK_MAX) g_brk[g_nbrk++] = e_jmp_fwd();
                        break;
                    }
                    if (nje) { e_patch_list(sw_je, nje); nje = 0; }
                    gen_stmt();
                }
                continue;
            }
            if (nje) { e_patch_list(sw_je, nje); nje = 0; }
            gen_stmt();
        }
        if (!accept_op(OP_RB)) { err_set("expected }"); return; }
        if (njn) { e_patch_list(sw_jn, njn); njn = 0; }   /* trailing labels */
        if (nje) { e_patch_list(sw_je, nje); nje = 0; }   /* label at '}' */
        for (int i = bb; i < g_nbrk; i++) e_patch_here(g_brk[i]);
        g_nbrk = bb;
        e_add_esp(4);                          /* pop switch value */
        return;
    }
    if (accept_kw("break")) {
        if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
        if (g_nbrk < BRK_MAX) g_brk[g_nbrk++] = e_jmp_fwd();
        return;
    }
    if (accept_kw("continue")) {
    if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
        if (g_ncont < BRK_MAX) g_cont[g_ncont++] = e_jmp_fwd();
        return;
    }
    if (accept_kw("goto")) {
        token_t *ln = cur();
        if (ln->kind != TK_ID) { err_set("label expected"); return; }
        g_ti++;
        if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
        int idx = lbl_decl(ln->sp, ln->len);
        if (g_lbl_off[idx] >= 0) {
            e_jmp_back(g_lbl_off[idx]);
        } else {
            int at = e_jmp_fwd();
            if (g_ngoto < LBL_MAX) { g_goto_at[g_ngoto] = at; g_goto_lbl[g_ngoto] = idx; g_ngoto++; }
            else err_set("too many gotos");
        }
        return;
    }
    /* label:   (identifier followed by ':') */
    if (cur()->kind == TK_ID && peek_op(1, OP_COLON)) {
        token_t *ln = cur();
        int idx = lbl_decl(ln->sp, ln->len);
        g_ti += 2;
        g_lbl_off[idx] = (int)ob_at();
        for (int i = 0; i < g_ngoto; i++)
            if (g_goto_lbl[i] == idx && g_goto_at[i] >= 0) {
                ob_patch((uint32_t)g_goto_at[i],
                         (uint32_t)(ob_at() - g_goto_at[i] - 4));
                g_goto_at[i] = -1;
            }
        return;
    }
    if (is_type_kw()) { gen_local_decl(1); return; }

    gen_expr();
    if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
}

/* ====================================================================
 * top level
 * ================================================================== */
/* address of the __ce_api slot inside the image (fixed after codegen) */
static int g_api_slot = -1;
static uint32_t g_entry_off;          /* image offset of ce_main (header entry) */
static int g_entry_jmp = -1;          /* stub jmp at code offset 0 -> ce_main */

static void parse_func(int rsz, int rptr, int rst, int rfp) {
    /* caller consumed the return type and name, cursor is at '(' */
    g_ti++;                                   /* ( */
    g_nloc = 0;
    g_frame = 0;
    int np = 0;
    int rstruct = (rst >= 0 && !rptr && rfp == 0);
    g_ret_st = rstruct ? rst : -1;
    int poff = rstruct ? 12 : 8;            /* hidden sret pointer occupies [ebp+8] */
    g_ret_fp = rfp;
    if (at_kw("void") && peek_op(1, OP_RP)) {
        g_ti++;                               /* (void): empty parameter list */
    }
    if (!at_op(OP_RP)) {
        for (;;) {
            int psz = 4, pp = 0, pst = -1, puns = 0, pconst = 0, pfp = 0;
            int pdim[MAXDIM], pnd = 0;
            if (at_op(OP_DOT) && peek_op(1, OP_DOT) &&
                peek_op(2, OP_DOT)) {
                g_ti += 3;                       /* `...` varargs: no slot registered */
                break;
            }
            if (!parse_type(&psz, &pp, &pst, &puns, &pconst)) {
                err_set("unsupported parameter type"); return;
            }
            pfp = g_last_fp;
            if (at_op(OP_LP)) {
                /* function-pointer parameter: int (*f)(int, int) */
                sym_t *ps = parse_fptr_local(psz, pp, pst, puns, pconst, pfp);
                if (!ps) return;
                ps->off = poff;
                poff += 4;
                np++;
                if (accept_op(OP_COMMA)) continue;
                break;
            }
            token_t *pn = cur();
            if (pn->kind != TK_ID) { err_set("parameter expected"); return; }
            g_ti++;
            while (at_op(OP_LSB)) {          /* `int m[2][3]` decays to int (*m)[3] */
                g_ti++;
                int d = const_size();
                if (!d) d = 16;
                if (!accept_op(OP_RSB)) err_set("expected ]");
                if (pnd >= MAXDIM) { err_set("too many array dimensions"); return; }
                pdim[pnd++] = d;
            }
            if (pnd >= 1) {                  /* first bracket is dropped by decay */
                if (pp) { err_set("array of pointers: only 1 dimension"); return; }
                for (int k = 1; k < pnd; k++) pdim[k - 1] = pdim[k];
                pnd--;
                pp = 1;
            }
            sym_t *ps = local_new(pn->sp, pn->len, psz, pp, 0, pdim, pnd, pst,
                                  puns, pfp, pp ? 0 : pconst);
            if (ps) {
                ps->off = poff;
                if (pp) poff += 4;
                else if (pst >= 0) {
                    int psz = g_st[pst].size;
                    psz = (psz + 3) & ~3;          /* struct block rounded to dword */
                    poff += psz;
                }
                else if (pfp == 2) poff += 8;
                else poff += 4;
            }
            np++;
            if (accept_op(OP_COMMA)) continue;
            break;
        }
    }
    if (!accept_op(OP_RP)) err_set("expected )");
    if (accept_op(OP_SEMI)) return;           /* prototype */

    /* prologue: push ebp / mov ebp,esp / sub esp,frame */
    ob8(0x55); ob8(0x89); ob8(0xE5);
    uint32_t sub_at = ob_at();
    ob8(0x81); ob8(0xEC); ob32(0);
    if (!at_op(OP_LB)) { err_set("expected {"); return; }
    gen_stmt();
    if (rfp == 1) e_mov_eax(0);
    else if (rfp == 2) { e_mov_eax(0); e_mov_edx(0); }
    else e_mov_eax(0);
    ob8(0x89); ob8(0xEC); ob8(0x5D); ob8(0xC3);
    ob_patch(sub_at + 2, (uint32_t)((g_frame + 15) & ~15u));
    g_ret_fp = 0;
    g_ret_st = -1;
}

/* ---- stage 1: struct / typedef / enum top-level parsers ---- */

/* parse a struct/union body `struct|union [tag] { members }`; leaves the
 * cursor after '}'.  Used for plain definitions, typedefs and inline bodies.
 * A union puts every member at offset 0; its size is the widest member
 * rounded to that member's alignment. */
static stdef_t *parse_struct_def(void) {
    int is_union = 0;
    if (!accept_kw("struct")) { accept_kw("union"); is_union = 1; }
    token_t *tag = cur();
    stdef_t *d = 0;
    int have_tag = 0;
    if (tag->kind == TK_ID) {
        g_ti++; have_tag = 1;
        d = st_find(tag->sp, tag->len);
        if (!d) {
            if (g_nst >= (int)g_st_cap) { err_set("too many structs"); return 0; }
            d = &g_st[g_nst++];
            memzero((char *)d, (int)sizeof(*d));
            int L = tag->len > TAG_MAX - 1 ? TAG_MAX - 1 : tag->len;
            sncpy(d->tag, tag->sp, L); d->tag[L] = 0;
        }
    }
    if (!at_op(OP_LB)) {
        /* `struct tag;` forward declaration with no body */
        if (!accept_op(OP_SEMI)) err_set("expected ;");
        return 0;
    }
    if (!d) {
        if (g_nst >= STRUCT_MAX) { err_set("too many structs"); return 0; }
        d = &g_st[g_nst++];
        memzero((char *)d, (int)sizeof(*d));
    }
    g_ti++;                                   /* '{' */
    int off = 0, usz = 0, ual = 1;
    d->is_union = is_union;
    d->nmemb = 0;
    while (!at_op(OP_RB) && cur()->kind != TK_EOF && !g_err) {
        if (accept_op(OP_SEMI)) continue;
        int msz = 4, mptr = 0, mst = -1, muns = 0, mconst = 0, mfp = 0;
        if (!parse_type(&msz, &mptr, &mst, &muns, &mconst)) { err_set("member type expected"); return 0; }
        mfp = mptr ? 0 : g_last_fp;
        token_t *nm = cur();
        int fptr_decl = 0;
        if (at_op(OP_LP)) {
            g_ti++;
            accept_op(OP_STAR);
            nm = cur();
            if (nm->kind != TK_ID) { err_set("fptr member name expected"); return 0; }
            g_ti++;
            if (!accept_op(OP_RP)) { err_set("expected ) in fptr member"); return 0; }
            if (accept_op(OP_LP)) {
                int depth = 1;
                while (depth > 0 && cur()->kind != TK_EOF && !g_err) {
                    if (at_op(OP_LP)) depth++;
                    else if (at_op(OP_RP)) depth--;
                    g_ti++;
                }
            }
            mptr = 1; msz = 4; fptr_decl = 1;
        }
        if (nm->kind != TK_ID) { err_set("member name expected"); return 0; }
        if (!fptr_decl) g_ti++;
        int is_arr = 0, asz = 0;
        if (accept_op(OP_LSB)) {
            asz = const_size(); if (!asz) asz = 16;
            if (!accept_op(OP_RSB)) err_set("expected ]");
            is_arr = 1;
        }
        /* bitfield width `: N`: placeholder cut — width skipped, the slot
         * keeps the member's full width; real bit packing is M1b. */
        if (accept_op(OP_COLON)) { if (cur()->kind == TK_NUM) g_ti++; }
        int align = mptr ? 4 : msz;
        if (align > 4) align = 4;
        if (!is_union && align != 1) off = (off + align - 1) & ~(align - 1);
        int idx = d->nmemb;
        int L = nm->len > MEM_NAME - 1 ? MEM_NAME - 1 : nm->len;
        sncpy(&d->m_name[idx * MEM_NAME], nm->sp, L); d->m_name[idx * MEM_NAME + L] = 0;
        d->m_off[idx] = is_union ? 0 : off;
        d->m_sz[idx] = msz;
        d->m_ptr[idx] = mptr;
        d->m_arr[idx] = is_arr;
        d->m_asz[idx] = asz;
        d->m_uns[idx] = muns;
        d->m_fp[idx] = mfp;
        d->m_st[idx] = mst;
        int unit = mptr ? 4 : msz;
        int mbytes = is_arr ? asz * unit : unit;
        if (is_union) { if (mbytes > usz) { usz = mbytes; ual = align; } }
        else off += mbytes;
        d->nmemb++;
        /* multiple declarators: int a, b, c; */
        while (accept_op(OP_COMMA)) {
            token_t *n2 = cur();
            if (n2->kind != TK_ID) { err_set("member name expected"); return 0; }
            g_ti++;
            int a2 = 0, z2 = 0;
            if (accept_op(OP_LSB)) {
                z2 = const_size(); if (!z2) z2 = 16;
                if (!accept_op(OP_RSB)) err_set("expected ]");
                a2 = 1;
            }
            if (accept_op(OP_COLON)) { if (cur()->kind == TK_NUM) g_ti++; }
            int al2 = mptr ? 4 : msz;
            if (al2 > 4) al2 = 4;
            if (!is_union && al2 != 1) off = (off + al2 - 1) & ~(al2 - 1);
            int i2 = d->nmemb;
            int L2 = n2->len > MEM_NAME - 1 ? MEM_NAME - 1 : n2->len;
            sncpy(&d->m_name[i2 * MEM_NAME], n2->sp, L2); d->m_name[i2 * MEM_NAME + L2] = 0;
            d->m_off[i2] = is_union ? 0 : off;
            d->m_sz[i2] = msz;
            d->m_ptr[i2] = mptr;
            d->m_arr[i2] = a2;
            d->m_asz[i2] = z2;
            d->m_uns[i2] = muns;
            d->m_fp[i2] = mfp;
            d->m_st[i2] = mst;
            int u2 = mptr ? 4 : msz;
            int b2 = a2 ? z2 * u2 : u2;
            if (is_union) { if (b2 > usz) { usz = b2; ual = al2; } }
            else off += b2;
            d->nmemb++;
        }
        if (!accept_op(OP_SEMI)) { err_set("expected ; in struct"); return 0; }
    }
    if (!accept_op(OP_RB)) { err_set("expected }"); return 0; }
    if (is_union) d->size = (usz + ual - 1) & ~(ual - 1);
    else d->size = (off + 3) & ~3;
    return d;
}

static void parse_typedef(void) {
    accept_kw("typedef");
    if (at_kw("struct") || at_kw("union")) {
        stdef_t *d = parse_struct_def();
        token_t *nm = cur();
        if (nm->kind == TK_ID) {
            g_ti++;
            int st = d ? (int)(d - g_st) : -1;
            add_alias(nm->sp, nm->len, d ? d->size : 4, 0, st, 0, 0, 0, 0);
        }
        if (!accept_op(OP_SEMI)) err_set("expected ;");
        return;
    }
    int sz = 4, ptr = 0, st = -1, tuns = 0, tconst = 0;
    if (!parse_type(&sz, &ptr, &st, &tuns, &tconst)) { err_set("typedef type expected"); return; }
    /* typedef function pointer: `typedef ret (*name)(params);` — the alias
     * is a 4-byte pointer; parameter types are skipped like the local case. */
    if (at_op(OP_LP)) {
        g_ti++;
        if (!accept_op(OP_STAR)) { err_set("function pointer: expected *"); return; }
        token_t *nm = cur();
        if (nm->kind != TK_ID) { err_set("function pointer name expected"); return; }
        g_ti++;
        if (!accept_op(OP_RP)) { err_set("function pointer: expected )"); return; }
        if (accept_op(OP_LP)) {
            int depth = 1;
            while (depth > 0 && cur()->kind != TK_EOF) {
                if (at_op(OP_LP)) depth++;
                else if (at_op(OP_RP)) depth--;
                g_ti++;
            }
        }
        add_alias(nm->sp, nm->len, 4, 1, st, 0, 0, 0, 0);
        if (!accept_op(OP_SEMI)) err_set("expected ;");
        return;
    }
    token_t *nm = cur();
    if (nm->kind != TK_ID) { err_set("typedef name expected"); return; }
    g_ti++;
    while (accept_op(OP_STAR)) ptr++;
    int arr = 0, ndim = 0, dim[MAXDIM];
    if (accept_op(OP_LSB)) {
        arr = 1;
        for (;;) {
            int d = const_size();
            if (!d) { err_set("bad array dimension"); return; }
            if (!accept_op(OP_RSB)) err_set("expected ]");
            if (ndim >= MAXDIM) { err_set("too many array dimensions"); return; }
            dim[ndim++] = d;
            if (!at_op(OP_LSB)) break;
            g_ti++;
        }
    }
    add_alias(nm->sp, nm->len, sz, ptr, st, arr, ndim, dim, g_last_fp);
    if (!accept_op(OP_SEMI)) err_set("expected ;");
}

static void enum_body(void) {
    int v = 0;
    for (;;) {
        token_t *nm = cur();
        if (nm->kind != TK_ID) { err_set("enum name expected"); return; }
        g_ti++;
        if (accept_op(OP_ASG)) {
            int neg = 0;
            if (accept_op(OP_MINUS)) neg = 1;
            if (cur()->kind != TK_NUM) { err_set("enum value"); return; }
            v = cur()->num; g_ti++;
            if (neg) v = -v;
        }
        if (g_nconst < CONST_MAX) {
            int L = nm->len > NAME_MAX - 1 ? NAME_MAX - 1 : nm->len;
            unsigned i;
            for (i = 0; i < NAME_MAX; i++) g_const[g_nconst].name[i] = 0;
            sncpy(g_const[g_nconst].name, nm->sp, L);
            g_const[g_nconst].val = v;
            g_nconst++;
        } else err_set("too many enum constants");
        v++;
        if (accept_op(OP_COMMA)) continue;
        break;
    }
    if (!accept_op(OP_RB)) { err_set("expected }"); return; }
}

static void parse_enum(void) {
    accept_kw("enum");
    if (cur()->kind == TK_ID) g_ti++;          /* tag ignored */
    if (accept_op(OP_LB)) enum_body();
    if (!accept_op(OP_SEMI)) err_set("expected ;");
}

/* Global/data-section struct brace filler: parses `{ ... }` at the cursor and
 * writes members into g_data[base + moff].  A pointer member accepts a string
 * literal (appended to the pool, relocated like other global pointers); a
 * scalar member folds an integer constant expression.  Shared by a bare
 * global struct object and by struct elements of a global array. */
static void glob_struct_fill(int st, uint32_t base) {
    stdef_t *sd = &g_st[st];
    int mi = 0;
    if (g_err) return;                        /* M3: stop churning after a prior error */
    g_ti++;                                   /* consume the opening '{' */
    while (!at_op(OP_RB) && cur()->kind != TK_EOF && !g_err) {
        int moff, msz = 4, mptr = 0, marr = 0, muns = 0, mst = -1, mfp = 0;
        if (at_op(OP_DOT)) {
            g_ti++;
            token_t *mn = cur();
            if (mn->kind != TK_ID) { err_set("member name expected"); return; }
            g_ti++;
            moff = st_member(sd, mn->sp, mn->len, &msz, &mptr, &marr,
                             &muns, &mst, &mfp);
            if (moff < 0) { err_set("no such member"); return; }
            if (!accept_op(OP_ASG)) { err_set("expected ="); return; }
            int k;
            for (k = 0; k < sd->nmemb; k++)
                if (name_eqn(&sd->m_name[k * MEM_NAME], mn->sp, mn->len)) break;
            mi = k + 1;
        } else {
            if (mi >= sd->nmemb) { err_set("too many initialisers"); return; }
            moff = sd->m_off[mi];
            msz  = sd->m_sz[mi]; mptr = sd->m_ptr[mi]; marr = sd->m_arr[mi];
            muns = sd->m_uns[mi]; mst = sd->m_st[mi]; mfp = sd->m_fp[mi];
            mi++;
        }
        uint32_t b = base + (uint32_t)moff;
        if (cur()->kind == TK_STR && mptr) {
            token_t *stt = cur();
            if (g_dlen + (uint32_t)stt->len + 1 > g_data_cap) {
                err_set("data section full"); return;
            }
            int o = (int)g_dlen;
            int w = str_decode((char *)&g_data[g_dlen],
                               (int)g_data_cap - 1 - (int)g_dlen,
                               stt->sp, stt->len);
            g_dlen += (uint32_t)w;
            if (g_dlen < g_data_cap) g_data[g_dlen++] = 0;
            g_data[b]     = (uint8_t)o;
            g_data[b + 1] = (uint8_t)(o >> 8);
            g_data[b + 2] = (uint8_t)(o >> 16);
            g_data[b + 3] = (uint8_t)(o >> 24);
            if (g_drel_n < DREL_MAX) {
                g_drel_at[g_drel_n] = (int)b;
                g_drel_off[g_drel_n] = o;
                g_drel_n++;
            } else { err_set("too many data relocs"); return; }
            g_ti++;
        } else if (mfp) {
            /* N3 (freestanding): FP struct member initialiser is packed at
             * compile time as raw IEEE bits -- no x87/SSE/libc at runtime.
             * float = 4 B, double = 8 B; a non-foldable constant is rejected. */
            int lo, hi;
            if (fp_is_tok(cur()) || (at_op(OP_MINUS) && fp_is_tok(peek(1)))) {
                if (!fp_const_at(mfp, &lo, &hi)) { err_set("bad floating initialiser"); return; }
            } else {
                int v = cexpr_value();
                if (g_err) return;
                fp_int_bits(v, mfp, &lo, &hi);
            }
            g_data[b]     = (uint8_t)lo;
            g_data[b + 1] = (uint8_t)(lo >> 8);
            g_data[b + 2] = (uint8_t)(lo >> 16);
            g_data[b + 3] = (uint8_t)(lo >> 24);
            if (mfp == 2) {
                g_data[b + 4] = (uint8_t)hi;
                g_data[b + 5] = (uint8_t)(hi >> 8);
                g_data[b + 6] = (uint8_t)(hi >> 16);
                g_data[b + 7] = (uint8_t)(hi >> 24);
            }
        } else {
            int v = cexpr_value();
            if (g_err) return;
            g_data[b] = (uint8_t)v;
            if (msz >= 2) g_data[b + 1] = (uint8_t)(v >> 8);
            if (msz >= 3) g_data[b + 2] = (uint8_t)(v >> 16);
            if (msz >= 4) g_data[b + 3] = (uint8_t)(v >> 24);
        }
        accept_op(OP_COMMA);
    }
    accept_op(OP_RB);
}

static void parse_program(void) {
    /* The kernel's CE loader demands entry == 0 and api_off + 4 <= image_size.
     * ce_main may be defined anywhere in the source, so we plant a 5-byte
     * `jmp ce_main` stub at code offset 0 (= image offset 0 after the 20-byte
     * header); the header entry stays 0 and the stub is patched in fixup_code. */
    g_entry_jmp = e_jmp_fwd();
    while (cur()->kind != TK_EOF && !g_err) {
        if (accept_op(OP_SEMI)) continue;
        if (accept_kw("typedef")) { parse_typedef(); continue; }
        if (at_kw("enum")) { parse_enum(); continue; }
        if (at_kw("struct") || at_kw("union")) {
            int li = 1;
            if (peek(li)->kind == TK_ID) li++;
            if (peek_op(li, OP_LB)) {
                /* body present: `struct s { ... };` is a definition-only
                 * statement, `struct s { ... } v;` is a declaration whose
                 * type parse_type() consumes inline.  Look past the matching
                 * '}' to tell the two apart. */
                int depth = 0, k = li;
                while (peek(k)->kind != TK_EOF) {
                    if (peek_op(k, OP_LB)) depth++;
                    else if (peek_op(k, OP_RB)) {
                        depth--;
                        if (depth == 0) break;
                    }
                    k++;
                }
                token_t *after = peek(k + 1);
                if (after->kind == TK_PUNCT && after->op == OP_SEMI) {
                    parse_struct_def();
                    if (!accept_op(OP_SEMI)) err_set("expected ; after struct");
                    continue;
                }
            }
            /* `struct tag v;` or an inline body with a declarator: falls
             * through as a normal declaration */
        }
        int sz, ptr, st = -1, uns = 0, is_const = 0, fp = 0;
        int is_func = 0;
        alias_t *ta = 0;
        if (cur()->kind == TK_ID) {
            alias_t *q = al_find(cur()->sp, cur()->len);
            if (q) ta = q;
        }
        parse_alignas();
        if (!parse_type(&sz, &ptr, &st, &uns, &is_const)) {
            token_t *t = cur();
            if (t->kind == TK_EOF) break;
            if (t->kind == TK_ID) {
                char q[NAME_MAX]; int ql = t->len > NAME_MAX - 1 ? NAME_MAX - 1 : t->len;
                for (int qi = 0; qi < ql; qi++) q[qi] = t->sp[qi];
                q[ql] = 0;
                err_set("unsupported type or qualifier ");   /* trailing space: the
                     * offending word is appended below, keep the two apart */
                sncpy(g_msg + slen(g_msg), q, (int)sizeof(g_msg) - slen(g_msg) - 2);
                g_ti++;
                return;
            }
            err_set("type expected");
            return;
        }
        fp = g_last_fp;
        for (;;) {
            if (at_op(OP_LP)) {
                /* global function pointer: ret (*name)(params); */
                g_ti++;
                if (!accept_op(OP_STAR)) { err_set("function pointer: expected *"); return; }
                token_t *nmf = cur();
                if (nmf->kind != TK_ID) { err_set("function pointer name expected"); return; }
                g_ti++;
                if (!accept_op(OP_RP)) { err_set("function pointer: expected )"); return; }
                if (accept_op(OP_LP)) {
                    int d = 1;
                    while (d > 0 && cur()->kind != TK_EOF) {
                        if (at_op(OP_LP)) d++;
                        else if (at_op(OP_RP)) d--;
                        g_ti++;
                    }
                }
                sym_t *gf = sym_new(nmf->sp, nmf->len, SY_FPTR);
                if (!gf) return;
                gf->sz = sz; gf->is_ptr = 1; gf->stidx = st;
                gf->addr = (int)g_dlen;
                if (g_dlen + 4 > g_data_cap) { err_set("data section full"); return; }
                g_data[g_dlen++] = 0; g_data[g_dlen++] = 0;
                g_data[g_dlen++] = 0; g_data[g_dlen++] = 0;
                if (accept_op(OP_ASG)) { err_set("global function-pointer initialiser not supported yet"); return; }
                if (!accept_op(OP_SEMI)) { err_set("expected ;"); return; }
                break;
            }
            while (at_op(OP_STAR)) g_ti++;     /* per-declarator `*` in `char *a, *b;` */
            token_t *nm = cur();
            if (nm->kind != TK_ID) { err_set("name expected"); return; }
            g_ti++;
            int is_arr = 0, ndim = 0, dim[MAXDIM];
            if (accept_op(OP_LSB)) {
                int d0 = const_size();
                if (!d0) {
                    /* unsized array: derive the size from the initialiser */
                    if (peek_op(0, OP_ASG)) {
                        if (peek(1)->kind == TK_STR) {
                            token_t *stt = peek(1);
                            char scratch[256];
                            int w = str_decode(scratch, (int)sizeof(scratch) - 1,
                                               stt->sp, stt->len);
                            d0 = w + 1;
                        } else if (peek_op(1, OP_LB)) {
                            int j = 2, cnt = 0;
                            for (;;) {
                                token_t *y = peek(j);
                                if (y->kind == TK_PUNCT && y->op == OP_RB) break;
                                if (y->kind == TK_NUM || y->kind == TK_CHR || y->kind == TK_STR) cnt++;
                                j++;
                                if (j > 128) break;
                            }
                            d0 = cnt > 0 ? cnt : 1;
                        }
                    }
                }
                if (!d0) d0 = 16;
                if (!accept_op(OP_RSB)) err_set("expected ]");
                dim[ndim++] = d0;
                is_arr = 1;
                while (at_op(OP_LSB)) {        /* up to MAXDIM dimensions */
                    g_ti++;
                    int d = const_size();
                    if (!d) d = 16;
                    if (!accept_op(OP_RSB)) err_set("expected ]");
                    if (ndim >= MAXDIM) { err_set("too many array dimensions"); return; }
                    dim[ndim++] = d;
                }
                if (ptr && ndim > 1) { err_set("array of pointers: only 1 dimension"); return; }
            }
            if (ta && ta->arr) {
                ndim = ta->ndim;
                for (int k = 0; k < ndim; k++) dim[k] = ta->dim[k];
                sz = ta->sz;
                if (!ptr) is_arr = 1;
            }
            if (at_op(OP_LP) && !is_arr) {
                /* remember ce_main: the kernel jumps to the header entry */
                if (name_eqn("ce_main", nm->sp, nm->len)) g_entry_off = (uint32_t)ob_at();
                sym_t *f = gfind(nm->sp, nm->len);   /* #56: reuse the prototype symbol */
                if (!f || f->kind != SY_FUNC) f = sym_new(nm->sp, nm->len, SY_FUNC);
                if (!f) return;
                f->addr = (int)ob_at();
                f->sz = sz; f->is_ptr = ptr; f->stidx = st;      /* return type */
                f->is_fp = ptr ? 0 : fp;
                is_func = 1;
                parse_func(sz, ptr, st, ptr ? 0 : fp);
                break;                        /* function: no comma list */
            }            sym_t *g = sym_new(nm->sp, nm->len, SY_GVAR);
            if (!g) return;
            g->sz = sz; g->is_ptr = ptr; g->is_arr = is_arr; g->ndim = ndim;
            for (int k = 0; k < ndim; k++) g->dim[k] = dim[k];
            g->stidx = st; g->uns = uns; g->is_fp = fp;
            /* `const int *p`: const qualifies the pointee, not the pointer
             * object, so assigning a new address to p stays legal. */
            g->is_const = ptr ? 0 : is_const;
            if (g_align > 1) g_dlen = (g_dlen + g_align - 1) & ~(g_align - 1);
            g->addr = (int)g_dlen;
            {
                int unit = ptr ? 4 : sz;
                int bytes = is_arr ? unit * dimprod(dim, 0, ndim)
                                   : (ptr ? 4 : (sz > 4 ? sz : 4));
                if (bytes < 4) bytes = 4;
                if (g_dlen + (uint32_t)bytes > g_data_cap) {
                    err_set("data section full"); return;
                }
                for (int i = 0; i < bytes; i++) g_data[g_dlen++] = 0;
            }
            if (accept_op(OP_ASG)) {
                if (!is_arr && !ptr && fp) {
                    int lo, hi;
                    if (!fp_const_at(fp, &lo, &hi)) {
                        int iv = cexpr_value();
                        if (g_err) return;
                        fp_int_bits(iv, fp, &lo, &hi);
                    }
                    {
                        uint32_t b0 = (uint32_t)g->addr;
                        g_data[b0] = (uint8_t)lo; g_data[b0+1] = (uint8_t)(lo >> 8);
                        g_data[b0+2] = (uint8_t)(lo >> 16); g_data[b0+3] = (uint8_t)(lo >> 24);
                        if (fp == 2) {
                            g_data[b0+4] = (uint8_t)hi; g_data[b0+5] = (uint8_t)(hi >> 8);
                            g_data[b0+6] = (uint8_t)(hi >> 16); g_data[b0+7] = (uint8_t)(hi >> 24);
                        }
                    }
                } else if (cur()->kind == TK_STR) {
                    token_t *st = cur();
                    if (is_arr) {
                        /* FIND-03: a global char array initialised from a
                         * string inlines the decoded bytes into its own
                         * reserved slot (NUL-terminated when it fits); the
                         * old pointer-style init left garbage in the array. */
                        int cap = dimprod(dim, 0, ndim) * (ptr ? 4 : sz);
                        if (cap < 4) cap = 4;
                        int w = str_decode((char *)&g_data[g->addr], cap,
                                           st->sp, st->len);
                        if (w < cap) g_data[g->addr + (uint32_t)w] = 0;
                        g_ti++;
                    } else {
                        /* char *p = "str": the string is appended at the
                         * end of the data section and the slot stores its
                         * offset (shared escape decoding with locals) */
                        if (g_dlen + (uint32_t)st->len + 1 > g_data_cap) {
                            err_set("data section full"); return;
                        }
                        int o = (int)g_dlen;
                        int w = str_decode((char *)&g_data[g_dlen],
                                           (int)g_data_cap - 1 - (int)g_dlen,
                                           st->sp, st->len);
                        g_dlen += (uint32_t)w;
                        if (g_dlen < g_data_cap) g_data[g_dlen++] = 0;
                        g_ti++;
                        if (g_drel_n < DREL_MAX) {
                            g_drel_at[g_drel_n] = (int)g->addr;
                            g_drel_off[g_drel_n] = o;
                            g_drel_n++;
                        } else err_set("too many data relocs");
                    }
                } else if (at_op(OP_LB) && !is_arr && !ptr && st >= 0) {
                    /* struct S g = { .y = 4, .x = 2 }; -- designated .m = v
                     * with positional fallback in declaration order. */
                    glob_struct_fill(st, (uint32_t)g->addr);
                } else if (at_op(OP_LB)) {
                    /* int a[N] = { v, v, ... } / unsized t a[] = { ... };
                     * nested rows `{ {1,2}, {3,4} }` fill in row-major order,
                     * so inner braces only need depth bookkeeping. */
                    g_ti++;
                    uint32_t unit = ptr ? 4 : sz;
                    int idx = 0;
                    int depth = 1;
                    while (depth && cur()->kind != TK_EOF) {
                        if (accept_op(OP_COMMA)) continue;   /* {a,b},{c,d} */
                        if (!ptr && st >= 0 && at_op(OP_LB)) {
                            /* struct element: { .m = v, ... } / positional
                             * { v, v }; fill the whole element brace in one
                             * shot (string members relocated like globals).
                             * APPROXIMATION (N2, v298-toolchain): elements are
                             * laid out row-major by `idx * unit`; mixing a
                             * braced struct element with a flat scalar sibling
                             * in the same array, or a multi-dim struct array,
                             * is an approximate layout -- shared with the
                             * existing scalar-array path.  Revisit when real
                             * multi-dim struct arrays land. */
                            uint32_t eslot = (uint32_t)g->addr +
                                             (uint32_t)(idx * (int)unit);
                            glob_struct_fill(st, eslot);
                            idx++;
                            continue;
                        }
                        if (at_op(OP_LB)) { depth++; g_ti++; continue; }
                        if (at_op(OP_RB)) { depth--; g_ti++; continue; }
                        if (at_op(OP_LSB)) {
                            /* array designator: [ k ] = v */
                            g_ti++;
                            idx = const_size();
                            if (!accept_op(OP_RSB)) { err_set("expected ]"); return; }
                            if (!accept_op(OP_ASG)) { err_set("expected ="); return; }
                        }
                        uint32_t b2 = (uint32_t)g->addr + (uint32_t)(idx * (int)unit);
                        if (cur()->kind == TK_STR && unit == 4) {
                            /* global pointer array from string literals: append
                             * the string, store its data offset, record reloc */
                            token_t *st = cur();
                            if (g_dlen + (uint32_t)st->len + 1 > g_data_cap) {
                                err_set("data section full"); return;
                            }
                            int o = (int)g_dlen;
                            int w = str_decode((char *)&g_data[g_dlen],
                                               (int)g_data_cap - 1 - (int)g_dlen,
                                               st->sp, st->len);
                            g_dlen += (uint32_t)w;
                            if (g_dlen < g_data_cap) g_data[g_dlen++] = 0;
                            g_data[b2] = (uint8_t)o;
                            g_data[b2 + 1] = (uint8_t)(o >> 8);
                            g_data[b2 + 2] = (uint8_t)(o >> 16);
                            g_data[b2 + 3] = (uint8_t)(o >> 24);
                            if (g_drel_n < DREL_MAX) {
                                g_drel_at[g_drel_n] = (int)b2;
                                g_drel_off[g_drel_n] = o;
                                g_drel_n++;
                            } else { err_set("too many data relocs"); return; }
                            g_ti++;
                        } else if (fp) {
                            int lo, hi;
                            if (fp_is_tok(cur()) || (at_op(OP_MINUS) && fp_is_tok(peek(1)))) {
                                if (!fp_const_at(fp, &lo, &hi)) { err_set("bad floating initialiser"); return; }
                                g_data[b2] = (uint8_t)lo; g_data[b2+1] = (uint8_t)(lo >> 8);
                                g_data[b2+2] = (uint8_t)(lo >> 16); g_data[b2+3] = (uint8_t)(lo >> 24);
                                if (fp == 2) {
                                    g_data[b2+4] = (uint8_t)hi; g_data[b2+5] = (uint8_t)(hi >> 8);
                                    g_data[b2+6] = (uint8_t)(hi >> 16); g_data[b2+7] = (uint8_t)(hi >> 24);
                                }
                            } else {
                                int v = cexpr_value();
                                if (g_err) return;
                                fp_int_bits(v, fp, &lo, &hi);
                                g_data[b2] = (uint8_t)lo; g_data[b2+1] = (uint8_t)(lo >> 8);
                                g_data[b2+2] = (uint8_t)(lo >> 16); g_data[b2+3] = (uint8_t)(lo >> 24);
                                if (fp == 2) {
                                    g_data[b2+4] = (uint8_t)hi; g_data[b2+5] = (uint8_t)(hi >> 8);
                                    g_data[b2+6] = (uint8_t)(hi >> 16); g_data[b2+7] = (uint8_t)(hi >> 24);
                                }
                            }
                        } else {
                            /* integer constant expression: enum id, sizeof,
                             * literal arithmetic / parens folded to a constant */
                            int v = cexpr_value();
                            if (g_err) return;
                            g_data[b2] = (uint8_t)v;
                            if (unit >= 2) g_data[b2 + 1] = (uint8_t)(v >> 8);
                            if (unit >= 3) g_data[b2 + 2] = (uint8_t)(v >> 16);
                            if (unit >= 4) g_data[b2 + 3] = (uint8_t)(v >> 24);
                        }
                        idx++;
                        accept_op(OP_COMMA);
                    }
                    if (!is_arr) err_set("brace init on scalar");
                } else if (ptr && (at_op(OP_AMP) ||
                                   (cur()->kind == TK_ID &&
                                    !is_type_kw_at(cur())))) {
                    /* C89 6.5.7: a pointer initialiser may name another object
                     * (&obj, or an array that decays to its address).  The slot
                     * stores a data-section offset and fixup_code() turns it
                     * into an absolute address, same as a string literal. */
                    int amp = at_op(OP_AMP);
                    if (amp) g_ti++;
                    token_t *rn = cur();
                    sym_t *rs = rn->kind == TK_ID ? sym_lookup(rn->sp, rn->len) : 0;
                    if (!rs || rs->kind == SY_FUNC || (!amp && !rs->is_arr)) {
                        err_set("bad pointer initialiser"); return;
                    }
                    g_ti++;
                    if (g_drel_n >= DREL_MAX) { err_set("too many data relocs"); return; }
                    g_drel_at[g_drel_n] = (int)g->addr;
                    g_drel_off[g_drel_n] = rs->addr;
                    g_drel_n++;
                } else {
                    int v = cexpr_value();
                    if (g_err) return;
                    uint32_t base = (uint32_t)g->addr;
                    g_data[base] = (uint8_t)v;
                    if (!is_arr) {
                        g_data[base+1] = (uint8_t)(v>>8);
                        g_data[base+2] = (uint8_t)(v>>16);
                        g_data[base+3] = (uint8_t)(v>>24);
                    }
                }
            }
            if (accept_op(OP_COMMA)) continue;
            break;
        }
        if (is_func) continue;                     /* a function body has no trailing ; */
        if (!accept_op(OP_SEMI)) {
            if (!g_err) err_set("expected ; after declaration");
            return;
        }
    }
    /* FIND-01: with no ce_main the entry stub would be patched to jump to
     * itself (rel32 = 0-(1+4) = -5, E9 FB FF FF FF) and hang the task;
     * reject the source instead of emitting a dead image. */
    if (!g_err && g_entry_off == 0) err_set("no ce_main");
}

/* ====================================================================
 * final image assembly
 * Layout inside the CE image (loaded at CE_LOAD_BASE):
 *     [0 .. 3]            __ce_api slot (kernel writes the table pointer)
 *     [4 .. 3+code)       code (g_ob)
 *     [4+code .. end)     data (g_data)
 * Functions were emitted at code offsets and every `call`/data/immediate
 * that names an address was recorded as a relocation in code coordinates;
 * here everything is shifted by 4 (the api slot) and made absolute.
 * ================================================================== */
#define IMG_MAX (320 * 1024)      /* CE_MAX_IMAGE (v2.92.9: 320 KiB) */
static int      g_imglen;         /* total .ce file size, header included */
static uint8_t  g_hdr[20];

/* little-endian store into a byte buffer (no alignment requirement) */
static void put32le(uint8_t *d, uint32_t v) {
    d[0] = (uint8_t)v; d[1] = (uint8_t)(v >> 8);
    d[2] = (uint8_t)(v >> 16); d[3] = (uint8_t)(v >> 24);
}

/* patch a dword inside g_ob (code buffer) */
static void code_patch(int at, uint32_t v) { ob_patch((uint32_t)at, v); }

/* the api slot address equals CE_LOAD_BASE + code + data (see fixup_code) */
static uint32_t g_api_slot_addr_code;

static void fixup_code(void) {
    /* The CE file is a 20-byte header followed by the raw body (code, data,
     * 4-byte api slot).  The kernel loads the BODY at CE_LOAD_BASE, so all
     * absolute addresses equal base + body offsets (no header shift).
     * rel32 jumps/calls inside the code buffer need no adjustment. */
    g_api_slot_addr_code = CE_LOAD_BASE + (uint32_t)g_olen + (uint32_t)g_dlen;
    uint32_t base = CE_LOAD_BASE;
    /* data relocations: mov eax, imm32 -> absolute address of data */
    for (int i = 0; i < g_nrel; i++)
        code_patch(g_rel_at[i], base + g_olen + (uint32_t)g_rel_off[i]);
    for (int i = 0; i < g_ncall; i++) {
        sym_t *f = &g_sym[g_call_sym[i]];
        int site = g_call_at[i];
        int rel = f->addr - (site + 4);
        code_patch(site, (uint32_t)rel);
    }
    for (int i = 0; i < g_nfnrel; i++) {
        sym_t *f = &g_sym[g_fnrel_sym[i]];
        code_patch(g_fnrel_at[i], base + (uint32_t)f->addr);
    }
    /* api slot loads: absolute address of the slot itself */
    for (int i = 0; i < g_napiref; i++)
        code_patch(g_apiref[i], (uint32_t)g_api_slot_addr_code);
    /* data-to-data relocations: global pointer slots -> absolute address
     * of their string in the data section (base + code + data offset) */
    for (int i = 0; i < g_drel_n; i++) {
        uint32_t v = base + g_olen + (uint32_t)g_drel_off[i];
        uint32_t a = (uint32_t)g_drel_at[i];
        g_data[a]     = (uint8_t)v;
        g_data[a + 1] = (uint8_t)(v >> 8);
        g_data[a + 2] = (uint8_t)(v >> 16);
        g_data[a + 3] = (uint8_t)(v >> 24);
    }
    /* entry stub: jmp ce_main (rel32 from the stub's next instruction) */
    if (g_entry_jmp >= 0)
        code_patch(g_entry_jmp, (uint32_t)(g_entry_off - (g_entry_jmp + 4)));
}



static int build_image(catos_api_t *api) {
    /* header (20 bytes): magic, entry, bss, api slot offset, image size */
    uint32_t img = (uint32_t)g_olen + (uint32_t)g_dlen + 4;   /* body + slot */
    g_imglen = 20 + (int)img;
    if (img > IMG_MAX) { (void)api; err_set("image too large"); return 0; }
    g_hdr[0] = (uint8_t)'C'; g_hdr[1] = (uint8_t)'E';
    g_hdr[2] = (uint8_t)'0'; g_hdr[3] = (uint8_t)'1';
    put32le(&g_hdr[4],  0);                    /* entry: stub at body offset 0 */
    put32le(&g_hdr[8],  0);                    /* bss (none)            */
    put32le(&g_hdr[12], (uint32_t)(g_olen + g_dlen));  /* api slot off   */
    put32le(&g_hdr[16], img);                  /* image size            */
    return 1;
}

/* Stream the .ce file to the volume: header, code, data, api slot.
 * api->file_write caps a single call at 16 KiB, so each piece is written
 * in chunks; mode 0 truncates on the first call and 1 appends after.
 * Writing straight from the code/data buffers avoids materialising a
 * second full copy of the image (see the memory-budget note above). */
static int save_image(catos_api_t *api, const char *out) {
    int mode = 0;                      /* first chunk truncates the file */
    int total = 0;

    if (g_ob_ovf) { api->write("cc: code buffer overflow\n"); return 0; }

    /* 1. the 20-byte header */
    {
        int r = api->file_write(out, (const char *)g_hdr, 20, mode);
        if (r < 0) goto werr;
        mode = 1; total += r > 0 ? r : 20;   /* R16: prefer real count */
    }

    /* 2. code */
    for (uint32_t off = 0; off < g_olen; ) {
        uint32_t n = g_olen - off;
        if (n > 16384u) n = 16384u;
        {
            int r = api->file_write(out, (const char *)(g_ob + off), (int)n, mode);
            if (r < 0) goto werr;
            total += r > 0 ? r : (int)n;     /* R16: real bytes when reported */
        }
        off += n;
    }

    /* 3. data */
    for (uint32_t off = 0; off < g_dlen; ) {
        uint32_t n = g_dlen - off;
        if (n > 16384u) n = 16384u;
        {
            int r = api->file_write(out, (const char *)(g_data + off), (int)n, mode);
            if (r < 0) goto werr;
            total += r > 0 ? r : (int)n;     /* R16: real bytes when reported */
        }
        off += n;
    }

    /* 4. the __ce_api slot (kernel fills it at load time) */
    {
        uint8_t zero[4] = { 0, 0, 0, 0 };
        {
            int r = api->file_write(out, (const char *)zero, 4, mode);
            if (r < 0) goto werr;
            total += r > 0 ? r : 4;          /* R16: real bytes when reported */
        }
    }

    /* R16: rc==0 only proves the kernel accepted each call, not that the
     * bytes reached the disk.  Height is verified on the host side
     * (ce_diff.py: header image_size vs real body length) until P1 makes
     * the kernel write all-or-nothing. */
    if (total != g_imglen) { api->write("cc: short write\n"); return 0; }
    return 1;

werr:
    api->write("cc: write failed on "); api->write(out); api->write("\n");
    return 0;
}

/* ====================================================================
 * entry
 * ================================================================== */
/* ce_main must sit at image offset 0 (see ce.ld / build_ce.sh) */
#ifdef CC_HOST
__attribute__((section(".text.ce_entry")))
#endif
int ce_main(int argc, char **argv) {
    init_tables();
    /* subset init: globals cannot be initialised from other globals */
    g_ob = g_ob_static;
    g_src = g_src_static;
    g_tok = g_tok_static;
    g_data = g_data_static;
    g_sym = g_sym_static;
    g_st = g_st_static;
    g_rel_at = g_rel_static; g_rel_off = g_rel_static + 32;
    g_call_at = g_call_static; g_call_sym = g_call_static + 32;
    g_mac = g_mac_static; g_mac_cap = PP_MAC_FALLBACK;
    g_inc_buf_cap = (uint32_t)sizeof(g_inc_buf_static);
    g_inc_out_cap = (uint32_t)sizeof(g_inc_out_static);
    catos_api_t *api = __ce_api;

    api->write("CatOS cc -- tiny C compiler (target one)\n");
    api->write("--------------------------------------\n");
    if (argc < 3) {
        api->write("usage: run /bin/cc.ce SRC.C OUT.CE\n");
        return 1;
    }
    sncpy(g_fname, argv[1], (int)sizeof(g_fname) - 1);

    /* Take the working sets from the heap: the CE image+bss window is only
     * 512 KiB (USER_IMAGE_BASE..USER_VSYSCALL) and the code must fit too,
     * while api->alloc() draws from the separate per-task heap window.
     *
     * The `fallback_cap` argument is the real capacity of the static
     * buffer in bytes; cc_alloc() writes it to *cap when the heap
     * request fails so the derived element count stays meaningful.
     * The nine requests total 2,653,696 B, which fits the ~2,878,400 B
     * arena payload of the 2.75 MiB heap with ~224 KiB to spare. */
    g_ob  = (uint8_t *)cc_alloc(api, OB_MAX,  g_ob_static,
                                 (uint32_t)sizeof(g_ob_static),  &g_ob_cap);
    g_src = (char *)   cc_alloc(api, SRC_MAX, (void *)g_src_static,
                                 (uint32_t)sizeof(g_src_static), &g_src_cap);
    {
        uint32_t cap = 0;
        token_t *t = (token_t *)cc_alloc(api, (uint32_t)TOK_HEAP * sizeof(token_t),
                                         g_tok_static,
                                         (uint32_t)sizeof(g_tok_static), &cap);
        g_tok = t; g_tok_cap = cap / (int)sizeof(token_t);
    }
    g_data = (uint8_t *)cc_alloc(api, DATA_MAX, g_data_static,
                                 (uint32_t)sizeof(g_data_static), &g_data_cap);
    {
        uint32_t cap = 0;
        sym_t *t = (sym_t *)cc_alloc(api, (uint32_t)SYM_MAX * sizeof(sym_t),
                                     g_sym_static,
                                     (uint32_t)sizeof(g_sym_static), &cap);
        g_sym = t; g_sym_cap = cap / (uint32_t)sizeof(sym_t);
    }
    {
        uint32_t cap = 0;
        stdef_t *t = (stdef_t *)cc_alloc(api, (uint32_t)STRUCT_MAX * sizeof(stdef_t),
                                         g_st_static,
                                         (uint32_t)sizeof(g_st_static), &cap);
        g_st = t; g_st_cap = cap / (uint32_t)sizeof(stdef_t);
    }
    {
        uint32_t cap = 0;
        pp_macro_t *t = (pp_macro_t *)cc_alloc(api,
                (uint32_t)PP_MAC_MAX * sizeof(pp_macro_t),
                g_mac_static, (uint32_t)sizeof(g_mac_static), &cap);
        g_mac = t; g_mac_cap = cap / (int)sizeof(pp_macro_t);
    }
    {
        uint32_t cap = 0;
        int *t = (int *)cc_alloc(api, 2u * REL_MAX * sizeof(int), g_rel_static,
                                 (uint32_t)sizeof(g_rel_static), &cap);
        g_rel_cap = cap / (2u * (uint32_t)sizeof(int));
        g_rel_at = t; g_rel_off = t + g_rel_cap;
    }
    {
        uint32_t cap = 0;
        int *t = (int *)cc_alloc(api, 2u * CALLMAX * sizeof(int), g_call_static,
                                 (uint32_t)sizeof(g_call_static), &cap);
        g_call_cap = cap / (2u * (uint32_t)sizeof(int));
        g_call_at = t; g_call_sym = t + g_call_cap;
    }
    api->write("heap: code "); api->print_int((int)g_ob_cap);
    api->write(" src "); api->print_int((int)g_src_cap);
    api->write(" tok "); api->print_int(g_tok_cap);
    api->write(" data "); api->print_int((int)g_data_cap);
    api->write(" sym "); api->print_int((int)g_sym_cap);
    api->write(" st "); api->print_int((int)g_st_cap); api->write("\n");
    api->write("source: "); api->write(argv[1]); api->write("\n");
    {   /* remember the source directory for #include "local.h" */
        int q=0, last=-1;
        while (argv[1] && argv[1][q]) { if (argv[1][q]=='/') last=q; q++; }
        if (last > 0) {
            int dl=last+1; if (dl>63) dl=63;
            for (q=0;q<dl;q++) g_src_dir[q]=argv[1][q];
            g_src_dir[dl]=0;
        }
    }
    /* api->file_read caps one call at 16 KiB, so read the source in
     * chunks until the buffer is full or the file ends. */
    int n = 0;
    for (;;) {
        int want = (int)g_src_cap - 1 - n;
        if (want <= 0) break;
        if (want > 16384) want = 16384;
        int got = api->file_read(argv[1], g_src + n, want, n);
        if (got < 0) { if (n > 0) break; n = got; break; }
        if (got == 0) break;
        n += got;
        if (got < want) break;
    }
    if (n < 0) {
        api->write("cc: cannot read source ("); api->print_int(n); api->write(")\n");
        return 1;
    }
    /* R14: explicit truncation guard.  If the buffer is full but the file
     * still has bytes past offset n, refuse to compile a crippled image
     * instead of silently dropping the tail. */
    if (n >= (int)g_src_cap - 1) {
        char probe[1];
        if (api->file_read(argv[1], probe, 1, n) > 0) {
            api->write("cc: source truncated at "); api->print_int(n);
            api->write(" bytes; file exceeds SRC_MAX\n");
            return 1;
        }
    }
    g_slen = (uint32_t)n;
    g_src[g_slen] = 0;

    /* B3 batch 2: preprocess (object macros, conditionals, #include) before
     * lexing.  The expanded source is written back into g_src; g_pp is the
     * scratch expansion buffer. */
    {
        g_pp = (char *)cc_alloc(api, SRC_MAX, g_pp_static,
                                (uint32_t)sizeof(g_pp_static), &g_pp_cap);
        uint32_t pp_len = 0;
        if (!pp_process(api, g_src, g_pp, &pp_len, 0, g_pp_cap)) {
            api->write("cc: "); api->write(g_fname);
            api->write(": preprocess: "); api->write(g_msg); api->write("\n");
            return 1;
        }
        g_slen = pp_len;
        uint32_t c = 0;
        for (c = 0; c < pp_len; c++) g_src[c] = g_pp[c];
        g_src[g_slen] = 0;
    }

    if (!tokenize()) {
        api->write("cc: "); api->write(g_fname);
        api->write(": lexer: "); api->write(g_msg); api->write("\n");
        return 1;
    }
    api->write("  "); api->print_int(n); api->write(" bytes, ");
    api->print_int(g_ntok); api->write(" tokens\n");

    /* the api slot occupies image offset 4 (after nothing); code starts at
     * code offset 0 which maps to image offset 4 */
    /* The api slot is stored after the code and the data, so no code
     * byte is clobbered; its absolute address is CE_LOAD_BASE + code + data. */
    /* g_api_slot_addr_code is computed in fixup_code(), once code+data are final */

    parse_program();
    if (g_err) {
        diag_emit(api, err_tok());
        /* R9 probe: dump data-section usage at failure (diagnostic only) */
        api->write("  data "); api->print_int((int)g_dlen);
        api->write("/"); api->print_int((int)g_data_cap);
        api->write(" B\n");
        return 1;
    }

    fixup_code();

    api->write("  code "); api->print_int((int)g_olen);
    api->write(" B, data "); api->print_int((int)g_dlen);
    api->write(" B\n");

    if (!build_image(api)) {
        api->write("cc: "); api->write(g_msg); api->write("\n");
        return 1;
    }
    api->write("  image "); api->print_int(g_imglen); api->write(" bytes\n");

    if (!save_image(api, argv[2])) return 1;

    api->write("OK -> "); api->write(argv[2]); api->write("\n");
    return 0;
}
