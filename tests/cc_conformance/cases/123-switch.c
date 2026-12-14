/* case: 123-switch.c
 * category: control-flow
 * baseline: PASS
 * feature: switch/case 分支（编译级，运行值未校验）
 */
int ce_main(int argc, char **argv) { int x = 2; switch (x) { case 1: return 1; case 2: return 2; default: return 0; } }
