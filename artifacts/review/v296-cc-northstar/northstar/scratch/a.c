static long floormod(long a, long b) {
    long r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return r;
}
int ce_main(int argc, char **argv) {
    long x = floormod(-7L, 5L);
    return (int)x;
}
