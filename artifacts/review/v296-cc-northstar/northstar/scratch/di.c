struct p { int a; const char *b; };
static const struct p t = { .a = 1, .b = "x" };
int ce_main(int argc, char **argv) { return t.a; }
