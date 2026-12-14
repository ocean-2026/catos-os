int ce_main(int argc, char **argv) {
    int a = 5;
    int b = 0;
    if (a > 3) { b += a; } else { b -= a; }
    if (b != 5) return 1;
    return 42;
}
