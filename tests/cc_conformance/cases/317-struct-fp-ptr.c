/* case: 317-struct-fp-ptr.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体指针 -> 访问浮点成员
 * exit: 20
 */
struct S { int k; double d; float f; };
int ce_main(int argc, char **argv) { struct S s; struct S *p = &s; p->k = 1; p->d = 2.5; p->f = 0.5f; return (int)((p->d - p->f) * 10.0); }
