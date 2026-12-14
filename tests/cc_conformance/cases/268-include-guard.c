/* case: 268-include-guard.c
 * category: preprocessor
 * baseline: PASS
 * feature: 重复 #include 去重
 */
#include <stddef.h>
#include <stddef.h>
int ce_main(int argc, char **argv) { return 0; }
