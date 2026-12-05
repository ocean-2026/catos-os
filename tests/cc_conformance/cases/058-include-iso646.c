/* case: 058-include-iso646.c
 * category: headers
 * baseline: FAIL
 * feature: #include <iso646.h> + alternative token
 */
#include <iso646.h>
int ce_main(int argc, char **argv) {
    int a = 1; int b = 0;
    return a and b;
}
