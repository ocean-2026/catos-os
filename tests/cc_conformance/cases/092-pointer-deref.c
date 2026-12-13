/* case: 092-pointer-deref.c
 * category: array-decay
 * baseline: PASS
 * feature: 指针解引用读值
 */
int ce_main(int argc, char **argv) {
    int v = 5; int *p = &v;
    return *p;
}
