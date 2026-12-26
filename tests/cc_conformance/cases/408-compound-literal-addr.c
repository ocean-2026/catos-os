/* case: 408-compound-literal-addr.c
 * category: initializer
 * baseline: PASS
 * feature: 复合字面量取地址与赋给指针：(int[]){...} 与 &(struct S){...}（G-CL-2）
 * exit: 45
 */
struct S { int x; int y; };
int ce_main(int argc, char **argv) {
    int *p = (int[]){ 10, 20, 30 };
    struct S *q = &(struct S){ 7, 8 };
    return p[2] + q->x + q->y;
}
