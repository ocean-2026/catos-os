/* ns_extras.c -- Northstar lift shared extras definitions (our own code).
 *
 * Concatenated into the single cc TU after include/cc_std/cc_glib.c at build
 * time.  C89 declaration position, one-pass order, no compound literals.
 */
#include <glib.h>
#include "cc_rt.h"
#include "ns_extras.h"

char **g_strsplit(const char *s, const char *delim, int max_tokens)
{
    int cap = 8, n = 0, i;
    char **arr;
    const char *p = s ? s : "";
    const char *next;

    (void)max_tokens;
    arr = (char **)g_malloc((guint)sizeof(char *) * (guint)cap);
    while (*p) {
        if (n + 2 >= cap) {
            cap *= 2;
            arr = (char **)g_realloc(arr, (guint)sizeof(char *) * (guint)cap);
        }
        next = rt_strchr((char *)p, (int)delim[0]);
        if (!next) {
            arr[n++] = g_strdup(p);
            break;
        }
        arr[n++] = g_strndup(p, (guint)(next - p));
        p = next + 1;
    }
    arr[n] = NULL;
    for (i = 0; i < n; i++) {
        if (!arr[i]) arr[i] = g_strdup("");
    }
    return arr;
}

void g_strfreev(char **strv)
{
    int i;
    if (!strv) return;
    for (i = 0; strv[i]; i++) g_free(strv[i]);
    g_free(strv);
}

char *g_strstrip(char *s)
{
    char *start, *end;
    int n;
    if (!s) return s;
    start = s;
    while (*start == ' ' || *start == '\t' || *start == '\n' ||
           *start == '\r' || *start == '\f' || *start == '\v')
        start++;
    n = rt_strlen(start);
    end = start + n;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t' ||
           end[-1] == '\n' || end[-1] == '\r' || end[-1] == '\f' ||
           end[-1] == '\v'))
        end--;
    *end = 0;
    if (start != s) {
        rt_memmove(s, start, (int)(end - start) + 1);
    }
    return s;
}

void *g_malloc0(guint n)
{
    void *p = g_malloc(n);
    if (p) rt_memset((char *)p, 0, (int)n);
    return p;
}

GPtrArray *g_ptr_array_new_freefunc(GDestroyNotify free_func)
{
    GPtrArray *a = (GPtrArray *)g_malloc((guint)sizeof(GPtrArray));
    a->pdata = 0;
    a->len = 0;
    a->alloc = 0;
    a->free_func = (void *)free_func;
    return a;
}

double g_ascii_strtod(const char *nptr, char **endptr)
{
    return rt_strtod(nptr, endptr);
}

int g_ascii_isalpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

int g_ascii_isdigit(char c)
{
    return c >= '0' && c <= '9';
}

int g_ascii_isxdigit(char c)
{
    return g_ascii_isdigit(c) ||
           (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int g_ascii_isspace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
           c == '\f' || c == '\v';
}

int g_ascii_isalnum(char c)
{
    return g_ascii_isalpha(c) || g_ascii_isdigit(c);
}

/* ---- GString / UTF-8 helpers for download_name ---------------------------- */

static void ns_grow(GString *s, int need)
{
    char *nb;
    int i, cap;
    if (need <= s->alloc) return;
    cap = s->alloc * 2;
    if (cap < need) cap = need;
    nb = (char *)api->alloc((unsigned int)(cap + 1));
    if (s->str != 0) {
        for (i = 0; i < s->len; i++) nb[i] = s->str[i];
        api->free(s->str);
    }
    s->str = nb;
    s->alloc = cap;
}

char *g_utf8_make_valid(const char *s, gssize len)
{
    (void)len;
    return g_strdup(s ? s : "");
}

gunichar g_utf8_get_char(const char *p)
{
    if (!p) return 0;
    return (gunichar)(unsigned char)p[0];
}

void g_string_append_unichar(GString *s, gunichar c)
{
    g_string_append_c(s, (char)(c & 0xFF));
}

void g_string_erase(GString *s, gssize pos, gssize len)
{
    int i, tail;
    if (!s || pos < 0) return;
    if (pos > s->len) pos = s->len;
    if (len < 0) len = 0;
    if (pos + len > s->len) len = s->len - pos;
    tail = s->len - pos - len;
    for (i = 0; i < tail; i++) s->str[pos + i] = s->str[pos + len + i];
    s->len -= len;
    s->str[s->len] = 0;
}

void g_string_prepend_c(GString *s, char c)
{
    int i;
    if (!s) return;
    ns_grow(s, s->len + 1);
    for (i = s->len; i > 0; i--) s->str[i] = s->str[i - 1];
    s->str[0] = c;
    s->len++;
    s->str[s->len] = 0;
}
