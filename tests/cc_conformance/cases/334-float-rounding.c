/* case: 334-float-rounding.c
 * category: float
 * baseline: PASS
 * feature: float 单精度除法截断
 * exit: 100
 */
int ce_main(int argc, char **argv) { float a = 1.0f / 3.0f; return (int)(a * 300.0f); }
