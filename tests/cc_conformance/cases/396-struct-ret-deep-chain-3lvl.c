/* case: 396-struct-ret-deep-chain-3lvl.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体返回调用结果三层成员链 f().i.k.z
 * exit: 9
 */
struct c2 { int z; };
struct c1 { struct c2 k; int u; };
struct outer { struct c1 i; int x; };
struct outer mk() { struct outer r; r.i.k.z = 9; r.i.u = 5; r.x = 1; return r; }
int ce_main(int argc, char **argv) {
    return mk().i.k.z;
}
