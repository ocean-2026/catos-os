/* probe: 2-D array parameter decays to a row pointer (047 runtime truth).
 * f writes through the parameter and reads back through the caller's array,
 * so both the row stride (12 B) and the store width are exercised.
 * expected: (m[1][2] == 6) + (a[1][1] == 9 written by set) -> 42
 */
int f(int m[2][3]) { return m[1][2]; }
void setit(int m[2][3]) { m[1][1] = 9; }
int ce_main(int argc, char **argv) {
    int a[2][3];
    a[0][0] = 1; a[0][1] = 2; a[0][2] = 3;
    a[1][0] = 4; a[1][1] = 5; a[1][2] = 6;
    setit(a);
    if (f(a) != 6) return 1;
    if (a[1][1] != 9) return 2;
    if (a[0][2] != 3) return 3;      /* neighbour row untouched */
    return 42;
}
