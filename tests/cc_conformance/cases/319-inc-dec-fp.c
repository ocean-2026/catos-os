/* case: 319-inc-dec-fp.c
 * category: float
 * baseline: PASS
 * feature: float/double 自增自减
 * exit: 50
 */
int ce_main(int argc, char **argv) { double d = 2.5; float f = 1.5f; d++; d--; ++d; d--; f++; return (int)((d + f) * 10.0); }
