/*
 * cfg.c -- I2 second cut: unified key=value configuration layer.
 *
 * See include/cfg.h for the parse and atomic-write contracts.  Freestanding:
 * no libc, local string helpers only.  This module does no type validation
 * itself; callers register their own whitelist on top of cfg_load_all().
 */
#include "cfg.h"
#include "fs.h"
#include "ro_mode.h"
#include "serial_log.h"
#include <stdint.h>

extern int memcmp(const void *a, const void *b, unsigned int n);

#define CFG_BUF_MAX  (FS_DATA_MAX - 1)   /* leave room for the NUL terminator */

/* ---- local freestanding helpers ---------------------------------------- */

static int c_len(const char *s) {
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

static int c_eq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static void c_trim(char *s) {
    char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    if (p != s) { char *d = s; while ((*d++ = *p++)); }
    int n = c_len(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = 0;
}

static int c_key_valid(const char *k) {
    if (!k || !*k || c_len(k) >= CFG_KEY_MAX) return 0;
    for (const char *p = k; *p; p++) {
        char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_') continue;
        return 0;
    }
    return 1;
}

static void c_copy(char *dst, int cap, const char *src) {
    if (cap <= 0) return;
    int i = 0;
    while (src[i] && i < cap - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void log_parse_fail(const char *path, int line, const char *reason) {
    ser_write("CFG:parse-fail path=");
    ser_write(path ? path : "?");
    ser_write(" line=");
    char b[12]; int m = 0, v = line;
    if (!v) b[m++] = '0';
    while (v) { b[m++] = (char)('0' + v % 10); v /= 10; }
    while (m) ser_putc(b[--m]);
    ser_write(" reason=");
    ser_write(reason);
    ser_write("\n");
}

static void log_write_fail(const char *path, const char *stage) {
    ser_write("CFG:write-fail path=");
    ser_write(path ? path : "?");
    ser_write(" stage=");
    ser_write(stage);
    ser_write("\n");
}

/* ---- bounded parse ------------------------------------------------------ */

struct walk_ud {
    cfg_kv_fn cb;
    void     *ud;
    int       count;
    int       abort;
};

static int parse_one(char *line, const char *path, int lineno, struct walk_ud *w) {
    c_trim(line);
    if (!*line || *line == '#') return 0;          /* blank / comment */

    char *eq = line;
    while (*eq && *eq != '=') eq++;
    if (!*eq) { log_parse_fail(path, lineno, "no-equals"); return 0; }
    *eq = 0;
    char *key = line, *val = eq + 1;
    c_trim(key);
    c_trim(val);

    if (!*key) { log_parse_fail(path, lineno, "empty-key"); return 0; }
    if (!c_key_valid(key)) { log_parse_fail(path, lineno, "bad-key"); return 0; }
    if (c_len(val) >= CFG_VAL_MAX) { log_parse_fail(path, lineno, "val-too-long"); return 0; }

    if (w->cb) {
        if (w->cb(key, val, w->ud) != 0) { w->abort = 1; return 1; }
    }
    w->count++;
    return 0;
}

static int cfg_parse_text(char *text, const char *path, struct walk_ud *w) {
    int lineno = 0;
    char *q = text;
    while (*q && !w->abort) {
        char *line = q;
        int phys = 0;
        while (*q && *q != '\n') { q++; phys++; }
        if (*q) *q++ = 0;
        lineno++;
        if (phys >= CFG_LINE_MAX) { log_parse_fail(path, lineno, "line-too-long"); continue; }
        parse_one(line, path, lineno, w);
    }
    return w->count;
}

int cfg_load_all(const char *path, cfg_kv_fn cb, void *ud) {
    if (!path || !*path) return -1;
    if (!fs_fs_ready()) return -1;

    static char buf[CFG_BUF_MAX + 1];
    int n = fs_read_text(path, buf, (int)sizeof(buf) - 1);
    if (n <= 0) return 0;                          /* missing -> defaults */
    buf[n] = 0;

    struct walk_ud w = { cb, ud, 0, 0 };
    cfg_parse_text(buf, path, &w);
    return w.count;
}

/* ---- cfg_get ------------------------------------------------------------ */

struct get_ud {
    const char *key;
    char       *out;
    int         cap;
    int         found;
};

static int get_cb(const char *key, const char *val, void *ud) {
    struct get_ud *u = (struct get_ud *)ud;
    if (c_eq_ci(key, u->key)) {
        c_copy(u->out, u->cap, val);
        u->found = 1;
        return 1;                                   /* abort the walk */
    }
    return 0;
}

static int join_sibling(const char *path, const char *suffix, char *out, int cap);
#define join_sibling_fwd join_sibling
static int cfg_get_raw(const char *path, const char *key, char *out, int cap, int *parsed) {
    static char buf[CFG_BUF_MAX + 1];
    int n = fs_read_text(path, buf, (int)sizeof(buf) - 1);
    *parsed = 0;
    if (n <= 0) return 0;
    buf[n] = 0;
    *parsed = n;
    struct get_ud u = { key, out, cap, 0 };
    struct walk_ud w = { get_cb, &u, 0, 0 };
    cfg_parse_text(buf, path, &w);
    return u.found;
}

int cfg_get(const char *path, const char *key, char *out, int cap) {
    if (!path || !*path || !key || !out || cap < 1) return -1;
    out[0] = 0;
    if (!fs_fs_ready()) return -1;

    int parsed = 0;
    int found = cfg_get_raw(path, key, out, cap, &parsed);
    if (!found) {
        /* v2.91.1: 主文件缺失/撕裂/没命中 -> 回退 <path>.bak（cfg_set 的提交前备份）。 */
        char bak[80];
        if (join_sibling_fwd(path, ".bak", bak, (int)sizeof(bak)) == 0) {
            int p2 = 0;
            if (cfg_get_raw(bak, key, out, cap, &p2)) {
                found = 1;
                ser_write("CFG:fallback-bak path="); ser_write(path);
                ser_write(" key="); ser_write(key); ser_write("\n");
            }
        }
    }
    if (found) {
        ser_write("CFG:get key=");
        ser_write(key);
        ser_write(" val=");
        ser_write(out);
        ser_write("\n");
        return 1;
    }
    return 0;
}

/* ---- cfg_set: best-effort atomic write ---------------------------------- */

static int join_sibling(const char *path, const char *suffix, char *out, int cap) {
    int pl = c_len(path);
    int sl = c_len(suffix);
    if (pl <= 0 || pl + sl + 1 >= cap) return -1;
    int i = 0;
    while (path[i]) { out[i] = path[i]; i++; }
    for (int s = 0; suffix[s]; s++) out[i++] = suffix[s];
    out[i] = 0;
    return 0;
}

static void parent_dir(const char *path, char *out, int cap) {
    int i = 0;
    while (path[i] && i < cap - 1) { out[i] = path[i]; i++; }
    out[i] = 0;
    int last = i;
    for (int k = i - 1; k >= 0; k--) {
        if (out[k] == '/') { last = k; break; }
    }
    if (last <= 0) { out[0] = '/'; out[1] = 0; }
    else out[last] = 0;
}

int cfg_set(const char *path, const char *key, const char *val) {
    /* preview mode: settings must stay session-only, never touch the disk */
    if (ro_mode_active()) return -1;
    if (!path || !*path || !c_key_valid(key) || !val || !*val) {
        log_write_fail(path, "validate");
        return -1;
    }
    if (c_len(val) >= CFG_VAL_MAX) { log_write_fail(path, "val-too-long"); return -1; }
    for (const char *p = val; *p; p++) {
        if (*p == '\n' || *p == '\r') { log_write_fail(path, "val-newline"); return -1; }
    }
    if (!fs_fs_ready()) { log_write_fail(path, "not-ready"); return -1; }
    if (fs_is_dir(path)) { log_write_fail(path, "target-is-dir"); return -1; }

    char newp[FS_PATH_MAX], bakp[FS_PATH_MAX], parent[FS_PATH_MAX];
    if (join_sibling(path, ".new", newp, sizeof(newp)) != 0 ||
        join_sibling(path, ".bak", bakp, sizeof(bakp)) != 0) {
        log_write_fail(path, "path-too-long");
        return -1;
    }
    parent_dir(path, parent, sizeof(parent));
    fs_mkdir(parent);   /* best-effort backstop, like the existing callers */

    static char oldbuf[CFG_BUF_MAX + 1];
    static char newbuf[CFG_BUF_MAX + 1];
    int oldn = fs_read_text(path, oldbuf, (int)sizeof(oldbuf) - 1);
    if (oldn > 0) oldbuf[oldn] = 0;

    /* Read-modify-write: keep every other line verbatim, replace the target
     * key's line, append it when absent. */
    int o = 0, replaced = 0;
    char *q = oldn > 0 ? oldbuf : 0;
    while (q && *q) {
        char *line = q;
        while (*q && *q != '\n') q++;
        int eol = (*q == '\n');
        if (eol) *q++ = 0;

        char tmp[CFG_LINE_MAX];
        int tl = 0;
        for (char *p = line; *p && tl < CFG_LINE_MAX - 1; p++) tmp[tl++] = *p;
        tmp[tl] = 0;
        char *eq = tmp;
        while (*eq && *eq != '=') eq++;
        int match = 0;
        if (*eq) {
            *eq = 0;
            c_trim(tmp); c_trim(eq + 1);
            match = c_eq_ci(tmp, key);
        }
        if (match) {
            replaced = 1;
            const char *pre = key;
            for (const char *p = pre; *p; p++) { if (o < CFG_BUF_MAX - 2) newbuf[o++] = *p; }
            newbuf[o++] = '=';
            for (const char *p = val; *p; p++) { if (o < CFG_BUF_MAX - 2) newbuf[o++] = *p; }
            newbuf[o++] = '\n';
        } else {
            for (char *p = line; *p; p++) { if (o < CFG_BUF_MAX - 2) newbuf[o++] = *p; }
            if (eol) newbuf[o++] = '\n';
        }
    }
    if (!replaced) {
        if (o > 0 && newbuf[o - 1] != '\n') newbuf[o++] = '\n';
        for (const char *p = key; *p; p++) { if (o < CFG_BUF_MAX - 2) newbuf[o++] = *p; }
        newbuf[o++] = '=';
        for (const char *p = val; *p; p++) { if (o < CFG_BUF_MAX - 2) newbuf[o++] = *p; }
        newbuf[o++] = '\n';
    }
    if (o >= CFG_BUF_MAX) { log_write_fail(path, "too-large"); return -1; }
    newbuf[o] = 0;

    /* stage 1: write the candidate to <path>.new */
    if (fs_write_text(newp, newbuf, (uint32_t)o) != 0) {
        log_write_fail(path, "new");
        fs_delete(newp);
        return -1;
    }

    /* stage 2: read-back verify, byte-for-byte */
    static char vbuf[CFG_BUF_MAX + 1];
    int vn = fs_read_text(newp, vbuf, (int)sizeof(vbuf) - 1);
    if (vn != o || (o > 0 && memcmp(vbuf, newbuf, (unsigned)o) != 0)) {
        log_write_fail(path, "verify");
        fs_delete(newp);
        return -1;
    }

    /* stage 3: copy the old content to <path>.bak (FAT has no rename). */
    if (oldn > 0) {
        if (fs_write_text(bakp, oldbuf, (uint32_t)oldn) != 0) {
            log_write_fail(path, "bak");
            fs_delete(newp);
            return -1;
        }
    }

    /* stage 4: commit the candidate over the target. */
    if (fs_write_text(path, newbuf, (uint32_t)o) != 0) {
        log_write_fail(path, "commit");
        /* old target and .bak are kept for rollback; drop the stray .new. */
        fs_delete(newp);
        return -1;
    }

    /* stage 5: cleanup the candidate (best-effort). */
    fs_delete(newp);

    ser_write("CFG:set key=");
    ser_write(key);
    ser_write(" val=");
    ser_write(val);
    ser_write("\n");
    return 0;
}
