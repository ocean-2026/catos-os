/* case: 060-include-stdalign.c
 * category: headers
 * baseline: FAIL
 * feature: #include <stdalign.h> + alignas
 */
#include <stdalign.h>
int ce_main(int argc, char **argv) {
    alignas(8) int x = 1;
    return x;
}
