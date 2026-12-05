/* float.h -- freestanding <float.h> 最小占位（B5 / M1a，2026-12-05）。
 *
 * 依赖与限制:
 *   - cc 当前没有 float / double 类型（见
 *     docs/developer/93-设计规格/kernel/cc-语言面差距-2026-12-05.md），
 *     本头尚未被 cc 摄入；内容先按 IEEE 754 单/双精度写，供宿主
 *     gcc -std=c89 -pedantic 语法自检。
 *   - 常量以 const 对象给出：cc 目前无宏展开，不能用 #define；enum
 *     只能装 int，装不下 float 极值。
 *   - FLT_EVAL_METHOD / 运行时 FLT_ROUNDS 要等 M1b 浮点落地后按真实
 *     代码生成与 FPU/软浮点 ABI 校准，本头数值是目标值，不是实测值。
 *   - 无包含守卫：cc 不支持宏展开，#ifndef/#define 守卫在 cc 侧
 *     会被当文本跳过；重复包含由 B3 预处理批统一解决。
 */

enum {
    FLT_RADIX  = 2,
    FLT_ROUNDS = 1   /* 目标：向零/就近取整由 M1b 定；现状未实现浮点 */
};

const int    FLT_MANT_DIG     = 24;
const int    FLT_DIG          = 6;
const int    FLT_MIN_EXP      = -125;
const int    FLT_MIN_10_EXP   = -37;
const int    FLT_MAX_EXP       = 128;
const int    FLT_MAX_10_EXP    = 38;
const float  FLT_MAX           = 3.40282347e+38;
const float  FLT_MIN           = 1.17549435e-38;
const float  FLT_EPSILON       = 1.19209290e-07;

const int    DBL_MANT_DIG      = 53;
const int    DBL_DIG           = 15;
const int    DBL_MIN_EXP       = -1021;
const int    DBL_MIN_10_EXP    = -307;
const int    DBL_MAX_EXP       = 1024;
const int    DBL_MAX_10_EXP    = 308;
const double DBL_MAX           = 1.7976931348623157e+308;
const double DBL_MIN          = 2.2250738585072014e-308;
const double DBL_EPSILON       = 2.2204460492503131e-16;
