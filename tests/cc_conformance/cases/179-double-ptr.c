/* case: 179-double-ptr.c
 * category: pointer
 * baseline: PASS
 * feature: 二级指针解引用 **pp
 */
int ce_main(int argc, char **argv) { int a = 3; int *p = &a; int **pp = &p; return **pp; }
