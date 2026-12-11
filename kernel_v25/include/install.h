#ifndef INSTALL_H
#define INSTALL_H

/* T-31 install-line: runtime installer.
 *
 * Flow (see src/install.c):
 *   1. enumerate ATA slots, reject the install media / zero-size /
 *      read-only devices, pick one writable target hard disk,
 *   2. mkfs the target FAT32 volume (fat_mkfs_drive),
 *   3. seed /bin, /etc, fonts, drivers (ce_install_builtins + pkg repo),
 *   4. write stage1 -> MBR sector 0, stage2 -> reserved area LBA 9,
 *      the running kernel image -> /boot/KERNEL.BIN,
 *   5. ONLY after stage1, stage2 and the kernel image are all verified
 *      durable, write /etc/install.ok.
 *
 * A half-install (partition written, boot code not written) is reported
 * as a failure and rolled back to the uninstalled state: the MBR boot
 * code area and the reserved stage2 area are wiped, and install.ok is
 * never written.  The installer never reports success without that file.
 */

enum {
    INST_OK = 0,
    INST_ERR_NODRIVE,      /* no writable hard disk attached */
    INST_ERR_TARGET_RO,    /* target is read-only / zero capacity */
    INST_ERR_MKFS,         /* FAT32 format failed */
    INST_ERR_SEED,         /* seeding builtins / package repo failed */
    INST_ERR_BOOT_STAGE1,  /* stage1 MBR write/verify failed */
    INST_ERR_BOOT_STAGE2,  /* stage2 reserved-area write/verify failed */
    INST_ERR_KERNEL,       /* kernel image write/verify failed */
    INST_ERR_VERIFY,       /* post-write verification mismatch */
};

int         install_run(void);
const char *install_strerror(int code);
/* install-firstboot-1211: 向导选定的界面语言（"zh"/"en"），装盘时写入目标盘 /etc/lang。 */
void        install_set_lang(const char *code);

#endif
