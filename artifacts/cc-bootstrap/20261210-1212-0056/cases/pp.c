static int b(void);
static int a(void) { return b(); }
static int b(void) { return 7; }
int ce_main(void) { return a(); }
