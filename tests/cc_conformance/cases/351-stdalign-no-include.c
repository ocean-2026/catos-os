/* case: 351-stdalign-no-include.c
 * category: headers
 * baseline: PASS
 * feature: 负向：未包含 stdalign.h 的裸 `alignas`
 * expect: reject
 */
int ce_main(int argc, char **argv) {
    alignas(8) int x = 1;
    return x;
}
