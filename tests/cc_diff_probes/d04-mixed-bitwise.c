int ce_main(int argc, char **argv) {
    int a = 12; int b = 5;
    int c = (a & b) + (a | b) + (a ^ b);
    if (c != 26) return 1;
    return 42;
}
