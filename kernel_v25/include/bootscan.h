#ifndef CATOS_BOOTSCAN_H
#define CATOS_BOOTSCAN_H

#include <stdint.h>

/*
 * bootscan.h -- v2.91 boot-time CatOS install discovery.
 *
 * At boot the kernel enumerates the MBR partitions of every attached ATA
 * drive, probes each FAT32 volume, and marks it as a CatOS install when it
 * carries the setup marker (/etc/install.ok) -- a freshly installed system
 * that has not yet completed first-time setup is still listed.
 *
 * If exactly one install is found it is selected automatically; several
 * installs open a keyboard menu (Up/Down + Enter) so the user picks the
 * volume to boot.  The chosen (drive, LBA) becomes the root volume mounted
 * by fs_init/fat_probe.  No install falls back to the default boot volume.
 */

/* Run discovery.  Safe to call before fs_init.  Returns the number of
 * detected CatOS installs. */
int      bootscan_discovery(void);

/* Number of installs from the last discovery. */
int      bootscan_count(void);

/* Describe install `i`: label (device name, e.g. hd0p1), drive and
 * partition LBA.  out_drive / out_lba may be 0. */
void     bootscan_get(int i, char *label, int cap,
                      uint8_t *out_drive, uint32_t *out_lba);

/* Show the selection menu when more than one install is present, apply the
 * choice, and publish the selected (drive, LBA) for fat_probe.  A single
 * install is auto-selected; none leaves the default boot volume. */
void     bootscan_menu(void);

/* Publish the chosen boot volume (drive, LBA) for the root probe.  Returns
 * 1 when an explicit non-default volume was selected. */
int      bootscan_choice(uint8_t *drive, uint32_t *lba);

#endif /* CATOS_BOOTSCAN_H */
