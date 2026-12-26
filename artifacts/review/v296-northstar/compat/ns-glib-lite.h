/*
 * ns-glib-lite.h -- Tier-0 GLib type shim for CatOS Northstar bring-up.
 *
 * Scope (intentional, minimal): provide only the GLib type aliases that a
 * pure leaf Northstar module actually touches, so the module can be compiled
 * without the real GLib headers. This is NOT a GLib compatibility layer:
 * no GString/GArray/GPtrArray/GHashTable, no event loop, no mutexes yet —
 * those belong to stage C in porting-checklist.md.
 *
 * The real GLib supplies stddef/NULL through <glib.h>; we pull stddef here
 * explicitly so the leaf source keeps returning NULL without a libc header.
 */
#ifndef NS_GLIB_LITE_H
#define NS_GLIB_LITE_H

#include <stddef.h>
#include <stdint.h>

typedef int            gboolean;
typedef long           gint64;
typedef unsigned long  guint64;
typedef int            gint;
typedef unsigned int   guint;
typedef char           gchar;
typedef size_t         gsize;
typedef void *         gpointer;
typedef const void *   gconstpointer;

#endif /* NS_GLIB_LITE_H */
