/* case: 341-global-float-array-int.c
 * category: float
 * baseline: PASS
 * feature: 全局 float 数组整型常量初始化
 * exit: 12
 */
float a[3] = { 0, 1, 2 };
int ce_main(int argc, char **argv) { return (int)((a[1] + a[2]) * 4.0f); }
