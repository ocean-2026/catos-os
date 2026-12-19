/* case: 336-float-array-init.c
 * category: float
 * baseline: PASS
 * feature: float 局部数组初始化
 * exit: 12
 */
int ce_main(int argc, char **argv) { float a[3] = { 1.5f, 2.0f, 2.5f }; return (int)((a[0] + a[1] + a[2]) * 2.0f); }
