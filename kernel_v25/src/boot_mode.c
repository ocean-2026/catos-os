/*
 * boot_mode.c -- 引导源判定 + 全局只读判定（T-32 预览模式线）。
 *
 * 契约（与 docs/developer/93-设计规格/kernel/预览模式-引导源与只读判定契约-2026-12-10.md
 * 保持一致，改判据两边一起改）：
 *   ISO 由 GRUB 传 catos.mode=preview；硬盘安装态由 loader 传 catos.mode=full。
 *   显式参数优先；没有参数时按 Multiboot boot_device 判：0x80..0x8F（第一块
 *   BIOS 硬盘）= FULL，CD/软盘/网络等 = PREVIEW（只读更安全）。非法参数按
 *   PREVIEW 处理（fail-safe：只读不会写坏介质）。
 *
 * 上游坑（a97096b 笔记）：命令行字符串在低内存，分配器可能覆盖，必须在内核
 * 入口最早期拷走；且 kernel.bin 自身含 "catos.mode=" 字面量，ISO 补丁不能拿
 * 全盘搜索做“已打”判断。本实现只在 boot_mode_init() 里读一次命令行并按值
 * 拷贝，不回读。
 */
#include "boot_mode.h"

#ifdef CATOS_HOST_TEST
/* 宿主单测：不链接内核串口，也不打印。 */
#define BM_SER_WRITE(s) ((void)(s))
#else
extern void ser_write(const char *s);
#define BM_SER_WRITE(s) ser_write(s)
#endif

static int  g_mode = BOOT_MODE_FULL;
static char g_reason[64] = "default:full";

/* ---------- tiny helpers (内核无 libc) ---------- */
static int bm_len(const char *s) { int n = 0; while (s && s[n]) n++; return n; }

static int bm_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *a == *b) { a++; b++; }
    return *a == 0 && *b == 0;
}

static void bm_copy(char *d, const char *s, int cap) {
    int i = 0;
    if (!d || cap < 1) return;
    while (s && s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static void bm_cat(char *d, const char *s, int cap) {
    int i = bm_len(d);
    while (s && *s && i < cap - 1) { d[i++] = *s++; }
    d[i] = 0;
}

static int bm_is_space(char c) { return c == ' ' || c == '\t'; }

/* 值脱敏：只留 [A-Za-z0-9._-]，其余换成 '_'，最长 16 字节，保证 reason
 * 里不会出现空格（探针按空白切字段）。 */
static void bm_sanitize(const char *v, char *out, int cap) {
    int i = 0;
    if (!out || cap < 2) return;
    while (v && *v && i < cap - 1 && i < 16) {
        char c = *v++;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')
            out[i++] = c;
        else
            out[i++] = '_';
    }
    out[i] = 0;
}

/* ---------- public ---------- */
int boot_mode(void) { return g_mode; }
int boot_mode_is_preview(void) { return g_mode == BOOT_MODE_PREVIEW; }
const char *boot_mode_name(void) {
    return g_mode == BOOT_MODE_PREVIEW ? "preview" : "full";
}
const char *boot_mode_reason(void) { return g_reason; }

int boot_mode_token(const char *cmdline, const char *key, char *val, int cap) {
    int klen;
    if (!cmdline || !key || !*key) return 0;
    klen = bm_len(key);
    const char *p = cmdline;
    while (*p) {
        while (*p && bm_is_space(*p)) p++;          /* 跳过前导空白 */
        const char *t = p;
        while (*p && !bm_is_space(*p)) p++;         /* 当前 token */
        int tlen = (int)(p - t);
        if (tlen > klen && t[klen] == '=' &&
            bm_len(key) == klen && tlen >= klen + 1) {
            int hit = 1;
            for (int i = 0; i < klen; i++) if (t[i] != key[i]) { hit = 0; break; }
            if (hit) {
                int n = 0;
                for (int i = klen + 1; i < tlen && n < cap - 1; i++)
                    val[n++] = t[i];
                val[n] = 0;
                return 1;
            }
        }
    }
    return 0;
}

int boot_mode_classify(uint32_t mb_magic, int has_cmdline, const char *cmdline,
                       int has_bootdev, uint32_t boot_device,
                       char *reason, int reason_cap) {
    char val[24];
    char san[20];

    if (reason && reason_cap > 0) reason[0] = 0;

    /* 1. 不是 Multiboot 加载：按硬盘安装态处理（自有 stage1/stage2 路径）。 */
    if (mb_magic != BOOT_MB1_MAGIC) {
        if (reason) bm_copy(reason, "no-mb-info", reason_cap);
        return BOOT_MODE_FULL;
    }

    /* 2/3. 显式参数优先。 */
    if (has_cmdline && cmdline && cmdline[0]) {
        if (boot_mode_token(cmdline, "catos.mode", val, (int)sizeof(val))) {
            if (bm_eq(val, "preview")) {
                if (reason) bm_copy(reason, "cmdline:catos.mode=preview", reason_cap);
                return BOOT_MODE_PREVIEW;
            }
            if (bm_eq(val, "full")) {
                if (reason) bm_copy(reason, "cmdline:catos.mode=full", reason_cap);
                return BOOT_MODE_FULL;
            }
            /* 非法值：只读兜底，绝不因为拼错就放开写盘。 */
            bm_sanitize(val, san, (int)sizeof(san));
            if (reason) {
                bm_copy(reason, "cmdline-invalid:", reason_cap);
                if (san[0]) bm_cat(reason, san, reason_cap);
            }
            return BOOT_MODE_PREVIEW;
        }
    }

    /* 4. 无参数：按 boot_device。0x80..0x8F = 第一块 BIOS 硬盘。 */
    if (has_bootdev) {
        char hex[12];
        static const char *digits = "0123456789abcdef";
        uint32_t v = boot_device & 0xFFu;
        hex[0] = '0'; hex[1] = 'x';
        hex[2] = digits[(v >> 4) & 0xF];
        hex[3] = digits[v & 0xF];
        hex[4] = 0;
        if (reason) {
            bm_copy(reason, "bootdev:", reason_cap);
            bm_cat(reason, hex, reason_cap);
        }
        if ((v & 0xF0u) == 0x80u) return BOOT_MODE_FULL;
        return BOOT_MODE_PREVIEW;   /* CD / 软盘 / 网络：只读 */
    }

    /* 5. Multiboot 有效但来源不明：只读兜底。 */
    if (reason) bm_copy(reason, "unknown-source", reason_cap);
    return BOOT_MODE_PREVIEW;
}

void boot_mode_init(uint32_t mb_magic, uint32_t mb_info) {
    int has_cmdline = 0, has_bootdev = 0;
    uint32_t boot_device = 0;
    char cmd[256];

    cmd[0] = 0;

    if (mb_magic == BOOT_MB1_MAGIC && mb_info >= 0x1000u && mb_info < 0x04000000u) {
        /* Multiboot 信息在低内存；paging_init 前恒等映射，直接读物理地址。 */
        volatile uint32_t *mi = (volatile uint32_t *)(uintptr_t)mb_info;
        uint32_t flags = mi[0];
        if (flags & BOOT_MB_FLAG_BOOTDEV) {
            has_bootdev = 1;
            boot_device = mi[BOOT_MB_OFF_BOOTDEV / 4];
        }
        if (flags & BOOT_MB_FLAG_CMDLINE) {
            uint32_t cp = mi[BOOT_MB_OFF_CMDLINE / 4];
            if (cp >= 0x1000u && cp < 0x04000000u) {
                /* 立刻拷走：低内存里 GRUB 放的字符串后续会被分配器覆盖。 */
                const char *s = (const char *)(uintptr_t)cp;
                int n = 0;
                while (n < (int)sizeof(cmd) - 1 && s[n]) {
                    cmd[n] = s[n];
                    n++;
                }
                cmd[n] = 0;
                has_cmdline = 1;
            }
        }
    }

    g_mode = boot_mode_classify(mb_magic, has_cmdline, cmd,
                                has_bootdev, boot_device,
                                g_reason, (int)sizeof(g_reason));

    /* 探针锚点：一行，空白分字段，脚本按 ^PREVIEW:mode= 匹配。 */
    BM_SER_WRITE("PREVIEW:mode=");
    BM_SER_WRITE(boot_mode_name());
    BM_SER_WRITE(" reason=");
    BM_SER_WRITE(g_reason);
    BM_SER_WRITE("\n");
}
