typedef unsigned int uint32_t;
typedef struct { int kind; char *sp; int len; } tk_t;
static tk_t g_t[4];
static int g_i;
static tk_t *cur(void) { return &g_t[g_i]; }
int ce_main(int argc, char **argv) {
    int y = 1;
    int *p = &y;
    *p = 5;
    if (cur()->sp != 0) return y;
    return y + cur()->len;
}
