/* B5 root-cause repro: enum body followed by typedef declarations.
 * Parser pin: must compile with rc=0 on host shim AND on CC2.
 * Historically CC2 (pre-#57) printed "SRC_MAX [token: id 'typedef']" here. */
enum {
    OB_MAX = 131072, CE_LOAD_BASE = 33554432, SRC_MAX = 172032,
    TOK_MAX = 32500,
    TOK_HEAP = 32500,
    SYM_MAX = 1024, LOC_MAX = 128
};
typedef unsigned int  uint32_t;
typedef unsigned char uint8_t;
typedef struct S { int x; int y; } S;
static S g_s;
int ce_main(void) { g_s.x = (int)SRC_MAX; return g_s.x > 0; }
