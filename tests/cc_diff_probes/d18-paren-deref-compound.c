int ce_main(int argc, char **argv) {
    int v = 3; int *p = &v;
    (*p) += 2;
    if (v != 5) return 1;
    return 42;
}
