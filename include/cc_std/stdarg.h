/* stdarg.h -- freestanding <stdarg.h> 最小占位（B5 / M1a，2026-12-05）。
 *
 * 依赖与限制:
 *   - cc 当前不识别 `...` 形参，也没有 va_list / va_start / va_arg /
 *     va_end（B3 第三批：语义-可变参数）。本头只给一个不透明指针类型
 *     占位，函数式宏一律不提供。
 *   - 真实 va_list 布局随调用约定（现状 cdecl，栈上从右向左压参）；
 *     落地时按 i386 栈帧实现 va_arg 取参，不能照抄宿主 gcc 的内置
 *     va_list。
 *   - 宿主 gcc -std=c89 -pedantic 下 typedef 可通过；cc 摄入前需先补
 *     可变参数语法。
 *   - 无包含守卫（cc 不支持宏展开）。
 */

typedef void *va_list;

/* va_start(ap, last) / va_arg(ap, type) / va_end(ap)：架构相关宏，
 * 待 B3 第三批实现；本头刻意不提供，避免给出不可用的假原型。 */
