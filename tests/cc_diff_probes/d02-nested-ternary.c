int ce_main(int argc, char **argv) {
    int x = 2;
    int y = x > 1 ? (x > 3 ? 10 : 20) : 30;
    if (y != 20) return 1;
    return 42;
}
