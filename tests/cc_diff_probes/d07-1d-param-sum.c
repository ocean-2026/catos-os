int sum2(int a[3]) { return a[0] + a[1] + a[2]; }
int ce_main(int argc, char **argv) {
    int x[3]; x[0]=3;x[1]=4;x[2]=5;
    if (sum2(x) != 12) return 1;
    return 42;
}
