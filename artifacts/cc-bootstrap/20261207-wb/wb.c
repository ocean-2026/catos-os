/* 最小用例：取地址局部变量的写回是否可见 */
static void set42(int *p) { *p = 42; }
int ce_main(void) {
    int x = 1;
    set42(&x);
    return x;          /* 正确应为 42；若写回丢失则为 1 */
}
