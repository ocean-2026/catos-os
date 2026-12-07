/* stdnoreturn.h -- freestanding <stdnoreturn.h> 占位（B5 / M1a，2026-12-05）。
 *
 * 依赖与限制:
 *   - 标准提供 noreturn 别名宏，映射到 C11 _Noreturn 函数说明符；
 *     cc 既无 C11 说明符也无宏展开，本头不提供可替换名字。
 *   - 现状 cc 每个函数结尾都发射 `mov esp,ebp; pop ebp; ret`；没有
 *     “不返回”的调用约定标注，也不做可达性分析。
 *   - 宿主 gcc -std=c89 -pedantic 下为空编译单元，无 error。
 *   - 落地路径：不在 C89 freestanding 目标内强推；若 B3 顺手带
 *     __attribute__((noreturn)) 类标注，再回填本头。
 */

/* 占位：不声明任何对象/类型。 */
