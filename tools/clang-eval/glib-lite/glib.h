/*
 * glib-lite/glib.h -- minimal GLib-type stub for the Northstar compile
 * acceptance line.
 *
 * NORTHSTAR SOURCE IS NOT COPIED INTO THIS HEADER.  This file declares only
 * the type aliases, macros and opaque prototype slots that Northstar's own
 * headers/function signatures reference; the real GLib implementation lives
 * on the host and is NOT linked into the CE probe.  Function bodies are
 * deliberately absent: any call to a real GLib entry point stays an
 * unresolved linker symbol, which the report records as a blocking point
 * rather than a misreported PASS.
 *
 * Scope for this round:
 *   - datetime.c:        gboolean only (Tier-0).
 *   - download_name.c:   gboolean/gunichar/gsize/gssize, GString layout,
 *                        g_unichar_type/G_UNICODE_FORMAT, and the g_string_* /
 *                        g_utf8_* / g_ascii_* prototypes the .c calls.
 *
 * Extend this stub only as a new Northstar module's header needs; do not
 * fill in function bodies here.
 */
#ifndef GLIB_LITE_GLIB_H
#define GLIB_LITE_GLIB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#define G_BEGIN_DECLS extern "C" {
#define G_END_DECLS   }
#else
#define G_BEGIN_DECLS
#define G_END_DECLS
#endif

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

typedef int      gboolean;
typedef uint32_t gunichar;
typedef size_t   gsize;
typedef long     gssize;  /* i386: ssize_t is long; freestanding stddef.h lacks ssize_t */

/* g_autofree is a cleanup attribute in real GLib; the stub leaves the
 * pointer as an ordinary local so the probe never calls GLib cleanup. */
#define g_autofree

/* GString layout mirrors real GLib (str/len/allocated_len); the stub only
 * needs the struct so field accesses in the .c type-check. */
typedef struct GString {
    char   *str;
    gsize   len;
    gsize   allocated_len;
} GString;

/* g_unichar_type() result enum (only the formatter constant Northstar
 * references is needed for compilation). */
typedef enum {
    G_UNICODE_FORMAT = 15
} GUnicodeType;

/* ---- prototypes for symbols the download_name.c call site references ---- */
/* The definitions are supplied by real GLib on a host build; here they are
 * intentionally undefined at link time. */
char    *g_string_new(const char *init);
GString *g_string_free(GString *string, gboolean free_segment);
void     g_string_append_c(GString *string, char c);
void     g_string_append_unichar(GString *string, gunichar uc);
void     g_string_append(GString *string, const char *val);
void     g_string_truncate(GString *string, gsize len);
void     g_string_erase(GString *string, gsize pos, gssize len);
void     g_string_prepend_c(GString *string, char c);

char    *g_utf8_make_valid(const char *str, gssize len);
const char *g_utf8_next_char(const char *p);
gunichar  g_utf8_get_char(const char *p);
GUnicodeType g_unichar_type(gunichar c);

int      g_ascii_strncasecmp(const char *s1, const char *s2, gsize n);
int      g_ascii_isdigit(char c);
char    *g_strdup(const char *str);
void     g_free(void *mem);

#endif /* GLIB_LITE_GLIB_H */
