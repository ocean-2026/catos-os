/* case: 331-noreturn-no-include.c
 * category: headers
 * baseline: PASS
 * feature: 负向：未包含 stdnoreturn.h 的裸 noreturn
 * expect: reject
 */
noreturn void stop(void) { for (;;) { } }
int ce_main(int argc, char **argv) { return 0; }
