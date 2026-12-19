/* case: 342-global-float-int-init.c
 * category: float
 * baseline: PASS
 * feature: 全局 float 标量整型常量初始化
 * exit: 9
 */
float g = 3;
int ce_main(int argc, char **argv) { return (int)(g * 3.0f); }
