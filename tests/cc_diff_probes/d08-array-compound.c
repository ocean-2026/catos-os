int ce_main(int argc, char **argv) {
    int a[4];
    a[0]=1; a[1]=2; a[2]=3; a[3]=4;
    a[2] += 10;
    if (a[2] != 13) return 1;
    return 42;
}
