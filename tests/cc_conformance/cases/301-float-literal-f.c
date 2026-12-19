/* case: 301-float-literal-f.c
 * category: float
 * baseline: PASS
 * feature: float 字面量与 f 后缀
 * exit: 6
 */
int ce_main(int argc, char **argv) { float f = 1.5f; return (int)(f * 4.0f); }
