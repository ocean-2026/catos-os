int mul(int a, int b) { return a * b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int);
    fp = mul;
    int r = fp(3, 4) + 2;
    if (r != 14) return 1;
    return 42;
}
