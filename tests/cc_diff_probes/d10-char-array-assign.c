int ce_main(int argc, char **argv) {
    char s[4];
    s[0]='w'; s[1]='x'; s[2]='y';
    if (s[2] != 'y') return 1;
    return 42;
}
