/* stdalign.h -- freestanding <stdalign.h> 占位（B5 / M1a，2026-12-05）。
 *
 * 依赖与限制:
 *   - 标准提供 alignas / alignof 两个别名宏，映射到 C11 关键字
 *     _Alignas / _Alignof；cc 既无 C11 关键字也无宏展开，本头不提供
 *     任何可替换名字。
 *   - 对齐现状：struct 成员按指针 4 B、其余按成员宽度对齐，整体凑
 *     4 B（cc.c parse_struct_def）；没有用户可控对齐属性。
 *   - 宿主 gcc -std=c89 -pedantic 下为空编译单元，无 error。
 *   - 落地路径：B3 第一批（类型与声明）评估是否引入对齐控制；C11
 *     关键字本身不在 C89 目标内，本头最终只做 freestanding 兼容别名。
 */

/* 占位：不声明任何对象/类型。 */
