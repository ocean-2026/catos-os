/* stdlib.h -- freestanding <stdlib.h> 最小映射（cc 子集 v2）。
 *
 * 可用：malloc/free/calloc/realloc（CE 任务堆 api->alloc/free；realloc 本轮
 * 不做就地扩容，只按新尺寸分配）、atoi/atof/strtol/strtod、abs、
 * qsort/bsearch、exit。
 *
 * 偏差说明（cc 语言面限制，详见报告）：cc 暂不支持函数指针形参声明，
 * qsort/bsearch 的比较器以普通指针传入，函数在内部赋给局部函数指针
 * 后再调用。比较器约定：int cmp(void *a, void *b)，返回负值/0/正值。
 * 未提供：abort/exit 状态回传完整语义/随机数/环境变量/multibyte 转换。
 */
#ifndef CC_STD_STDLIB_H
#define CC_STD_STDLIB_H
#include "cc_rt.h"

#define atoi  rt_atoi
#define strtod rt_strtod

static void *malloc(unsigned int n) { return api->alloc(n); }
static void  free(void *p) { if (p) api->free(p); }
static void *realloc(void *p, unsigned int n) { (void)p; return api->alloc(n); }

static void *calloc(int n, int size) {
    char *p; int i;
    p = (char *)api->alloc((unsigned int)(n * size));
    if (p == 0) return 0;
    for (i = 0; i < n * size; i++) p[i] = 0;
    return p;
}

static int abs(int x) { return x < 0 ? -x : x; }

static double atof(const char *s) { return rt_strtod(s, 0); }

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

static void exit(int c) { api->exit(c); }

/* qsort: comparator is a plain pointer (see header note); local fptr inside. */
static void qsort(void *base, int n, int size, void *cmp) {
    int (*fp)(void *, void *);
    char *a = (char *)base;
    int i, j, k;
    if (n <= 1 || size <= 0) return;
    fp = cmp;
    for (i = 0; i < n - 1; i++) {
        for (j = 0; j < n - 1 - i; j++) {
            if (fp(a + j * size, a + (j + 1) * size) > 0) {
                for (k = 0; k < size; k++) {
                    char t = a[j * size + k];
                    a[j * size + k] = a[(j + 1) * size + k];
                    a[(j + 1) * size + k] = t;
                }
            }
        }
    }
}

static void *bsearch(const void *key, const void *base, int n, int size, void *cmp) {
    int (*fp)(void *, void *);
    char *a = (char *)base;
    int lo = 0, hi = n - 1, mid, c;
    if (n <= 0 || size <= 0) return 0;
    fp = cmp;
    while (lo <= hi) {
        mid = (lo + hi) / 2;
        c = fp((void *)key, a + mid * size);
        if (c == 0) return a + mid * size;
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    return 0;
}

#endif /* CC_STD_STDLIB_H */
