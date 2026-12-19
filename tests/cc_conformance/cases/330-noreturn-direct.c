/* case: 330-noreturn-direct.c
 * category: headers
 * baseline: PASS
 * feature: _Noreturn 函数说明符直接使用
 * exit: 6
 */
_Noreturn void stop(void) { for (;;) { } }
int ce_main(int argc, char **argv) { if (argc > 100) stop(); return 6; }
