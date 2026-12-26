/* math.h -- freestanding <math.h> 最小映射（cc 子集 v2）。
 *
 * 只提供可在 cc 子集内用纯整数/浮点算术表达的标量工具：fabs/floor/ceil/
 * sqrt/fmin/fmax/round。sqrt 为 16 轮牛顿迭代；无边界收缩、无 NaN/Inf 处理。
 *
 * 未提供（数值库未实现，头内不给桩以免冒充语义）：sin/cos/tan/asin/acos/
 * atan/atan2/sinh/cosh/tanh/exp/log/log10/pow/modf/ldexp/frexp/erf/
 * 舍入到整数的其余变体、浮点分类宏。需要时按同一 cc_rt 纯 C 路径补。
 */
#ifndef CC_STD_MATH_H
#define CC_STD_MATH_H

enum {
    HUGE_VAL = 0
};

#define M_PI 3.14159265358979323846

static double fabs(double x) { return x < 0.0 ? -x : x; }

static double floor(double x) {
    double r = (double)(int)x;
    if (x < r) r = r - 1.0;
    return r;
}

static double ceil(double x) {
    double r = (double)(int)x;
    if (x > r) r = r + 1.0;
    return r;
}

static double sqrt(double x) {
    double g = x;
    int i;
    if (x <= 0.0) return 0.0;
    for (i = 0; i < 16; i++) { g = (g + x / g) * 0.5; }
    return g;
}

static double fmin(double a, double b) { return a < b ? a : b; }
static double fmax(double a, double b) { return a > b ? a : b; }

static double round(double x) {
    if (x >= 0.0) return (double)(int)(x + 0.5);
    return (double)(int)(x - 0.5);
}

#endif /* CC_STD_MATH_H */
