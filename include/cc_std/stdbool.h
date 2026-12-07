/* stdbool.h -- freestanding <stdbool.h> 最小占位（B5 / M1a，2026-12-05）。
 *
 * 依赖与限制:
 *   - C89 没有 bool 关键字；cc 现状用 int 表达布尔（关系/逻辑表达式
 *     结果落 EAX，0/非 0）。本头用 typedef + enum 给兼容名：
 *       bool  -> unsigned char
 *       true  -> 1（enum 常量）
 *       false -> 0（enum 常量）
 *   - 标准里 bool/true/false 是宏；cc 无宏展开，这里改成类型/枚举
 *     常量，语义等价但不是宏（不能 #undef）。
 *   - 宿主 gcc -std=c89 -pedantic 下可编译；cc 摄入需先支持 typedef
 *     别名（现状已支持 typedef 与 enum）。
 *   - 无包含守卫（cc 不支持宏展开）。
 */

typedef unsigned char bool;

enum {
    false = 0,
    true  = 1
};
