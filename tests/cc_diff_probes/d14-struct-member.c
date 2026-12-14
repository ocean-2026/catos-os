struct point { int x; int y; };
int ce_main(int argc, char **argv) {
    struct point p;
    p.x = 3; p.y = 4;
    if (p.x + p.y != 7) return 1;
    return 42;
}
