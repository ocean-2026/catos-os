/* cc_glib.c -- glib-lite v2 definitions (see glib.h).
 *
 * API-compatible minimal reimplementation; no upstream GLib code was copied.
 * This translation unit is concatenated into the single cc TU at build time
 * (cc has no linker); do not #include it from a .c -- the preprocessor cannot
 * recursively include a .c.
 *
 * cc dialect constraints honoured here: C89 declaration position, one-pass
 * order (leaf helpers before composites), no compound literals, no designated
 * initializers, no VLA, no `static inline`, pointer arithmetic only.
 */
#include <glib.h>
#include "cc_rt.h"

/* ---- heap allocation ----------------------------------------------------- */
void *g_malloc(guint n) { return api->alloc(n); }
void  g_free(void *p) { if (p) api->free(p); }
void *g_realloc(void *p, guint n) { (void)p; return api->alloc(n); }

char *g_strndup(const char *s, guint n) {
    char *d = (char *)api->alloc(n + 1);
    guint k = 0;
    while (k < n && s[k] != 0) { d[k] = s[k]; k++; }
    d[k] = 0;
    return d;
}

char *g_strdup(const char *s) { return g_strndup(s, (guint)rt_strlen((char *)s)); }

int g_snprintf(char *buf, guint size, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = rt_vsnprintf(buf, (int)size, (char *)fmt, ap);
    return r;
}

/* ---- g_ascii_* predicates and transforms --------------------------------- */
int g_ascii_is_digit(char c) { return c >= '0' && c <= '9'; }
int g_ascii_is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
int g_ascii_is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
char g_ascii_tolower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
char g_ascii_toupper(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

int g_ascii_strcasecmp(const char *a, const char *b) { return rt_strcasecmp(a, b); }
int g_ascii_strncasecmp(const char *a, const char *b, int n) { return rt_strncasecmp(a, b, n); }

char *g_ascii_strdown(const char *s) {
    char *d = g_strdup(s);
    int i = 0;
    while (d[i] != 0) { d[i] = g_ascii_tolower(d[i]); i++; }
    return d;
}

char *g_ascii_strup(const char *s) {
    char *d = g_strdup(s);
    int i = 0;
    while (d[i] != 0) { d[i] = g_ascii_toupper(d[i]); i++; }
    return d;
}

int g_strcmp0(const char *a, const char *b) {
    if (a == 0 && b == 0) return 0;
    if (a == 0) return -1;
    if (b == 0) return 1;
    return rt_strcmp((char *)a, (char *)b);
}

/* ---- string hash / equality ----------------------------------------------- */
guint g_str_hash(const char *str) {
    guint h = 5381;
    int i = 0;
    while (str[i] != 0) { h = h * 33 + (guint)str[i]; i++; }
    return h;
}

int g_str_equal(const char *a, const char *b) {
    while (*a != 0 && *a == *b) { a++; b++; }
    return *a == *b;
}

/* ---- GError --------------------------------------------------------------- */
void g_error_free(GError *e) {
    if (e == 0) return;
    if (e->message) api->free(e->message);
    api->free(e);
}

GError *g_error_new(int domain, int code, const char *msg) {
    GError *e = (GError *)api->alloc((unsigned int)sizeof(GError));
    e->domain = domain;
    e->code = code;
    e->message = g_strdup(msg);
    return e;
}

void g_set_error(GError **err, int domain, int code, const char *msg) {
    GError *e;
    if (err == 0) return;
    if (*err != 0) g_error_free(*err);
    e = g_error_new(domain, code, msg);
    *err = e;
}

/* ---- GString -------------------------------------------------------------- */
static void g_string_ensure(GString *s, int need) {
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

void g_string_append_len(GString *s, const char *t, int len) {
    int i;
    if (len <= 0) return;
    g_string_ensure(s, s->len + len);
    for (i = 0; i < len; i++) s->str[s->len + i] = t[i];
    s->len += len;
    s->str[s->len] = 0;
}

void g_string_append(GString *s, const char *t) {
    int i = 0;
    while (t[i] != 0) i++;
    g_string_append_len(s, t, i);
}

void g_string_append_c(GString *s, char c) {
    g_string_ensure(s, s->len + 1);
    s->str[s->len] = c;
    s->len++;
    s->str[s->len] = 0;
}

GString *g_string_new(const char *init) {
    GString *s = (GString *)api->alloc((unsigned int)sizeof(GString));
    s->len = 0;
    s->alloc = 0;
    s->str = 0;
    if (init != 0) g_string_append(s, init);
    return s;
}

GString *g_string_sized_new(int dflt) {
    GString *s = (GString *)api->alloc((unsigned int)sizeof(GString));
    s->len = 0;
    s->alloc = dflt;
    s->str = 0;
    if (dflt > 0) s->str = (char *)api->alloc((unsigned int)(dflt + 1));
    return s;
}

void g_string_truncate(GString *s, int len) {
    if (len < 0) len = 0;
    s->len = len;
    if (s->str != 0) s->str[len] = 0;
}

void g_string_free(GString *s, int free_segment) {
    if (s == 0) return;
    if (free_segment && s->str != 0) api->free(s->str);
    api->free(s);
}

/* ---- GPtrArray ------------------------------------------------------------ */
GPtrArray *g_ptr_array_new(void) {
    GPtrArray *a = (GPtrArray *)api->alloc((unsigned int)sizeof(GPtrArray));
    a->pdata = 0;
    a->len = 0;
    a->alloc = 0;
    return a;
}

void g_ptr_array_add(GPtrArray *a, void *data) {
    void **np;
    int i, cap;
    if (a->len >= a->alloc) {
        cap = a->alloc * 2;
        if (cap < 4) cap = 4;
        np = (void **)api->alloc((unsigned int)(cap * 4));
        for (i = 0; i < a->len; i++) np[i] = a->pdata[i];
        if (a->pdata) api->free(a->pdata);
        a->pdata = np;
        a->alloc = cap;
    }
    a->pdata[a->len] = data;
    a->len++;
}

void g_ptr_array_set_size(GPtrArray *a, int n) {
    if (n < 0) n = 0;
    a->len = n;
}

void g_ptr_array_free(GPtrArray *a, int free_seg) {
    if (a == 0) return;
    if (free_seg && a->pdata) api->free(a->pdata);
    api->free(a);
}

/* ---- GList ----------------------------------------------------------------- */
GList *g_list_append(GList *list, void *data) {
    GList *n = (GList *)api->alloc((unsigned int)sizeof(GList));
    GList *tail;
    n->data = data;
    n->next = 0;
    n->prev = 0;
    if (list == 0) return n;
    tail = list;
    while (tail->next != 0) tail = tail->next;
    tail->next = n;
    n->prev = tail;
    return list;
}

GList *g_list_prepend(GList *list, void *data) {
    GList *n = (GList *)api->alloc((unsigned int)sizeof(GList));
    n->data = data;
    n->next = list;
    n->prev = 0;
    if (list != 0) list->prev = n;
    return n;
}

void *g_list_find(GList *list, const void *data) {
    GList *l = list;
    while (l != 0) {
        if (l->data == data) return l->data;
        l = l->next;
    }
    return 0;
}

void g_list_free(GList *list) {
    GList *l = list;
    while (l != 0) {
        GList *n = l->next;
        api->free(l);
        l = n;
    }
}

/* ---- GSList ---------------------------------------------------------------- */
GSList *g_slist_append(GSList *list, void *data) {
    GSList *n = (GSList *)api->alloc((unsigned int)sizeof(GSList));
    GSList *tail;
    n->data = data;
    n->next = 0;
    if (list == 0) return n;
    tail = list;
    while (tail->next != 0) tail = tail->next;
    tail->next = n;
    return list;
}

GSList *g_slist_prepend(GSList *list, void *data) {
    GSList *n = (GSList *)api->alloc((unsigned int)sizeof(GSList));
    n->data = data;
    n->next = list;
    return n;
}

void *g_slist_find(GSList *list, const void *data) {
    GSList *l = list;
    while (l != 0) {
        if (l->data == data) return l->data;
        l = l->next;
    }
    return 0;
}

void g_slist_free(GSList *list) {
    GSList *l = list;
    while (l != 0) {
        GSList *n = l->next;
        api->free(l);
        l = n;
    }
}

/* ---- GHashTable ------------------------------------------------------------- */
static GHEntry *g_hash_find_slot(GHashTable *h, const char *key, int create) {
    guint hc;
    int i, idx;
    if (h->entries == 0) return 0;
    hc = g_str_hash(key);
    idx = (int)(hc % (guint)h->size);
    for (i = 0; i < h->size; i++) {
        GHEntry *e = h->entries[idx];
        if (e == 0) {
            if (create) {
                e = (GHEntry *)api->alloc((unsigned int)sizeof(GHEntry));
                e->key = 0; e->value = 0; e->used = 0;
                h->entries[idx] = e;
            }
            return h->entries[idx];
        }
        if (e->used && g_str_equal(e->key, key)) return e;
        idx = (idx + 1) % h->size;
    }
    return 0;
}

GHashTable *g_hash_table_new(void) {
    GHashTable *h = (GHashTable *)api->alloc((unsigned int)sizeof(GHashTable));
    h->entries = (GHEntry **)api->alloc(16 * (unsigned int)sizeof(GHEntry *));
    h->size = 16;
    return h;
}

void g_hash_table_insert(GHashTable *h, const char *key, void *value) {
    GHEntry *e = g_hash_find_slot(h, key, 1);
    if (e == 0) return;
    if (!e->used) {
        e->key = g_strdup(key);
        e->used = 1;
    }
    e->value = value;
}

void *g_hash_table_lookup(GHashTable *h, const char *key) {
    GHEntry *e = g_hash_find_slot(h, key, 0);
    if (e == 0 || !e->used) return 0;
    return e->value;
}

void g_hash_table_remove(GHashTable *h, const char *key) {
    GHEntry *e = g_hash_find_slot(h, key, 0);
    if (e == 0 || !e->used) return;
    e->used = 0;
    if (e->key) { api->free(e->key); e->key = 0; }
}

void g_hash_table_destroy(GHashTable *h) {
    int i;
    if (h == 0) return;
    if (h->entries != 0) {
        for (i = 0; i < h->size; i++) {
            GHEntry *e = h->entries[i];
            if (e != 0) {
                if (e->key) api->free(e->key);
                api->free(e);
            }
        }
        api->free(h->entries);
    }
    api->free(h);
}

/* ---- Unicode minimal set (ASCII approximation) ------------------------------- */
int g_unichar_type(gunichar c) {
    /* GLib GUnicodeType numbering: 5 upper, 4 lower, 9 digit, 12 space,
     * 29 other symbol, 0 unassigned (see glib.h header note). */
    if (c >= 'A' && c <= 'Z') return 5;
    if (c >= 'a' && c <= 'z') return 4;
    if (c >= '0' && c <= '9') return 9;
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') return 12;
    if (c < 128) return 29;
    return 0;
}

int g_utf8_char_len(const char *p) {
    unsigned char c = (unsigned char)p[0];
    if (c < 0x80) return 1;
    if (c < 0xE0) return 2;
    if (c < 0xF0) return 3;
    return 4;
}

const char *g_utf8_next_char(const char *p) {
    int n = g_utf8_char_len(p);
    return p + n;
}

int g_utf8_strlen(const char *p) {
    int n = 0;
    while (p[0] != 0) { p = g_utf8_next_char(p); n++; }
    return n;
}
/* case: string_extra.c
 * category: cc_std
 * feature: memchr/memrchr/strnlen/strspn/strcspn/strcasecmp/strtok_r
 * exit: 42
 */
#include <string.h>

int ce_main(int argc, char **argv) {
    char data[16];
    char *sp;
    char *tok;
    char *p;

    strcpy(data, "abcdef");
    p = memchr(data, 'd', 6);
    if (p == 0 || p[0] != 'd') return 31;

    p = memrchr(data, 'b', 6);
    if (p == 0 || p[0] != 'b') return 32;

    if (strnlen(data, 10) != 6) return 33;
    if (strspn("aabx", "ab") != 3) return 34;
    if (strcspn("aabx", "bx") != 2) return 35;
    if (strcasecmp("AbC", "aBc") != 0) return 36;

    strcpy(data, "one,two,three");
    tok = strtok_r(data, ",", &sp);
    if (tok == 0 || tok[0] != 'o') return 37;
    tok = strtok_r(0, ",", &sp);
    if (tok == 0 || tok[0] != 't') return 38;

    return 42;
}
