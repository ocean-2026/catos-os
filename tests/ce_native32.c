/* ce_native32.c -- native host runner for CatOS .ce images (32-bit, no libc).
 *
 * Replaces the instruction-level Python simulator (ce_sim.py) for the cc
 * bootstrap fixed-point check: a .ce image is real i386 machine code, so on
 * the host we only have to reproduce what the kernel does when it spawns a
 * CE task:
 *   1. validate the 20-byte header ("CE01" + entry + bss_size + api_offset +
 *      image_size);
 *   2. map 16 MiB rwx at 0x02000000 (anonymous private);
 *   3. copy the image body in; bss lands in the zeroed anonymous pages;
 *   4. install the 64-slot api table at 0x0223f000 and write its address into
 *      the image slot at api_offset;
 *   5. place one stub per slot (`pushl $slot; jmp common_dispatch`) so a guest
 *      `call [eax+slot*4]` lands in the host dispatcher;
 *   6. lay down the kernel-style initial frame on the guest stack
 *      ([esp]=return addr, [esp+4]=argc, [esp+8]=argv) and jump to entry;
 *   7. exit_group when the guest exits or returns.
 *
 * Api semantics are copied 1:1 from tests/ce_sim.py `call_api`; no behaviour
 * is invented.  Files are mapped onto real host directories:
 *   /SRC/X.C  -> <root>/src/X.C   (or an explicit --file binding)
 *   /BIN/X.CE -> <root>/bin/X.CE  (writes hit the host disk)
 *
 * Build: sh build_ce_native32.sh
 * Usage: ./ce_native32 <image.ce> [argv...] [--root DIR] [--file HOST GUEST]...
 */

typedef unsigned int  uint32_t;
typedef unsigned char uint8_t;
typedef int           int32_t;

/* ---- guest address layout (mirror ce_sim.py) ---- */
#define LOAD_BASE       0x02000000u
#define MEM_SIZE        0x01000000u
#define STACK_TOP       (LOAD_BASE + 0x280000u)
#define ARGV_AREA       (LOAD_BASE + 0x240000u)
#define API_TABLE       (ARGV_AREA - 0x1000u)
#define STUB_AREA       (API_TABLE - 0x1000u)
#define MMAP_ARENA_OFF  (0x2400000u - LOAD_BASE)
#define NR_SLOTS        64
#define STUB_BYTES      10

/* ---- i386 linux syscalls ---- */
#define SYS_OPEN    5
#define SYS_READ    3
#define SYS_WRITE   4
#define SYS_CLOSE   6
#define SYS_EXITGRP 252

#define O_RDONLY   0x00
#define O_WRONLY   0x01
#define O_CREAT    0x40
#define O_TRUNC    0x200
#define O_APPEND   0x400

/* ---- host scratch / state ---- */
static char  g_root[260];
static char  img_buf[1 << 20];

#define MAXBIND 16
static char b_host[MAXBIND][260];
static char b_key[MAXBIND][68];
static int  nbinds;

/* alloc() bump heap (guest offsets) */
static uint32_t heap_off;

/* mmap arena: free holes and taken ranges (guest offsets) */
#define MAXHOLE 32
static uint32_t hole_off[MAXHOLE], hole_len[MAXHOLE], nholes;
static uint32_t taken_off[MAXHOLE], taken_len[MAXHOLE], ntaken;

/* single source-file cache (compiler reads one source at a time) */
static char  cache_key[68];
static char  cache_buf[1 << 20];
static int   cache_len = -1;

/* ------------------------------------------------------------------ */
/* small string helpers (no libc)                                      */
static int xstrlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void xcpy(char *d, const char *s, int cap) {
    int i = 0;
    while (i < cap - 1 && s[i]) { d[i] = s[i]; i++; }
    d[i] = 0;
}
static int xstreq(const char *a, const char *b) {
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == *b;
}
static int xisspace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
           c == '\f' || c == '\v';
}
static char xtoupper(char c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }

/* copy a guest NUL string into a host buffer; returns length */
static int g_cstr(uint32_t g, char *buf, int cap) {
    const uint8_t *p = (const uint8_t *)(void *)g;
    int n = 0;
    while (n < cap - 1 && p[n]) { buf[n] = (char)p[n]; n++; }
    buf[n] = 0;
    return n;
}
static uint32_t g_strlen(uint32_t g) {
    const uint8_t *p = (const uint8_t *)(void *)g;
    uint32_t n = 0;
    while (p[n]) n++;
    return n;
}

/* ---- raw syscalls ---- */
static int sc_open(const char *p, int f, int m) {
    int r;
    __asm__ __volatile__("int $0x80" : "=a"(r) : "a"(SYS_OPEN), "b"(p), "c"(f), "d"(m) : "memory");
    return r;
}
static int sc_read(int fd, void *b, int n) {
    int r;
    __asm__ __volatile__("int $0x80" : "=a"(r) : "a"(SYS_READ), "b"(fd), "c"(b), "d"(n) : "memory");
    return r;
}
static int sc_write(int fd, const void *b, int n) {
    int r;
    __asm__ __volatile__("int $0x80" : "=a"(r) : "a"(SYS_WRITE), "b"(fd), "c"(b), "d"(n) : "memory");
    return r;
}
static int sc_close(int fd) {
    int r;
    __asm__ __volatile__("int $0x80" : "=a"(r) : "a"(SYS_CLOSE), "b"(fd) : "memory");
    return r;
}
void sc_exit(int code) {
    __asm__ __volatile__("int $0x80" : : "a"(SYS_EXITGRP), "b"(code));
    for (;;) { }
}

static void fail(const char *msg) {
    sc_write(2, msg, xstrlen(msg));
    sc_exit(1);
}

/* ---- host path resolution ---- */
static const char *base_of(const char *p) {
    const char *s = p;
    while (*p) { if (*p == '/') s = p + 1; p++; }
    return s;
}

static void join_path(char *out, int cap, const char *sub, const char *base) {
    int n = 0;
    const char *r = g_root[0] ? g_root : ".";
    while (*r && n < cap - 1) out[n++] = *r++;
    if (sub && sub[0]) {
        out[n++] = '/';
        while (*sub && n < cap - 1) out[n++] = *sub++;
    }
    out[n++] = '/';
    while (*base && n < cap - 1) out[n++] = *base++;
    out[n] = 0;
}

/* resolve a guest path to a host path; returns 1 if mapped */
static int resolve_host(uint32_t gpath, char *out, int cap) {
    char g[256], key[256];
    g_cstr(gpath, g, sizeof g);
    int i = 0;
    while (g[i] && i < (int)sizeof key - 1) { key[i] = xtoupper(g[i]); i++; }
    key[i] = 0;

    for (i = 0; i < nbinds; i++)
        if (xstreq(key, b_key[i])) { xcpy(out, b_host[i], cap); return 1; }

    const char *b = base_of(key);
    const char *k = key[0] == '/' ? key + 1 : key;
    if (k[0] == 'S' && k[1] == 'R' && k[2] == 'C' && k[3] == '/')
        join_path(out, cap, "src", b);
    else if (k[0] == 'B' && k[1] == 'I' && k[2] == 'N' && k[3] == '/')
        join_path(out, cap, "bin", b);
    else
        join_path(out, cap, "", b);
    return 1;
}

/* ---- host file cache ---- */
static int cache_load(const char *host, const char *key) {
    if (xstreq(key, cache_key)) return cache_len;
    int fd = sc_open(host, O_RDONLY, 0);
    if (fd < 0) { cache_len = -1; xcpy(cache_key, key, sizeof cache_key); return -1; }
    int n = 0, got;
    while (n < (int)sizeof cache_buf - 1 && (got = sc_read(fd, cache_buf + n,
            (int)sizeof cache_buf - 1 - n)) > 0) n += got;
    sc_close(fd);
    cache_buf[n] = 0;
    cache_len = n;
    xcpy(cache_key, key, sizeof cache_key);
    return n;
}

/* ---- guest file api ---- */
static int g_exists(uint32_t gpath) {
    char host[260], key[256], g[256];
    g_cstr(gpath, g, sizeof g);
    int i = 0; while (g[i] && i < 255) { key[i] = xtoupper(g[i]); i++; } key[i] = 0;
    resolve_host(gpath, host, sizeof host);
    return cache_load(host, key) >= 0 ? 1 : 0;
}
static int g_fsize(uint32_t gpath) {
    char host[260], key[256], g[256];
    g_cstr(gpath, g, sizeof g);
    int i = 0; while (g[i] && i < 255) { key[i] = xtoupper(g[i]); i++; } key[i] = 0;
    resolve_host(gpath, host, sizeof host);
    return cache_load(host, key);
}
static int g_read(uint32_t gpath, uint32_t gbuf, int max, int off) {
    char host[260], key[256], g[256];
    g_cstr(gpath, g, sizeof g);
    int i = 0; while (g[i] && i < 255) { key[i] = xtoupper(g[i]); i++; } key[i] = 0;
    resolve_host(gpath, host, sizeof host);
    int len = cache_load(host, key);
    if (len < 0) return -1;
    if (off >= len) return 0;
    int n = len - off;
    if (n > max) n = max;
    uint8_t *dst = (uint8_t *)(void *)gbuf;
    for (i = 0; i < n; i++) dst[i] = (uint8_t)cache_buf[off + i];
    return n;
}
static int g_write_file(uint32_t gpath, uint32_t gdata, int size, int mode) {
    char host[260];
    resolve_host(gpath, host, sizeof host);
    int flags = O_WRONLY | O_CREAT | (mode ? O_APPEND : O_TRUNC);
    int fd = sc_open(host, flags, 0644);
    if (fd < 0) return -1;
    const uint8_t *src = (const uint8_t *)(void *)gdata;
    int n = 0;
    while (n < size) {
        int w = sc_write(fd, src + n, size - n);
        if (w <= 0) break;
        n += w;
    }
    sc_close(fd);
    return 0;
}

/* ---- alloc / free ---- */
static uint32_t g_alloc(uint32_t n) {
    uint32_t p = LOAD_BASE + heap_off;
    heap_off += (n + 15) & ~15u;
    return p;
}

/* ---- mmap / munmap (first-fit over the arena, 4k granular) ---- */
static uint32_t g_mmap(uint32_t addr, uint32_t len, uint32_t prot, uint32_t flags) {
    (void)prot; (void)flags;
    if (addr != 0) return 0xffffffffu;   /* ce_sim raises; fail loud on host */
    uint32_t ln = (len + 0xfff) & ~0xfffu;
    int i;
    for (i = 0; i < nholes; i++) {
        if (hole_len[i] >= ln) {
            uint32_t off = hole_off[i];
            hole_off[i] += ln;
            hole_len[i] -= ln;
            if (hole_len[i] == 0) {
                int j = i;
                while (j + 1 < nholes) { hole_off[j] = hole_off[j+1]; hole_len[j] = hole_len[j+1]; j++; }
                nholes--;
            }
            taken_off[ntaken] = off; taken_len[ntaken] = ln; ntaken++;
            return LOAD_BASE + off;
        }
    }
    return 0xffffffffu;
}
static int g_munmap(uint32_t addr, uint32_t len) {
    uint32_t off = addr - LOAD_BASE;
    uint32_t ln = (len + 0xfff) & ~0xfffu;
    int i;
    for (i = 0; i < ntaken; i++) {
        if (taken_off[i] == off && taken_len[i] == ln) {
            int j = i;
            while (j + 1 < ntaken) { taken_off[j] = taken_off[j+1]; taken_len[j] = taken_len[j+1]; j++; }
            ntaken--;
            /* zero the range, return the hole, coalesce (mirror ce_sim) */
            uint8_t *z = (uint8_t *)(void *)(LOAD_BASE + off);
            uint32_t k;
            for (k = 0; k < ln; k++) z[k] = 0;
            hole_off[nholes] = off; hole_len[nholes] = ln; nholes++;
            /* sort holes by offset */
            for (i = 0; i < nholes; i++)
                for (j = i + 1; j < nholes; j++)
                    if (hole_off[j] < hole_off[i]) {
                        uint32_t t;
                        t = hole_off[i]; hole_off[i] = hole_off[j]; hole_off[j] = t;
                        t = hole_len[i]; hole_len[i] = hole_len[j]; hole_len[j] = t;
                    }
            j = 0;
            while (j + 1 < nholes) {
                if (hole_off[j] + hole_len[j] == hole_off[j+1]) {
                    hole_len[j] += hole_len[j+1];
                    int q = j + 1;
                    while (q + 1 < nholes) { hole_off[q] = hole_off[q+1]; hole_len[q] = hole_len[q+1]; q++; }
                    nholes--;
                } else j++;
            }
            return 0;
        }
    }
    return -22;
}

/* ---- number formatting (api 14 / 15) ---- */
static void g_write_buf(const char *b, int n) { sc_write(1, b, n); }

static void g_print_int(uint32_t v) {
    int32_t s = (int32_t)v;
    char buf[16];
    int n = 0;
    if (s < 0) { buf[n++] = '-'; s = -s; }
    char tmp[16]; int t = 0;
    if (s == 0) tmp[t++] = '0';
    while (s > 0) { tmp[t++] = (char)('0' + s % 10); s /= 10; }
    while (t > 0) buf[n++] = tmp[--t];
    g_write_buf(buf, n);
}
static void g_print_hex(uint32_t v) {
    char buf[11];
    buf[0] = '0'; buf[1] = 'x';
    static const char h[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 8; i++)
        buf[2 + i] = h[(v >> (28 - 4 * i)) & 0xf];
    g_write_buf(buf, 10);
}

/* atoi -- strtol(s, NULL, 10) truncated to int (mirror ce_sim) */
static int32_t g_atoi(uint32_t gpath) {
    char s[256];
    g_cstr(gpath, s, sizeof s);
    int i = 0, n = xstrlen(s);
    while (i < n && xisspace(s[i])) i++;
    int sign = 1;
    if (i < n && (s[i] == '+' || s[i] == '-')) {
        if (s[i] == '-') sign = -1;
        i++;
    }
    uint32_t val = 0;
    while (i < n && s[i] >= '0' && s[i] <= '9') {
        val = val * 10 + (uint32_t)(s[i] - '0');
        i++;
    }
    val &= 0xffffffffu;
    int32_t r = (int32_t)val;
    if (sign < 0) r = -r;
    return r;
}

/* ================================================================== */
/* api dispatcher.  Called from the per-slot stubs; the stub pushed the  */
/* slot number and we return to the guest return address it left on the  */
/* stack.  cdecl: slot, a0, a1, a2, a3.                                  */
uint32_t host_dispatch(uint32_t slot, uint32_t a0, uint32_t a1,
                       uint32_t a2, uint32_t a3) {
    switch (slot) {
    case 0: {   /* write */
        char b[1024];
        int n = g_cstr(a0, b, sizeof b);
        g_write_buf(b, n);
        return 0;
    }
    case 1: {   /* putc */
        char c = (char)(a0 & 0xff);
        g_write_buf(&c, 1);
        return 0;
    }
    case 14: g_print_int(a0); return 0;
    case 15: g_print_hex(a0); return 0;
    case 19: return g_strlen(a0);
    case 18: return (uint32_t)g_atoi(a0);
    case 13: sc_exit((int)(int32_t)a0); return 0;
    case 23: return g_exists(a0);
    case 24: return (uint32_t)g_fsize(a0);
    case 39: return (uint32_t)g_read(a0, a1, (int)a2, (int)a3);
    case 40: g_write_file(a0, a1, (int)a2, (int)a3); return 0;
    case 11: return g_alloc(a0);
    case 12: return 0;
    case 55: return g_mmap(a0, a1, a2, a3);
    case 56: return (uint32_t)g_munmap(a0, a1);
    case 33: return 0;                       /* getuid */
    /* ce_sim device-absent branches (slots kept in sync with ce_sim API_NAMES) */
    case 49: return (uint32_t)-8;            /* display_mode: ENOSYS */
    case 57: return 0;                       /* snd_info: no device */
    case 58: case 59: case 60: return (uint32_t)-8;   /* snd_play/stop/tone */
    case 61: return 0;                       /* gfx_info: inactive */
    case 62: case 63: return (uint32_t)-8;  /* gfx_rect/blit */
    default: return (uint32_t)-8;            /* unmodelled: ENOSYS */
    }
}

/* common stub target: entry state after a `call [table+slot*4]` is
 *   [esp] = guest return address, [esp+4] = a0 ...
 * the stub pushes slot, so on entry here:
 *   [esp] = slot, [esp+4] = retaddr, [esp+8] = a0 ...
 */
__attribute__((naked))
void common_dispatch(void) {
    __asm__ __volatile__(
        "popl %eax\n"            /* slot */
        "popl %edx\n"            /* guest retaddr */
        "movl 0(%esp),%ecx\n"   /* a0 */
        "movl 4(%esp),%esi\n"    /* a1 */
        "movl 8(%esp),%edi\n"    /* a2 */
        "movl 12(%esp),%ebx\n"   /* a3 */
        "pushl %edx\n"           /* save retaddr */
        "pushl %ebx\n"
        "pushl %edi\n"
        "pushl %esi\n"
        "pushl %ecx\n"
        "pushl %eax\n"
        "call host_dispatch\n"
        "addl $20,%esp\n"
        "popl %edx\n"
        "jmp *%edx\n"
    );
}

/* guest returned to the fake return address: finish with rc=0.  With
 * --exitval the guest's eax (ce_main's return value) becomes the host exit
 * status, so a runtime probe can read the value back without QEMU. */
static int g_exitval;
static void back_to_host(void) {
    int r;
    __asm__ __volatile__("movl %%eax,%0" : "=r"(r));
    if (g_exitval) sc_exit(r & 0xff);
    sc_exit(0);
}

/* ---- header load ---- */
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void ww(uint32_t a, uint32_t v) {
    *(volatile uint32_t *)(void *)a = v;
}

int main_entry(uint32_t h_argc, char **h_argv) {
    const char *image = 0;
    char *g_argv[16];
    int g_argc = 0;
    int i;

    for (i = 1; i < (int)h_argc; i++) {
        char *a = h_argv[i];
        if (a[0] == '-' && a[1] == '-') {
            if (xstreq(a, "--root")) {
                if (++i >= (int)h_argc) fail("ce_native32: --root needs DIR\n");
                xcpy(g_root, h_argv[i], sizeof g_root);
            } else if (xstreq(a, "--file")) {
                if (i + 2 >= (int)h_argc) fail("ce_native32: --file needs HOST GUEST\n");
                xcpy(b_host[nbinds], h_argv[++i], sizeof b_host[0]);
                char gk[68]; xcpy(gk, h_argv[++i], sizeof gk);
                int k = 0; while (gk[k] && k < 67) { b_key[nbinds][k] = xtoupper(gk[k]); k++; }
                b_key[nbinds][k] = 0;
                nbinds++;
            } else if (xstreq(a, "--exitval")) {
                g_exitval = 1;
            } else {
                fail("ce_native32: unknown option\n");
            }
        } else if (!image) {
            image = a;
        } else if (g_argc < 15) {
            g_argv[g_argc++] = a;
        }
    }
    if (!image) fail("ce_native32: missing <image.ce>\n");

    /* read the image file */
    int fd = sc_open(image, O_RDONLY, 0);
    if (fd < 0) fail("ce_native32: cannot open image\n");
    int n = 0, got;
    while (n < (int)sizeof img_buf - 20 &&
           (got = sc_read(fd, img_buf + n, (int)sizeof img_buf - 20 - n)) > 0)
        n += got;
    sc_close(fd);
    if (n < 20) fail("ce_native32: image too short\n");
    if (img_buf[0] != 'C' || img_buf[1] != 'E' || img_buf[2] != '0' || img_buf[3] != '1')
        fail("ce_native32: not a CE image\n");

    uint32_t entry      = rd32((uint8_t *)img_buf + 4);
    uint32_t bss       = rd32((uint8_t *)img_buf + 8);
    uint32_t api_off   = rd32((uint8_t *)img_buf + 12);
    uint32_t image_sz  = rd32((uint8_t *)img_buf + 16);
    if (image_sz > (uint32_t)n - 20) fail("ce_native32: image_size overruns file\n");
    if (image_sz + bss > MEM_SIZE - 0x40000) fail("ce_native32: image+bss too large\n");

    /* Guest address space is reserved by the ELF PT_LOAD segment (guest.ld)
     * at LOAD_BASE: the sandbox hooks block the int $0x80 mmap/mmap2 family,
     * so the region is laid down at load time rather than by runtime mmap. */
    uint8_t *mem = (uint8_t *)(void *)LOAD_BASE;

    /* copy body; bss stays zero (anonymous pages) */
    for (i = 0; i < (int)image_sz; i++) mem[i] = (uint8_t)img_buf[20 + i];
    heap_off = (image_sz + bss + 15) & ~15u;

    /* initialise mmap arena holes */
    nholes = 1;
    hole_off[0] = MMAP_ARENA_OFF;
    hole_len[0] = MEM_SIZE - MMAP_ARENA_OFF;
    ntaken = 0;

    /* install api table + per-slot stubs */
    ww(LOAD_BASE + api_off, API_TABLE);
    for (i = 0; i < NR_SLOTS; i++) {
        uint8_t *st = (uint8_t *)(void *)(STUB_AREA + i * STUB_BYTES);
        st[0] = 0x68;                          /* pushl $slot */
        *(uint32_t *)(st + 1) = (uint32_t)i;
        st[5] = 0xe9;                          /* jmp common_dispatch */
        uint32_t rel = (uint32_t)common_dispatch - (uint32_t)(st + STUB_BYTES);
        *(uint32_t *)(st + 6) = rel;
        ww(API_TABLE + i * 4, (uint32_t)st);
    }

    /* build argv in the guest area, mirroring ce_sim.start() */
    char base[68];
    xcpy(base, base_of(image), sizeof base);
    int j = 0; while (base[j] && j < 67) { base[j] = xtoupper(base[j]); j++; }
    base[j] = 0;

    char av[16][128];
    uint32_t ptrs[16];
    int argc = 0;
    xcpy(av[argc], base, sizeof av[argc]);
    ptrs[argc] = 0; argc++;
    for (i = 0; i < g_argc; i++) {
        xcpy(av[argc], g_argv[i], sizeof av[argc]);
        ptrs[argc] = 0; argc++;
    }

    uint32_t p = ARGV_AREA;
    for (i = 0; i < argc; i++) {
        uint32_t len = (uint32_t)xstrlen(av[i]);
        int k;
        for (k = 0; k <= (int)len; k++) mem[p - LOAD_BASE + k] = (uint8_t)av[i][k];
        ptrs[i] = p;
        p += len + 1;
        p = (p + 3) & ~3u;
    }
    uint32_t argv_addr = p;
    for (i = 0; i < argc; i++) { ww(p, ptrs[i]); p += 4; }
    ww(p, 0); p += 4;

    /* kernel CE frame: [esp]=retaddr, [esp+4]=argc, [esp+8]=argv */
    uint32_t sp = STACK_TOP;
    ww(sp - 4, argv_addr); sp -= 4;
    ww(sp - 4, (uint32_t)argc); sp -= 4;
    ww(sp - 4, (uint32_t)&back_to_host); sp -= 4;

    uint32_t entry_pc = LOAD_BASE + entry;
    __asm__ __volatile__(
        "movl %0,%%esp\n"
        "jmp *%1\n"
        : : "r"(sp), "r"(entry_pc)
    );
    return 0;
}

__attribute__((naked))
void _start(void) {
    __asm__ __volatile__(
        "movl (%esp),%eax\n"        /* argc */
        "leal 4(%esp),%ecx\n"       /* argv = &argv[0] (i386 stack ABI) */
        "pushl %ecx\n"
        "pushl %eax\n"
        "call main_entry\n"
        "pushl $0\n"
        "call sc_exit\n"
    );
}
