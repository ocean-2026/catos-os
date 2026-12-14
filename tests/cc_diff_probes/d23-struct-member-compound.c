struct point { int x; int y; };
int ce_main(int argc, char **argv) {
    struct point p;
    p.x = 4;
    p.x += 3;
    if (p.x != 7) return 1;
    return 42;
}
