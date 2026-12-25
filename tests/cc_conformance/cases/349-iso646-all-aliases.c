/* case: 349-iso646-all-aliases.c
 * category: headers
 * baseline: PASS
 * feature: <iso646.h> 全 11 个别名（位/比较/复合赋值）
 * exit: 42
 */
#include <iso646.h>
int ce_main(int argc, char **argv) {
    int x = 0xF; int y = 0x3;
    if ((x bitand y) != 0x3) return 1;
    if ((x bitor y) != 0xF) return 2;
    if ((x xor y) != 0xC) return 3;
    if (compl 0 != -1) return 4;
    if (x not_eq y == 0) return 5;
    x and_eq y; if (x != 0x3) return 6;
    x or_eq 0xC; if (x != 0xF) return 7;
    x xor_eq 0xF; if (x != 0) return 8;
    return 42;
}
