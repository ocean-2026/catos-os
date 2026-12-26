/* stdlib.h -- freestanding <stdlib.h> 最小映射（cc 子集 v1）。
 *
 * 可用：malloc/free/realloc（CE 任务堆 api->alloc/free，realloc 本轮不做
 * 就地扩容，只按新尺寸分配）、atoi、strtol（十进制/可选符号，基 10，32 位
 * 截断）、abs。未提供：qsort/bsearch/exit/abort/strtod/随机数/环境变量
 * （按需再补）。
 */
#ifndef CC_STD_STDLIB_H
#define CC_STD_STDLIB_H
#include "cc_rt.h"

#define atoi rt_atoi

static void *malloc(unsigned int n) { return api->alloc(n); }
static void  free(void *p) { if (p) api->free(p); }
static void *realloc(void *p, unsigned int n) { (void)p; return api->alloc(n); }

static int abs(int x) { return x < 0 ? -x : x; }

static long strtol(const char *s, char **endp, int base) {
    long v = 0;
    int sign = 1, i = 0;
    (void)base;
    while (s[i] == ' ' || s[i] == '\t') i++;
    if (s[i] == '-') { sign = -1; i++; }
    else if (s[i] == '+') i++;
    while (s[i] >= '0' && s[i] <= '9') { v = v * 10 + (s[i] - '0'); i++; }
    if (endp) *endp = (char *)(s + i);
    return sign * v;
}

#endif /* CC_STD_STDLIB_H */
