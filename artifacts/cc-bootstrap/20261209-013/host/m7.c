typedef unsigned int uint32_t;
typedef struct { int kind; int line; int num; } token_t;
static token_t g_tok[4];
static int g_ti;
static token_t *cur(void) { return &g_tok[g_ti]; }
int ce_main(int argc, char **argv) {
    if (cur()->kind != 2) return 1;
    if (cur()->num != 0) return 2;
    return (int)cur()->kind;
}
