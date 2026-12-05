/* case: 024-bitfield-int.c
 * category: bitfield
 * baseline: FAIL
 * feature: struct 内 int 位域声明
 */
struct s { int a:3; int b:4; };
int ce_main(int argc, char **argv) { return 0; }
