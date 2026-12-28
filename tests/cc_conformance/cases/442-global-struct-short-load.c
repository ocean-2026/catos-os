/* case: 442-global-struct-short-load.c
 * category: initializer
 * baseline: PASS
 * feature: 全局结构体两个 short 成员按 16-bit 加载，不读邻位垃圾
 * exit: 340
 */
struct Pair { short a; short b; };
struct Pair g = { 300, 40 };
int ce_main(int argc, char **argv) {
    return g.a + g.b;
}
