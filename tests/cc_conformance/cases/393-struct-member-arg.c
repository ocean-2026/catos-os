/* case: 393-struct-member-arg.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体局部的成员表达式作实参（不被误判为整结构体按值传递）
 * exit: 7
 */
struct m { int disp_sym; int pad; };
int f(int v) { return v + 1; }
int ce_main(int argc, char **argv) {
    struct m mm; mm.disp_sym = 6; mm.pad = 2;
    return f(mm.disp_sym);
}
