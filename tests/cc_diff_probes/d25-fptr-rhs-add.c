int mul(int a, int b) { return a * b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int);
    fp = mul;
    int r = 2 + fp(3, 4);
    if (r != 14) return 1;
    return 42;
}
