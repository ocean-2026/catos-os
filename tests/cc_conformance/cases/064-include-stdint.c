/* case: 064-include-stdint.c
 * category: headers
 * baseline: FAIL
 * feature: #include <stdint.h> + int32_t
 */
#include <stdint.h>
int ce_main(int argc, char **argv) {
    int32_t x = 0;
    return (int)x;
}
