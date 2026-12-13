/* case: 218-include-ifcond.c
 * category: preprocessor
 * baseline: PASS
 * feature: #include + #if 条件编译
 */
#include <limits.h>
int ce_main(int argc, char **argv) { #if 1
 return INT_MAX;
#endif
 }
