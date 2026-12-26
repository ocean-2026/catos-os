/* stddef.h -- freestanding <stddef.h> 最小占位（B5 / M1a，2026-12-05）。
 *
 * 依赖与限制:
 *   - 指针宽度现状 4 B（i386 flat image，CE_LOAD_BASE 0x02000000），
 *     故 size_t / ptrdiff_t 按 32 位给；64 位目标随战略 P2 再定。
 *   - NULL 标准上是“实现定义的空指针常量宏”；cc 无宏展开，这里用
 *     const 指针对象占位。注意：cc 现状 const 修饰是“接受但忽略”
 *     （parse_type），不做只读检查。
 *   - offsetof(type, member) 是函数式宏，依赖成员偏移计算与宏/字符串
 *     处理；cc 现状 struct 成员偏移在解析期已记录（m_off[]），但
 *     offsetof 表达式形式未接入，待 B3 第二批预处理 + 常量表达式批。
 *   - wchar_t：cc 无宽字符，先以 int 占位，不承诺宽度/编码。
 *   - 无包含守卫（cc 不支持宏展开）。
 */

typedef int            ptrdiff_t;
typedef unsigned int   size_t;
typedef int            wchar_t;

/* NULL as an object macro: a global pointer object cannot be referenced from
 * another global's brace initializer in the current cc subset (language-side
 * gap), so null pointer constants must be literal 0 at parse time. */
#ifndef NULL
#define NULL 0
#endif
const unsigned int SIZE_MAX = 4294967295U;

/* offsetof 待落地；本头不提供假宏。 */
