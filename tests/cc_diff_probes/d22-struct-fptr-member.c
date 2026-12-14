struct box { int (*fp)(int, int); int v; };
int add(int a, int b) { return a + b; }
int ce_main(int argc, char **argv) {
    struct box b;
    b.fp = add;
    if (b.fp(1, 2) != 3) return 1;
    return 42;
}
