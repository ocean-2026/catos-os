#ifndef CFG_H
#define CFG_H

#include <stdint.h>

/*
 * cfg.h -- I2 second cut: unified key=value configuration layer.
 *
 * One simple `KEY=VALUE` text file per configuration (currently
 * /etc/cde.conf and /etc/style).  This module owns the bounded parse and
 * the best-effort atomic write; individual callers keep their own key
 * whitelist and type validation (hive > file > default precedence stays
 * in the callers, per A7.5).
 *
 * Parse contract:
 *   - blank lines and lines starting with '#' are comments;
 *   - spaces / tabs / '\r' around the key, '=' and value are trimmed;
 *   - physical lines longer than CFG_LINE_MAX are rejected, not truncated;
 *   - a rejected line falls back to the caller's default; it never aborts
 *     the rest of the file and never crashes.  Every rejected line is logged
 *     on the serial port as `CFG:parse-fail path=... line=N reason=...`.
 *
 * Write contract (best-effort atomic, FAT has no rename primitive):
 *   1. write `<path>.new`;
 *   2. read it back and verify byte-for-byte;
 *   3. copy the old `<path>` content to `<path>.bak`;
 *   4. overwrite `<path>`;
 *   5. drop `<path>.new`.
 * Any stage failure returns a negative code, leaves the old file intact,
 * and logs `CFG:write-fail path=... stage=...`.  On FAT the "rename" step
 * is the copy-to-.bak + overwrite described above; a power loss between
 * copy and commit is recovered from the `.bak` file on the next boot.
 */

#define CFG_LINE_MAX  128   /* max physical line length incl. NUL          */
#define CFG_KEY_MAX   32    /* max key length incl. NUL                   */
#define CFG_VAL_MAX   64    /* max value length incl. NUL                 */

/* Read `key` from `path` into `out` (capacity `cap`).
 * Returns 1 when found, 0 when absent / file missing, negative on a
 * read error.  Parse failures are skipped and logged; they do not fail
 * the call.  On a hit the serial port gets `CFG:get key=<k> val=<v>`. */
int cfg_get(const char *path, const char *key, char *out, int cap);

/* Upsert `key=value` into `path` through the atomic write sequence above.
 * Returns 0 on success, negative on any stage failure (old file kept). */
int cfg_set(const char *path, const char *key, const char *val);

/* Per-line visitor.  Return 0 to continue, non-zero to abort the walk.
 * `key`/`val` are trimmed NUL-terminated strings in a scratch buffer. */
typedef int (*cfg_kv_fn)(const char *key, const char *val, void *ud);

/* Walk every valid key=value line in `path`, invoking `cb` per line.
 * Returns the number of lines handed to `cb`, or negative on a read
 * error.  Missing file -> 0 (defaults apply). */
int cfg_load_all(const char *path, cfg_kv_fn cb, void *ud);

#endif /* CFG_H */
