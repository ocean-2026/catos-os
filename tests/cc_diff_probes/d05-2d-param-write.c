void touch(int m[2][3]) { m[1][0] = 7; }
int ce_main(int argc, char **argv) {
    int a[2][3];
    a[0][0]=1;a[0][1]=2;a[0][2]=3;
    a[1][0]=4;a[1][1]=5;a[1][2]=6;
    touch(a);
    if (a[1][0] != 7) return 1;
    if (a[0][1] != 2) return 2;
    return 42;
}
