static long days_from_civil(int y, int m, int d) {
    int yy = y - (m <= 2);
    long era = (yy >= 0 ? yy : yy - 399) / 400;
    unsigned yoe = (unsigned)(yy - era * 400);
    return era;
}
int ce_main(int argc, char **argv) {
    return (int)days_from_civil(2026, 12, 26);
}
