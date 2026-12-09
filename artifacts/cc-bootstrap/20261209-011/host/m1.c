static int g_n;
static void putc1(char c, char *out, unsigned int *o, unsigned int cap) {
    if (*o >= cap) return;
    out[*o] = c;
    (*o)++;
}
int ce_main(int argc, char **argv) { char b[4]; unsigned int o = 0; putc1('a', b, &o, 4); return g_n + (int)o; }
