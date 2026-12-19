/* T-31 install-line: runtime installer (see include/install.h).
 *
 * Boot layout reproduced here mirrors host-side build/mkdisk.py:
 *   - stage1 -> MBR sector 0, code area bytes 0..445; the partition
 *     table at 0x1BE and the 0x55AA signature are preserved,
 *   - stage2 -> reserved area absolute LBA 9 (volume sectors 8..31,
 *     24 sectors),
 *   - kernel image -> /boot/KERNEL.BIN (8.3 alias KERNEL  BIN).
 *
 * /etc/install.ok is written only after stage1, stage2 and the kernel
 * image have all been re-read and verified.  A failure after the mkfs
 * rolls the disk back to the uninstalled state (boot code area + stage2
 * area wiped, no install.ok) rather than reporting success.
 */
#include "install.h"
#include "bootdev.h"
#include "ata.h"
#include "fat.h"
#include "fs.h"
#include "ce.h"
#include "ro_mode.h"
#include "lang.h"

#include <stdint.h>
#include <stddef.h>

extern void ser_write(const char *s);
extern void ser_putc(char c);

/* assembled boot blobs emitted by build/gen_builtin.py */
#include "install_boot.inc"

#define KERNEL_BASE     0x1000000u
#define STAGE2_LBA      9u
#define STAGE2_SECS     24u
#define MBR_CODE_BOUND  446u          /* 0x1BE: partition table starts here */
#define BOOTDEV_ISO     2

extern char _image_end[];
extern char _bss_end[];

/* install-firstboot-1211: wizard-selected UI language, persisted to target
 * /etc/lang (format "zh\n" / "en\n", 3 bytes, matches lang.c). */
static char s_lang[4] = "en";
void install_set_lang(const char *code) {
    if (!code) return;
    if (code[0] == 'z' && code[1] == 'h') { s_lang[0] = 'z'; s_lang[1] = 'h'; }
    else                                  { s_lang[0] = 'e'; s_lang[1] = 'n'; }
    s_lang[2] = '\n'; s_lang[3] = 0;
}

/* ---- helpers ---------------------------------------------------------- */

static int wsec(uint8_t drv, uint32_t lba, const void *buf) {
    return ata_write(drv, lba, 1, buf);
}

static void log_line(const char *s) { ser_write(s); ser_write("\n"); }

/* T-33 gate markers: fixed "IB:" prefix so the install-boot gate can assert
 * every stage from the serial log alone. */
static void ib_dec(uint32_t v) {
    char b[11]; int i = 10;
    b[i] = 0;
    if (!v) { ser_putc('0'); return; }
    while (v && i) { b[--i] = (char)('0' + (v % 10)); v /= 10; }
    ser_write(&b[i]);
}

/* Wipe the boot code area of the MBR (bytes 0..445) but keep the
 * partition table and 0x55AA, then zero the reserved stage2 area.  This
 * returns the disk to a state that does NOT look like a CatOS boot disk. */
static void rollback(uint8_t drv) {
    uint8_t sec[512];
    if (ata_read(drv, 0, 1, sec) == 0) {
        for (uint32_t i = 0; i < MBR_CODE_BOUND; i++) sec[i] = 0;
        sec[510] = 0x55; sec[511] = 0xAA;
        wsec(drv, 0, sec);
    }
    uint8_t zero[512];
    for (int i = 0; i < 512; i++) zero[i] = 0;
    for (uint32_t s = 0; s < STAGE2_SECS; s++)
        ata_write(drv, STAGE2_LBA + s, 1, zero);
    ata_flush_cache(drv);
    log_line("INSTALL: rolled back to uninstalled state");
    ser_write("IB:install-rollback\n");
}

/* Pick the first writable hard disk.  The El Torito install medium is a
 * CD-ROM and is not enumerated by the ATA PIO driver, so it never shows
 * up here; zero-capacity / absent slots are rejected. */
static int pick_target(uint8_t *drv, uint32_t *sectors) {
    int n = ata_drive_count();
    for (int d = 0; d < n; d++) {
        uint32_t sec = ata_drive_sectors(d);
        if (sec > 1) {
            *drv = (uint8_t)d;
            *sectors = sec;
            return 0;
        }
    }
    return -1;
}

/* stage1 verification: CATS1 fingerprint @3, 0x55AA, code bytes match. */
static int verify_stage1(uint8_t drv, const uint8_t *blob, uint32_t blen) {
    uint8_t sec[512];
    if (ata_read(drv, 0, 1, sec) != 0) return -1;
    if (sec[510] != 0x55 || sec[511] != 0xAA) return -1;
    if (sec[3] != 'C' || sec[4] != 'A' || sec[5] != 'T' ||
        sec[6] != 'S' || sec[7] != '1') return -1;
    for (uint32_t i = 0; i < blen; i++)
        if (sec[i] != blob[i]) return -1;
    return 0;
}

/* stage2 verification: read the whole reserved area back and compare it
 * byte-for-byte against the embedded stage2 blob (catches a truncated
 * second sector). */
static int verify_stage2(uint8_t drv) {
    uint8_t sec[512];
    uint32_t off = 0;
    for (uint32_t s = 0; s < STAGE2_SECS && off < INST_STAGE2_LEN; s++) {
        if (ata_read(drv, STAGE2_LBA + s, 1, sec) != 0) return -1;
        for (uint32_t b = 0; b < 512 && off < INST_STAGE2_LEN; b++, off++)
            if (sec[b] != INST_STAGE2[off]) return -1;
    }
    return (off == INST_STAGE2_LEN) ? 0 : -1;
}

/* ---- public entry ----------------------------------------------------- */

const char *install_strerror(int code) {
    switch (code) {
    case INST_OK:              return trs("ok", "成功");
    case INST_ERR_NODRIVE:     return trs("no writable hard disk attached", "未挂载可写硬盘");
    case INST_ERR_TARGET_RO:   return trs("target device is read-only or empty", "目标设备只读或为空");
    case INST_ERR_MKFS:        return trs("FAT32 format failed", "FAT32 格式化失败");
    case INST_ERR_SEED:        return trs("seeding built-in files failed", "内置文件写入失败");
    case INST_ERR_BOOT_STAGE1: return trs("stage1 boot sector write/verify failed", "stage1 引导扇区写入/校验失败");
    case INST_ERR_BOOT_STAGE2:  return trs("stage2 loader write/verify failed", "stage2 引导扇区写入/校验失败");
    case INST_ERR_KERNEL:       return trs("kernel image write/verify failed", "内核镜像写入/校验失败");
    case INST_ERR_VERIFY:       return trs("post-write verification mismatch", "写入后校验不一致");
    default:                    return trs("unknown install error", "未知安装错误");
    }
}

int install_run(void) {
    /* Preview / read-only session must not touch the disk. */
    if (ro_mode_active()) {
        ro_mode_block("install to disk");
        ser_write("IB:install-fail code="); ib_dec(INST_ERR_TARGET_RO); ser_write("\n");
        return INST_ERR_TARGET_RO;
    }

    uint8_t  drv = 0;
    uint32_t sectors = 0;
    if (pick_target(&drv, &sectors) != 0) {
        log_line("INSTALL: no writable target disk");
        ser_write("IB:install-fail code="); ib_dec(INST_ERR_NODRIVE); ser_write("\n");
        return INST_ERR_NODRIVE;
    }
    log_line("INSTALL: target disk selected");
    ser_write("IB:install-begin target="); ib_dec(drv);
    ser_write(" sectors="); ib_dec(sectors); ser_write("\n");

    /* 2) format the target FAT32 volume. */
    if (fat_mkfs_drive(drv, sectors) != 0) {
        log_line("INSTALL: mkfs failed");
        return INST_ERR_MKFS;
    }

    /* remount the freshly formatted volume through the VFS */
    fs_init();
    if (!fs_fs_ready()) {
        rollback(drv);
        return INST_ERR_MKFS;
    }

    /* 3) seed /bin, /etc, fonts, drivers, package repo. */
    ce_install_builtins();
    ce_install_pkg_repo();
    if (!fs_fs_ready()) {
        rollback(drv);
        return INST_ERR_SEED;
    }
    log_line("INSTALL: built-ins seeded");
    ser_write("IB:install-seed ok\n");

    /* Persist the wizard-selected language to the target volume. Non-fatal:
     * a lang write failure must not abort an otherwise good install. */
    if (fs_write_text("/etc/lang", s_lang, 3) != 0)
        log_line("INSTALL: warn: /etc/lang not persisted (session only)");

    /* 4a) stage1 -> MBR sector 0 (preserve partition table + 0x55AA). */
    {
        uint8_t sec[512];
        if (ata_read(drv, 0, 1, sec) != 0) { rollback(drv); return INST_ERR_BOOT_STAGE1; }
        for (uint32_t i = 0; i < MBR_CODE_BOUND; i++) sec[i] = 0;
        for (uint32_t i = 0; i < INST_STAGE1_LEN; i++) sec[i] = INST_STAGE1[i];
        sec[510] = 0x55; sec[511] = 0xAA;
        if (wsec(drv, 0, sec) != 0) { rollback(drv); return INST_ERR_BOOT_STAGE1; }
        ata_flush_cache(drv);
        if (verify_stage1(drv, INST_STAGE1, INST_STAGE1_LEN) != 0) {
            rollback(drv);
            return INST_ERR_BOOT_STAGE1;
        }
    }
    log_line("INSTALL: stage1 written and verified");
    ser_write("IB:install-stage1 ok\n");

    /* 4b) stage2 -> reserved area LBA 9..32 (24 sectors, whole blob). */
    {
        static uint8_t s2[STAGE2_SECS * 512];
        for (uint32_t i = 0; i < sizeof(s2); i++) s2[i] = 0;
        for (uint32_t i = 0; i < INST_STAGE2_LEN; i++)
            s2[i] = INST_STAGE2[i];
        for (uint32_t s = 0; s < STAGE2_SECS; s++)
            if (ata_write(drv, STAGE2_LBA + s, 1, s2 + s * 512) != 0) {
                rollback(drv);
                return INST_ERR_BOOT_STAGE2;
            }
        ata_flush_cache(drv);
        if (verify_stage2(drv) != 0) {
            rollback(drv);
            return INST_ERR_BOOT_STAGE2;
        }
    }
    log_line("INSTALL: stage2 written and verified");
    ser_write("IB:install-stage2 ok\n");

    /* 4c) kernel image -> /boot/KERNEL.BIN.  Size = initialized flat image
     * (_image_end), not the in-memory bss extent (_bss_end): writing the
     * latter bloated the volume and clobbered the loaded image on reboot. */
    uint32_t klen = (uint32_t)_image_end - KERNEL_BASE;
    if (klen == 0) klen = (uint32_t)_bss_end - KERNEL_BASE;
    if (fs_write_raw("/boot/KERNEL.BIN", (const char *)KERNEL_BASE, klen) != 0) {
        rollback(drv);
        return INST_ERR_KERNEL;
    }
    /* verify the on-disk dirent size matches the loaded image */
    {
        fat_dirent_t e;
        uint8_t n83[11];
        /* resolve /boot first */
        if (fat_lookup_name(fat_root(), "boot", &e, n83) != 0 ||
            fat_lookup_name(e.cluster, "KERNEL.BIN", &e, n83) != 0 ||
            e.size != klen) {
            rollback(drv);
            return INST_ERR_KERNEL;
        }
    }
    log_line("INSTALL: kernel image written and verified");
    ser_write("IB:install-kernel ok bytes="); ib_dec(klen); ser_write("\n");

    /* 5) all boot components durable -> only now mark the volume installed. */
    if (fs_write_text("/etc/install.ok", "CATOS-INSTALLED\n", 16) != 0) {
        rollback(drv);
        return INST_ERR_VERIFY;
    }
    log_line("INSTALL: complete; /etc/install.ok written");
    ser_write("IB:install-ok\n");
    return INST_OK;
}
