/* hda.h -- Intel High Definition Audio (HDA) playback driver for CatOS.
 *
 * Target hardware (verified against QEMU v6.2 hw/audio/intel-hda.c,
 * hda-codec.c, intel-hda-defs.h, hda-codec-common.h):
 *
 *   - "-device ich9-intel-hda -device hda-duplex"  PCI 8086:293E
 *   - "-device intel-hda"                            PCI 8086:2668
 *   - BAR0 is a 16 KiB MMIO region (memory BAR, not I/O).
 *   - Controller streams: IN0..IN3 = sd 0..3, OUT0..OUT3 = sd 4..7.
 *     This driver drives OUT0 (sd 4, register base 0x100).
 *
 * Programming model (see src/hda.c for the verb/register notes that were
 * cross-checked against the QEMU 6.2 source):
 *   probe : raw 0xCF8/0xCFC PCI config scan for 8086:293E/2668; latch BAR0
 *           MMIO physical address, IRQ line (config 0x3C), enable MEM +
 *           bus-master.
 *   init  : controller reset, bring up CORB/RIRB command/response rings in
 *           static low memory, enumerate the codec (root vendor id -> node
 *           count -> widget capabilities), find the first Audio Output
 *           Converter (widget type 0), program 48 kHz / 16 bit / stereo,
 *           bind the stream tag and unmute the output amp.
 *   start : copy S16 stereo PCM into the two 16 KiB DMA buffers, build the
 *           BDL (2 entries, IOC on the last), program the stream descriptor
 *           and raise SD_CTL RUN.  Returns immediately (asynchronous).
 *   done  : completion is latched in hda_irq() from INTSTS + SD_STS BCIS;
 *           hda_playing() also falls back to LPIB / bounded timer-tick
 *           timeout so a missed interrupt cannot hang the caller.
 *
 * DMA memory: static low memory, identity-mapped, not used by the frame
 * allocator.  0x580000, <= 64 KiB.  Physical address IS the kernel pointer
 * (low 64 MiB identity mapping), same trick es1371.c / net.c use.
 *
 * NOTE: this driver is playback-only.  Capture, pin routing negotiation,
 * mixer enumeration, multi-codec and position-buffer modes are out of scope.
 */
#ifndef HDA_H
#define HDA_H

#include <stdint.h>

/* ---- hda_info(what) selectors ---- */
#define HDA_INFO_READY      0   /* 1 = probed + init ok, ready to play     */
#define HDA_INFO_PLAYING    1   /* 1 = DMA block still in flight           */
#define HDA_INFO_IRQS       2   /* count of acknowledged HDA IRQs          */
#define HDA_INFO_ERROR      3   /* last driver error code (0 = none)       */
#define HDA_INFO_BUFSZ      4   /* DMA buffer capacity in bytes            */
#define HDA_INFO_RATE       5   /* fixed output rate (48000)               */
#define HDA_INFO_CODEC_ID   6   /* codec root vendor/subsystem id verb rsp */
#define HDA_INFO_GCAP       7   /* raw controller GCAP readback            */
#define HDA_INFO_UNDERRUNS  8   /* FIFO/descriptor error counter           */

/* ---- DMA window geometry ----
 * 0x580000 .. < 0x590000 (64 KiB ceiling).  Layout:
 *   +0x0000  CORB ring  16 verbs x 4 B  (64 B)
 *   +0x0040  RIRB ring  16 resp  x 8 B  (128 B)
 *   +0x0100  BDL        8 entries x 16 B (128 B, 128 B aligned)
 *   +0x0200  buffer A   16 KiB
 *   +0x4200  buffer B   16 KiB
 * Everything stays inside one 64 KiB window; no buffer crosses a 64 KiB
 * boundary.  (Occupied windows already reserved by other drivers:
 * 0x500000..0x548400 PCnet, 0x550000..0x560000 ES1371.)
 */
#define HDA_DMA_PHYS        0x580000u
#define HDA_DMA_WIN_SZ      0x10000u
#define HDA_BUF_BYTES       16384u                 /* per buffer, 2 buffers */
#define HDA_BUF_A_PHYS      (HDA_DMA_PHYS + 0x0200u)
#define HDA_BUF_B_PHYS      (HDA_DMA_PHYS + 0x4200u)
#define HDA_CAP_FRAMES      (2u * HDA_BUF_BYTES / 4u)  /* S16 stereo frame */

/* ---- public API (called by the snd.c facade; ring0 builtin use only) ---- */

/* 1 = controller + codec found and output converter ready, 0 = absent.
 * Idempotent; a missing device returns quickly (no busy-wait). */
int      hda_probe(void);

/* 0 = output stream ready to play, negative = absent / init failure. */
int      hda_init(void);

/* Asynchronous start.  'stereo_s16' is little-endian interleaved S16
 * stereo (left, right, ...).  The stream is fixed 48 kHz: if rate !=
 * 48000 the caller is expected to have converted already; this driver does
 * NOT resample, it plays the block at 48 kHz regardless.
 *   0 = DMA armed, negative = errno. */
int      hda_start(const void *stereo_s16, uint32_t frames, uint32_t rate);
int      hda_stop(void);
int      hda_playing(void);

/* IRQ top half.  1 = this card's interrupt, 0 = spurious / another
 * device.  The PIC EOI is sent centrally by isr_irq(). */
int      hda_irq(void);
/* PCI config 0x3C IRQ line, -1 = unknown / not probed. */
int      hda_irq_line(void);

int      hda_info(int what);

/* Bitmask: bit0 8-bit, bit1 16-bit, bit2 mono, bit3 stereo, bit4 fixed 48k.
 * This driver advertises 16-bit stereo fixed-48k only. */
uint32_t hda_caps(void);

/* 0..100, applied through the converter output amp gain.  0 = muted
 * (gain 0, mute bit left clear); 100 = full amp steps. */
int      hda_volume(int pct);

#endif /* HDA_H */
