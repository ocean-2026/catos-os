/* glib/gstdio.h -- glib-lite v2: GLib gstdio minimal shim.
 *
 * Thin layer over the CE task heap / api file slots.  g_open/g_close/g_unlink
 * are stubs returning 0/-1; real CE file access goes through
 * api->file_read / api->file_write.  No upstream GLib code was copied.
 */
#ifndef GLIB_LITE_GSTDIO_H
#define GLIB_LITE_GSTDIO_H
#include "glib.h"

static int g_open(const char *path, int flags) { (void)path; (void)flags; return -1; }
static int g_close(int fd) { (void)fd; return 0; }
static int g_unlink(const char *path) { (void)path; return 0; }

#endif /* GLIB_LITE_GSTDIO_H */
