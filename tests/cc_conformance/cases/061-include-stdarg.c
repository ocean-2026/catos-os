/* case: 061-include-stdarg.c
 * category: headers
 * baseline: FAIL
 * feature: #include <stdarg.h> + va_list
 */
#include <stdarg.h>
int ce_main(int argc, char **argv) {
    va_list ap;
    return 0;
}
