/*
 * lnk.c -- v2.83 R15：`.lnk` 快捷方式解析（方案 A：纯文本单行绝对路径）。
 *
 * 设计要点：不新增 FS 类型，.lnk 只是普通文件；解析只认首行，去首尾空白与 CR；
 * 目标必须以 '/' 开头。跟随链最多 LNK_MAX_DEPTH 层（FAT 无 symlink，防无限递归）。
 */
#include "gui/lnk.h"
#include "gui/gui.h"
#include "gui_int.h"
#include "fs.h"
#include "ro_mode.h"
#include "kstring.h"
#include "serial_log.h"

extern int shell_ssh_exec_line(const char *line, char *out, int outmax, int *rc);

static int lnk_slen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
static void lnk_scopy(char *d, int cap, const char *s) {
    int n = lnk_slen(s); if (n > cap - 1) n = cap - 1;
    for (int i = 0; i < n; i++) d[i] = s[i];
    d[n] = 0;
}
static int lnk_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

int lnk_is_path(const char *name) {
    if (!name) return 0;
    int n = lnk_slen(name);
    if (n < 5) return 0;
    const char *e = name + n - 4;
    return e[0] == '.' && lnk_lower(e[1]) == 'l' && lnk_lower(e[2]) == 'n' &&
           lnk_lower(e[3]) == 'k';
}

int lnk_target(const char *path, char *out, int cap) {
    if (!path || !out || cap < 2) return LNK_MISSING;
    char buf[FS_PATH_MAX + 1];
    int n = fs_read_text(path, buf, (int)sizeof(buf) - 1);
    if (n <= 0) return LNK_MISSING;
    buf[n] = 0;
    /* 只取首行。 */
    int i = 0, o = 0;
    while (i < n && buf[i] != '\n' && buf[i] != '\r') {
        if (o < cap - 1) out[o++] = buf[i];
        i++;
    }
    out[o] = 0;
    /* 去首尾空白与 CR。 */
    int s = 0;
    while (out[s] == ' ' || out[s] == '\t') s++;
    int e = lnk_slen(out);
    while (e > s && (out[e - 1] == ' ' || out[e - 1] == '\t' || out[e - 1] == '\r')) e--;
    int len = e - s;
    if (len <= 0) return LNK_BAD_PATH;
    for (int k = 0; k < len; k++) out[k] = out[s + k];
    out[len] = 0;
    if (out[0] != '/') return LNK_BAD_PATH;
    return LNK_OK;
}

int lnk_resolve(const char *path, char *out, int cap, int *depth_out) {
    char cur[FS_PATH_MAX];
    lnk_scopy(cur, sizeof(cur), path);
    int depth = 0;
    while (depth < LNK_MAX_DEPTH) {
        char tgt[FS_PATH_MAX];
        int rc = lnk_target(cur, tgt, sizeof(tgt));
        if (rc != LNK_OK) return rc;
        depth++;
        if (lnk_is_path(tgt)) { lnk_scopy(cur, sizeof(cur), tgt); continue; }
        lnk_scopy(out, cap, tgt);
        if (depth_out) *depth_out = depth;
        return LNK_OK;
    }
    if (depth_out) *depth_out = depth;
    return LNK_TOO_DEEP;
}

const char *lnk_err_name(int rc) {
    switch (rc) {
    case LNK_OK:       return "ok";
    case LNK_NOT_LNK:  return "not-lnk";
    case LNK_MISSING:  return "missing";
    case LNK_BAD_PATH: return "bad-path";
    case LNK_TOO_DEEP: return "too-deep";
    case LNK_DANGLING: return "dangling";
    }
    return "?";
}

int lnk_is_installer(const char *target) {
    /* 只认基名：install / installer / catos-install（大小写不敏感，可带扩展名）。
     * 不看目录，因为安装器可能以 /bin/install、/Apps/catos-install.ce 等形式出现。 */
    if (!target || target[0] != '/') return 0;
    const char *b = target;
    for (const char *p = target; *p; p++) if (*p == '/') b = p + 1;
    int n = lnk_slen(b);
    int dot = -1;
    for (int i = 0; i < n; i++) if (b[i] == '.') dot = i;
    int stem = (dot >= 0) ? dot : n;
    static const char *const k_names[] = { "install", "installer", "catos-install" };
    for (unsigned k = 0; k < sizeof(k_names) / sizeof(k_names[0]); k++) {
        const char *want = k_names[k];
        int wl = lnk_slen(want);
        if (wl != stem) continue;
        int same = 1;
        for (int i = 0; i < wl; i++)
            if (lnk_lower(b[i]) != want[i]) { same = 0; break; }
        if (same) return 1;
    }
    return 0;
}

int lnk_dispatch(const char *target) {
    if (!target || target[0] != '/') return LNK_BAD_PATH;
    /* 安装器目标优先：它通常不是普通文件，落到后面的存在性判断只会变成
     * "什么都没发生"，用户不知道该怎么办。 */
    if (lnk_is_installer(target)) {
        static char label[FS_PATH_MAX + 8];
        int o = 0;
        const char *r = "installer ";
        while (*r && o < (int)sizeof(label) - 1) label[o++] = *r++;
        for (int i = 0; target[i] && o < (int)sizeof(label) - 1; i++) label[o++] = target[i];
        label[o] = 0;
        ro_mode_notice_install(label);
        return 0;
    }
    if (fs_is_dir(target)) { gui_filemgr_open(target); return 0; }
    int n = lnk_slen(target);
    int dot = -1;
    for (int i = 0; i < n; i++) if (target[i] == '.') dot = i;
    const char *e = (dot >= 0) ? target + dot : target + n;
    if (lnk_lower(e[0]) == '.' && lnk_lower(e[1]) == 't' && lnk_lower(e[2]) == 'x' &&
        lnk_lower(e[3]) == 't' && e[4] == 0) { gui_notepad_open(target); return 0; }
    if (lnk_lower(e[0]) == '.' &&
        ((lnk_lower(e[1]) == 'b' && lnk_lower(e[2]) == 'm' && lnk_lower(e[3]) == 'p') ||
         (lnk_lower(e[1]) == 'p' && lnk_lower(e[2]) == 'p' && lnk_lower(e[3]) == 'm')) &&
        e[4] == 0) { gui_images_open(target); return 0; }
    /* .catpkg（应用包）：安装会写盘，预览态给出专用说明而不是"写入拦截"。 */
    {
        static const char k_pkg[] = ".catpkg";
        int m = 1;
        for (int i = 0; i < 7; i++) if (lnk_lower(e[i]) != k_pkg[i]) { m = 0; break; }
        if (m && e[7] == 0) {
            if (ro_mode_active()) { ro_mode_notice("安装应用 / install app"); return 0; }
            return LNK_DANGLING;   /* 安装态仍走原路径（无 GUI 安装器） */
        }
    }
    if (lnk_lower(e[0]) == '.' && lnk_lower(e[1]) == 'c' && lnk_lower(e[2]) == 'e' && e[3] == 0) {
        char line[FS_PATH_MAX + 8]; int o = 0;
        const char *r = "run ";
        while (*r) line[o++] = *r++;
        for (int i = 0; target[i] && o < (int)sizeof(line) - 1; i++) line[o++] = target[i];
        line[o] = 0;
        static char cap2[1024]; int rc = 0;
        shell_ssh_exec_line(line, cap2, sizeof(cap2), &rc);
        return 0;
    }
    return LNK_DANGLING;
}
