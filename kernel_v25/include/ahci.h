#ifndef CATOS_AHCI_H
#define CATOS_AHCI_H

#include <stdint.h>

/* Read-only AHCI (SATA) probe.
 *
 * This is deliberately NOT a block driver: it finds the controller, brings
 * one port up, issues IDENTIFY DEVICE and prints the model/capacity.  It
 * never registers a disk and never writes, so the ATA PIO boot path stays
 * exactly as it was.  Upstream CatOS-Next's SATA_SMP notes supply the
 * register offsets and start sequence this follows.
 *
 * Returns the number of controllers found (0 = none).
 */
int ahci_probe(void);
int ahci_ready(void);        /* 1 = at least one controller enumerated */

/* R17 shutdown: stop every discovered controller/port (clear PxCMD.ST,
 * wait CR=0, clear FRE, wait FR=0) and latch a global "stopped" flag.
 * Returns 1 when at least one controller was stopped, 0 when there was
 * no AHCI controller (`ahci=none`).  After this flag is set the probe
 * path refuses any new activity. */
int ahci_stop_all(void);
int ahci_is_stopped(void);

#endif /* CATOS_AHCI_H */
