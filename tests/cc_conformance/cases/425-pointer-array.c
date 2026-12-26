/* case: 425-pointer-array.c
 * category: boundary
 * baseline: PASS
 * feature: 指向局部变量的指针数组
 */
int ce_main(int argc, char **argv) {
    int x = 5, y = 6, z = 7;
    int *p[3];
    p[0] = &x; p[1] = &y; p[2] = &z;
    return *p[0] + *p[1] + *p[2];
}
