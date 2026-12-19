/* stdnoreturn.h -- C11 <stdnoreturn.h> (B5 / M1b 真摄入，2026-12-19)。
 *
 * cc 接受 C11 函数说明符 `_Noreturn`（出现在声明说明符中，作为标注
 * 忽略；代码生成与普通函数一致，不做不返回可达性优化）。本头按 C11
 * 7.23 提供别名宏 `noreturn` -> `_Noreturn`。
 *
 * 注意：cc 不再把裸 `noreturn` 当关键字——未包含本头时使用 `noreturn`
 * 必须报错（M1b 负向对照）；包含后由宏展开为 `_Noreturn`。
 * 无包含守卫（保持与 cc_std 其它头一致）。
 */
#define noreturn _Noreturn
