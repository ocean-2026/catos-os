/* iso646.h -- C89 7.12 / C99 7.19 <iso646.h>: alternative token macro aliases.
 *
 * 11 个宏把字母拼写别名映射回标准标点。对 cc 而言，预处理层把对象式
 * 宏展开为标点文本；词法层在 <iso646.h> 已包含（g_iso646 置位）时也把
 * 这些拼写识别为对应标点。未包含本头时，`and`/`or`/`not` 等仍是普通
 * 标识符，不会被当作关键字（C 标准语义：别名仅由本头的宏引入）。
 *
 * 映射表（C89 7.12）:
 *   and      -> &&        and_eq   -> &=
 *   bitand   -> &         bitor    -> |
 *   compl    -> ~         not      -> !
 *   not_eq   -> !=        or       -> ||
 *   or_eq    -> |=        xor      -> ^
 *   xor_eq   -> ^=
 *
 * 无包含守卫（与 cc_std 其它头一致；cc 预处理以 include guard 宏展开
 * 去重，不靠 #ifndef）。
 */
#define and      &&
#define and_eq   &=
#define bitand   &
#define bitor    |
#define compl    ~
#define not      !
#define not_eq   !=
#define or       ||
#define or_eq    |=
#define xor      ^
#define xor_eq   ^=
