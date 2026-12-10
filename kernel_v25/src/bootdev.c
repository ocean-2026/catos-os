#include "bootdev.h"
#include "ata.h"
#include "vga.h"

extern void ser_write(const char *s);
extern void ser_putc(char c);

#define S2_BOOT_MAGIC   0x43415431u   /* "CAT1" -- stage2 passes this in EAX */
#define GRUB_MAGIC      0x2BADB002u   /* multiboot loader magic from GRUB    */
#define PARAM_BLOCK     0x00000500u   /* stage1's parameter block            */
#define PARAM_SIG       0x31425343u   /* "CSB1" (informational only)          */

typedef struct {
    uint32_t flags;
    uint32_t mem_lower, mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
} mb_head_t;

static int      g_dev = BOOT_DEV_UNKNOWN;
static uint32_t g_magic = 0;
static uint32_t g_param_ok = 0;
static const char *g_cmdline = "";

static int tok_is(const char *t, int tlen, const char *key, int klen) {
    if (tlen == klen) {
        for (int i = 0; i < klen; i++) if (t[i] != key[i]) return 0;
        return 1;
    }
    /* key=1 is the explicit form; key=0 / key=<other> is not a match */
    if (tlen == klen + 2) {
        for (int i = 0; i < klen; i++) if (t[i] != key[i]) return 0;
        return t[klen] == '=' && t[klen + 1] == '1';
    }
    return 0;
}

void bootdev_init(uint32_t mb_magic, uint32_t mb_info) {
    g_magic = mb_magic;
    g_dev = BOOT_DEV_UNKNOWN;

    if (mb_magic == S2_BOOT_MAGIC) {
        g_dev = BOOT_DEV_DISK_STAGE1;
        /* stage1 leaves its block at 0x0500; stage2 consumed it but did
         * not clear it, so the signature is still there as evidence. */
        g_param_ok = (*(volatile uint32_t *)PARAM_BLOCK == PARAM_SIG);
    } else if (mb_magic == GRUB_MAGIC) {
        g_dev = BOOT_DEV_ISO_GRUB;
    }

    if (mb_info) {
        mb_head_t *mi = (mb_head_t *)mb_info;
        if ((mi->flags & (1u << 2)) && mi->cmdline)
            g_cmdline = (const char *)(uintptr_t)mi->cmdline;
    }

    /* One line, greppable, before anything else in the kernel log.  The
     * IB: line is the T-33 install-boot gate's fixed-prefix marker: every
     * boot of the 4-step scenario must state which medium it came from. */
    ser_write("IB:boot=");
    ser_write(bootdev_name(g_dev));
    ser_write(" magic=0x");
    {
        static const char *hx = "0123456789abcdef";
        for (int sh = 28; sh >= 0; sh -= 4) ser_putc(hx[(g_magic >> sh) & 0xF]);
    }
    ser_write("\n");
    ser_write("BOOTDEV:");
    ser_write(bootdev_name(g_dev));
    ser_write(" magic=0x");
    {
        static const char *hex = "0123456789abcdef";
        for (int sh = 28; sh >= 0; sh -= 4) ser_putc(hex[(g_magic >> sh) & 0xF]);
    }
    if (g_dev == BOOT_DEV_DISK_STAGE1) {
        ser_write(" stage1_param=");
        ser_write(g_param_ok ? "ok" : "missing");
    }
    if (*g_cmdline) {
        ser_write(" cmdline=\"");
        ser_write(g_cmdline);
        ser_write("\"");
    }
    ser_write("\n");
}

int bootdev_get(void) { return g_dev; }

const char *bootdev_name(int dev) {
    switch (dev) {
    case BOOT_DEV_DISK_STAGE1: return "disk-stage1";
    case BOOT_DEV_ISO_GRUB:    return "iso-grub";
    default:                   return "unknown";
    }
}

const char *bootdev_cmdline(void) { return g_cmdline; }

int bootdev_flag(const char *key) {
    int klen = 0;
    const char *p = g_cmdline;
    while (key[klen]) klen++;
    if (!klen) return 0;
    while (*p) {
        while (*p == ' ') p++;
        const char *start = p;
        while (*p && *p != ' ') p++;
        if (tok_is(start, (int)(p - start), key, klen)) return 1;
    }
    return 0;
}

int bootdev_probe_mbr(void) {
    static uint8_t sec[512];
    int d = 0, found = 0;
    if (ata_drive_count() <= 0) return -1;
    for (d = 0; d < ata_drive_count() && d < ATA_DRIVES; d++) {
        if (ata_drive_sectors(d) == 0) continue;
        if (ata_read(d, 0, 1, sec) != 0) continue;
        int bits = 0;
        if (sec[510] == 0x55 && sec[511] == 0xAA) bits |= 1;
        if (sec[3] == 'C' && sec[4] == 'A' && sec[5] == 'T' &&
            sec[6] == 'S' && sec[7] == '1') bits |= 2;
        if (bits & 2) return bits;
        if (bits & 1) found |= bits;
    }
    return found;
}

static void emit_hex(uint32_t v) {
    static const char *hex = "0123456789abcdef";
    char b[9];
    int i;
    for (i = 0; i < 8; i++) b[i] = hex[(v >> (28 - i * 4)) & 0xF];
    b[8] = 0;
    vga_write("0x"); vga_write(b);
    ser_write("0x"); ser_write(b);
}

void bootdev_dump(void) {
    int p = bootdev_probe_mbr();
    vga_write("boot device (T-32): ");
    vga_write(bootdev_name(g_dev));
    vga_write("  loader magic=");
    emit_hex(g_magic);
    vga_write("\n  cmdline: ");
    vga_write(*g_cmdline ? g_cmdline : "(none)");
    vga_write("\n  mbr probe: ");
    if (p < 0) vga_write("no ATA drive");
    else {
        vga_write((p & 1) ? "0x55AA " : "no-55AA ");
        vga_write((p & 2) ? "CATS1-stage1 present" : "no stage1 fingerprint");
    }
    vga_write("\n");
    ser_write("BOOTDEV:probe ");
    ser_write(g_dev == BOOT_DEV_DISK_STAGE1 ? "disk" : "iso");
    ser_write(*g_cmdline ? " cmdline-present" : " cmdline-none");
    ser_write(p < 0 ? " mbr=none" : ((p & 2) ? " mbr=stage1" : ((p & 1) ? " mbr=other" : " mbr=blank")));
    ser_write("\n");
}
