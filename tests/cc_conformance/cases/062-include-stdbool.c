/* case: 062-include-stdbool.c
 * category: headers
 * baseline: FAIL
 * feature: #include <stdbool.h> + bool
 */
#include <stdbool.h>
int ce_main(int argc, char **argv) {
    bool b = true;
    return (int)b;
}
