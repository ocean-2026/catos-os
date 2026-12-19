/* case: 318-compound-double.c
 * category: double
 * baseline: PASS
 * feature: double 复合赋值 += *= -= /=
 * exit: 150
 */
int ce_main(int argc, char **argv) { double d = 1.0; d += 2.5; d *= 2.0; d -= 1.0; d /= 4.0; return (int)(d * 100.0); }
