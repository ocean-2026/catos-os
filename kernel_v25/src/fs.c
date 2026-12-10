#include "fs.h"
#include "palette.h"
#include "fat.h"
#include "part.h"
#include "vga.h"
#include "lang.h"   /* v2.76: fs diagnostics are bilingual */
#include "hw.h"
#include "pager.h"      /* v2.59 generic console pager */
#include "crypto.h"     /* A7.4: crypto_random() backs /dev/random */
#include "kvheap.h"     /* A7.4: heap usage for /dev/meminfo */
#include "serial_log.h" /* A7.4: ser_putc() backs /dev/console */
#include "boot_mode.h"  /* T-32: preview mode = global read-only */
#include "catos_version.h"
#include "ro_mode.h"   /* preview mode: refuse every mutating path */
extern uint32_t uptime_ms(void);
#ifdef CATOS_BENCH
#include "perf.h"       /* fs.read segment counters (light perf follow-up) */
#endif
static void fs_dbg2(const char *tag, uint32_t v) {
    (void)tag; (void)v;  /* v2.5 debug: no-op */
}

/* T-32 预览模式：全局只读闸门。
 * 所有写盘入口（建/删/改名/写内容/格式化）先过这里，统一返回 FS_ERR_RO，
 * 上层据此给人话提示（禁止静默失败）。ISO 预览态不落任何字节到卷上；
 * 硬盘安装态 boot_mode=FULL 时这里恒 0，既有行为零变化。 */
static int fs_ro_gate(void) {
    /* 单一判据：只读会话由 boot_mode 决定（ISO 预览=只读，安装/硬盘=可写）。
     * 各写入口先给带人话标签的 ro_mode_block()，这里做契约兜底（宿主审计
     * tests/preview_mode_host_test.sh 逐个写入口点名 fs_ro_gate()）。 */
    return ro_mode_active() ? FS_ERR_RO : FS_OK;
}

/* CatOS filesystem: thin compatibility layer over the FAT32 driver.
 * All paths are handled as absolute; relative paths are joined to the
 * current working directory and normalised (".", ".."). */

static int      fs_ready = 0;
static uint32_t g_cwd;                  /* FAT cluster of current dir */
static char     cwd_path[FS_PATH_MAX];  /* absolute path, e.g. "/etc" */
static fs_entry_t g_ent;                /* single open-file buffer */

/* one-slot absolute-path -> dirent cache: repeated reads of the same file
 * skip the parent-dir + leaf directory scan.  Stores cluster+size only;
 * invalidated on every create/delete/rewrite below. */
static char     rc_path[FS_PATH_MAX];
static uint32_t rc_clus = 0, rc_size = 0;
static int      rc_valid = 0;
static void fs_rcache_invalidate(void) { rc_valid = 0; }

#ifdef CATOS_BENCH
/* fs.read segment counters, armed around the benchrt file_read probe only.
 * resolve = path parse + FAT dirent lookup (incl. directory IDE reads);
 * chain   = in-memory FAT chain skip walk; ide = cluster sector PIO reads;
 * mem     = cluster staging buffer -> caller byte copy.  Production builds
 * omit all of this. */
uint64_t perf_fs_resolve = 0, perf_fs_chain = 0, perf_fs_ide = 0,
         perf_fs_mem = 0;
uint32_t perf_fs_count = 0;
#endif

/* P2: mount table.  Volume slot 0 is the implicit root volume (letter
 * 'A'); g_mnt[] holds the manually mounted extra partitions. */
#define VFS_MAX_MOUNTS (FAT_VOL_MAX - 1)
struct vfs_mount {
    uint8_t used;
    char    mnt[FS_PATH_MAX];   /* absolute mount point, e.g. "/docs" */
    int     vol;                /* fat volume slot */
    char    letter;             /* drive suffix, e.g. 'B' */
    char    dev[16];            /* device name, e.g. "hd0p2" */
};
static struct vfs_mount g_mnt[VFS_MAX_MOUNTS];
static const char ROOT_LETTER = 'A';

/* ---------- tiny string helpers ---------- */
static int slen(const char *s) { int n = 0; while (s && s[n]) n++; return n; }
static int scmp(const char *a, const char *b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
static void scpy(char *d, const char *s) { while ((*d++ = *s++)); }
static void scat(char *d, const char *s) {
    while (*d) d++;
    scpy(d, s);
}
static void memz(void *d, int n) { unsigned char *p = (unsigned char *)d; while (n--) *p++ = 0; }
static void memcpy_(void *d, const void *s, int n) {
    unsigned char *dp = (unsigned char *)d;
    const unsigned char *sp = (const unsigned char *)s;
    while (n--) *dp++ = *sp++;
}

/* ---------- number printing (for fs_list) ---------- */
static void print_int(int v) {
    char b[12]; int i = 0;
    if (v == 0) { b[i++] = '0'; }
    if (v < 0) { v = -v; }
    while (v > 0) { b[i++] = '0' + (v % 10); v /= 10; }
    while (i > 0) { i--; vga_putc(b[i]); }
}

/* ---------- path helpers ---------- */

/* v2.18: components may exceed 8.3 (VFAT LFN entries carry the long
 * name; the fat layer generates a unique BODY~N.EXT short alias).
 * name_too_long83()/path_has_long_names() are gone. */
/* normalise "/a/./b/../c" -> "/a/c"; result always starts with '/' */
static void path_norm(const char *in, char *out) {
    char stack[FS_PATH_MAX / 2][FS_NAME_MAX];
    int sp = 0;
    const char *p = in;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != '/') p++;
        int l = (int)(p - s);
        if (l == 1 && s[0] == '.') continue;
        if (l == 2 && s[0] == '.' && s[1] == '.') {
            if (sp > 0) sp--;
            continue;
        }
        if (l >= FS_NAME_MAX) l = FS_NAME_MAX - 1;
        if (sp < (int)(FS_PATH_MAX / 2)) {
            int i;
            for (i = 0; i < l; i++) stack[sp][i] = s[i];
            stack[sp][l] = 0;
            sp++;
        }
    }
    int o = 0;
    for (int i = 0; i < sp && o < FS_PATH_MAX - 2; i++) {
        out[o++] = '/';
        const char *n = stack[i];
        while (*n && o < FS_PATH_MAX - 1) out[o++] = *n++;
    }
    if (o == 0) out[o++] = '/';
    out[o] = 0;
}

/* return the absolute path for a (possibly relative) input path.
 * #170: the old scpy/scat were unbounded, so a deep cwd plus a long
 * relative name could overflow tmp[FS_PATH_MAX*2] on the stack.  The
 * composition is now length-checked and bounded; returns 0 on success,
 * -1 when the composed path would not fit (callers refuse the path). */
static int abs_path(const char *p, char *out) {
    char tmp[FS_PATH_MAX * 2];
    const int cap = (int)sizeof(tmp) - 1;
    const char *base;
    int o = 0;
    if (!p || !*p) {
        base = cwd_path;
        int l = slen(base);
        if (l > cap) return -1;
        for (int i = 0; i < l; i++) tmp[o++] = base[i];
    } else if (p[0] == '/') {
        int l = slen(p);
        if (l > cap) return -1;
        for (int i = 0; i < l; i++) tmp[o++] = p[i];
    } else {
        int cl = slen(cwd_path);
        int pl = slen(p);
        if (cl + 1 + pl > cap) return -1;
        for (int i = 0; i < cl; i++) tmp[o++] = cwd_path[i];
        if (o == 0 || tmp[o - 1] != '/') tmp[o++] = '/';
        for (int i = 0; i < pl; i++) tmp[o++] = p[i];
    }
    tmp[o] = 0;
    path_norm(tmp, out);
    return 0;
}

/* P2: find the mount entry whose mount point owns `abs` (longest prefix
 * match).  Returns the g_mnt index, or -1 when the path lives on the
 * root volume. */
static int mount_for(const char *abs) {
    int best = -1, bestlen = 0;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++) {
        if (!g_mnt[i].used) continue;
        const char *m = g_mnt[i].mnt;
        int ml = slen(m);
        int match = 0;
        if (scmp(abs, m) == 0) match = 1;
        else if (abs[ml] == '/') {
            int k = 0;
            for (; k < ml; k++) if (abs[k] != m[k]) break;
            if (k == ml) match = 1;
        }
        if (match && ml > bestlen) { best = i; bestlen = ml; }
    }
    return best;
}

/* does `abs` sit inside (or equal) mount point `m`? */
static int path_under(const char *abs, const char *m) {
    int ml = slen(m);
    if (scmp(abs, m) == 0) return 1;
    if (abs[ml] != '/') return 0;
    for (int k = 0; k < ml; k++) if (abs[k] != m[k]) return 0;
    return 1;
}

/* ---------- A7.4: virtual /dev character devices --------------------- *
 * CatOS has no devfs; /dev is shadowed by an in-kernel virtual layer sitting
 * on top of the real FAT volume.  The FS entry points consult this layer
 * first; create / remove / copy under /dev are refused with a clear code.
 *
 * Virtual nodes MUST report cluster 0 together with their real (possibly
 * bounded) size: a nonzero cluster would make fs_read_text / fs_read_at walk
 * a FAT chain off cluster 0 on disk (known pitfall).
 *
 * Nodes:
 *   null     reads EOF, writes swallowed
 *   zero     reads NUL bytes (bounded by DEV_CAP), writes swallowed
 *   random   reads crypto_random() bytes (demo-grade kernel RNG), writes swallowed
 *   full     reads NUL bytes, every non-empty write returns ENOSPC
 *   console  writes go to COM1/console, reads EOF
 *   version  generated: kernel version string (read-only)
 *   uptime   generated: uptime in milliseconds (read-only)
 *   meminfo  generated: disk + kernel heap usage summary (read-only)
 */
enum {
    DEV_NULL = 0, DEV_ZERO, DEV_RANDOM, DEV_FULL,
    DEV_CONSOLE, DEV_VERSION, DEV_UPTIME, DEV_MEMINFO
};
struct dev_node { const char *name; uint8_t kind; };
static const struct dev_node DEV_NODES[] = {
    { "null",    DEV_NULL    },
    { "zero",    DEV_ZERO    },
    { "random",  DEV_RANDOM  },
    { "full",    DEV_FULL    },
    { "console", DEV_CONSOLE },
    { "version", DEV_VERSION },
    { "uptime",  DEV_UPTIME  },
    { "meminfo", DEV_MEMINFO },
};
#define DEV_COUNT  (int)(sizeof(DEV_NODES) / sizeof(DEV_NODES[0]))
#define DEV_CAP    4096u   /* bounded read cap for the byte-source nodes */

static char dev_scratch[224];   /* ring0 single shell: no reentry */

static char dev_lc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int dev_eq(const char *a, const char *b) {
    while (*a && *b) { if (dev_lc(*a) != dev_lc(*b)) return 1; a++; b++; }
    return dev_lc(*a) - dev_lc(*b);
}

/* abs == "/dev" (case-insensitive) */
static int dev_is_dir(const char *abs) {
    if (!abs || abs[0] != '/') return 0;
    const char *p = abs + 1;
    return dev_eq(p, "dev") == 0;
}

/* match "/dev/<node>"; returns node index, or -1 */
static int dev_match_node(const char *abs) {
    if (!abs || abs[0] != '/') return -1;
    const char *p = abs + 1;
    if (dev_lc(p[0]) != 'd' || dev_lc(p[1]) != 'e' || dev_lc(p[2]) != 'v') return -1;
    if (p[3] != '/') return -1;
    const char *leaf = p + 4;
    if (!*leaf) return -1;
    for (int i = 0; i < DEV_COUNT; i++)
        if (dev_eq(leaf, DEV_NODES[i].name) == 0) return i;
    return -1;
}

/* any path equal to /dev or underneath it (existing node or stray name) */
static int dev_under(const char *abs) {
    if (dev_is_dir(abs)) return 1;
    if (dev_match_node(abs) >= 0) return 1;
    if (!abs || abs[0] != '/') return 0;
    const char *p = abs + 1;
    return dev_lc(p[0]) == 'd' && dev_lc(p[1]) == 'e' && dev_lc(p[2]) == 'v' && p[3] == '/';
}

static int dev_u2a(uint32_t v, char *out) {
    char b[12]; int n = 0;
    if (v == 0) b[n++] = '0';
    while (v > 0) { b[n++] = (char)('0' + v % 10); v /= 10; }
    int i = 0;
    while (n > 0) out[i++] = b[--n];
    out[i] = 0;
    return i;
}

static const char *dev_version_text(void) {
    int n = 0; const char *p;
    for (p = "CatOS v"; *p && n < (int)sizeof(dev_scratch) - 2; ) dev_scratch[n++] = *p++;
    for (p = CATOS_VERSION; *p && n < (int)sizeof(dev_scratch) - 2; ) dev_scratch[n++] = *p++;
    dev_scratch[n++] = '\n'; dev_scratch[n] = 0;
    return dev_scratch;
}

static const char *dev_uptime_text(void) {
    int n = dev_u2a(uptime_ms(), dev_scratch);
    const char *p = " ms\n";
    while (*p && n < (int)sizeof(dev_scratch) - 1) dev_scratch[n++] = *p++;
    dev_scratch[n] = 0;
    return dev_scratch;
}

static const char *dev_meminfo_text(void) {
    uint32_t tot = fat_total_clusters(), fre = fat_free_clusters();
    uint32_t cs  = fat_cluster_size();
    uint32_t used = tot > fre ? tot - fre : 0;
    int n = 0;
    const char *p = "disk : ";
    while (*p) dev_scratch[n++] = *p++;
    n += dev_u2a((used * cs) / 1024, dev_scratch + n);
    p = "K used, ";
    while (*p) dev_scratch[n++] = *p++;
    n += dev_u2a((fre * cs) / 1024, dev_scratch + n);
    p = "K free\nheap : ";
    while (*p) dev_scratch[n++] = *p++;
    n += dev_u2a(kvheap_inuse_objs(), dev_scratch + n);
    p = " objs, ";
    while (*p) dev_scratch[n++] = *p++;
    n += dev_u2a(kvheap_inuse_bytes() / 1024, dev_scratch + n);
    p = "K bytes\n";
    while (*p && n < (int)sizeof(dev_scratch) - 1) dev_scratch[n++] = *p++;
    dev_scratch[n] = 0;
    return dev_scratch;
}

static const char *dev_text(int kind) {
    switch (kind) {
    case DEV_VERSION: return dev_version_text();
    case DEV_UPTIME:  return dev_uptime_text();
    default:          return dev_meminfo_text();
    }
}

/* reported (bounded) byte size of a node */
static uint32_t dev_node_size(int kind) {
    switch (kind) {
    case DEV_NULL: case DEV_CONSOLE: return 0;
    case DEV_VERSION: case DEV_UPTIME: case DEV_MEMINFO:
        return (uint32_t)slen(dev_text(kind));
    default: return DEV_CAP;          /* zero / random / full */
    }
}

/* fill buf with up to max bytes starting at offset; returns bytes filled */
static int dev_read(int kind, char *buf, int max, uint32_t off) {
    if (max <= 0) return 0;
    switch (kind) {
    case DEV_NULL: case DEV_CONSOLE: return 0;
    case DEV_ZERO: case DEV_FULL:
        for (int i = 0; i < max; i++) buf[i] = 0;
        return max;
    case DEV_RANDOM:
        crypto_random((uint8_t *)buf, max);
        return max;
    default: {
        const char *t = dev_text(kind);
        uint32_t len = slen(t);
        if (off >= len) return 0;
        uint32_t n = len - off;
        if ((uint32_t)max < n) n = (uint32_t)max;
        memcpy_(buf, t + off, n);
        return (int)n;
    }
    }
}

/* write side.  Returns FS_OK / FS_ERR_FULL / FS_ERR_RO. */
static int dev_write(int kind, const char *data, uint32_t size) {
    switch (kind) {
    case DEV_NULL: case DEV_ZERO: case DEV_RANDOM:
        return FS_OK;                 /* swallowed, no disk touch */
    case DEV_CONSOLE:
        for (uint32_t i = 0; i < size; i++) ser_putc(data[i]);
        return FS_OK;
    case DEV_FULL:
        return size > 0 ? FS_ERR_FULL : FS_OK;
    default:
        return FS_ERR_RO;             /* version / uptime / meminfo: generated */
    }
}

/* resolve an absolute path (must start with '/'); returns FAT cluster of
 * the final component, or 0 on error.  Walks through mount points: once a
 * prefix matches a mount entry, resolution continues inside that volume. */
static uint32_t resolve_path(const char *abs, fat_dirent_t *out) {
    int mi = mount_for(abs);
    const char *rel = abs;
    if (mi >= 0) {
        fat_activate(g_mnt[mi].vol);
        int ml = slen(g_mnt[mi].mnt);
        rel = abs + ml;
        if (*rel == '/') rel++;
    } else {
        fat_activate(0);
    }
    uint32_t cur = fat_root();
    int filled = 0;
    const char *p = rel;
    if (*p == '/') p++;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != '/') p++;
        int l = (int)(p - s);
        char name[FS_NAME_MAX];
        int i;
        if (l >= FS_NAME_MAX) l = FS_NAME_MAX - 1;
        for (i = 0; i < l; i++) name[i] = s[i];
        name[i] = 0;

        uint8_t n83[11];
        fat_dirent_t e;
        if (fat_lookup_name(cur, name, &e, n83) != 0) return 0;
        cur = e.cluster;
        if (out) { *out = e; filled = 1; }
    }
    if (out && !filled) {           /* root path "/" has no components */
        out->attr = FAT_ATTR_DIR;
        out->cluster = fat_root();
        out->size = 0;
    }
    return cur;
}

/* ---------- lifecycle ---------- */
void fs_init(void) {
    btime_mark("F0 fs_init enter");
    for (int i = 0; i < VFS_MAX_MOUNTS; i++) g_mnt[i].used = 0;
    btime_mark("F1 before fat_probe");
    fs_ready = (fat_probe() == 0);
    btime_mark("F2 fat_probe done");
    if (fs_ready) part_scan();     /* enumerate MBR partitions for mount */
    btime_mark("F3 part_scan done");
    g_cwd = fat_root();
    scpy(cwd_path, "/");
    memz(&g_ent, sizeof(g_ent));
}

int fs_fs_ready(void) { return fs_ready; }

int fs_format(void) {
    if (ro_mode_active()) {
        ro_mode_block("格式化磁盘 / format");
        return FS_ERR_RO;
    }
    if (fs_ro_gate() != FS_OK) return FS_ERR_RO;   /* T-32 契约兜底 */
    if (fat_mkfs() != 0) return -1;        /* v2.32: no IDE disk */
    fs_init();
    fs_rcache_invalidate();                /* wiped volume: no dirent survives */
    return 0;
}

uint16_t fs_cwd_index(void) { return (uint16_t)g_cwd; }

/* ---------- chdir / mkdir / touch ---------- */
int fs_chdir(const char *path) {
    if (!fs_ready) return FS_ERR_NOENT;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return FS_ERR_INVAL;
    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    if (!clus) return FS_ERR_NOENT;
    if (!(e.attr & FAT_ATTR_DIR)) return FS_ERR_NOTDIR;
    g_cwd = clus;
    scpy(cwd_path, abs);
    return FS_OK;
}

/* create a leaf (dir or file) at the end of `path` */
static int create_path(const char *path, uint8_t type) {
    if (ro_mode_active()) {
        ro_mode_block(type == FS_DIR ? "新建目录 / mkdir" : "新建文件 / create");
        return FS_ERR_RO;
    }
    if (fs_ro_gate() != FS_OK) return FS_ERR_RO;   /* T-32 契约兜底 */
    if (!fs_ready) return FS_ERR_NOENT;
    if (!path || !*path) return FS_ERR_INVAL;
    fs_rcache_invalidate();   /* new entry can appear in a parent dir */

    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return FS_ERR_INVAL;
    if (dev_under(abs)) return FS_ERR_RO;   /* /dev is a virtual layer */

    /* split parent path + leaf name */
    const char *leaf = abs;
    for (const char *q = abs; *q; q++) if (*q == '/') leaf = q + 1;
    if (!*leaf) return FS_ERR_INVAL;

    char ppath[FS_PATH_MAX];
    int plen = (int)(leaf - abs);
    if (plen >= (int)sizeof(ppath)) return FS_ERR_INVAL;
    int i;
    for (i = 0; i < plen; i++) ppath[i] = abs[i];
    ppath[plen] = 0;

    fat_dirent_t pe;
    uint32_t pclus = resolve_path(ppath, &pe);
    if (!pclus) return FS_ERR_NOENT;
    if (!(pe.attr & FAT_ATTR_DIR)) return FS_ERR_NOTDIR;

    /* validate leaf name */
    if (!*leaf || !scmp(leaf, ".") || !scmp(leaf, "..")) return FS_ERR_INVAL;
    if (slen(leaf) >= FS_NAME_MAX) return FS_ERR_INVAL;
    /* v2.48: FAT reserved chars / control codes / trailing dot-space */
    if (fat_name_illegal(leaf)) return FS_ERR_INVAL;

    fat_dirent_t tmp;
    uint8_t rn[11];
    if (fat_lookup_name(pclus, leaf, &tmp, rn) == 0) return FS_ERR_EXIST;

    int rc = (type == FS_DIR) ? fat_mkdir_name(pclus, leaf)
                              : fat_mkfile_name(pclus, leaf);
    return rc == 0 ? FS_OK : FS_ERR_FULL;
}

int fs_mkdir(const char *path) {
    return create_path(path, FS_DIR);
}

int fs_touch(const char *path) {
    if (!fs_ready) return FS_ERR_NOENT;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return FS_ERR_INVAL;
    if (dev_under(abs)) return FS_ERR_RO;   /* /dev is a virtual layer */
    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    if (clus) {
        return (e.attr & FAT_ATTR_DIR) ? FS_ERR_NOTDIR : FS_OK;
    }
    return create_path(path, FS_FILE);
}

/* ---------- list / pwd / enum ---------- */

/* Enumerate regular-file entries of a directory.  Names are display
 * names: the VFAT long name when present, else 8.3 lower-case.
 * Returns the number of names found, or -1 if the path is not an
 * existing directory (e.g. the volume is not mounted). */
struct enumf_ud { char (*out)[FS_NAME_MAX]; int maxn; int count; };
static void enumf_all_cb(const char *name, uint8_t attr,
                         uint32_t clus, uint32_t size, void *ud) {
    struct enumf_ud *u = ud;
    (void)clus; (void)size;
    if (u->count < u->maxn) {
        int k;
        for (k = 0; name[k] && k < FS_NAME_MAX - 2; k++) u->out[u->count][k] = name[k];
        if (attr & FAT_ATTR_DIR) { u->out[u->count][k++] = '/'; }
        u->out[u->count][k] = 0;
    }
    u->count++;
}
static void enumf_cb(const char *name, uint8_t attr,
                     uint32_t clus, uint32_t size, void *ud) {
    struct enumf_ud *u = (struct enumf_ud *)ud;
    if (attr & FAT_ATTR_DIR) return;
    if (u->count < u->maxn) {
        int k;
        for (k = 0; name[k] && k < FS_NAME_MAX - 1; k++) u->out[u->count][k] = name[k];
        u->out[u->count][k] = 0;
    }
    u->count++;
}

/* v2.28: like fs_enum_files but includes directories; a directory name
 * comes back with a trailing '/' so completion can offer both kinds. */
int fs_enum_entries(const char *path, char out[][FS_NAME_MAX], int maxn) {
    if (!fs_ready || !path || maxn < 1) return -1;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;
    if (dev_is_dir(abs)) {
        int n = 0;
        for (int i = 0; i < DEV_COUNT && n < maxn; i++) {
            int k;
            for (k = 0; DEV_NODES[i].name[k] && k < FS_NAME_MAX - 1; k++)
                out[n][k] = DEV_NODES[i].name[k];
            out[n][k] = 0;
            n++;
        }
        return n;
    }
    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    if (!clus || !(e.attr & FAT_ATTR_DIR)) return -1;

    struct enumf_ud u = { out, maxn, 0 };
    fat_list_dir(clus, enumf_all_cb, &u);
    return u.count;
}

struct raw_collect { struct fs_raw_ent *out; int maxn; int count; };
static void raw_collect_cb(const fat_view_t *v, void *ud) {
    struct raw_collect *u = (struct raw_collect *)ud;
    if (u->count < u->maxn) {
        struct fs_raw_ent *e = &u->out[u->count];
        scpy(e->name, v->name);
        e->attr = v->attr;
        e->cluster = v->cluster;
        e->size = v->size;
        e->first = v->first;
        memcpy_(e->raw, v->raw, 11);
        e->insane = v->insane;
        e->slot = v->slot;
        e->wtime = v->wtime;
        e->wdate = v->wdate;
    }
    u->count++;
}

int fs_enum_entries_raw(const char *path, struct fs_raw_ent *out,
                         int maxn, int *hidden) {
    if (!fs_ready || !path || maxn < 1) return -1;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;
    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    if (!clus || !(e.attr & FAT_ATTR_DIR)) return -1;
    struct raw_collect u = { out, maxn, 0 };
    int h = 0;
    fat_list_dir_view(clus, raw_collect_cb, &u, 1, &h);
    if (hidden) *hidden = h;
    return u.count;
}

int fs_enum_files(const char *path, char out[][FS_NAME_MAX], int maxn) {
    if (!fs_ready || !path || maxn < 1) return -1;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;
    if (dev_is_dir(abs)) {
        int n = 0;
        for (int i = 0; i < DEV_COUNT && n < maxn; i++) {
            int k;
            for (k = 0; DEV_NODES[i].name[k] && k < FS_NAME_MAX - 1; k++)
                out[n][k] = DEV_NODES[i].name[k];
            out[n][k] = 0;
            n++;
        }
        return n;
    }
    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    if (!clus || !(e.attr & FAT_ATTR_DIR)) return -1;

    struct enumf_ud u = { out, maxn, 0 };
    fat_list_dir(clus, enumf_cb, &u);
    return u.count;
}

/* P2: if `name` inside `parent_abs` is a mount point, fill `suf` with
 * "(X:)" (drive letter) and return 1; otherwise leave it empty. */
static int mount_suffix(const char *parent_abs, const char *name, char *suf) {
    char full[FS_PATH_MAX];
    if (!scmp(parent_abs, "/")) { scpy(full, "/"); scat(full, name); }
    else { scpy(full, parent_abs); scat(full, "/"); scat(full, name); }
    for (int i = 0; i < VFS_MAX_MOUNTS; i++) {
        if (g_mnt[i].used && !scmp(g_mnt[i].mnt, full)) {
            suf[0] = '('; suf[1] = g_mnt[i].letter; suf[2] = ':';
            suf[3] = ')'; suf[4] = 0;
            return 1;
        }
    }
    suf[0] = 0;
    return 0;
}

/* v2.45 aesthetic: collect entries first, sort dirs-first then
 * case-insensitive name, then print -- matches the ordered column look
 * of modern ls/eza instead of raw FAT directory order. */
#define LS_MAX 96
struct ls_ent {
    char     name[FS_NAME_MAX];
    uint8_t  attr;
    uint32_t size;
    uint32_t cluster;
    int      slot;
    uint8_t  first;
    uint8_t  raw[11];
    int      insane;
};
static struct ls_ent ls_buf[LS_MAX];
static int ls_n;

static char ls_lc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int ls_icmp(const char *a, const char *b) {
    while (*a && *b) {
        char x = ls_lc(*a), y = ls_lc(*b);
        if (x != y) return x - y;
        a++; b++;
    }
    return ls_lc(*a) - ls_lc(*b);
}
static void ls_view_cb(const fat_view_t *v, void *ud) {
    (void)ud;
    if (ls_n >= LS_MAX) return;
    scpy(ls_buf[ls_n].name, v->name);
    ls_buf[ls_n].attr = v->attr;
    ls_buf[ls_n].size = v->size;
    ls_buf[ls_n].cluster = v->cluster;
    ls_buf[ls_n].slot = v->slot;
    ls_buf[ls_n].first = v->first;
    memcpy_(ls_buf[ls_n].raw, v->raw, 11);
    ls_buf[ls_n].insane = v->insane;
    ls_n++;
}

static void ls_hexbyte(uint8_t b) {
    const char *h = "0123456789ABCDEF";
    vga_putc(h[(b >> 4) & 0xF]);
    vga_putc(h[b & 0xF]);
}
static void ls_sort(void) {
    for (int i = 1; i < ls_n; i++) {
        struct ls_ent k = ls_buf[i];
        int j = i - 1;
        int kdir = (k.attr & FAT_ATTR_DIR) != 0;
        while (j >= 0) {
            int jdir = (ls_buf[j].attr & FAT_ATTR_DIR) != 0;
            int swap = (jdir == kdir) ? ls_icmp(ls_buf[j].name, k.name) > 0
                                      : (!jdir && kdir);
            if (!swap) break;
            ls_buf[j + 1] = ls_buf[j];
            j--;
        }
        ls_buf[j + 1] = k;
    }
}
static int ls_fmt_size(uint32_t size, char *out) {
    char b[12]; int n = 0;
    if (size == 0) out[n++] = '0';
    else while (size > 0) { b[n++] = (char)('0' + size % 10); size /= 10; }
    int i = 0;
    while (n > 0) out[i++] = b[--n];
    out[i] = 0;
    return i;
}
static void ls_print_raw_detail(const struct ls_ent *e) {
    con_set_fg_rgb(pal_rgb(PAL_ERROR));
    vga_write("  c="); print_int((int)e->cluster);
    vga_write(" o="); print_int(e->slot * 32);
    vga_write(" first=0x"); ls_hexbyte(e->first);
    vga_write(" raw=");
    for (int k = 0; k < 11; k++) { ls_hexbyte(e->raw[k]); vga_putc(' '); }
    con_set_fg_rgb(pal_rgb(PAL_FG));
}

static void ls_print_one(const struct ls_ent *e, const char *parent,
                         int longfmt, int raw) {
    char suf[8];
    int isdir = (e->attr & FAT_ATTR_DIR) != 0;
    int ismount = isdir && mount_suffix(parent, e->name, suf);
    char sz[12];
    int sn = ls_fmt_size(e->size, sz);
    char line[FS_NAME_MAX + 48];
    int n = 0;
    if (longfmt) {
        const char *perm = isdir ? "drwxr-xr-x  " : "-rw-r--r--  ";
        for (const char *p = perm; *p; p++) line[n++] = *p;
        for (int p = sn; p < 8; p++) line[n++] = ' ';
        for (const char *p = sz; *p; p++) line[n++] = *p;
        line[n++] = ' '; line[n++] = ' ';
        for (const char *p = e->name; *p && n < (int)sizeof(line)-1; p++) line[n++] = *p;
        if (ismount) for (const char *p = suf; *p; p++) line[n++] = *p;
        if (isdir && !ismount) line[n++] = '/';
        line[n] = 0;
        con_set_fg_rgb(pal_rgb(isdir ? PAL_PROMPT_PATH : PAL_FG));
        pager_line(line);
        con_set_fg_rgb(pal_rgb(PAL_FG));
        return;
    }
    if (isdir) {
        n = 0;
        for (const char *p = "[DIR] "; *p; ) line[n++] = *p++;
        for (const char *p = e->name; *p && n < (int)sizeof(line)-1; p++) line[n++] = *p;
        if (ismount) for (const char *p = suf; *p; p++) line[n++] = *p;
        else line[n++] = '/';
        line[n] = 0;
        /* v2.59 fix: the prefix used to be written with vga_write() and the
         * rest fed to pager_line() -- two geometry paths that desynchronise
         * once the pager owns the output (and it skipped row accounting for
         * the prefix).  Emit the whole line through the pager instead. */
        con_set_fg_rgb(pal_rgb(PAL_PROMPT_PATH));
        pager_line(line);
        con_set_fg_rgb(pal_rgb(PAL_FG));
        if (raw && e->insane) ls_print_raw_detail(e);
    } else {
        n = 0;
        for (const char *p = "[FILE] "; *p; ) line[n++] = *p++;
        for (const char *p = e->name; *p && n < (int)sizeof(line)-1; p++) line[n++] = *p;
        line[n++] = ' '; line[n++] = ' '; line[n++] = '(';
        for (int p = sn; p < 8; p++) line[n++] = ' ';
        for (const char *p = sz; *p; p++) line[n++] = *p;
        line[n++] = ' '; line[n++] = 'b'; line[n++] = 'y'; line[n++] = 't'; line[n++] = 'e'; line[n++] = 's'; line[n++] = ')';
        line[n] = 0;
        /* v2.59 fix: same as the [DIR] branch -- one line, one path.  The
         * previous split printed the file name twice ("[FILE] a.ce a.ce
         * ( 100 bytes)") because the tail handed to pager_line() still
         * contained the name. */
        con_set_fg_rgb(pal_rgb(PAL_FG));
        pager_line(line);
        con_set_fg_rgb(pal_rgb(PAL_FG));
        if (raw && e->insane) ls_print_raw_detail(e);
    }
}

void fs_list(const char *path) {
    if (!fs_ready) {
        vga_write(trs("catos: no FAT32 volume. Run 'format' first.\n", "catos: 没有 FAT32 卷，请先运行 format。\n"));
        return;
    }
    int longfmt = 0, raw = 0;
    const char *p = path;
    if (p) {
        while (*p == ' ') p++;
        while (p[0] == '-' && p[1]) {
            if (p[1] == 'l') { longfmt = 1; p += 2; }
            else if (p[1] == '-' && p[2] == 'r') { raw = 1; p += 5; }
            else break;
            while (*p == ' ') p++;
        }
        if (!*p) p = 0;
    }
    path = p;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) {
        vga_write(trs("catos: path too long\n", "catos: 路径太长\n")); return;
    }
    if (dev_is_dir(abs)) {          /* A7.4: virtual /dev listing */
        ls_n = 0;
        for (int i = 0; i < DEV_COUNT && ls_n < LS_MAX; i++) {
            struct ls_ent *en = &ls_buf[ls_n];
            scpy(en->name, DEV_NODES[i].name);
            en->attr = FAT_ATTR_FILE;
            en->size = dev_node_size(DEV_NODES[i].kind);
            en->cluster = 0; en->slot = 0; en->first = 0; en->insane = 0;
            memz(en->raw, 11);
            ls_n++;
        }
        ls_sort();
        pager_begin(1);
        for (int i = 0; i < ls_n; i++) {
            if (pager_quit()) break;
            ls_print_one(&ls_buf[i], abs, longfmt, raw);
        }
        if (!pager_quit()) {
            con_set_fg_rgb(pal_rgb(PAL_FG));
            vga_write("--- ");
            print_int(ls_n);
            vga_write(ls_n == 1 ? " entry ---\n" : " entries ---\n");
        }
        pager_end();
        return;
    }
    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    if (!clus) { vga_write(trs("catos: dir: no such directory\n", "catos: dir: 目录不存在\n")); return; }
    if (!(e.attr & FAT_ATTR_DIR) && !longfmt) { vga_write(trs("catos: dir: not a directory\n", "catos: dir: 不是目录\n")); return; }

    if (longfmt && !(e.attr & FAT_ATTR_DIR)) {
        /* v2.34: ls -l <file> -- show just that entry */
        const char *nm = abs;
        for (const char *p = abs; *p; p++) if (*p == '/') nm = p + 1;
        struct ls_ent one;
        scpy(one.name, nm); one.attr = e.attr; one.size = e.size;
        one.cluster = 0; one.slot = 0; one.first = 0; one.insane = 0;
        pager_begin(1);
        vga_write(trs("perms      size     name\n", "权限       大小     名称\n"));
        ls_print_one(&one, abs, 1, 0);
        pager_end();
        return;
    }
    ls_n = 0;
    int hidden = 0;
    fat_list_dir_view(clus, ls_view_cb, 0, raw, &hidden);
    ls_sort();
    pager_begin(1);
    for (int i = 0; i < ls_n; i++) {
        if (pager_quit()) break;
        ls_print_one(&ls_buf[i], abs, longfmt, raw);
    }
    if (!pager_quit()) {
        con_set_fg_rgb(pal_rgb(PAL_FG));
        vga_write("--- ");
        print_int(ls_n);
        vga_write(ls_n == 1 ? " entry ---\n" : " entries ---\n");
        if (!raw && hidden > 0) {
            print_int(hidden);
            vga_write(trs(" hidden invalid entries (use ls --raw to show)\n", " 个隐藏的无效项（用 ls --raw 查看）\n"));
        }
    }
    pager_end();
}

void fs_pwd(char *out, int outlen) {
    if (!out || outlen < 1) return;
    int n = slen(cwd_path);
    if (n >= outlen) n = outlen - 1;
    int i;
    for (i = 0; i < n; i++) out[i] = cwd_path[i];
    out[n] = 0;
}

/* See fs.h: absolute + dot/dotdot/slash normalisation (reusing abs_path)
 * followed by ASCII lowercase folding.  Used by the ACL layer so that
 * every path variant FAT resolves to one file maps to exactly one key.
 * NOTE: this is deliberately ASCII-only; FAT names here are 8.3 ASCII. */
void fs_canon_path(const char *in, char *out, int outlen) {
    char abs[FS_PATH_MAX];
    if (!out || outlen < 1) return;
    if (abs_path(in, abs) != 0) { out[0] = 0; return; }
    int i = 0;
    for (; abs[i] && i < outlen - 1; i++) {
        char c = abs[i];
        out[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
    }
    out[i] = 0;
}

/* ---------- editor helpers ---------- */
fs_entry_t *fs_open_file(const char *path) {
    if (!fs_ready) return 0;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return 0;

    /* split parent + leaf so we can remember the directory entry */
    const char *leaf = abs;
    for (const char *q = abs; *q; q++) if (*q == '/') leaf = q + 1;

    char ppath[FS_PATH_MAX];
    int plen = (int)(leaf - abs);
    if (plen >= (int)sizeof(ppath)) return 0;
    int i;
    for (i = 0; i < plen; i++) ppath[i] = abs[i];
    ppath[plen] = 0;

    fat_dirent_t pe;
    uint32_t pclus = resolve_path(ppath, &pe);
    if (!pclus) return 0;

    uint8_t n83[11];
    fat_dirent_t e;
    if (fat_lookup_name(pclus, leaf, &e, n83) != 0) return 0;
    if (e.attr & FAT_ATTR_DIR) return 0;

    memz(&g_ent, sizeof(g_ent));
    g_ent.type = FS_FILE;
    g_ent.used = 1;
    g_ent.cluster = e.cluster;
    g_ent.parent_cluster = pclus;
    memcpy_(g_ent.name83, n83, 11);
    i = 0;
    while (leaf[i] && i < FS_NAME_MAX - 1) { g_ent.name[i] = leaf[i]; i++; }
    g_ent.name[i] = 0;

    uint32_t sz = e.size;
    if (sz >= FS_DATA_MAX) sz = FS_DATA_MAX - 1;   /* room for the NUL */
    g_ent.size = (uint16_t)sz;
    char tmp[FS_DATA_MAX + 1];
    if (fat_read_file(e.cluster, sz, tmp) != 0) return 0;
    memcpy_(g_ent.data, tmp, sz);
    g_ent.data[sz] = 0;
    return &g_ent;
}

fs_entry_t *fs_create_file(const char *path) {
    if (fs_touch(path) < 0) return 0;
    return fs_open_file(path);
}

int fs_file_size(const fs_entry_t *f) { return f ? (int)f->size : 0; }

int fs_append_line(fs_entry_t *f, const char *line) {
    if (!f || !line) return -1;
    int l = slen(line);
    if (f->size + l + 2 > FS_DATA_MAX) return -1;  /* text + '\n' + NUL */
    int i;
    for (i = 0; i < l; i++) f->data[f->size + i] = line[i];
    f->size = (uint16_t)(f->size + l);
    f->data[f->size++] = '\n';
    f->data[f->size] = 0;
    return 0;
}

int fs_line_count(const fs_entry_t *f) {
    if (!f) return 0;
    int n = 0;
    for (int i = 0; i < f->size; i++)
        if (f->data[i] == '\n') n++;
    if (f->size && f->data[f->size - 1] != '\n') n++;
    return n;
}

int fs_get_line(const fs_entry_t *f, int idx, char *out, int outlen) {
    if (!f || !out || outlen < 1) return -1;
    int line = 0, o = 0;
    for (int i = 0; i < f->size; i++) {
        char c = f->data[i];
        if (c == '\n') {
            if (line == idx) { out[o] = 0; return 0; }
            line++;
        } else if (line == idx) {
            if (o < outlen - 1) out[o++] = c;
        }
    }
    if (line == idx) { out[o] = 0; return 0; }
    return -1;
}

int fs_delete_line(fs_entry_t *f, int idx) {
    if (!f) return -1;
    int line = 0, start = -1, end = -1;
    for (int i = 0; i <= f->size; i++) {
        if (i == f->size || f->data[i] == '\n') {
            if (line == idx) { start = (end < 0) ? 0 : end + 1; end = i; break; }
            end = i;
            line++;
        }
    }
    if (start < 0) return -1;
    int rest = f->size - end - 1;
    if (rest < 0) rest = 0;
    for (int i = 0; i < rest; i++) f->data[start + i] = f->data[end + 1 + i];
    f->size = (uint16_t)(start + rest);
    f->data[f->size] = 0;
    return 0;
}

void fs_clear_file(fs_entry_t *f) {
    if (!f) return;
    f->size = 0;
    f->data[0] = 0;
}

int fs_save(fs_entry_t *f) {
    if (ro_mode_active()) {
        ro_mode_block("保存文档 / save document");
        return FS_ERR_RO;
    }
    if (fs_ro_gate() != FS_OK) return FS_ERR_RO;   /* T-32 契约兜底 */
    if (!fs_ready || !f) return -1;
    fs_rcache_invalidate();   /* size/cluster may change on persist */
    if (fat_write_file(f->cluster, f->data, f->size) != 0) return -1;
    /* T-2026-12-05-04：目录项回写（cluster/size）原先丢弃返回值、仍 return 0，
     * 上层拿到"成功"，重开却还是旧 size/旧内容。元数据没落盘同样是保存失败。 */
    if (fat_update_entry(f->parent_cluster, f->name83, f->cluster, f->size) != 0)
        return -1;
    return 0;
}

/* ---------- raw access (CE loader / CE system calls) ---------- */

int fs_resolve_file(const char *path, uint32_t *cluster, uint32_t *size) {
    if (!fs_ready || !path || !*path) return -1;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;

    int di = dev_match_node(abs);
    if (di >= 0) {                       /* virtual node: cluster 0, real size */
        if (cluster) *cluster = 0;
        if (size)    *size = dev_node_size(DEV_NODES[di].kind);
        return 0;
    }

    if (rc_valid && scmp(abs, rc_path) == 0) {
        if (cluster) *cluster = rc_clus;
        if (size)    *size = rc_size;
        return 0;
    }

    const char *leaf = abs;
    for (const char *q = abs; *q; q++) if (*q == '/') leaf = q + 1;
    if (!*leaf) { fs_dbg2("[F2]",0); return -1; }

    char ppath[FS_PATH_MAX];
    int plen = (int)(leaf - abs);
    if (plen >= (int)sizeof(ppath)) return -1;
    int i;
    for (i = 0; i < plen; i++) ppath[i] = abs[i];
    ppath[plen] = 0;

    fat_dirent_t pe;
    uint32_t pclus = resolve_path(ppath, &pe);
    if (!pclus) return -1;

    fat_dirent_t e;
    if (fat_lookup_name(pclus, leaf, &e, 0) != 0) return -1;
    if (e.attr & FAT_ATTR_DIR) return -1;
    scpy(rc_path, abs); rc_clus = e.cluster; rc_size = e.size; rc_valid = 1;
    if (cluster) *cluster = e.cluster;
    if (size)    *size = e.size;
    return 0;
}

struct fe_ud { fs_foreach_cb cb; void *ud; };
static void fe_cb(const char *name, uint8_t attr,
                  uint32_t clus, uint32_t size, void *ud) {
    struct fe_ud *u = (struct fe_ud *)ud;
    u->cb((attr & FAT_ATTR_DIR) ? 1 : 0, name, size, u->ud);
}

int fs_foreach(const char *path, fs_foreach_cb cb, void *ud) {
    if (!fs_ready || !cb) return -1;
    char abs[FS_PATH_MAX];
    if (abs_path(path ? path : "/", abs) != 0) return -1;
    if (dev_is_dir(abs)) {
        for (int i = 0; i < DEV_COUNT; i++)
            cb(0, DEV_NODES[i].name, dev_node_size(DEV_NODES[i].kind), ud);
        return 0;
    }
    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    if (!clus) return -1;
    if (!(e.attr & FAT_ATTR_DIR)) { fs_dbg2("[F5]",0); return -1; }

    struct fe_ud fe = { cb, ud };
    fat_list_dir(clus, fe_cb, &fe);
    return 0;
}

int fs_read_text(const char *path, char *buf, int max) {
    if (!fs_ready || !buf || max < 1) return -1;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;
    int di = dev_match_node(abs);
    if (di >= 0) return dev_read(DEV_NODES[di].kind, buf, max, 0);
    uint32_t clus = 0, size = 0;
    if (fs_resolve_file(path, &clus, &size) != 0) return -1;
    uint32_t n = size;
    if (n >= (uint32_t)max) n = (uint32_t)max - 1;
    if (fat_read_file(clus, n, buf) != 0) return -1;
    return (int)n;
}

int fs_write_text(const char *path, const char *data, uint32_t size) {
    if (ro_mode_active()) {
        ro_mode_block("写入文件 / write text");
        return FS_ERR_RO;
    }
    if (fs_ro_gate() != FS_OK) return FS_ERR_RO;   /* T-32 契约兜底 */
    if (!fs_ready || !path || !*path || !data) { fs_dbg2("[F0]",0); return -1; }
    if (size >= FS_DATA_MAX) return -1;          /* room for the NUL */
    {
        char abs[FS_PATH_MAX];
        if (abs_path(path, abs) == 0 && dev_under(abs)) return FS_ERR_RO;
    }
    fs_rcache_invalidate();
    fs_entry_t *f = fs_create_file(path);
    if (!f) return -1;
    int i;
    for (i = 0; i < (int)size; i++) f->data[i] = data[i];
    f->size = (uint16_t)size;
    f->data[size] = 0;
    return fs_save(f);
}

/* raw write of arbitrary-size data (no FS_DATA_MAX limit); skips if the
 * file already exists.  Used to install built-in .ce apps and docs. */
int fs_write_raw(const char *path, const char *data, uint32_t size) {
    if (ro_mode_active()) {
        ro_mode_block("写入文件 / write raw");
        return FS_ERR_RO;
    }
    if (fs_ro_gate() != FS_OK) return FS_ERR_RO;   /* T-32 契约兜底 */
    if (!fs_ready || !path || !*path || !data) { fs_dbg2("[F0]",0); return -1; }
    fs_rcache_invalidate();
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;

    int di = dev_match_node(abs);
    if (di >= 0) return dev_write(DEV_NODES[di].kind, data, size);
    if (dev_under(abs)) return FS_ERR_RO;   /* no new nodes under /dev */

    /* split parent path + leaf name */
    const char *leaf = abs;
    for (const char *q = abs; *q; q++) if (*q == '/') leaf = q + 1;
    if (!*leaf) { fs_dbg2("[F2]",0); return -1; }

    char parent[FS_PATH_MAX];
    int plen = (int)(leaf - abs);
    if (plen <= 0) { fs_dbg2("[F3]",0); return -1; }
    if (plen == 1) scpy(parent, "/");
    else {
        for (int i = 0; i < plen - 1; i++) parent[i] = abs[i];
        parent[plen - 1] = 0;
    }

    uint8_t n83[11];
    fat_dirent_t e;
    uint32_t pclus = resolve_path(parent, &e);
    if (!pclus) { fs_dbg2("[F4]",0); return -1; }
    if (!(e.attr & FAT_ATTR_DIR)) { fs_dbg2("[F5]",0); return -1; }
    if (fat_lookup_name(pclus, leaf, &e, n83) == 0) return 0;  /* already installed */

    if (fat_mkfile_name(pclus, leaf) != 0) return -1;
    if (fat_lookup_name(pclus, leaf, &e, n83) != 0) return -1;
    if (fat_write_file(e.cluster, data, size) != 0) return -1;
    return fat_update_entry(pclus, n83, e.cluster, size);
}

/* ---- v2.5: offset read / mode write / delete (big files) ---------------- */

int fs_read_at(const char *path, char *buf, int offset, int max) {
    /* read min(max, size-offset) bytes starting at `offset`; >=0 bytes,
     * 0 = offset past EOF, -1 = error.  Walks the FAT chain to the right
     * cluster so files larger than any single buffer can be read in
     * chunks. */
    if (!fs_ready || !buf || max < 1) return -1;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;
    int di = dev_match_node(abs);
    if (di >= 0) {
        if (offset < 0) offset = 0;
        return dev_read(DEV_NODES[di].kind, buf, max, (uint32_t)offset);
    }
#ifdef CATOS_BENCH
    uint64_t _t0 = perf_now();
#endif
    uint32_t clus = 0, size = 0;
    if (fs_resolve_file(path, &clus, &size) != 0) return -1;
#ifdef CATOS_BENCH
    perf_fs_resolve += perf_now() - _t0;
    uint64_t _tc = perf_now();
#endif
    if (offset < 0) offset = 0;
    if ((uint32_t)offset >= size) return 0;
    uint32_t n = size - (uint32_t)offset;
    if (n > (uint32_t)max) n = (uint32_t)max;
    uint32_t csz = fat_cluster_size();
    uint32_t skip = (uint32_t)offset / csz;
    uint32_t c = clus;
    for (uint32_t i = 0; i < skip; i++) {
        uint32_t nxt = fat_get(c);
        if (nxt < 2 || nxt >= 0x0FFFFFF0) return -1;
        c = nxt;
    }
#ifdef CATOS_BENCH
    perf_fs_chain += perf_now() - _tc;
#endif
    uint32_t within = (uint32_t)offset % csz;
    uint32_t got = 0;
    static uint8_t rbuf[FAT_CLUSTER_SZ_MAX];
    while (c >= 2 && c < 0x0FFFFFF0 && got < n) {
#ifdef CATOS_BENCH
        uint64_t _ta = perf_now();
#endif
        if (fat_read_cluster(c, rbuf) != 0) return -1;
#ifdef CATOS_BENCH
        perf_fs_ide += perf_now() - _ta;
        uint64_t _tb = perf_now();
#endif
        uint32_t take = csz - within; if (take > n - got) take = n - got;
        for (uint32_t i = 0; i < take; i++) buf[got + i] = (char)rbuf[within + i];
#ifdef CATOS_BENCH
        perf_fs_mem += perf_now() - _tb;
#endif
        got += take;
        within = 0;
        uint32_t nxt = fat_get(c);
        if (nxt == FAT_EOC || nxt < 2) break;
        c = nxt;
    }
#ifdef CATOS_BENCH
    perf_fs_count++;
#endif
    return (int)got;
}


int fs_write_raw_mode(const char *path, const char *data, uint32_t size, int mode) {
    if (ro_mode_active()) {
        ro_mode_block("写入文件 / write raw (mode)");
        return FS_ERR_RO;
    }
    /* v2.5 big-file write.  mode 0 = truncate-replace, 1 = append; the
     * file is created when absent.  Returns 0 ok / negative error. */
    if (fs_ro_gate() != FS_OK) return FS_ERR_RO;   /* T-32 契约兜底 */
    if (!fs_ready || !path || !*path || !data) { fs_dbg2("[F0]",0); return -1; }
    if (mode != 0 && mode != 1) { fs_dbg2("[F1]",0); return -1; }
    fs_rcache_invalidate();
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;

    int di = dev_match_node(abs);
    if (di >= 0) return dev_write(DEV_NODES[di].kind, data, size);
    if (dev_under(abs)) return FS_ERR_RO;   /* no new nodes under /dev */

    const char *leaf = abs;
    for (const char *q = abs; *q; q++) if (*q == '/') leaf = q + 1;
    if (!*leaf) { fs_dbg2("[F2]",0); return -1; }

    char parent[FS_PATH_MAX];
    int plen = (int)(leaf - abs);
    if (plen <= 0) { fs_dbg2("[F3]",0); return -1; }
    if (plen == 1) scpy(parent, "/");
    else {
        for (int i = 0; i < plen - 1; i++) parent[i] = abs[i];
        parent[plen - 1] = 0;
    }

    uint8_t n83[11];
    fat_dirent_t e;
    uint32_t pclus = resolve_path(parent, &e);
    if (!pclus) { fs_dbg2("[F4]",0); return -1; }
    if (!(e.attr & FAT_ATTR_DIR)) { fs_dbg2("[F5]",0); return -1; }
    if (fat_lookup_name(pclus, leaf, &e, n83) != 0) {
        if (fat_mkfile_name(pclus, leaf) != 0) { fs_dbg2("[F6]",0); return -1; }
        if (fat_lookup_name(pclus, leaf, &e, n83) != 0) { fs_dbg2("[F7]",0); return -1; }
    }
    fs_dbg2("[F8 c=", e.cluster); fs_dbg2("F9 sz=", e.size);
    if (mode == 1) {
        if (fat_append_file(e.cluster, e.size, data, size) != 0) { fs_dbg2("[F10]",e.cluster); return -1; }
    } else {
        if (fat_write_file(e.cluster, data, size) != 0) { fs_dbg2("[F11]",e.cluster); return -1; }
    }
    uint32_t new_size = (mode == 1) ? e.size + size : size;
    int ur = fat_update_entry(pclus, n83, e.cluster, new_size);
    fs_dbg2("[F12 u=", ur);
    return ur;
}


int fs_is_dir(const char *path) {
    if (!fs_ready || !path || !*path) return 0;
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return 0;
    if (dev_is_dir(abs)) return 1;
    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    return (clus && (e.attr & FAT_ATTR_DIR)) ? 1 : 0;
}

/* v2.24: remove an EMPTY directory.  The recursive emptier lives in the
 * shell (rm -r); the kernel API stays minimal and refuses anything that
 * still holds entries (besides the always-present "." / ".."). */
struct rmdir_ud { int count; };
static void rmdir_cb(const char *name, uint8_t attr,
                     uint32_t clus, uint32_t size, void *ud) {
    (void)attr; (void)clus; (void)size;
    struct rmdir_ud *u = (struct rmdir_ud *)ud;
    /* v2.50: count real entries only; skip the "." / ".." dots.  The old
     * condition required the name to be BOTH "." AND ".." at once, so the
     * count stayed 0 and non-empty directories passed the emptiness check
     * as if empty. */
    if (scmp(name, ".") != 0 && scmp(name, "..") != 0) u->count++;
}

static int fs_rmdir_impl(const char *path, int strict) {
    if (ro_mode_active()) {
        ro_mode_block("删除目录 / rmdir");
        return FS_ERR_RO;
    }
    if (fs_ro_gate() != FS_OK) return FS_ERR_RO;   /* T-32 契约兜底 */
    if (!fs_ready || !path || !*path) return -1;
    fs_rcache_invalidate();
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;
    if (dev_under(abs)) return FS_ERR_RO;   /* /dev is a virtual layer */
    const char *leaf = abs;
    for (const char *q = abs; *q; q++) if (*q == '/') leaf = q + 1;
    if (!*leaf) return -2;                    /* root: never deletable */
    char parent[FS_PATH_MAX];
    int plen = (int)(leaf - abs);
    if (plen == 1) scpy(parent, "/");
    else {
        for (int i = 0; i < plen - 1; i++) parent[i] = abs[i];
        parent[plen - 1] = 0;
    }
    fat_dirent_t e;
    uint32_t pclus = resolve_path(parent, &e);
    if (!pclus || !(e.attr & FAT_ATTR_DIR)) return -1;
    uint8_t n83[11];
    if (fat_lookup_name(pclus, leaf, &e, n83) != 0) return -1;
    if (!(e.attr & FAT_ATTR_DIR)) return -2;
    struct rmdir_ud u = { 0 };
    fat_list_dir(e.cluster, rmdir_cb, &u);
    if (strict && u.count) return -3;         /* still has entries */
    fat_free_chain(e.cluster);
    return fat_delete_name(pclus, leaf);
}

/* strict: refuse a non-empty directory (used by the `rmdir` shell command,
 * POSIX rmdir(2) semantics). */
int fs_rmdir(const char *path) { return fs_rmdir_impl(path, 1); }

/* v2.50: force variant for the shell's own recursive `rm -r` emptier.  The
 * caller has already walked and deleted every descendant post-order, so the
 * directory is expected empty; this skips the re-check.  The latent nested
 * delete-name reentrancy in the fat layer is tracked separately in the
 * kernel issue list; keeping this path identical to the pre-v2.50 behavior
 * avoids changing rm -r semantics in this batch. */
int fs_rmdir_force(const char *path) { return fs_rmdir_impl(path, 0); }

int fs_delete(const char *path) {
    if (ro_mode_active()) {
        ro_mode_block("删除文件 / delete file");
        return FS_ERR_RO;
    }
    /* remove a file: free its cluster chain and mark the directory entry
     * deleted.  Directories are not deletable through this API (v2.5). */
    if (fs_ro_gate() != FS_OK) return FS_ERR_RO;   /* T-32 契约兜底 */
    if (!fs_ready || !path || !*path) return -1;
    fs_rcache_invalidate();
    char abs[FS_PATH_MAX];
    if (abs_path(path, abs) != 0) return -1;
    if (dev_under(abs)) return FS_ERR_RO;   /* /dev is a virtual layer */

    const char *leaf = abs;
    for (const char *q = abs; *q; q++) if (*q == '/') leaf = q + 1;
    if (!*leaf) { fs_dbg2("[F2]",0); return -1; }

    char parent[FS_PATH_MAX];
    int plen = (int)(leaf - abs);
    if (plen <= 0) { fs_dbg2("[F3]",0); return -1; }
    if (plen == 1) scpy(parent, "/");
    else {
        for (int i = 0; i < plen - 1; i++) parent[i] = abs[i];
        parent[plen - 1] = 0;
    }

    uint8_t n83[11];
    fat_dirent_t e;
    uint32_t pclus = resolve_path(parent, &e);
    if (!pclus) { fs_dbg2("[F4]",0); return -1; }
    if (fat_lookup_name(pclus, leaf, &e, n83) != 0) return -1;
    if (e.attr & FAT_ATTR_DIR) return -1;
    fat_free_chain(e.cluster);
    return fat_delete_name(pclus, leaf);
}

/* ---------- P2: mount table (Linux-style bind of a partition) ---------- */

struct empty_ud { int count; };
static void empty_cb(const char *name, uint8_t attr,
                     uint32_t clus, uint32_t size, void *ud) {
    (void)attr; (void)clus; (void)size;
    struct empty_ud *u = (struct empty_ud *)ud;
    if (scmp(name, ".") && scmp(name, "..")) u->count++;
}

int fs_mount(const char *spec, const char *dir) {
    if (!fs_ready) return FS_ERR_NOENT;
    if (!spec || !*spec || !dir || !*dir) return FS_ERR_INVAL;

    int pi = part_lookup(spec);
    if (pi < 0) return FS_ERR_INVAL;
    const part_t *p = part_get(pi);
    if (p->extended) return -10;  /* EBR chains unsupported */
    if (!p->fat32)  return -10;

    char abs[FS_PATH_MAX];
    if (abs_path(dir, abs) != 0) return FS_ERR_INVAL;
    if (!scmp(abs, "/")) return FS_ERR_INVAL;    /* root is never a mountpoint */

    fat_dirent_t e;
    uint32_t clus = resolve_path(abs, &e);
    if (!clus) return FS_ERR_NOENT;
    if (!(e.attr & FAT_ATTR_DIR)) return FS_ERR_NOTDIR;
    if (mount_for(abs) >= 0) return FS_ERR_EXIST;

    struct empty_ud u = { 0 };
    fat_list_dir(clus, empty_cb, &u);
    if (u.count) return -13;                      /* target directory not empty */

    int mi = -1;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
        if (!g_mnt[i].used) { mi = i; break; }
    if (mi < 0) return -11;

    /* #142: refuse mounting the same partition a second time at another
     * point -- two volume slots over one LBA would keep diverging FAT caches.
     * The check covers the root volume slot 0 as well: re-binding the boot
     * partition under a second mount point is the same cache-divergence risk. */
    char dev[16];
    part_devname(p, dev, sizeof(dev));
    if (fat_volume_owns(p->drive, p->start)) return -15;

    int vol = -1;
    if (fat_mount_partition(p->drive, p->start, p->size, &vol) != 0)
        return -12;

    int n = 0;
    for (int j = 0; j < VFS_MAX_MOUNTS; j++) if (g_mnt[j].used) n++;
    g_mnt[mi].used = 1;
    g_mnt[mi].vol = vol;
    g_mnt[mi].letter = (char)(ROOT_LETTER + 1 + n);
    scpy(g_mnt[mi].mnt, abs);
    scpy(g_mnt[mi].dev, dev);

    fat_activate(0);                             /* back to the root volume */
    fs_rcache_invalidate();                      /* mount table changed: cached dirents may be shadowed */
    return FS_OK;
}

int fs_umount(const char *dir) {
    if (!fs_ready) return FS_ERR_NOENT;
    if (!dir || !*dir) return FS_ERR_INVAL;
    char abs[FS_PATH_MAX];
    if (abs_path(dir, abs) != 0) return FS_ERR_INVAL;

    int mi = -1;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
        if (g_mnt[i].used && !scmp(g_mnt[i].mnt, abs)) { mi = i; break; }
    if (mi < 0) return FS_ERR_NOENT;

    if (path_under(cwd_path, abs)) return -14;    /* cwd is inside: busy */

    if (fat_active_slot() == g_mnt[mi].vol) fat_activate(0);
    fat_release_slot(g_mnt[mi].vol);
    g_mnt[mi].used = 0;
    fs_rcache_invalidate();                      /* mount table changed */
    return FS_OK;
}

static void df_put_k(uint32_t k) {
    char b[12]; int n = 0;
    if (k == 0) b[n++] = '0';
    while (k > 0) { b[n++] = (char)('0' + k % 10); k /= 10; }
    for (int p = n; p < 7; p++) vga_putc(' ');
    while (n > 0) vga_putc(b[--n]);
    vga_write("K");
}

void fs_mount_list(void) {
    vga_write(trs("Filesystem  Mounted on\n", "文件系统    挂载在\n"));
    vga_write("hd0");
    for (int p = 3; p < 12; p++) vga_putc(' ');
    vga_write("/\n");
    for (int i = 0; i < VFS_MAX_MOUNTS; i++) {
        if (!g_mnt[i].used) continue;
        vga_write(g_mnt[i].dev);
        for (int p = slen(g_mnt[i].dev); p < 12; p++) vga_putc(' ');
        vga_write(g_mnt[i].mnt);
        vga_write("  (");
        vga_putc(g_mnt[i].letter);
        vga_write(":)\n");
    }
}

/* one df row for volume `vol` mounted at `mnt` (device `dev`) */
static void df_row(const char *dev, const char *mnt, int vol) {
    fat_activate(vol);
    uint32_t cs  = fat_cluster_size();
    uint32_t tot = fat_total_clusters();
    uint32_t fre = fat_free_clusters();
    uint32_t used = tot > fre ? tot - fre : 0;
    uint32_t tot_k = (uint32_t)(((uint64_t)tot * cs) / 1024);
    uint32_t use_k = (uint32_t)(((uint64_t)used * cs) / 1024);
    uint32_t fre_k = (uint32_t)(((uint64_t)fre * cs) / 1024);
    vga_write(dev);
    for (int p = slen(dev); p < 12; p++) vga_putc(' ');
    df_put_k(tot_k); vga_write("  ");
    df_put_k(use_k); vga_write("  ");
    df_put_k(fre_k); vga_write("  ");
    int pct = tot ? (int)(used * 100 / tot) : 0;
    char pc[4]; int pn = 0;
    if (pct == 0) pc[pn++] = '0';
    while (pct > 0) { pc[pn++] = (char)('0' + pct % 10); pct /= 10; }
    for (int p = pn; p < 3; p++) vga_putc(' ');
    while (pn > 0) vga_putc(pc[--pn]);
    vga_write("%  ");
    vga_write(mnt);
    vga_write("\n");
}

void fs_df(void) {
    if (!fs_ready) { vga_write(trs("df: no FAT32 volume\n", "df: 没有 FAT32 卷\n")); return; }
    vga_write(trs("Filesystem   total    used    free   use%  Mounted on\n", "文件系统      总量     已用     可用   使用率  挂载在\n"));
    df_row("hd0", "/", 0);
    for (int i = 0; i < VFS_MAX_MOUNTS; i++) {
        if (!g_mnt[i].used) continue;
        df_row(g_mnt[i].dev, g_mnt[i].mnt, g_mnt[i].vol);
    }
    fat_activate(0);
}
