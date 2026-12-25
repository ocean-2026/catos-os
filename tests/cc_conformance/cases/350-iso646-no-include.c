/* case: 350-iso646-no-include.c
 * category: headers
 * baseline: PASS
 * feature: 负向：未包含 iso646.h 的别名 `and`
 * expect: reject
 */
int ce_main(int argc, char **argv) {
    int a = 1; int b = 0;
    return a and b;
}
