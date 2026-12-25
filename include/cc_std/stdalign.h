/* stdalign.h -- C11 7.19 <stdalign.h>: alignment alias macros.
 *
 * cc 接受对齐说明符 `alignas(常量)` / `_Alignas(常量)`（声明说明符前缀，
 * 见 parse_alignas）；本头按 C11 7.19 提供别名宏：
 *   alignas  -> _Alignas
 *   alignof  -> _Alignof
 *
 * `alignof(类型)` 求值该类型的对齐要求（i386 默认：char 1，short 2，
 * 其余标量/指针/结构体 4；double 按 i386 默认 4 对齐）。
 *
 * 未包含本头时裸用 `alignas`/`alignof` 必须报错（负向对照）。
 * 无包含守卫（与 cc_std 其它头一致）。
 */
#define alignas  _Alignas
#define alignof  _Alignof
