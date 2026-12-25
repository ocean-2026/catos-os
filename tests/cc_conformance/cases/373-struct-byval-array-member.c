/* case: 373-struct-byval-array-member.c
 * category: struct-member
 * baseline: PASS
 * feature: 含数组成员结构体按值传参
 * exit: 6
 */
struct av { int v[3]; };
int f(struct av q) { return q.v[0] + q.v[1] + q.v[2]; }
int ce_main(int argc, char **argv) {
    struct av w; w.v[0] = 1; w.v[1] = 2; w.v[2] = 3;
    return f(w);
}
