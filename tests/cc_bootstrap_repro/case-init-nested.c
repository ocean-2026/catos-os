/* P5b: nested 2-D brace init (041) + flat form + negative literal */
int ce_main(int argc, char **argv) {
    int a[2][2] = { { 1, 2 }, { 3, 4 } };
    int b[3] = { -1, 2, 3 };
    int c[2][3] = { 1, 2, 3, 4, 5, 6 };
    return a[1][1] + b[0] + c[1][2];
}
