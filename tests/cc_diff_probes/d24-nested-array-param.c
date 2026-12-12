int get2d(int m[2][3], int r, int c) { return m[r][c]; }
int ce_main(int argc, char **argv) {
    int a[2][3];
    a[0][0]=1;a[0][1]=2;a[0][2]=3;
    a[1][0]=4;a[1][1]=5;a[1][2]=6;
    if (get2d(a, 1, 2) != 6) return 1;
    return 42;
}
