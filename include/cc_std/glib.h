/* glib.h -- glib-lite v1: minimal GLib-compatible shim for the Northstar cc port.
 *
 * This is NOT the real GLib.  It provides only the types and a few helpers the
 * freestanding CatOS cc subset can express, mapped onto the CE runtime / cc_rt.
 * Everything here is a static local copy per translation unit (cc builds a
 * single module, no linker), matching cc_rt.h's convention.
 *
 * Tier-0 needs only the basic typedefs + TRUE/FALSE/NULL; the helpers below are
 * kept minimal and grow as real Northstar modules require them.  Unsupported
 * GLib surface (GHashTable, GList, variants, logging, ...) is intentionally
 * absent; add on demand.
 */

#ifndef GLIB_LITE_H
#define GLIB_LITE_H

#include <stddef.h>
#include <stdint.h>
#include "cc_rt.h"

/* ---- basic scalar types ------------------------------------------------- */
typedef int            gboolean;
typedef unsigned int   gsize;
typedef int            gint;
typedef unsigned int   guint;
typedef signed char    gint8;
typedef short          gint16;
typedef int            gint32;
typedef unsigned char  guint8;
typedef unsigned short guint16;
typedef unsigned int   guint32;
typedef unsigned long  gulong;

#ifndef TRUE
#define TRUE  1
#define FALSE 0
#endif

/* ---- heap allocation (thin wrapper over the CE task heap) ---------------
 * NOTE: cc has no `sizeof` expression yet; struct-sized allocations must hand
 * a fixed byte size until sizeof lands.  g_malloc/g_free are for scalar /
 * byte buffers only this round. */
static void *g_malloc(guint n) { return api->alloc(n); }
static void  g_free(void *p) { if (p) api->free(p); }
static void *g_realloc(void *p, guint n) { (void)p; return api->alloc(n); }

static char *g_strndup(const char *s, guint n) {
    char *d = (char *)api->alloc(n + 1);
    guint k = 0;
    while (k < n && s[k] != 0) { d[k] = s[k]; k++; }
    d[k] = 0;
    return d;
}
static char *g_strdup(const char *s) { return g_strndup(s, (guint)rt_strlen((char *)s)); }

static int g_snprintf(char *buf, guint size, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = rt_vsnprintf(buf, (int)size, (char *)fmt, ap);
    return r;
}

/* ---- g_ascii_* predicates ---------------------------------------------- */
static int g_ascii_is_digit(char c) { return c >= '0' && c <= '9'; }
static int g_ascii_is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static int g_ascii_is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
static char g_ascii_tolower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static char g_ascii_toupper(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

#endif /* GLIB_LITE_H */
