/*
 * cdeconf.c -- v2.82 A1.4: /etc/cde.conf appearance configuration mirror.
 *
 * See include/cdeconf.h for the file format and precedence rules.  This
 * module deliberately adds no CE ABI entry and no shell command; it is the
 * file-backed mirror next to the hive registry, on the same line as
 * /etc/lang, /etc/env and /etc/style.
 */
#include "cdeconf.h"
#include "gui/tokens.h"
#include "fs.h"
#include "hive.h"
#include "palette.h"
#include "kstring.h"
#include "serial_log.h"
#include <stdint.h>

#define CDE_PATH "/etc/cde.conf"
#define DESK_PATH "/etc/desk.cfg"   /* v2.83：圆角模式 / 智能吸附 */

static char g_scheme[16];   /* last theme= label read from the file ("" if none) */
static char g_accent[10];   /* last accent= value read ("#RRGGBB", "" if none)   */

/* ---- local freestanding helpers (mirror the shell/palette local ones) ----- */

static int cde_len(const char *s) {
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

static int cde_eq_ci(const char *a, const char *b) {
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

static void cde_trim(char *s) {
    char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    if (p != s) { char *d = s; while ((*d++ = *p++)); }
    int n = cde_len(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = 0;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Accept "#RRGGBB" only (the mirror writes hex via pal_hex()). */
static int parse_hex6(const char *s, uint32_t *v) {
    if (!s || !v) return -1;
    if (*s != '#') return -1;
    s++;
    uint32_t r = 0;
    for (int i = 0; i < 6; i++) {
        int d = hex_digit(s[i]);
        if (d < 0) return -1;
        r = r * 16 + (uint32_t)d;
    }
    if (s[6] != 0) return -1;
    *v = r;
    return 0;
}

static void cde_reject_unknown(const char *key) {
    ser_write("CDECONF reject unknown key=");
    ser_write(key ? key : "");
    ser_write("\n");
}

static void cde_reject_value(const char *key, const char *val) {
    ser_write("CDECONF reject bad value key=");
    ser_write(key ? key : "");
    ser_write(" val=");
    ser_write(val ? val : "");
    ser_write("\n");
}

static int cde_uint(const char *s, int *out) {
    if (!s || !*s || !out) return -1;
    int v = 0;
    for (int i = 0; s[i]; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        if (v > 9999) return -1;
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return 0;
}

static void cde_write_file(const char *scheme, const char *accent);

static int scheme_valid(const char *n) {
    return cde_eq_ci(n, "dark") || cde_eq_ci(n, "light") ||
           cde_eq_ci(n, "solarized") || cde_eq_ci(n, "mono");
}

const char *cdeconf_scheme(void) { return g_scheme; }
const char *cdeconf_accent(void) { return g_accent; }

int cdeconf_accent_rgb(unsigned *rgb) {
    uint32_t v;
    if (!rgb || !g_accent[0]) return -1;
    if (parse_hex6(g_accent, &v) != 0) return -1;
    *rgb = (unsigned)v;
    return 0;
}

static void desk_cfg_load(void);

void cdeconf_load(void) {
    g_scheme[0] = 0;
    g_accent[0] = 0;
    if (!fs_fs_ready()) return;

    char buf[256];
    int n = fs_read_text(CDE_PATH, buf, (int)sizeof(buf) - 1);
    if (n <= 0) return;                 /* missing file -> compiled defaults */
    buf[n] = 0;

    /* The hive stays the primary source (v2.72 rule).  Adopt the file only
     * when the hive carries no scheme label yet; a label that reads
     * "custom" means the palette was hand-edited, also treat as unlabeled. */
    const char *hive_theme = hive_sz("HKLM\\Software\\CatOS\\Terminal\\Theme", "");
    int hive_labeled = hive_theme && *hive_theme &&
                       !cde_eq_ci(hive_theme, "custom");

    char *q = buf;
    while (*q) {
        char *line = q;
        while (*q && *q != '\n') q++;
        if (*q) *q++ = 0;
        cde_trim(line);
        if (!*line || *line == '#') continue;

        char *eq = line;
        while (*eq && *eq != '=') eq++;
        if (!*eq) continue;
        *eq = 0;
        char *key = line, *val = eq + 1;
        cde_trim(key);
        cde_trim(val);

        if (cde_eq_ci(key, "theme")) {
            if (!scheme_valid(val)) { cde_reject_value(key, val); continue; }
            int m = 0;
            while (val[m] && m < 15) { g_scheme[m] = val[m]; m++; }
            g_scheme[m] = 0;
            if (!hive_labeled) pal_apply_scheme(val, 0);
        } else if (cde_eq_ci(key, "accent")) {
            uint32_t rgb;
            if (parse_hex6(val, &rgb) != 0) { cde_reject_value(key, val); continue; }
            int m = 0;
            while (val[m] && m < 9) { g_accent[m] = val[m]; m++; }
            g_accent[m] = 0;
            /* I2: accent has its own hive key; adopt the file only when that
             * key carries no label (per-key L3 > L2 precedence, A7.5). */
            {
                const char *ha = hive_sz("HKLM\\Software\\CatOS\\Terminal\\Colors\\Accent", "");
                if (!ha || !*ha) pal_set_rgb(PAL_ACCENT, rgb);
            }
        } else if (cde_eq_ci(key, "fontsize")) {
            int fs = 0;
            if (cde_uint(val, &fs) != 0 || fs < 8 || fs > 32)
                { cde_reject_value(key, val); continue; }
            /* reserved: no runtime font-size state; validated but not applied */
        } else if (cde_eq_ci(key, "taskbar")) {
            if (!cde_eq_ci(val, "bottom")) { cde_reject_value(key, val); continue; }
            /* reserved: taskbar is fixed to the bottom edge; not applied */
        } else {
            /* A7.3: unknown keys must be rejected loudly, not silently ignored. */
            cde_reject_unknown(key);
        }
    }
    desk_cfg_load();
}

/* v2.83 需求 8：圆角模式与吸附开关的持久化（独立小文件，不进 cde.conf 的
 * 严格键集，避免 A7.3 的 unknown-key 拒收）。 */
static void desk_cfg_load(void) {
    char buf[96];
    int n = fs_read_text(DESK_PATH, buf, (int)sizeof(buf) - 1);
    if (n <= 0) return;
    buf[n] = 0;
    uint8_t mode = gui_desk_shape_mode();
    int snap = gui_desk_snap_on();
    int px = gui_desk_snap_px();
    char *q = buf;
    while (*q) {
        char *line = q;
        while (*q && *q != '\n') q++;
        if (*q) *q++ = 0;
        while (*line == ' ') line++;
        char *eq = line;
        while (*eq && *eq != '=') eq++;
        if (!*eq) continue;
        *eq = 0;
        const char *val = eq + 1;
        if (cde_eq_ci(line, "shape")) {
            if (cde_eq_ci(val, "square")) mode = 0;
            else if (cde_eq_ci(val, "round")) mode = 1;
            else if (cde_eq_ci(val, "snap")) mode = 2;
            else cde_reject_value("shape", val);
        } else if (cde_eq_ci(line, "snap")) {
            int v = 0;
            if (cde_eq_ci(val, "off")) { snap = 0; }
            else if (cde_eq_ci(val, "on")) { snap = 1; }
            else if (cde_uint(val, &v) == 0) { snap = v > 0; px = v; }
            else cde_reject_value("snap", val);
        }
    }
    gui_desk_set_shape(mode);
    gui_desk_set_snap(snap, px);
}

void cdeconf_save_shape(uint8_t mode) {
    char buf[64]; int o = 0;
    const char *head = "# CatOS desk shape (v2.83 requirement 8).\n";
    for (int i = 0; head[i]; i++) buf[o++] = head[i];
    const char *sk = "shape=";
    for (int i = 0; sk[i]; i++) buf[o++] = sk[i];
    const char *v = (mode == 0) ? "square" : (mode == 1) ? "round" : "snap";
    for (int i = 0; v[i]; i++) buf[o++] = v[i];
    buf[o++] = '\n';
    if (mode == 2) {
        const char *nk = "snap=";
        for (int i = 0; nk[i]; i++) buf[o++] = nk[i];
        char num[4]; int q = 0, px = gui_desk_snap_px();
        if (!px) num[q++] = '0';
        while (px) { num[q++] = (char)('0' + px % 10); px /= 10; }
        while (q) buf[o++] = num[--q];
        buf[o++] = '\n';
    }
    fs_mkdir("/etc");
    fs_write_text(DESK_PATH, buf, (uint32_t)o);
}

void cdeconf_save_theme(const char *scheme) {
    if (!scheme || !scheme_valid(scheme)) return;
    /* v2.82 R1 P0-1: keep the in-memory mirror in step with the live scheme.
     * gui_demo_build() reads cdeconf_scheme() when a session is rebuilt; the
     * old code wrote the file only, so a re-entered desktop still saw the
     * boot-time scheme and stayed dark after `theme light`. */
    {
        int m = 0;
        while (scheme[m] && m < (int)sizeof(g_scheme) - 1) { g_scheme[m] = scheme[m]; m++; }
        g_scheme[m] = 0;
    }
    if (!fs_fs_ready()) return;

    /* Preserve an existing accent= mirror line; otherwise mirror the live
     * PAL_ACCENT role. */
    char accent[10] = {0};
    char old[256];
    int on = fs_read_text(CDE_PATH, old, (int)sizeof(old) - 1);
    if (on > 0) {
        old[on] = 0;
        char *q = old;
        while (*q) {
            char *line = q;
            while (*q && *q != '\n') q++;
            if (*q) *q++ = 0;
            char *eq = line;
            while (*eq && *eq != '=') eq++;
            if (*eq) {
                *eq = 0;
                cde_trim(line); cde_trim(eq + 1);
                if (cde_eq_ci(line, "accent") && *(eq + 1)) {
                    int m = 0;
                    while (eq[1 + m] && m < 8) { accent[m] = eq[1 + m]; m++; }
                    accent[m] = 0;
                }
            }
        }
    }
    {
        uint32_t probe;
        if (accent[0] && parse_hex6(accent, &probe) != 0) accent[0] = 0;
    }
    if (!accent[0]) {
        const char *h = pal_hex(PAL_ACCENT);
        int m = 0;
        while (h[m] && m < 8) { accent[m] = h[m]; m++; }
        accent[m] = 0;
    }

    cde_write_file(scheme, accent);
}

/* I2: shared writer.  `scheme`/`accent` may be "" -> that line is omitted. */
static void cde_write_file(const char *scheme, const char *accent) {
    char buf[256];
    int o = 0;
    const char *head = "# CatOS appearance mirror (v2.82 A1.4); hive stays primary.\n";
    for (int i = 0; head[i]; i++) buf[o++] = head[i];
    if (scheme && *scheme) {
        const char *tk = "theme=";
        for (int i = 0; tk[i]; i++) buf[o++] = tk[i];
        for (int i = 0; scheme[i] && o < (int)sizeof(buf) - 2; i++) buf[o++] = scheme[i];
        buf[o++] = '\n';
    }
    if (accent && *accent) {
        const char *ak = "accent=";
        for (int i = 0; ak[i]; i++) buf[o++] = ak[i];
        for (int i = 0; accent[i] && o < (int)sizeof(buf) - 2; i++) buf[o++] = accent[i];
        buf[o++] = '\n';
    }

    fs_mkdir("/etc");   /* volume missing the directory: backstop, like settings.c */
    fs_write_text(CDE_PATH, buf, (uint32_t)o);
}

/* I2: persist accent= while keeping the current theme label. */
void cdeconf_save_accent(const char *hex) {
    uint32_t rgb;
    if (!hex || parse_hex6(hex, &rgb) != 0) return;
    {
        int m = 0;
        while (hex[m] && m < (int)sizeof(g_accent) - 1) { g_accent[m] = hex[m]; m++; }
        g_accent[m] = 0;
    }
    if (!fs_fs_ready()) return;

    /* Recover the theme label from memory, else from the file's theme= line. */
    char scheme[16] = {0};
    if (g_scheme[0]) {
        int m = 0;
        while (g_scheme[m] && m < 15) { scheme[m] = g_scheme[m]; m++; }
        scheme[m] = 0;
    } else {
        char old[256];
        int on = fs_read_text(CDE_PATH, old, (int)sizeof(old) - 1);
        if (on > 0) {
            old[on] = 0;
            char *q = old;
            while (*q) {
                char *line = q;
                while (*q && *q != '\n') q++;
                if (*q) *q++ = 0;
                cde_trim(line);
                char *eq = line;
                while (*eq && *eq != '=') eq++;
                if (!*eq) continue;
                *eq = 0;
                cde_trim(line); cde_trim(eq + 1);
                if (cde_eq_ci(line, "theme") && scheme_valid(eq + 1)) {
                    int m = 0;
                    while (eq[1 + m] && m < 15) { scheme[m] = eq[1 + m]; m++; }
                    scheme[m] = 0;
                    break;
                }
            }
        }
    }
    cde_write_file(scheme, hex);
}
