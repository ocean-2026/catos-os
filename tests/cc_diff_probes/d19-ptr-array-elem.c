int ce_main(int argc, char **argv) {
    int a[3]; a[0]=1;a[1]=2;a[2]=3;
    int *p = &a[1];
    if (*p != 2) return 1;
    *p = 9;
    if (a[1] != 9) return 2;
    return 42;
}
