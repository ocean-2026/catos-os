/* case: 027-bitfield-mixed.c
 * category: bitfield
 * baseline: FAIL
 * feature: 位域与普通成员混合
 */
struct s { int a:3; char c; };
int ce_main(int argc, char **argv) { return 0; }
