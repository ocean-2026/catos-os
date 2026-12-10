#ifndef BOOTDEV_H
#define BOOTDEV_H

#include <stdint.h>

/*
 * T-32: "where did I boot from?" -- a distinction the kernel never had.
 *
 * The ISO path is GRUB with the multiboot magic in EAX; the disk path is
 * our own stage1/stage2, which passes a *different* magic and a stage2
 * parameter block.  Two independent signals are recorded:
 *
 *   1. loader magic (authoritative):
 *        0x2BADB002  -> GRUB El Torito (ISO) boot
 *        0x43415431  -> CatOS stage2 "CAT1" (disk stage1 boot)
 *   2. on-disk fingerprint (corroborating, probed on demand):
 *        sector 0 == 0x55AA and "CATS1" at offset 3 -> stage1 is present
 *
 * The magic is the decision (a loader cannot fake it by accident); the
 * fingerprint exists so a user/诊断 can see whether the disk *is* a
 * CatOS boot disk even when the machine booted from the ISO.
 */

#define BOOT_DEV_UNKNOWN     0
#define BOOT_DEV_DISK_STAGE1 1
#define BOOT_DEV_ISO_GRUB    2

void bootdev_init(uint32_t mb_magic, uint32_t mb_info);
int  bootdev_get(void);
const char *bootdev_name(int dev);

/* Multiboot command line, "" when the loader passed none. */
const char *bootdev_cmdline(void);
/* 1 when the command line contains `key` or `key=1`; 0 otherwise. */
int  bootdev_flag(const char *key);

/* Probe LBA 0 through the ATA driver: bit0 = 0x55AA signature,
 * bit1 = "CATS1" stage1 fingerprint at offset 3.  Returns -1 when no
 * drive answered.  Safe to call any time after ata_scan(). */
int  bootdev_probe_mbr(void);

/* Print the full judgement (magic, cmdline, fingerprint) to serial and
 * the console.  Used by the `bootdev` shell command. */
void bootdev_dump(void);

#endif
