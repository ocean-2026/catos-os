/* cc_rt.h -- CatOS 自举 cc 子集的最小 freestanding 运行时（B5-4）。
 *
 * 只使用 cc 已确认可用的语言子集：一维数组、指针算术、for/while/if/break、
 * 字符字面量、类型转换；不使用二维数组、表达式尺寸、并列指针声明、
 * const 粘性指针、复合字面量或函数指针。
 *
 * 内存/字符串/atoi 为纯 C 实现，宿主 gcc 与 cc 均可编译；格式化层
 * rt_vsnprintf 写入调用方缓冲，rt_printf 经 CE api->write 输出（CE 侧绑定，
 * 宿主 gcc 测试可改为本地 fwrite）。
 *
 * 函数均为 static：本头被单个翻译单元摄入一次即形成本地副本，避免 cc
 * 单模块链接模型下的重复定义。
 */
#ifndef CC_RT_H
#define CC_RT_H

#include <stdarg.h>

/* ---- memory ---------------------------------------------------------- */
static char *rt_memcpy(char *d, char *s, int n) {
    int i = 0;
    for (i = 0; i < n; i++) d[i] = s[i];
    return d;
}

static char *rt_memset(char *d, int c, int n) {
    int i = 0;
    for (i = 0; i < n; i++) d[i] = (char)c;
    return d;
}

static char *rt_memmove(char *d, char *s, int n) {
    int i = 0;
    if (d == s) return d;
    if (d < s) {
        for (i = 0; i < n; i++) d[i] = s[i];
    } else {
        for (i = n - 1; i >= 0; i--) d[i] = s[i];
    }
    return d;
}

static int rt_memcmp(char *a, char *b, int n) {
    int i = 0;
    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
    }
    return 0;
}

/* ---- strings --------------------------------------------------------- */
static int rt_strlen(char *s) {
    int n = 0;
    while (s[n] != 0) n++;
    return n;
}

static int rt_strcmp(char *a, char *b) {
    int i = 0;
    while (a[i] != 0 && a[i] == b[i]) i++;
    return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
}

static int rt_strncmp(char *a, char *b, int n) {
    int i = 0;
    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
        if (a[i] == 0) return 0;
    }
    return 0;
}

static char *rt_strcpy(char *d, char *s) {
    int i = 0;
    while ((d[i] = s[i]) != 0) i++;
    return d;
}

static char *rt_strncpy(char *d, char *s, int n) {
    int i = 0;
    for (i = 0; i < n; i++) d[i] = (s[i] != 0) ? s[i] : 0;
    return d;
}

static char *rt_strchr(char *s, int c) {
    int i = 0;
    while (s[i] != 0) {
        if ((int)(unsigned char)s[i] == c) return s + i;
        i++;
    }
    return 0;
}

static char *rt_strrchr(char *s, int c) {
    int i = 0;
    char *last = 0;
    while (s[i] != 0) {
        if ((int)(unsigned char)s[i] == c) last = s + i;
        i++;
    }
    return last;
}

static char *rt_strstr(char *hay, char *ndl) {
    int i = 0, j = 0;
    if (ndl[0] == 0) return hay;
    while (hay[i] != 0) {
        j = 0;
        while (ndl[j] != 0 && hay[i + j] == ndl[j]) j++;
        if (ndl[j] == 0) return hay + i;
        i++;
    }
    return 0;
}

static int rt_atoi(char *s) {
    int i = 0, sign = 1, v = 0;
    while (s[i] == 32) i++;
    if (s[i] == '-') { sign = -1; i++; }
    else if (s[i] == '+') i++;
    while (s[i] >= 48 && s[i] <= 57) { v = v * 10 + (s[i] - 48); i++; }
    return sign * v;
}

/* ---- minimal formatting --------------------------------------------- */
/* write one digit group into tmp (LSB first); returns digit count.
 * base 10/16; neg emits a '-' handled by the caller path. */
static int rt_utoa(unsigned int v, int base, char *tmp) {
    int n = 0;
    char dig;
    if (v == 0) { tmp[n++] = '0'; return n; }
    while (v != 0) {
        int r = v % (unsigned int)base;
        dig = (r < 10) ? (char)('0' + r) : (char)('a' + r - 10);
        tmp[n++] = dig;
        v = v / (unsigned int)base;
    }
    return n;
}

/* Append `len` bytes of `src` to buf (capacity size), track written count w. */
static void rt_put(char *buf, int size, int *w, char *src, int len) {
    int k = 0;
    for (k = 0; k < len; k++) {
        if (*w < size - 1) buf[*w] = src[k];
        (*w)++;
    }
}

/* Minimal vsnprintf: supports %d %u %x %c %s %%.  Unknown specs copy
 * verbatim.  Returns the number of characters that would have been written
 * (like vsnprintf), truncating at `size - 1` and NUL-terminating buf. */
static int rt_vsnprintf(char *buf, int size, char *fmt, va_list ap) {
    int w = 0, fi = 0;
    char tmp[16];
    int tn, k, neg;
    unsigned int uv;
    if (size > 0) buf[0] = 0;
    while (fmt[fi] != 0) {
        if (fmt[fi] != '%') {
            char one[1]; one[0] = fmt[fi];
            rt_put(buf, size, &w, one, 1);
            fi++;
            continue;
        }
        fi++;
        if (fmt[fi] == '%') {
            char one[1]; one[0] = '%';
            rt_put(buf, size, &w, one, 1);
            fi++;
            continue;
        }
        if (fmt[fi] == 'd') {
            int v = va_arg(ap, int);
            neg = 0;
            if (v < 0) { neg = 1; uv = (unsigned int)(-v); }
            else uv = (unsigned int)v;
            tn = rt_utoa(uv, 10, tmp);
            if (neg) { char m[1]; m[0] = '-'; rt_put(buf, size, &w, m, 1); }
            for (k = tn - 1; k >= 0; k--) {
                char one[1]; one[0] = tmp[k];
                rt_put(buf, size, &w, one, 1);
            }
            fi++;
        } else if (fmt[fi] == 'u') {
            uv = (unsigned int)va_arg(ap, int);
            tn = rt_utoa(uv, 10, tmp);
            for (k = tn - 1; k >= 0; k--) {
                char one[1]; one[0] = tmp[k];
                rt_put(buf, size, &w, one, 1);
            }
            fi++;
        } else if (fmt[fi] == 'x') {
            uv = (unsigned int)va_arg(ap, int);
            tn = rt_utoa(uv, 16, tmp);
            for (k = tn - 1; k >= 0; k--) {
                char one[1]; one[0] = tmp[k];
                rt_put(buf, size, &w, one, 1);
            }
            fi++;
        } else if (fmt[fi] == 'c') {
            char one[1]; one[0] = (char)va_arg(ap, int);
            rt_put(buf, size, &w, one, 1);
            fi++;
        } else if (fmt[fi] == 's') {
            char *s = va_arg(ap, char *);
            rt_put(buf, size, &w, s, rt_strlen(s));
            fi++;
        } else {
            char p[2]; p[0] = '%'; p[1] = fmt[fi];
            rt_put(buf, size, &w, p, 2);
            fi++;
        }
    }
    if (size > 0) buf[w < size - 1 ? w : size - 1] = 0;
    return w;
}

static int rt_snprintf(char *buf, int size, char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = rt_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return r;
}

/* ---- extended string / memory (v2) ------------------------------------ */
static char *rt_memchr(char *s, int c, int n) {
    int i = 0;
    for (i = 0; i < n; i++) {
        if ((int)(unsigned char)s[i] == c) return s + i;
    }
    return 0;
}

static char *rt_memrchr(char *s, int c, int n) {
    int i = n - 1;
    for (i = n - 1; i >= 0; i--) {
        if ((int)(unsigned char)s[i] == c) return s + i;
    }
    return 0;
}

static int rt_strnlen(const char *s, int max) {
    int n = 0;
    while (n < max && s[n] != 0) n++;
    return n;
}

static int rt_strspn(const char *s, const char *accept) {
    int i = 0, j, ok;
    while (s[i] != 0) {
        ok = 0; j = 0;
        while (accept[j] != 0) { if (s[i] == accept[j]) ok = 1; j++; }
        if (!ok) break;
        i++;
    }
    return i;
}

static int rt_strcspn(const char *s, const char *reject) {
    int i = 0, j, hit;
    while (s[i] != 0) {
        hit = 0; j = 0;
        while (reject[j] != 0) { if (s[i] == reject[j]) hit = 1; j++; }
        if (hit) break;
        i++;
    }
    return i;
}

/* Non-reentrant tokenizer reentrant variant: caller keeps the state in
 * `saveptr`; first call passes the string, later calls pass 0. */
static char *rt_strtok_r(char *s, const char *delim, char **saveptr) {
    char *start;
    int i, j, ok, k, found;
    if (s != 0) { *saveptr = s; }
    start = *saveptr;
    if (start == 0) return 0;
    i = 0;
    while (start[i] != 0) {
        ok = 1; j = 0;
        while (delim[j] != 0) { if (start[i] == delim[j]) ok = 0; j++; }
        if (ok) break;
        i++;
    }
    if (start[i] == 0) { *saveptr = 0; return 0; }
    found = 0; j = i;
    while (start[j] != 0) {
        ok = 1; k = 0;
        while (delim[k] != 0) { if (start[j] == delim[k]) ok = 0; k++; }
        if (!ok) { start[j] = 0; *saveptr = start + j + 1; found = 1; break; }
        j++;
    }
    if (!found) *saveptr = 0;
    return start + i;
}

static int rt_strcasecmp(const char *a, const char *b) {
    int i = 0, ca, cb;
    while (a[i] != 0 && b[i] != 0) {
        ca = (int)(unsigned char)a[i]; cb = (int)(unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return ca - cb;
        i++;
    }
    ca = (int)(unsigned char)a[i]; cb = (int)(unsigned char)b[i];
    return ca - cb;
}

static int rt_strncasecmp(const char *a, const char *b, int n) {
    int i = 0, ca, cb;
    if (n <= 0) return 0;
    while (i < n && a[i] != 0 && b[i] != 0) {
        ca = (int)(unsigned char)a[i]; cb = (int)(unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return ca - cb;
        i++;
    }
    if (i >= n) return 0;
    ca = (int)(unsigned char)a[i]; cb = (int)(unsigned char)b[i];
    return ca - cb;
}

/* Minimal decimal floating-point parse: optional sign, whole digits,
 * optional '.' fraction.  No exponent, no hex/NaN/Inf. */
static double rt_strtod(const char *s, char **endp) {
    int i = 0, sign = 1;
    double whole = 0.0, frac = 0.0, scale = 1.0;
    if (s[i] == '-') { sign = -1; i++; }
    else if (s[i] == '+') i++;
    while (s[i] >= '0' && s[i] <= '9') { whole = whole * 10.0 + (double)(s[i] - '0'); i++; }
    if (s[i] == '.') {
        i++;
        while (s[i] >= '0' && s[i] <= '9') {
            frac = frac * 10.0 + (double)(s[i] - '0');
            scale = scale * 10.0;
            i++;
        }
    }
    if (endp) *endp = (char *)(s + i);
    return sign * (whole + frac / scale);
}

#endif /* CC_RT_H */
