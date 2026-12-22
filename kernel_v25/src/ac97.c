/* ac97.c -- Intel 82801AA AC'97 bus-master PCM-out for CatOS.
 *
 * Layout (QEMU 6.2 hw/audio/ac97.c, AC'97 2.3 spec):
 *   BAR0  NAM  mixer, 16-bit registers at even byte offsets
 *   BAR1  NABM bus-master engine
 *
 * NAM registers used here:
 *   0x00 Reset (write 1 then 0)
 *   0x02 Master Volume        0x0808 = 0 dB, bit15 = mute
 *   0x18 PCM Out Volume       0x0808
 *   0x26 Extended Audio Stat/Ctrl (bit0 VRA)
 *   0x28 Extended Audio ID
 *   0x2C PCM Front DAC Rate   48000
 *
 * NABM registers (byte offsets):
 *   0x00 GLOB_CNT  bit0 GIE, bit1 cold reset, bit2 warm reset
 *   0x04 GLOB_STA
 *   0x10 PCM-out BDBAR (u32)
 *   0x14 CIV (u8)   0x15 LVI (u8)   0x16 SR (u16)
 *   0x18 PICB (u16) 0x1A PIV (u8)   0x1B CR (u8)
 *
 * CR bits: 0x01 RPBM (run), 0x02 RR (reset regs), 0x04 LVBIE, 0x08 IOCE.
 * SR bits: 0x01 DCH (halted), 0x02 CELV, 0x04 LVBCI, 0x08 BCIS; write 1
 * to clear the interrupt bits.
 *
 * Descriptor (BDL entry), 8 bytes: u32 addr, u16 length, u16 flags
 * (bit15 IOC, bit14 BUP).  QEMU's bus master reads guest memory through
 * pci_dma_read(), so PCI_COMMAND_MASTER is mandatory.
 */
#include "ac97.h"
#include "snd.h"
#include "io.h"

/* ---- PCI config access (same raw mechanism as net.c/es1371.c) -------- */
static uint32_t pci_rd(uint8_t b, uint8_t d, uint8_t f, uint8_t off) {
    outl(0xCF8, 0x80000000u | ((uint32_t)b << 16) | ((uint32_t)(d & 0x1F) << 11) |
                ((uint32_t)(f & 7) << 8) | (uint32_t)(off & 0xFC));
    return inl(0xCFC);
}
static void pci_wr(uint8_t b, uint8_t d, uint8_t f, uint8_t off, uint32_t v) {
    outl(0xCF8, 0x80000000u | ((uint32_t)b << 16) | ((uint32_t)(d & 0x1F) << 11) |
                ((uint32_t)(f & 7) << 8) | (uint32_t)(off & 0xFC));
    outl(0xCFC, v);
}

#define AC97_VENDOR_INTEL 0x8086u
#define AC97_DEV_82801AA  0x2415u
#define AC97_DEV_82801BA  0x2445u

/* ---- register offsets ------------------------------------------------ */
#define NAM_RESET      0x00
#define NAM_MASTER_VOL 0x02
#define NAM_PCM_VOL    0x18
#define NAM_EXT_CTRL   0x26
#define NAM_EXT_ID     0x28
#define NAM_PCM_RATE   0x2Cu

#define NABM_GLOB_CNT  0x00
#define NABM_GLOB_STA  0x04
#define PO_BDBAR       0x10
#define PO_CIV         0x14
#define PO_LVI         0x15
#define PO_SR          0x16
#define PO_PICB        0x18
#define PO_PIV         0x1A
#define PO_CR          0x1B

#define GLOB_GIE       0x01u
#define GLOB_COLD      0x02u
#define CR_RPBM        0x01u
#define CR_RR          0x02u
#define CR_LVBIE       0x04u
#define CR_IOCE        0x08u
#define SR_DCH         0x01u
#define SR_LVBCI       0x04u
#define SR_BCIS        0x08u
#define SR_CLR         0x1Cu

typedef struct {
    uint32_t addr;
    uint16_t len;
    uint16_t flags;
} ac97_bd_t;

#define BD_IOC 0x8000u
#define BD_BUP 0x4000u

static volatile ac97_bd_t *const bdl = (volatile ac97_bd_t *)AC97_BDL_PHYS;

static int      ac_ok;         /* probe done + found */
static int      ac_ready;
static int      ac_busy;
static uint16_t ac_nam;        /* BAR0 */
static uint16_t ac_nabm;       /* BAR1 */
static uint8_t  ac_irq;
static uint16_t ac_vendor, ac_device;
static int      ac_last_err;
static uint32_t ac_irq_count;
static uint32_t ac_start_tick;
static uint32_t ac_play_ticks;
static uint32_t ac_frames;

extern volatile uint32_t timer_ticks;

static inline uint16_t nrd(uint16_t off) { return inw((uint16_t)(ac_nam + off)); }
static inline void nwr(uint16_t off, uint16_t v) { outw((uint16_t)(ac_nam + off), v); }
static inline uint8_t  brd8(uint16_t off) { return inb((uint16_t)(ac_nabm + off)); }
static inline void brw8(uint16_t off, uint8_t v) { outb((uint16_t)(ac_nabm + off), v); }
static inline uint16_t brd16(uint16_t off) { return inw((uint16_t)(ac_nabm + off)); }
static inline void brw16(uint16_t off, uint16_t v) { outw((uint16_t)(ac_nabm + off), v); }
static inline uint32_t brd32(uint16_t off) { return inl((uint16_t)(ac_nabm + off)); }
static inline void brw32(uint16_t off, uint32_t v) { outl((uint16_t)(ac_nabm + off), v); }

int ac97_probe(void) {
    if (ac_ok) return 1;
    for (uint8_t d = 0; d < 32; d++) {
        for (uint8_t f = 0; f < 8; f++) {
            uint32_t id = pci_rd(0, d, f, 0);
            uint16_t v = (uint16_t)(id & 0xFFFFu);
            if (v == 0xFFFFu || v == 0) continue;
            if (v != AC97_VENDOR_INTEL) continue;
            uint16_t dev = (uint16_t)(id >> 16);
            if (dev != AC97_DEV_82801AA && dev != AC97_DEV_82801BA) continue;
            uint32_t bar0 = pci_rd(0, d, f, 0x10);
            uint32_t bar1 = pci_rd(0, d, f, 0x14);
            if (!(bar0 & 1u) || !(bar1 & 1u)) continue;   /* I/O BARs only */
            ac_nam  = (uint16_t)(bar0 & 0xFFFCu);
            ac_nabm = (uint16_t)(bar1 & 0xFFFCu);
            ac_irq  = (uint8_t)(pci_rd(0, d, f, 0x3C) & 0xFFu);
            ac_vendor = v; ac_device = dev;
            uint16_t cmd = (uint16_t)pci_rd(0, d, f, 0x04);
            cmd |= 0x0001u | 0x0002u | 0x0004u;   /* IO | MEM | MASTER */
            pci_wr(0, d, f, 0x04, cmd);
            ac_ok = 1;
            return 1;
        }
    }
    return 0;
}

int ac97_init(void) {
    if (!ac97_probe()) { ac_last_err = 1; return -1; }

    /* Cold reset the codec, then enable global interrupts. */
    brw32(NABM_GLOB_CNT, GLOB_COLD);
    for (volatile int i = 0; i < 1000; i++) inb(0x80);
    brw32(NABM_GLOB_CNT, GLOB_COLD);
    brw32(NABM_GLOB_CNT, GLOB_GIE);

    /* Unmute + 0 dB on master and PCM-out. */
    nwr(NAM_MASTER_VOL, 0x0000u);   /* 0 dB, not muted */
    nwr(NAM_PCM_VOL, 0x0000u);
    nwr(NAM_PCM_RATE, 48000u);     /* accepted; QEMU voice is fixed 48k */

    /* Park the engine. */
    brw8(PO_CR, CR_RR);
    for (volatile int i = 0; i < 1000; i++) inb(0x80);
    brw16(PO_SR, SR_CLR);
    brw8(PO_CIV, 0);
    brw8(PO_LVI, 0);
    brw32(PO_BDBAR, AC97_BDL_PHYS);
    brw8(PO_CR, 0);

    ac_busy = 0;
    ac_last_err = 0;
    ac_ready = 1;
    return 0;
}

int ac97_play(const void *pcm, uint32_t frames, uint32_t rate,
              int fmt, int ch) {
    if (!ac_ready) return -8;
    if (!pcm || !frames) return -22;
    if (ac_busy && ac97_info(AC97_INFO_PLAYING)) return -16;

    uint32_t n = snd_convert((void *)AC97_BUF_PHYS, AC97_BUF_SZ,
                             SND_FMT_S16, 2, 48000u,
                             pcm, frames, fmt, ch, rate);
    if (!n) return -22;
    uint32_t bytes = n * 4u;
    if (bytes > 0xFFFEu) { n = 0xFFFEu / 4u; bytes = n * 4u; }

    bdl[0].addr  = AC97_BUF_PHYS;
    bdl[0].len   = (uint16_t)bytes;
    bdl[0].flags = BD_IOC;         /* interrupt when this buffer ends */

    brw8(PO_CR, CR_RR);
    for (volatile int i = 0; i < 500; i++) inb(0x80);
    brw16(PO_SR, SR_CLR);
    brw32(PO_BDBAR, AC97_BDL_PHYS);
    brw8(PO_CIV, 0);
    brw8(PO_LVI, 0);
    brw8(PO_CR, (uint8_t)(CR_RPBM | CR_IOCE | CR_LVBIE));

    ac_frames = n;
    snd_note_last_frames(n);
    ac_start_tick = timer_ticks;
    ac_play_ticks = (n * 100u) / 48000u + 3u;   /* bounded fallback */
    ac_busy = 1;
    ac_last_err = 0;
    return 0;
}

static int ac_done(void) {
    uint16_t sr = brd16(PO_SR);
    if (sr & (SR_LVBCI | SR_BCIS)) return 1;
    if ((sr & SR_DCH) && !(brd8(PO_CR) & CR_RPBM)) return 1;
    return 0;
}

int ac97_info(int what) {
    switch (what) {
    case AC97_INFO_READY:  return ac_ready ? 1 : 0;
    case AC97_INFO_PLAYING: {
        if (!ac_busy) return 0;
        if (ac_done() || (timer_ticks - ac_start_tick) >= ac_play_ticks) {
            brw8(PO_CR, 0);
            brw16(PO_SR, SR_CLR);
            ac_busy = 0;
            return 0;
        }
        return 1;
    }
    case AC97_INFO_IRQS:   return (int)ac_irq_count;
    case AC97_INFO_ERROR:  return ac_last_err;
    case AC97_INFO_BUFSZ:  return (int)AC97_BUF_SZ;
    case AC97_INFO_RATE:   return 48000;
    case AC97_INFO_IOBASE: return (int)ac_nam;
    case AC97_INFO_IRQ:    return (int)ac_irq;
    case AC97_INFO_DEVICE: return (int)ac_device;
    case AC97_INFO_CODEC:  return (int)(((uint32_t)ac_vendor << 16) | ac_device);
    case AC97_INFO_UNDERRUNS: return 0;
    default: return -8;
    }
}

int ac97_stop(void) {
    if (!ac_ready) return -8;
    brw8(PO_CR, 0);
    brw16(PO_SR, SR_CLR);
    ac_busy = 0;
    return 0;
}

int ac97_irq(void) {
    if (!ac_ready) return 0;
    uint16_t sr = brd16(PO_SR);
    if (!(sr & (SR_LVBCI | SR_BCIS))) return 0;
    brw16(PO_SR, SR_CLR);          /* write 1 to clear */
    ac_irq_count++;
    /* Keep ac_busy: completion is latched by the poll side (QEMU may not
     * raise the line again).  The poll sees SR cleared but its software
     * deadline is the authority, same policy as es1371.c. */
    return 1;
}

int ac97_irq_line(void) { return ac_ok ? (int)ac_irq : -1; }

int ac97_mixer_read(int reg) {
    if (!ac_ready || reg < 0 || reg > 0x7E || (reg & 1)) return -1;
    return (int)nrd((uint16_t)reg);
}

int ac97_volume(int pct) {
    if (!ac_ready) return -1;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    /* AC'97: each step is 1.5 dB below 0 dB (0x00).  0 dB = 0x0000 with
     * bit15 = mute; scale 0..100 onto 0..0x3F attenuation steps. */
    uint16_t att = (uint16_t)(((100 - pct) * 0x3F) / 100);
    uint16_t v = (uint16_t)(att | (att << 8));
    nwr(NAM_MASTER_VOL, v);
    nwr(NAM_PCM_VOL, v);
    return pct;
}
