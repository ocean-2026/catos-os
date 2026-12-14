/* case: 145-nested-struct.c
 * category: struct-member
 * baseline: FAIL
 * feature: 嵌套结构体成员访问（缺口：struct 成员链未穿透）
 */
struct inner { int a; }; struct outer { struct inner i; int b; };
int ce_main(int argc, char **argv) { struct outer o; o.i.a = 3; o.b = 4; return o.i.a + o.b; }
