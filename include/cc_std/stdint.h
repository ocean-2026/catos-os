/* stdint.h -- freestanding <stdint.h> 最小占位（B5 / M1a，2026-12-05）。
 *
 * 依赖与限制:
 *   - cc 现状只有 char(1 B) / int(4 B) / 指针(4 B)；8/16/32 位定宽
 *     类型可在宿主与现状 ABI 上映射；64 位整型（long long / int64_t）
 *     未实现，属 B3 第一批，本头刻意不定义 64 位类型，避免把 32 位
 *     别名冒充 64 位 ABI。
 *   - 极值用 const 对象；MIN 写成 -MAX-1 规避 C89 越界字面量。
 *   - 宿主 gcc -std=c89 -pedantic 自检通过；cc 摄入需先补 short/long
 *     修饰与 64 位类型。
 *   - 无包含守卫（cc 不支持宏展开）。
 */

typedef signed char        int8_t;
typedef unsigned char      uint8_t;
typedef short              int16_t;
typedef unsigned short     uint16_t;
typedef int                int32_t;
typedef unsigned int       uint32_t;

/* 注：intptr_t/uintptr_t 未注册别名——cc 的 typedef 别名表只有 24 项，
 * 被定宽类型与 stddef 占位类型占满；需要指针宽整型时直接用 int/unsigned int。
 *
 * 待 B3 第一批（64 位整型）:
 *   typedef long long       int64_t;
 *   typedef unsigned long long uint64_t;
 */

const int8_t   INT8_MIN   = -127 - 1;
const int8_t   INT8_MAX   = 127;
const uint8_t  UINT8_MAX  = 255;

const int16_t  INT16_MIN  = -32767 - 1;
const int16_t  INT16_MAX  = 32767;
const uint16_t UINT16_MAX = 65535;

const int32_t  INT32_MIN  = -2147483647 - 1;
const int32_t  INT32_MAX  = 2147483647;
const uint32_t UINT32_MAX = 4294967295U;
