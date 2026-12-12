int ce_main(int argc, char **argv) {
    int a[2][2][2];
    a[1][0][1] = 11;
    if (a[1][0][1] != 11) return 1;
    a[0][1][0] = 12;
    if (a[0][1][0] != 12) return 2;
    return 42;
}
