typedef unsigned int uint32_t;
static int g_n;
static void pu(char c, char *out, uint32_t *o, uint32_t cap) {
    if (*o >= cap) return;
    out[*o] = c;
    (*o)++;
}
int ce_main(int argc, char **argv) { char b[4]; uint32_t o = 0; pu('a', b, &o, 4); return g_n + (int)o; }
