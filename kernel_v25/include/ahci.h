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

#endif /* CATOS_AHCI_H */
