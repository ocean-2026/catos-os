/* case: 329-stdnoreturn-include.c
 * category: headers
 * baseline: PASS
 * feature: <stdnoreturn.h> noreturn 宏展开
 * exit: 5
 */
#include <stdnoreturn.h>
noreturn void stop(void) { for (;;) { } }
int ce_main(int argc, char **argv) { if (argc > 100) stop(); return 5; }
