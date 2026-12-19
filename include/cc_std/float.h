/* float.h -- freestanding <float.h> (B5 / M1b 真摄入，2026-12-19)。
 *
 * ABI（见 docs/developer/93-设计规格/kernel/cc-实现定义行为.md）:
 *   - float  = IEEE-754 binary32, 4 B, 对齐 4，返回/传参走 EAX 单槽；
 *   - double = IEEE-754 binary64, 8 B，局部 8 字节对齐，传参占 2 个
 *     4 字节槽（低 dword 在前），返回值在 EDX:EAX；
 *   - 运算全部经 x87 80 位寄存器求值（fld/faddp/... fstp 回存），所以
 *     FLT_EVAL_METHOD = 2（按 long double 精度求值）；默认控制字为
 *     就近舍入（FLT_ROUNDS = 1），浮点→整数转换临时切截断（向零）。
 *   - 无包含守卫（cc 侧兼容 B3 预处理现状），重复包含暂由单次摄入约束。
 */

enum {
    FLT_RADIX        = 2,
    FLT_ROUNDS       = 1,      /* round to nearest; (int) casts truncate momentarily */
    FLT_EVAL_METHOD  = 2       /* x87 80-bit evaluation registers */
};

const int    FLT_MANT_DIG     = 24;
const int    FLT_DIG          = 6;
const int    FLT_MIN_EXP      = -125;
const int    FLT_MIN_10_EXP   = -37;
const int    FLT_MAX_EXP      = 128;
const int    FLT_MAX_10_EXP   = 38;
const float  FLT_MAX          = 3.4028234663852886e+38F;
const float  FLT_MIN          = 1.1754943508222875e-38F;
const float  FLT_EPSILON      = 1.1920928955078125e-07F;

const int    DBL_MANT_DIG     = 53;
const int    DBL_DIG          = 15;
const int    DBL_MIN_EXP      = -1021;
const int    DBL_MIN_10_EXP   = -307;
const int    DBL_MAX_EXP      = 1024;
const int    DBL_MAX_10_EXP   = 308;
const double DBL_MAX          = 1.7976931348623157e+308;
const double DBL_MIN          = 2.2250738585072014e-308;
const double DBL_EPSILON      = 2.2204460492503131e-16;

const int    DECIMAL_DIG      = 21;
