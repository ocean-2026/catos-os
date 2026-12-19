/* case: 308-float-cmp-mixed.c
 * category: float
 * baseline: PASS
 * feature: float 与 int 混合比较
 * exit: 7
 */
int ce_main(int argc, char **argv) { float f = 0.5f; int i = 1; int r = 0; if (f < i) r += 1; if (f == 0.5f) r += 2; if (i > f) r += 4; return r; }
