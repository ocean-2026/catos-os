/* case: 032-fptr-array.c
 * category: func-pointer
 * baseline: FAIL
 * feature: 函数指针数组
 */
int ce_main(int argc, char **argv) {
    int (*fps[2])(int, int);
    return 0;
}
