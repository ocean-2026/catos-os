/* case: 444-global-struct-double-member.c
 * category: initializer
 * baseline: PASS
 * feature: 全局结构体 double 成员按 8B IEEE 位宽编译期填充，读回参与浮点运算
 * exit: 25
 */
struct Probe2 { double a; double b; };
struct Probe2 g = { 3.5, 1.25 };
int ce_main(int argc, char **argv) {
    return (int)((g.a + g.b) * 10.0 - (g.a - g.b) * 10.0);
}
