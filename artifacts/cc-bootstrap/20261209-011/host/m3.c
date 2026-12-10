typedef unsigned int uint32_t;
static char g_m[8];
static void err_set(const char *s) { int i=0; while (s[i]) { g_m[i]=s[i]; i++; } g_m[i]=0; }
static void pu(char c, char *out, uint32_t *o, uint32_t cap) {
    if (*o >= cap) { err_set("preprocess buffer full"); return; }
    out[*o] = (char)c;
    (*o)++;
}
int ce_main(int argc, char **argv) { char b[4]; uint32_t o = 0; pu('a', b, &o, 4); return (int)o + g_m[0]; }
