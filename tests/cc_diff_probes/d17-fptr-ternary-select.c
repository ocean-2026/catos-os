int f1(int a) { return a + 1; }
int f2(int a) { return a + 2; }
int ce_main(int argc, char **argv) {
    int (*fp)(int);
    int pick = 1;
    fp = pick ? f1 : f2;
    if (fp(10) != 11) return 1;
    return 42;
}
