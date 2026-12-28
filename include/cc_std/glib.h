/* glib.h -- glib-lite v2: minimal GLib-compatible shim for the Northstar cc port.
 *
 * This is NOT the real GLib.  It provides only the types, containers and string
 * helpers the freestanding CatOS cc subset can express, mapped onto the CE
 * runtime / cc_rt.  API-compatible minimal reimplementation; no upstream GLib
 * code was copied (GLib is LGPL -- this file is an independent shape-level
 * reimplementation).
 *
 * Layout: this header carries scalar typedefs, macros, struct layouts and
 * prototypes only.  Definitions live in the sibling translation unit
 * `cc_glib.c`, which the build concatenates into the single cc TU (cc has no
 * linker).  The split exists because cc's preprocessor expands one included
 * header into a 16 KiB scratch buffer; inlining all container bodies here
 * together with <cc_rt.h> overflows it.
 *
 * Deliberately absent (needs language surface cc does not have yet):
 *   - GVariant / GObject / GIO / main loops / signals / closures
 *   - destroy-notifier callbacks on containers (function-pointer parameters)
 *   - full Unicode case folding, locale, regular expressions
 *   - GArray / GQueue / GTree / GList sorted helpers / mutable iterators
 */

#ifndef GLIB_LITE_H
#define GLIB_LITE_H

/* The runtime helpers (cc_rt.h) are included by cc_glib.c, not here: cc's
 * preprocessor expands one included header into a 16 KiB scratch buffer, and
 * pulling cc_rt.h into this header would leave no room for the prototypes.
 * stddef.h is small and already provides NULL / size_t, so it is inlined here. */
#include <stddef.h>

/* ---- basic scalar types -------------------------------------------------
 * cc's typedef alias table caps at 24 entries; the builtin stdint/stddef
 * aliases already take the bulk of it, so this header keeps only the aliases
 * its prototypes and the Northstar shim actually use.  gchar/guchar/gint64/
 * guint64/gsize/gssize/gulong/gconstpointer are NOT aliased: use the base
 * type directly (char/unsigned char/long long/unsigned long long/unsigned
 * int/int/long/const void *).  Width 8/16/32 aliases are omitted too.
 */
typedef int             gint;
typedef unsigned int    guint;
typedef guint           gunichar;
typedef int             gboolean;
typedef void           *gpointer;

#ifndef TRUE
#define TRUE  1
#define FALSE 0
#endif

#define G_BEGIN_DECLS
#define G_END_DECLS

#define GUINT_TO_POINTER(u)  ((gpointer)(guint)(u))
#define GPOINTER_TO_UINT(p)  ((guint)(gpointer)(p))
#define GINT_TO_POINTER(i)   ((gpointer)(gint)(i))
#define GPOINTER_TO_INT(p)   ((gint)(gpointer)(p))

/* ---- heap allocation ----------------------------------------------------- */
void *g_malloc(guint n);
void  g_free(void *p);
void *g_realloc(void *p, guint n);
char *g_strndup(const char *s, guint n);
char *g_strdup(const char *s);
int   g_snprintf(char *buf, guint size, const char *fmt, ...);

/* ---- g_ascii_* predicates and transforms --------------------------------- */
int   g_ascii_is_digit(char c);
int   g_ascii_is_alpha(char c);
int   g_ascii_is_space(char c);
char  g_ascii_tolower(char c);
char  g_ascii_toupper(char c);
int   g_ascii_strcasecmp(const char *a, const char *b);
int   g_ascii_strncasecmp(const char *a, const char *b, int n);
char *g_ascii_strdown(const char *s);
char *g_ascii_strup(const char *s);
int   g_strcmp0(const char *a, const char *b);

/* ---- string hash / equality (used by GHashTable) ------------------------- */
guint g_str_hash(const char *str);
int   g_str_equal(const char *a, const char *b);

/* ---- GError --------------------------------------------------------------- */
typedef struct {
    int   domain;
    int   code;
    char *message;
} GError;

void    g_error_free(GError *e);
GError *g_error_new(int domain, int code, const char *msg);
void    g_set_error(GError **err, int domain, int code, const char *msg);

/* ---- GString -------------------------------------------------------------- */
typedef struct {
    char *str;
    int   len;
    int   alloc;
} GString;

GString *g_string_new(const char *init);
GString *g_string_sized_new(int dflt);
void     g_string_append(GString *s, const char *t);
void     g_string_append_len(GString *s, const char *t, int len);
void     g_string_append_c(GString *s, char c);
void     g_string_truncate(GString *s, int len);
char    *g_string_free(GString *s, int free_segment);

/* ---- GPtrArray ------------------------------------------------------------ */
typedef struct {
    void **pdata;
    int    len;
    int    alloc;
    void  *free_func;   /* optional element free callback (Northstar lift extras) */
} GPtrArray;

GPtrArray *g_ptr_array_new(void);
void       g_ptr_array_add(GPtrArray *a, void *data);
void       g_ptr_array_set_size(GPtrArray *a, int n);
void       g_ptr_array_free(GPtrArray *a, int free_seg);

/* ---- GList / GSList -------------------------------------------------------- */
typedef struct _GList {
    struct _GList *next;
    struct _GList *prev;
    void *data;
} GList;

GList *g_list_append(GList *list, void *data);
GList *g_list_prepend(GList *list, void *data);
void  *g_list_find(GList *list, const void *data);
void   g_list_free(GList *list);

typedef struct _GSList {
    struct _GSList *next;
    void *data;
} GSList;

GSList *g_slist_append(GSList *list, void *data);
GSList *g_slist_prepend(GSList *list, void *data);
void   *g_slist_find(GSList *list, const void *data);
void    g_slist_free(GSList *list);

/* ---- GHashTable (string keys, fixed 16-bucket linear probe) ------------- */
typedef struct {
    char *key;
    void *value;
    int   used;
} GHEntry;

typedef struct {
    GHEntry **entries;
    int       size;
    int       n;            /* live entries (v298-toolchain: drives grow/shrink) */
} GHashTable;

GHashTable *g_hash_table_new(void);
void        g_hash_table_insert(GHashTable *h, const char *key, void *value);
void       *g_hash_table_lookup(GHashTable *h, const char *key);
void        g_hash_table_remove(GHashTable *h, const char *key);
void        g_hash_table_destroy(GHashTable *h);

/* ---- Unicode minimal set (ASCII approximation) ----------------------------
 * Category constants follow GLib's GUnicodeType numbering:
 *   0 unassigned, 4 lowercase letter, 5 uppercase letter, 9 decimal number,
 *   12 space separator, 29 other symbol.  The full GLib category table is
 *   not exposed as macros: cc's preprocessor macro table caps at 48 entries.
 * g_unichar_type returns one of those numbers; g_utf8_* work on byte leads. */
int         g_unichar_type(gunichar c);
int         g_utf8_char_len(const char *p);
const char *g_utf8_next_char(const char *p);
int         g_utf8_strlen(const char *p);

#endif /* GLIB_LITE_H */
