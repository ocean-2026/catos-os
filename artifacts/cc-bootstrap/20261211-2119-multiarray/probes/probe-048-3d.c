/* probe: 3-D array layout (048 runtime truth).
 * Each [i][j][k] must land on i*16 + j*8 + k*4 bytes for int.
 * Also checks a trailing 1-D array is not clobbered (frame size correct)
 * and that a flat brace initialiser fills the 8 slots in row-major order.
 * expected: 42
 */
int ce_main(int argc, char **argv) {
    int a[2][2][2];
    int tail[2];
    tail[0] = 77; tail[1] = 88;
    a[0][0][0] = 1; a[0][1][0] = 2;
    a[1][0][0] = 3; a[1][1][1] = 4;
    if (a[0][0][0] != 1) return 1;
    if (a[0][1][0] != 2) return 2;
    if (a[1][0][0] != 3) return 3;
    if (a[1][1][1] != 4) return 4;
    if (tail[0] != 77) return 5;
    if (tail[1] != 88) return 6;
    if ((int)sizeof(a) != 32) return 7;
    int c[2][2][2] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    if (c[0][0][0] != 1) return 8;
    if (c[0][1][1] != 4) return 9;
    if (c[1][0][0] != 5) return 10;
    if (c[1][1][1] != 8) return 11;
    return 42;
}
