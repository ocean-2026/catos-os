/* case: 306-mixed-promotion.c
 * category: float
 * baseline: PASS
 * feature: int 与 double 混合提升
 * exit: 110
 */
int ce_main(int argc, char **argv) { int i = 3; double d = 2.5; double r = d + i; float f = r * 2; return (int)(f * 10.0); }
