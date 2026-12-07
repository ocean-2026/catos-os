/* case: 019-int64-typedef.c
 * category: int64
 * baseline: PASS
 * feature: <stdint.h> 定宽 typedef（int32_t/uint16_t/int8_t；int64_t 仍属 B3-1）
 */
#include <stdint.h>
int ce_main(int argc, char **argv) {
    int32_t x = 0; uint16_t y = 1; int8_t z = 2;
    return (int)(x + y + z);
}
