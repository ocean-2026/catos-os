/* case: 422-union-array.c
 * category: boundary
 * baseline: PASS
 * feature: union 数组初始化与下标访问
 */
union U { int i; char c; };
int ce_main(int argc, char **argv) {
    union U arr[4];
    arr[0].i = 1; arr[1].i = 2; arr[2].i = 3; arr[3].i = 4;
    return arr[0].i + arr[3].i;
}
