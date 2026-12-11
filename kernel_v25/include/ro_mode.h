#ifndef RO_MODE_H
#define RO_MODE_H

#include <stdint.h>

/*
 * Preview (read-only) session -- install-line.
 *
 * Contract: "看得见、点得动、留不下" -- every window opens, every control
 * responds, but nothing is written to the disk.  There is deliberately NO
 * RAM disk / temporary writable overlay: the user did not approve one, so
 * writes are refused, not redirected.
 *
 * Blocked surfaces (all four acceptance cases go through these):
 *   save document  -> fs_save / fs_write_text / fs_write_raw (fs.c gate)
 *   change setting -> cfg_set (cfg.c gate)
 *   install app    -> fs_write_raw in pkg_install_file + ce_install_builtins
 *   create user    -> user_store save via fs_write_text (gate) + useradd
 *
 * Enabled by: -D CATOS_PREVIEW_DEFAULT=1 at build time (the install
 * medium build), or the multiboot command line "preview=1" (GRUB menu),
 * and can be toggled at runtime with the `preview on|off` shell command.
 * "full=1" on the command line forces it off.  Default is OFF so the
 * existing ISO/GRUB regressions keep their writable behaviour.
 */

void ro_mode_init(void);
int  ro_mode_active(void);
void ro_mode_set(int on);

/* Refuse one write and tell the user, on serial and on the console.
 * `what` is a short bilingual label, e.g. "保存文档 / save document". */
void ro_mode_block(const char *what);

/* Explain, without pretending a write was attempted, why an action is not
 * available in this session (e.g. installing a .catpkg needs the installed
 * system).  Serial tag: `ROMODE:note <what>`. */
void ro_mode_notice(const char *what);

/* Account-family variant of ro_mode_notice(): useradd/userdel/passwd/chcaps
 * edit /etc/passwd, which only exists on the installed volume.  Saying
 * "write blocked, turn preview off and retry" would be wrong -- an ISO
 * session cannot keep accounts at all.  Serial tag:
 * `ROMODE:note account <what>`. */
void ro_mode_notice_account(const char *what);

/* Installer variant: a `.lnk` that points at the installer.  In preview the
 * installer must not run (it writes a whole disk, not one file), so the text
 * sends the user to the "安装 CatOS" boot entry instead of saying "blocked".
 * On an installed disk it says there is nothing to install.  Serial tags:
 * `ROMODE:note install <what>` + `INSTALL:preview-block` / `INSTALL:already`. */
void ro_mode_notice_install(const char *what);

/* Short text for status lines / banners (GUI). */
const char *ro_mode_banner(void);

#endif
