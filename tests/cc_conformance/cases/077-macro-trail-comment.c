/* case: 077-macro-trail-comment.c
 * category: pp-macro-comment
 * baseline: PASS
 * feature: 宏替换体尾部块注释不随展开带入
 */
#define N 10 /* array size note */
int ce_main(int argc, char **argv) {
    int a[N];
    a[0] = 1;
    return a[0];
}
