typedef unsigned int uint32_t;
static int g_err; static char g_msg[8];
static void err_set(const char *m) { g_err = 1; g_msg[0] = m[0]; }
static void A(char *p) { *p = 'x'; }
static int C(char *p) { return *p; }          /* 第二个 * 表达式：吃掉泄漏标志 */
static void B(char c, char *out, uint32_t *q, uint32_t cap) {
    if (*q >= cap) { err_set("buf full"); return; }
    out[*q] = c; (*q)++;
}
int ce_main(int argc, char **argv) { char b[4]; uint32_t o=0; A(b); C(b); B('a',b,&o,4); return g_err+(int)o; }
