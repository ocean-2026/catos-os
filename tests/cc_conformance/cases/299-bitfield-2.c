/* case: 299-bitfield-2.c
 * category: struct-member
 * baseline: PASS
 * feature: 位域第二字段读写
 */
struct bf { unsigned a:4; unsigned b:4; }; struct bf z; int ce_main(int argc, char **argv) { z.b = 3; return z.b; }
