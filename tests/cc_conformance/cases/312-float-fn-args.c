/* case: 312-float-fn-args.c
 * category: float
 * baseline: PASS
 * feature: float 形参/返回值
 * exit: 25
 */
float half(float x) { return x / 2.0f; }
int ce_main(int argc, char **argv) { return (int)(half(5.0f) * 10.0f); }
