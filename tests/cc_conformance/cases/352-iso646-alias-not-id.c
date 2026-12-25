/* case: 352-iso646-alias-not-id.c
 * category: headers
 * baseline: PASS
 * feature: 负向：含头后别名拼写不能再作标识符
 * expect: reject
 */
#include <iso646.h>
int ce_main(int argc, char **argv) {
    int and = 1;
    return and;
}
