/* case: 310-int-float-conv.c
 * category: float
 * baseline: PASS
 * feature: int 与 float 双向转换
 * exit: 4
 */
int ce_main(int argc, char **argv) { float f = 9; int n = (int)(f / 2.0f); return n; }
