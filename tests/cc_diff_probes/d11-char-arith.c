int ce_main(int argc, char **argv) {
    char c = 'a';
    char d = c + 1;
    if (d != 'b') return 1;
    return 42;
}
