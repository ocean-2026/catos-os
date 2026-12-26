/* ns_extras.h -- Northstar lift shared extras (CatOS-side, our own code).
 *
 * Minimal API-compatible additions on top of glib-lite v2 for the lifted
 * Northstar modules.  No upstream GLib/Northstar source is copied here.
 *
 * Budget notes: the cc typedef alias table (24 slots) is nearly full, so the
 * small GLib scalar types are spelled as object macros instead of typedefs:
 * the preprocessor substitutes the token before type parsing, so no alias
 * slot is consumed.
 */
#ifndef NS_EXTRAS_H
#define NS_EXTRAS_H

#define gsize  unsigned int
#define gssize int
#define guchar unsigned char
#define gchar  char

#ifndef G_N_ELEMENTS
#define G_N_ELEMENTS(arr) (sizeof(arr) / sizeof((arr)[0]))
#endif

typedef void (*GDestroyNotify)(void *data);

char **g_strsplit(const char *s, const char *delim, int max_tokens);
void   g_strfreev(char **strv);
char  *g_strstrip(char *s);

void  *g_malloc0(guint n);
GPtrArray *g_ptr_array_new_freefunc(GDestroyNotify free_func);
double g_ascii_strtod(const char *nptr, char **endptr);

int g_ascii_isalpha(char c);
int g_ascii_isdigit(char c);
int g_ascii_isxdigit(char c);
int g_ascii_isspace(char c);
int g_ascii_isalnum(char c);

#define g_new0(type, n) ((type *)g_malloc0((guint)(n) * (guint)sizeof(type)))

/* g_autofree is a GCC cleanup attribute; the cc subset has no attributes,
 * so it expands to nothing. */
#define g_autofree

#ifndef G_UNICODE_FORMAT
#define G_UNICODE_FORMAT 1
#endif

char    *g_utf8_make_valid(const char *s, gssize len);
gunichar g_utf8_get_char(const char *p);
void     g_string_append_unichar(GString *s, gunichar c);
void     g_string_erase(GString *s, gssize pos, gssize len);
void     g_string_prepend_c(GString *s, char c);

#endif
