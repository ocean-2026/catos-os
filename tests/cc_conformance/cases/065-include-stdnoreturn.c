/* case: 065-include-stdnoreturn.c
 * category: headers
 * baseline: FAIL
 * feature: noreturn：R2 起明确报不支持（不再静默忽略）
 */
#include <stdnoreturn.h>
noreturn void f(void) { }
int ce_main(int argc, char **argv) { return 0; }
