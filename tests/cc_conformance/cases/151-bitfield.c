/* case: 151-bitfield.c
 * category: struct-member
 * baseline: PASS
 * feature: 位域 :N 声明与读写（占位宽度）
 */
struct bf { unsigned a:3; unsigned b:5; };
int ce_main(int argc, char **argv) { struct bf z; z.a = 2; return z.a; }
