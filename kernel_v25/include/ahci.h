#ifndef CATOS_AHCI_H
#define CATOS_AHCI_H

#include <stdint.h>

/* AHCI (SATA) probe + block-backend skeleton.
 *
 * The probe path finds the controller, brings a port up, issues IDENTIFY
 * DEVICE and records the model/capacity.  It deliberately still does NOT
 * register a block device: the FAT/block path keeps using the ATA PIO
 * backend, and the ATA PIO fallback is unchanged.  Upstream CatOS-Next's
 * SATA_SMP notes supply the register offsets and start sequence this
 * follows.
 *
 * The read/write entry points below are placeholders for the S2 DMA
 * command path (READ/WRITE DMA EXT).  Until that path is wired and
 * gate-probed they reject every transfer; no mount/FAT code may call them.
 *
 * Returns the number of controllers found (0 = none).
 */
int ahci_probe(void);

/* R17 shutdown: stop every discovered controller/port (clear PxCMD.ST,
 * wait CR=0, clear FRE, wait FR=0) and latch a global "stopped" flag.
 * Returns 1 when at least one controller was stopped, 0 when there was
 * no AHCI controller (`ahci=none`).  After this flag is set the probe
 * path refuses any new activity. */
int ahci_stop_all(void);
int ahci_is_stopped(void);

/* ---- Block-backend skeleton (S1/S2 boundary; not yet registered) ---- */

/* Number of probed, device-present ports recorded by ahci_probe(). */
int         ahci_disk_count(void);
/* Model string (IDENTIFY) / sector count for port slot i; "" / 0 when
 * the slot is empty.  Read-only query for a later block-layer registration. */
const char *ahci_disk_model(int i);
uint32_t    ahci_disk_sectors(int i);

/* S2 DMA transfer entry points (code-first, not QEMU-validated).  The
 * READ/WRITE DMA EXT command header, LBA48 FIS and PRDT entries are laid
 * out per spec; requests are rejected when the port record, frames or
 * bounce buffer are missing, and transfers are capped at one 4 KiB bounce
 * frame (8 sectors).  Single slot, polled completion; interrupt hookup and
 * multi-frame scatter-gather are follow-ups.  Do not call from any mount
 * / FAT path before block-layer registration and a read-consistency probe.
 *
 * Return codes: 0 ok; -1 ENODEV (absent port / missing frame / invalid
 * args); -2 EIO (slot busy, LBA over-range, alloc failure, completion
 * timeout or device ERR).  Any non-zero value is failure; the ATA PIO
 * fallback path remains the only FAT-reachable backend. */
int  ahci_read_sectors(int ctrl, int port, uint32_t lba, uint8_t count, void *buf);
int  ahci_write_sectors(int ctrl, int port, uint32_t lba, uint8_t count, const void *buf);

#endif /* CATOS_AHCI_H */
