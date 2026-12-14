int ce_main(int argc, char **argv) {
    int a = 10;
    a += 5;
    a *= 2;
    a -= 3;
    if (a != 27) return 1;
    return 42;
}
