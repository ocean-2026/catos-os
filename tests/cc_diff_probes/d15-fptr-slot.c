int add(int a, int b) { return a + b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int);
    fp = add;
    if (fp(2, 3) != 5) return 1;
    return 42;
}
