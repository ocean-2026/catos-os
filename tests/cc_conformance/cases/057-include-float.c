/* case: 057-include-float.c
 * category: headers
 * baseline: FAIL
 * feature: #include <float.h> + float 类型
 */
#include <float.h>
int ce_main(int argc, char **argv) {
    float f = 1.0f;
    return (int)f;
}
