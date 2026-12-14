/* case: 117-goto.c
 * category: control-flow
 * baseline: PASS
 * feature: goto 标签跳转
 */
int ce_main(int argc, char **argv) { int x = 1; goto end; x = 2; end: return x; }
