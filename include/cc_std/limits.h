/* limits.h -- freestanding <limits.h> 最小占位（B5 / M1a，2026-12-05）。
 *
 * 依赖与限制:
 *   - cc 当前类型宽度实测：char=1 B、int=4 B、指针=4 B；short/long/
 *     signed/unsigned 修饰组合未实现（见语言面差距文档）。本头 16/32 位
 *     区间值按目标 i386 ABI 给宿主自检用；64 位区间待 B3 第一批落地。
 *   - 常量用 const 对象：MIN 一侧写成 -MAX-1 形式，避免 C89 下
 *     2147483648 这类越界整数字面量；cc 无宏展开，不用 #define。
 *   - char 符号位现状见
 *     docs/developer/93-设计规格/kernel/cc-实现定义行为.md：
 *     现状字节加载走 movsx（符号扩展），近似 signed char；unsigned char
 *     普通左值未走 movzx 是已知缺陷。
 *   - 无包含守卫（cc 不支持宏展开）。
 */

enum {
    CHAR_BIT    = 8,
    SCHAR_MIN   = -128,
    SCHAR_MAX   = 127,
    UCHAR_MAX   = 255,
    CHAR_MIN    = -128,   /* 现状近似 signed char；目标与 i386 GCC 一致 */
    CHAR_MAX    = 127
};

const short   SHRT_MIN    = -32767 - 1;
const short   SHRT_MAX    = 32767;
const unsigned short USHRT_MAX = 65535;

const int      INT_MIN     = -2147483647 - 1;
const int      INT_MAX     = 2147483647;
const unsigned int UINT_MAX = 4294967295U;

/* i386 ILP32：long 为 32 位，与 int 同宽。long long 64 位区间待 B3。 */
const long      LONG_MIN    = -2147483647 - 1;
const long      LONG_MAX    = 2147483647;
const unsigned long ULONG_MAX = 4294967295U;
