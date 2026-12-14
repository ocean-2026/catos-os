union big { int a[4]; char b; };
int ce_main(int argc, char **argv) {
    union big w;
    w.a[2] = 9;
    if (w.a[2] != 9) return 1;
    return 42;
}
