/* case: 063-include-stddef.c
 * category: headers
 * baseline: FAIL
 * feature: #include <stddef.h> + size_t
 */
#include <stddef.h>
int ce_main(int argc, char **argv) {
    size_t n = 0;
    return (int)n;
}
