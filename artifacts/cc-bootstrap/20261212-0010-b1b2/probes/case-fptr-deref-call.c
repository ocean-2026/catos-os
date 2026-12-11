int add(int a, int b) { return a + b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int);
    fp = add;
    return (*fp)(1, 2);
}
