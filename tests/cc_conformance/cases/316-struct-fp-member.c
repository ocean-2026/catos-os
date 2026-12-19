/* case: 316-struct-fp-member.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体 float/double 成员读写
 * exit: 35
 */
struct S { int k; double d; float f; };
int ce_main(int argc, char **argv) { struct S s; s.k = 2; s.d = 1.25; s.f = 0.5f; return (int)((s.d + s.f) * s.k * 10.0); }
