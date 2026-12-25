/* stdarg.h -- freestanding <stdarg.h>（B5 / M1a；2026-12-24 补 gcc 兼容）。
 *
 * va_list 在 cc 侧是不透明指针。va_start / va_arg / va_end 在 cc 侧是
 * 编译器内建（cc.c 词法/语义层直接识别这三个名字），本头不给 cc 用宏，
 * 避免给内建套一层错误的栈帧语义。
 *
 * 宿主 gcc 编译同一运行时代码时 __GNUC__ 已定义，include_next 引入系统
 * 平台的 stdarg.h（正确的 va_list 布局与可变参宏）；cc 不预定义
 * __GNUC__，整段被条件编译跳过，走内建与下方 typedef。
 */

#ifdef __GNUC__
#include_next <stdarg.h>
#else
typedef void *va_list;
#endif
