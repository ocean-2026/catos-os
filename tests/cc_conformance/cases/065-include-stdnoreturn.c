/* case: 065-include-stdnoreturn.c
 * category: headers
 * baseline: SEMI
 * feature: #include <stdnoreturn.h> + noreturn（说明符被静默忽略，编译接受）
 */
#include <stdnoreturn.h>
noreturn void f(void) { }
int ce_main(int argc, char **argv) { return 0; }
