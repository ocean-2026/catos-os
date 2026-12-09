/* hda.c -- Intel High Definition Audio (HDA) playback driver for CatOS.
 *
 * =====================================================================
 * Verified against QEMU v6.2 sources pulled from the qemu/qemu v6.2.0 tag:
 *   hw/audio/intel-hda.c        (controller emulation, register table)
 *   hw/audio/intel-hda-defs.h   (register offsets, bits, verb / param ids)
 *   hw/audio/hda-codec.c        (codec verb dispatch, format parsing)
 *   hw/audio/hda-codec-common.h (hda-duplex node / widget description)
 *
 * Device IDs (intel-hda.c class_init):
 *   vendor 0x8086, device 0x2668 (intel-hda, ich6) / 0x293E (ich9-intel-hda).
 *   BAR0 is a MEMORY BAR, 0x4000 bytes (16 KiB + a 0x2000 alias).
 *
 * Controller streams (intel-hda.c regtab / HDA_STREAM macro):
 *   IN0..IN3 = sd 0..3, OUT0..OUT3 = sd 4..7; ST_REG(n,o) = 0x80+n*0x20+o.
 *   This driver drives OUT0 = sd 4, stream base 0x100.
 *
 * Verified behaviours that differ from generic HDA lore:
 *
 *  (1) Verb dword layout (intel_hda_send_command):
 *        cad  = (verb >> 28) & 0x0f
 *        nid  = (verb >> 20) & 0x7f
 *        data =  verb        & 0xfffff
 *      and inside data: verb = (data >> 8) & 0xfff, payload = data & 0xff
 *      for 12/8 verbs, else verb = (data >> 8) & 0xf00, payload 16 bits.
 *      We build 4/16 verbs:  word = cad<<28 | nid<<20 | verb<<8 | payload.
 *
 *  (2) RIRB entry is 8 bytes: dword0 = response, dword1 =
 *      (unsolicited << 4) | cad.  The first response lands at ring index 1
 *      (wp starts at 0, advanced before the write).
 *
 *  (3) Stream status byte lives at stream base + 0x03 (shift 24 in the
 *      controller dword, same layout Linux uses): COMPLETE 0x04,
 *      FIFO_ERR 0x08, DESC_ERR 0x10, FIFO_READY 0x20.  Write-1-to-clear.
 *
 *  (4) SD_CTL is a dword at +0x00: SRST 0x01, RUN 0x02, stream tag in
 *      bits 20..23 (SD_CTL_STREAM_TAG_MASK 0xf<<20).  Raising RUN parses
 *      the BDL; flipping RUN off notifies the codec stream callback.
 *
 *  (5) BDL entry is 16 bytes: addr lo, addr hi, len, flags.  flags bit0 is
 *      IOC (intel_hda_xfer sets ctl bit26 when an IOC entry finishes).
 *      bentries = LVI + 1; CBL is the total ring byte count.
 *
 *  (6) Format word for 48 kHz / 16 bit / 2 ch (hda_codec_parse_fmt):
 *        channels = (fmt & 0x0f) + 1          -> 1 for stereo
 *        bits     = (fmt >> 4) & 7           -> 1 = S16
 *        rate     = 48 kHz unless bit14 (44.1k base) is set
 *      => 0x11 = S16 / stereo / 48k.  (The task brief's "0x02" would
 *         decode to S8 / 3-channel per parse_fmt; 0x11 is the source-verified
 *         encoding.  See docs/audio/hda-notes.md.)
 *
 *  (7) SET_CHANNEL_STREAMID (0x706) payload = (stream << 4) | channel
 *      (hda-codec.c: st->stream = payload>>4, st->channel = payload&0xf).
 *      The codec matches the controller stream by this tag; the tag written
 *      to SD_CTL bits 20..23 MUST equal the verb payload tag.
 *
 *  (8) hda-duplex node map (hda-codec-common.h duplex_nodes_):
 *        nid 0 root, nid 1 AFG, nid 2 DAC (Audio Out, type 0),
 *        nid 3 line-out pin (conn = {2}), nid 4 ADC, nid 5 line-in pin.
 *      We enumerate by widget capability instead of hard-coding nid 2, so
 *      the driver also finds the DAC on a differently ordered real codec.
 *
 * Why 0x580000 for the DMA window:
 *   Low 64 MiB is identity-mapped, so a physical address is a usable C
 *   pointer (same trick net.c / es1371.c use).  Other static reservations:
 *   0x500000..0x548400 PCnet rings, 0x550000..0x560000 ES1371.  0x580000
 *   is 64 KiB aligned; the whole window stays inside one 64 KiB region.
 *
 * Why no hlt / no timer busy-wait:
 *   int 0x80 enters through an interrupt gate (IF=0).  All polls use fixed
 *   iteration caps; completion is decided by the IOC interrupt latched in
 *   hda_irq(), with a LPIB / bounded timer-tick fallback in hda_playing().
 * =====================================================================
 */

#include "hda.h"
#include "io.h"
#include "intr.h"      /* intr_unmask_irq() */
#include "paging.h"     /* vbe_lfb_map(): generic high-MMIO identity mapper */

/* ---- PCI configuration space (copied verbatim from es1371.c) --------- */
static uint32_t pci_cfg_read(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)(dev & 0x1F) << 11) | ((uint32_t)(fn & 7) << 8) |
                    (uint32_t)(off & 0xFC);
    outl(0xCF8, addr);
    return inl(0xCFC);
}
static void pci_cfg_write(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off,
                          uint32_t v) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)(dev & 0x1F) << 11) | ((uint32_t)(fn & 7) << 8) |
                    (uint32_t)(off & 0xFC);
    outl(0xCF8, addr);
    outl(0xCFC, v);
}

/* ---- PCI ids / command bits ------------------------------------------ */
#define PCI_VENDOR_INTEL    0x8086u
#define PCI_DEV_ICH6_HDA     0x2668u   /* -device intel-hda               */
#define PCI_DEV_ICH9_HDA     0x293Eu   /* -device ich9-intel-hda          */
#define PCI_COMMAND_IO       0x0001u
#define PCI_COMMAND_MEM      0x0002u
#define PCI_COMMAND_MASTER   0x0004u

/* ---- Controller register offsets (intel-hda-defs.h, QEMU 6.2) -------- */
#define R_GCAP               0x00u   /* u16, RO                          */
#define R_VMIN               0x02u
#define R_VMAJ               0x03u
#define R_GCTL               0x08u   /* u32                              */
#define R_WAKEEN             0x0Cu
#define R_STATESTS           0x0Eu   /* u16, W1C                         */
#define R_INTCTL             0x20u   /* u32                              */
#define R_INTSTS             0x24u   /* u32, W1C                         */
#define R_CORBLBASE          0x40u
#define R_CORBUBASE          0x44u
#define R_CORBWP             0x48u   /* u16                              */
#define R_CORBRP             0x4Au   /* u16                              */
#define R_CORBCTL            0x4Cu   /* u8                               */
#define R_CORBSTS            0x4Du   /* u8, W1C                          */
#define R_CORBSIZE           0x4Eu   /* u8                               */
#define R_RIRBLBASE          0x50u
#define R_RIRBUBASE          0x54u
#define R_RIRBWP             0x58u   /* u16                              */
#define R_RINTCNT            0x5Au   /* u16                              */
#define R_RIRBCTL            0x5Cu   /* u8                               */
#define R_RIRBSTS            0x5Du   /* u8, W1C                          */
#define R_RIRBSIZE           0x5Eu   /* u8                               */
#define R_ICW                0x60u
#define R_IRR                0x64u
#define R_ICS                0x68u   /* u16                              */

/* GCTL bits */
#define GCTL_RESET           (1u << 0)
#define GCTL_UNSOL           (1u << 8)

/* CORBCTL / RIRBCTL bits */
#define CORBCTL_RUN          (1u << 1)
#define RIRBCTL_IRQ_EN       (1u << 0)
#define RIRBCTL_DMA_EN       (1u << 1)
#define RIRBCTL_OVERRUN_EN   (1u << 2)

/* RIRBSTS bits */
#define RIRBSTS_IRQ          (1u << 0)
#define RIRBSTS_OVERRUN      (1u << 2)

/* INTCTL / INTSTS bits */
#define INT_STREAM_MASK      0x000000FFu
#define INT_CTRL_EN          (1u << 30)
#define INT_GLOBAL_EN        (1u << 31)

/* ICS bits */
#define ICS_BUSY             (1u << 0)
#define ICS_VALID            (1u << 1)

/* ---- Stream descriptor offsets (per stream base) ---------------------- */
#define SD_CTL               0x00u
#define SD_STS               0x03u   /* status byte, see note (3)         */
#define SD_LPIB              0x04u
#define SD_CBL               0x08u
#define SD_LVI               0x0Cu
#define SD_FORMAT            0x12u
#define SD_BDLPL             0x18u
#define SD_BDLPU             0x1Cu

/* SD_CTL bits / tag field */
#define SD_CTL_RESET        0x01u
#define SD_CTL_RUN          0x02u
#define SD_CTL_IOCE         0x04u   /* interrupt on completion enable    */
#define SD_CTL_QEMU_BCIS    (1u << 26)  /* QEMU latches BCIS here        */
#define SD_CTL_TAG_SHIFT    20u
#define SD_CTL_TAG_MASK     (0x0Fu << SD_CTL_TAG_SHIFT)

/* SD_STS bits (status byte) */
#define SD_STS_COMPLETE      0x04u
#define SD_STS_FIFO_ERR      0x08u
#define SD_STS_DESC_ERR     0x10u
#define SD_STS_FIFO_READY    0x20u

/* Controller stream assignment: OUT0 = sd 4. */
#define HDA_SD_OUT0         4u
#define SD_BASE             (0x80u + HDA_SD_OUT0 * 0x20u)

/* ---- Codec verbs (intel-hda-defs.h) ---------------------------------- */
#define AC_VERB_SET_STREAM_FORMAT   0x200u
#define AC_VERB_SET_AMP_GAIN_MUTE    0x300u
#define AC_VERB_SET_CONNECT_SEL     0x701u
#define AC_VERB_SET_CHANNEL_STREAMID 0x706u
#define AC_VERB_SET_PIN_WIDGET_CONTROL 0x707u
#define AC_VERB_PARAMETERS           0x0f00u

/* Parameter ids */
#define AC_PAR_VENDOR_ID       0x00u
#define AC_PAR_NODE_COUNT      0x04u
#define AC_PAR_FUNCTION_TYPE  0x05u
#define AC_PAR_AUDIO_WIDGET_CAP 0x09u

/* Widget cap: type field */
#define AC_WCAP_TYPE_SHIFT     20u
#define AC_WID_AUD_OUT         0u
#define AC_WID_PIN             4u

/* Function group type */
#define AC_GRP_AUDIO_FUNCTION  1u

/* Amp gain/mute payload flags */
#define AC_AMP_SET_OUTPUT      (1u << 15)
#define AC_AMP_SET_INPUT       (1u << 14)
#define AC_AMP_SET_LEFT        (1u << 13)
#define AC_AMP_SET_RIGHT       (1u << 12)
#define AC_AMP_MUTE            (1u << 7)
#define AC_AMP_GAIN_MASK       0x7Fu

/* Pin widget control */
#define AC_PINCTL_OUT_EN       (1u << 6)

/* Format word: S16 / stereo / 48 kHz base (see note (6)). */
#define FMT_CHAN_SHIFT         0u
#define FMT_BITS_SHIFT         4u
#define FMT_BITS_16            (1u << FMT_BITS_SHIFT)
#define HDA_FMT_48K16S         (FMT_BITS_16 | (1u << FMT_CHAN_SHIFT))

/* ---- DMA geometry (hda.h) -------------------------------------------- */
/* 256 entries each: QEMU's hw/audio/intel-hda.c masks the ring pointers
 * with 0xff and ignores CORBSIZE, so a 16-entry ring would desynchronise
 * after 15 verbs and let responses land outside our RIRB array. */
#define HDA_CORB_N            256u   /* verb ring entries                  */
#define HDA_RIRB_N            256u   /* response ring entries              */
#define HDA_BDL_N             8u     /* BDL entries (3 used)               */
#define CORB_PHYS             (HDA_DMA_PHYS + 0x0000u)  /* 1 KiB          */
#define RIRB_PHYS             (HDA_DMA_PHYS + 0x0400u)  /* 2 KiB          */
#define BDL_PHYS              (HDA_DMA_PHYS + 0x0C00u)  /* 128 B, aligned */

/* QEMU hda-duplex amp range: QEMU_HDA_AMP_STEPS = 0x4a (74). */
#define HDA_AMP_STEPS         0x4Au

/* Fixed polling caps (no hlt, no timer spin). */
#define HDA_VERB_TIMEOUT       100000u
#define HDA_RESET_TIMEOUT     100000u
#define HDA_CODEC_TIMEOUT      100000u

/* ---- BDL entry (16 bytes, little-endian) ----------------------------- */
struct hda_bdl {
    uint32_t addr_lo;
    uint32_t addr_hi;
    uint32_t len;
    uint32_t flags;
};
#define BDL_FLAG_IOC          0x01u

/* ---- Time source: intr.c's 100 Hz tick counter (READ ONLY) ----------- */
extern volatile uint32_t timer_ticks;

/* ---- Driver state ----------------------------------------------------- */
static int      hd_probed;        /* 1 = controller found on PCI bus       */
static int      hd_ready;         /* 1 = init ok, can play                */
static volatile int hd_busy;      /* 1 = DMA block in flight              */
static volatile int hd_done;      /* 1 = BCIS seen (block finished)       */
static uint8_t  hd_bus, hd_dev;
static uint8_t  hd_irq_line;
static uint16_t hd_vendor, hd_device;
static uint32_t hd_bar_phys;
static volatile uint32_t *hd_mmio;
static uint32_t hd_gcap;
static uint32_t hd_codec_id;
static uint32_t hd_irq_count;
static uint32_t hd_underruns;
static int      hd_last_err;
static uint32_t hd_rate;          /* fixed 48000                          */
static uint8_t  hd_cad;           /* codec address on the HDA link        */
static uint8_t  hd_dac_nid;       /* Audio Output Converter node id       */
static uint8_t  hd_pin_nid;        /* line-out pin node id (0 = none)     */
static uint8_t  hd_stream_tag;     /* tag bound to the codec + SD_CTL      */
static uint8_t  hd_volume_pct;

/* CORB / RIRB / BDL live in static low memory; phys == virt. */
static volatile uint32_t *const hd_corb = (volatile uint32_t *)CORB_PHYS;
static volatile uint32_t *const hd_rirb = (volatile uint32_t *)RIRB_PHYS;
static volatile struct hda_bdl *const hd_bdl = (volatile struct hda_bdl *)BDL_PHYS;

static int      hd_dbg_verb_rc;
static uint32_t hd_dbg_verb_resp;
static uint8_t  hd_corb_wp;        /* our CORB write pointer (mod 256)     */
static uint16_t hd_rirb_wp_seen;  /* last RIRBWP value we consumed        */
static uint32_t hd_start_tick;
static uint32_t hd_play_ticks;

/* ---- MMIO helpers ----------------------------------------------------- */
static inline uint8_t  mmio_rb(uint32_t off) {
    return *(volatile uint8_t  *)((volatile uint8_t *)hd_mmio + off);
}
static inline void     mmio_wb(uint32_t off, uint8_t v) {
    *(volatile uint8_t  *)((volatile uint8_t *)hd_mmio + off) = v;
}
static inline uint16_t mmio_rw(uint32_t off) {
    return *(volatile uint16_t *)((volatile uint8_t *)hd_mmio + off);
}
static inline void     mmio_ww(uint32_t off, uint16_t v) {
    *(volatile uint16_t *)((volatile uint8_t *)hd_mmio + off) = v;
}
static inline uint32_t mmio_rl(uint32_t off) {
    return *(volatile uint32_t *)((volatile uint8_t *)hd_mmio + off);
}
static inline void     mmio_wl(uint32_t off, uint32_t v) {
    *(volatile uint32_t *)((volatile uint8_t *)hd_mmio + off) = v;
}

/* ---- Verb transaction -------------------------------------------------
 * Send one codec verb and (optionally) collect the solicited response.
 * Bounded poll on RIRBWP advance; never spins on the timer.  Returns 0 on
 * success, -1 on timeout. */
static int hda_verb(uint32_t cad, uint32_t nid, uint32_t verb,
                    uint32_t payload, uint32_t *resp) {
    uint32_t word = (cad << 28) | (nid << 20) | (verb << 8) |
                    (payload & 0xFFFFu);
    /* The hardware consumes entry (rp+1): CORBWP must already point AT the
     * entry that holds the new verb, so advance first, then store. */
    hd_corb_wp = (uint8_t)((hd_corb_wp + 1u) & (HDA_CORB_N - 1u));
    hd_corb[hd_corb_wp] = word;
    mmio_ww(R_CORBWP, hd_corb_wp);

    uint16_t seen = hd_rirb_wp_seen;
    for (uint32_t i = 0; i < HDA_VERB_TIMEOUT; i++) {
        uint16_t wp = mmio_rw(R_RIRBWP) & 0xFFu;
        if (wp != seen) {
            hd_rirb_wp_seen = wp;
            const volatile uint32_t *e =
                &hd_rirb[(wp & (HDA_RIRB_N - 1u)) * 2u];   /* 8 B/entry */
            if (resp) *resp = e[0];
            /* Ack the RIRB interrupt so QEMU's rirb_count resets and the
             * ring keeps being drained even though we poll. */
            mmio_wb(R_RIRBSTS, 0x05u);
            return 0;
        }
    }
    hd_last_err = 1;
    return -1;
}

/* Enumerate the codec: root vendor id, node count, then widget caps. */
static int hda_codec_enumerate(void) {
    uint32_t root = 0, nodes = 0, vendor = 0;

    if (hda_verb(hd_cad, 0, AC_VERB_PARAMETERS, AC_PAR_VENDOR_ID, &vendor))
        return -1;
    hd_codec_id = vendor;

    if (hda_verb(hd_cad, 0, AC_VERB_PARAMETERS, AC_PAR_NODE_COUNT, &nodes))
        return -1;
    uint32_t last_nid = (nodes >> 8) & 0xFFu;
    if (last_nid == 0u) last_nid = nodes & 0xFFu;

    hd_dac_nid = 0;
    hd_pin_nid = 0;
    for (uint32_t nid = 1; nid <= last_nid && nid < 16u; nid++) {
        uint32_t cap = 0, ftype = 0;
        if (hda_verb(hd_cad, (uint8_t)nid, AC_VERB_PARAMETERS,
                     AC_PAR_AUDIO_WIDGET_CAP, &cap))
            continue;
        uint32_t wtype = (cap >> AC_WCAP_TYPE_SHIFT) & 0x0Fu;
        if (wtype == AC_WID_AUD_OUT && hd_dac_nid == 0u) {
            hd_dac_nid = (uint8_t)nid;
        } else if (wtype == AC_WID_PIN && hd_pin_nid == 0u) {
            hd_pin_nid = (uint8_t)nid;
        }
        /* AFG sanity (informational only): function type 1. */
        if (hda_verb(hd_cad, (uint8_t)nid, AC_VERB_PARAMETERS,
                     AC_PAR_FUNCTION_TYPE, &ftype) == 0 &&
            (ftype & 0xFFu) == AC_GRP_AUDIO_FUNCTION) {
            root = nid;
        }
    }
    (void)root;

    return hd_dac_nid ? 0 : -1;
}

/* Program the codec output path: format, stream tag, amp unmute. */
static int hda_codec_setup(void) {
    uint32_t amp_flags = AC_AMP_SET_OUTPUT | AC_AMP_SET_LEFT | AC_AMP_SET_RIGHT;
    uint32_t streamid = ((uint32_t)hd_stream_tag << 4) | 0u;

    /* 48 kHz / 16 bit / stereo. */
    if (hda_verb(hd_cad, hd_dac_nid, AC_VERB_SET_STREAM_FORMAT,
                 HDA_FMT_48K16S, 0))
        return -1;
    /* Bind controller stream tag to this converter (note (7)). */
    if (hda_verb(hd_cad, hd_dac_nid, AC_VERB_SET_CHANNEL_STREAMID,
                 streamid, 0))
        return -1;
    /* Amp: full gain, not muted.  Volume is re-applied by hda_volume(). */
    if (hda_verb(hd_cad, hd_dac_nid, AC_VERB_SET_AMP_GAIN_MUTE,
                 amp_flags | HDA_AMP_STEPS, 0))
        return -1;
    /* Enable the line-out pin (QEMU's default pinctl already has OUT_EN;
     * this is a no-op there, but correct on a real codec that powers down
     * the pin). */
    if (hd_pin_nid) {
        (void)hda_verb(hd_cad, hd_pin_nid, AC_VERB_SET_PIN_WIDGET_CONTROL,
                       AC_PINCTL_OUT_EN, 0);
    }
    return 0;
}

/* ---- Public API -------------------------------------------------------- */

int hda_probe(void) {
    if (hd_probed) return 1;   /* idempotent: no repeated config writes */

    for (uint8_t dev = 0; dev < 32; dev++) {
        uint32_t id = pci_cfg_read(0, dev, 0, 0);
        uint16_t v  = (uint16_t)(id & 0xFFFFu);
        if (v == 0xFFFFu || v == 0u) continue;       /* empty slot  */
        uint16_t d  = (uint16_t)(id >> 16);
        if (v != PCI_VENDOR_INTEL) continue;
        if (d != PCI_DEV_ICH6_HDA && d != PCI_DEV_ICH9_HDA) continue;

        uint32_t bar0 = pci_cfg_read(0, dev, 0, 0x10);
        if (bar0 & 1u) continue;              /* HDA BAR0 is memory, not IO */
        hd_bar_phys = bar0 & 0xFFFFFFF0u;
        if (!hd_bar_phys) continue;

        hd_irq_line = (uint8_t)(pci_cfg_read(0, dev, 0, 0x3C) & 0xFFu);
        hd_vendor = v;
        hd_device = d;
        hd_bus = 0;
        hd_dev = dev;

        /* MEM + bus-master.  MASTER is required for QEMU pci_dma_read()
         * (same gate net.c / es1371.c rely on). */
        uint16_t cmd = (uint16_t)pci_cfg_read(0, dev, 0, 0x04);
        cmd |= PCI_COMMAND_IO | PCI_COMMAND_MEM | PCI_COMMAND_MASTER;
        pci_cfg_write(0, dev, 0, 0x04, cmd);

        hd_probed = 1;
        return 1;
    }
    return 0;   /* no HDA controller: NOT fatal, boot continues silently */
}

int hda_init(void) {
    hd_ready = 0;
    hd_busy  = 0;
    hd_last_err = 0;
    hd_underruns = 0;
    hd_irq_count = 0;
    hd_rate = 48000u;
    hd_stream_tag = 1;
    hd_volume_pct = 100;

    if (!hda_probe()) { hd_last_err = 1; return -1; }

    /* Map BAR0 MMIO.  vbe_lfb_map() identity-maps high MMIO into the
     * kernel + current page directory; a BAR below 64 MiB is already
     * covered by the identity PSE pages (e1000.c same pattern). */
    if (hd_bar_phys >= 0x04000000u) {
        void *p = vbe_lfb_map(hd_bar_phys, 0x4000u);
        if (!p) { hd_last_err = 2; return -2; }
        hd_mmio = (volatile uint32_t *)p;
    } else {
        hd_mmio = (volatile uint32_t *)hd_bar_phys;
    }

    hd_gcap = mmio_rw(R_GCAP);

    /* ---- Controller reset (note: QEMU reset runs on the RESET 1->0
     * falling edge; intel_hda_set_g_ctl).  Bounded waits only. */
    mmio_wl(R_GCTL, GCTL_RESET);
    for (uint32_t i = 0; i < HDA_RESET_TIMEOUT; i++) { }
    mmio_wl(R_GCTL, 0u);
    for (uint32_t i = 0; i < HDA_RESET_TIMEOUT; i++) {
        if (mmio_rw(R_STATESTS) != 0u) break;
    }

    /* ---- Bring up CORB / RIRB rings in static low memory. */
    mmio_wl(R_CORBLBASE, CORB_PHYS & ~0x7Fu);
    mmio_wl(R_CORBUBASE, 0u);
    mmio_wl(R_RIRBLBASE, RIRB_PHYS & ~0x7Fu);
    mmio_wl(R_RIRBUBASE, 0u);

    /* Declare 256-entry rings (encoding 2) and clear both rings so a stale
     * verb can never be re-executed. */
    mmio_wb(R_CORBSIZE, 0x02u);
    mmio_wb(R_RIRBSIZE, 0x02u);
    for (uint32_t i = 0; i < HDA_CORB_N; i++) hd_corb[i] = 0u;
    for (uint32_t i = 0; i < HDA_RIRB_N * 2u; i++) hd_rirb[i] = 0u;

    /* Reset RIRB write pointer (RIRBWP_RST self-clearing). */
    mmio_ww(R_RIRBWP, (uint16_t)(1u << 15));
    hd_rirb_wp_seen = mmio_rw(R_RIRBWP) & 0xFFu;
    hd_corb_wp = 0;

    /* Responses per interrupt; must be > 0 or CORB stops draining
     * (intel_hda_corb_run: rirb_count == rirb_cnt guard). */
    /* RINTCNT: QEMU stops draining CORB while (rirb_count == rirb_cnt) and
     * only clears that counter when the RIRB interrupt is acknowledged.
     * Polled bring-up never takes that interrupt, so use the maximum count
     * (255) and clear RIRBSTS after every response (see hda_verb). */
    mmio_ww(R_RINTCNT, 0xFFu);
    mmio_wb(R_CORBCTL, CORBCTL_RUN);
    mmio_wb(R_RIRBCTL, RIRBCTL_IRQ_EN | RIRBCTL_DMA_EN | RIRBCTL_OVERRUN_EN);

    /* ---- Locate the codec from STATESTS (bit per codec address). */
    uint32_t sts = mmio_rw(R_STATESTS);
    hd_cad = 0xFFu;
    for (uint32_t cad = 0; cad < 8u; cad++) {
        if (sts & (1u << cad)) { hd_cad = (uint8_t)cad; break; }
    }
    if (hd_cad == 0xFFu) { hd_last_err = 3; return -3; }

    if (hda_codec_enumerate() != 0) { hd_last_err = 4; return -4; }
    if (hda_codec_setup() != 0)     { hd_last_err = 5; return -5; }

    /* Unmask our output stream + controller + global interrupt enable. */
    mmio_wl(R_INTCTL, INT_GLOBAL_EN | INT_CTRL_EN |
            (1u << HDA_SD_OUT0));

    /* INTx is level-triggered here: the IRQ handler acks INTSTS. */
    if (hd_irq_line < 16u) intr_unmask_irq((int)hd_irq_line);

    hd_ready = 1;
    return 0;
}

/* Debug: run one root-node vendor-id verb and record the raw outcome. */
int hda_dbg_verb(void) {
    uint32_t r = 0xDEADBEEFu;
    int rc = hda_verb(hd_cad, 0, AC_VERB_PARAMETERS, AC_PAR_VENDOR_ID, &r);
    hd_dbg_verb_rc = rc;
    hd_dbg_verb_resp = r;
    return rc;
}

int hda_start(const void *stereo_s16, uint32_t frames, uint32_t rate) {
    if (!hd_ready) return -8;                  /* ENOSYS: no card / init  */
    if (!stereo_s16 || !frames) return -22;     /* EINVAL                  */
    if (frames > HDA_CAP_FRAMES) return -22;   /* DMA ring too small      */
    (void)rate;                                 /* fixed 48 kHz, no resample */

    if (hd_busy) {
        (void)hda_playing();
        if (hd_busy) return -16;               /* EBUSY                   */
    }

    const uint8_t *src = (const uint8_t *)stereo_s16;
    uint32_t bytes = frames * 4u;              /* S16 stereo frame = 4 B  */
    /* Fill up to 3 DMA buffers.  A 250 ms block at 48 kHz is 48000 bytes =
     * three 16 KiB buffers; the old two-buffer ring topped out at 170 ms
     * (T-2026-12-08-05).  Byte loops: ring0 has no libc memcpy. */
    static const uint32_t buf_phys[3] = {
        HDA_BUF_A_PHYS, HDA_BUF_B_PHYS, HDA_BUF_C_PHYS
    };
    uint32_t used = 0, off = 0;
    while (off < bytes) {
        uint32_t chunk = bytes - off;
        if (chunk > HDA_BUF_BYTES) chunk = HDA_BUF_BYTES;
        volatile uint8_t *dst = (volatile uint8_t *)buf_phys[used];
        for (uint32_t i = 0; i < chunk; i++) dst[i] = src[off + i];
        hd_bdl[used].addr_lo = buf_phys[used];
        hd_bdl[used].addr_hi = 0u;
        hd_bdl[used].len     = chunk;
        hd_bdl[used].flags   = 0u;             /* IOC only on the last entry */
        off  += chunk;
        used += 1u;
    }
    hd_bdl[used - 1u].flags = BDL_FLAG_IOC;    /* note (5): last entry only  */

    uint32_t lvi = used - 1u;

    /* Program the stream descriptor.  Reset the stream first, then format /
     * BDL / CBL / LVI, and raise RUN last (edge-activated, note (4)). */
    mmio_wl(SD_BASE + SD_CTL, SD_CTL_RESET);
    mmio_ww(SD_BASE + SD_FORMAT, HDA_FMT_48K16S);
    mmio_wl(SD_BASE + SD_BDLPL, BDL_PHYS & ~0x7Fu);
    mmio_wl(SD_BASE + SD_BDLPU, 0u);
    mmio_wl(SD_BASE + SD_CBL, bytes);
    mmio_ww(SD_BASE + SD_LVI, (uint16_t)lvi);
    /* IOCE (bit 2) arms the completion interrupt; QEMU additionally latches
     * the completion flag in SD_CTL bit 26 (see intel_hda_xfer()). */
    mmio_wl(SD_BASE + SD_CTL,
            ((uint32_t)hd_stream_tag << SD_CTL_TAG_SHIFT) |
            SD_CTL_IOCE | SD_CTL_RUN);

    hd_done = 0;
    hd_start_tick = timer_ticks;
    /* 100 Hz PIT: frames / 48000 s * 100 ticks/s, +3 ticks slack. */
    hd_play_ticks = (frames * 100u) / 48000u + 3u;
    hd_busy = 1;
    hd_last_err = 0;
    return 0;                                  /* 0 = DMA armed (async)   */
}

int hda_playing(void) {
    if (!hd_ready) return 0;
    /* hda_irq() clears hd_busy on BCIS, so the "finished" test has to come
     * first -- otherwise the early return would leave the stream RUNning and
     * QEMU would keep looping the BDL (heard as a tone that never stops). */
    if (hd_done) { hda_stop(); return 0; }
    if (!hd_busy) return 0;

    uint8_t sts = mmio_rb(SD_BASE + SD_STS);
    /* Completion is latched by the IRQ handler: polling alone misses BCIS
     * because hda_irq() acks it, and a looping stream never reports
     * lpib >= cbl. */
    if (hd_done || (sts & SD_STS_COMPLETE) ||
        (mmio_rl(SD_BASE + SD_CTL) & SD_CTL_QEMU_BCIS)) {
        hda_stop();
        return 0;
    }
    if (sts & (SD_STS_FIFO_ERR | SD_STS_DESC_ERR)) {
        hd_underruns++;
        hda_stop();
        return 0;
    }
    uint32_t lpib = mmio_rl(SD_BASE + SD_LPIB);
    uint32_t cbl  = mmio_rl(SD_BASE + SD_CBL);
    if (cbl && lpib >= cbl) { hda_stop(); return 0; }

    /* READ ONLY difference; never spin waiting for timer_ticks. */
    uint32_t elapsed = timer_ticks - hd_start_tick;
    if (elapsed >= hd_play_ticks) {
        hd_underruns++;
        hda_stop();
        return 0;
    }
    return 1;
}

int hda_stop(void) {
    if (!hd_ready) return -8;
    /* Clear RUN, hold stream reset.  The codec stream callback is notified
     * on the RUN 1->0 edge (intel_hda_set_st_ctl). */
    mmio_wl(SD_BASE + SD_CTL, SD_CTL_RESET);
    hd_busy = 0;
    return 0;
}

int hda_irq(void) {
    if (!hd_ready) return 0;

    uint32_t intsts = mmio_rl(R_INTSTS);
    uint32_t mine = intsts & ((1u << HDA_SD_OUT0) | INT_CTRL_EN);
    if (!mine) return 0;                       /* spurious / other card   */

    uint8_t sts = mmio_rb(SD_BASE + SD_STS);
    uint8_t ack = sts & (SD_STS_COMPLETE | SD_STS_FIFO_ERR | SD_STS_DESC_ERR);
    if (ack) mmio_wb(SD_BASE + SD_STS, ack);   /* write-1-to-clear        */

    if (sts & SD_STS_COMPLETE) {
        hd_busy = 0;
        hd_done = 1;
    }
    if (sts & (SD_STS_FIFO_ERR | SD_STS_DESC_ERR)) {
        hd_underruns++;
    }

    /* Ack controller-level status (W1C). */
    mmio_wl(R_INTSTS, mine);
    hd_irq_count++;
    return 1;
}

int hda_irq_line(void) {
    if (!hd_probed) return -1;
    return (int)hd_irq_line;
}

uint32_t hda_caps(void) {
    /* bit1 16-bit, bit3 stereo, bit4 fixed 48 kHz. */
    return (1u << 1) | (1u << 3) | (1u << 4);
}

int hda_volume(int pct) {
    if (!hd_ready) return -8;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    hd_volume_pct = (uint8_t)pct;

    uint32_t gain = ((uint32_t)pct * HDA_AMP_STEPS) / 100u;
    uint32_t amp_flags = AC_AMP_SET_OUTPUT | AC_AMP_SET_LEFT | AC_AMP_SET_RIGHT;
    /* Mute bit stays clear; gain 0 at pct 0 is silence. */
    uint32_t payload = amp_flags | (gain & AC_AMP_GAIN_MASK);
    if (hda_verb(hd_cad, hd_dac_nid, AC_VERB_SET_AMP_GAIN_MUTE, payload, 0))
        return -1;
    return 0;
}

int hda_info(int what) {
    switch (what) {
    case HDA_INFO_READY:     return hd_ready ? 1 : 0;
    case HDA_INFO_PLAYING:   return hda_playing() ? 1 : 0;
    case HDA_INFO_IRQS:      return (int)hd_irq_count;
    case HDA_INFO_ERROR:     return hd_last_err;
    case HDA_INFO_BUFSZ:     return (int)(3u * HDA_BUF_BYTES);
    case HDA_INFO_RATE:      return (int)hd_rate;
    case HDA_INFO_CODEC_ID:  return (int)hd_codec_id;
    case HDA_INFO_GCAP:      return (int)hd_gcap;
    case HDA_INFO_UNDERRUNS: return (int)hd_underruns;
    case HDA_INFO_BAR_PHYS:  return (int)hd_bar_phys;
    case HDA_INFO_GCTL:      return hd_mmio ? (int)mmio_rw(R_GCTL) : -1;
    case HDA_INFO_STATESTS:  return hd_mmio ? (int)mmio_rw(R_STATESTS) : -1;
    case HDA_INFO_SDSTS:     return hd_mmio ? (int)mmio_rb(SD_BASE + SD_STS) : -1;
    case HDA_INFO_LPIB:      return hd_mmio ? (int)mmio_rl(SD_BASE + SD_LPIB) : -1;
    case HDA_INFO_CBL:       return hd_mmio ? (int)mmio_rl(SD_BASE + SD_CBL) : -1;
    case HDA_INFO_CORBCTL:   return hd_mmio ? (int)mmio_rb(R_CORBCTL) : -1;
    case HDA_INFO_CORBRP:    return hd_mmio ? (int)mmio_rw(R_CORBRP) : -1;
    case HDA_INFO_CORBWP:    return hd_mmio ? (int)mmio_rw(R_CORBWP) : -1;
    case HDA_INFO_RIRBCTL:   return hd_mmio ? (int)mmio_rb(R_RIRBCTL) : -1;
    case HDA_INFO_RIRBWP:    return hd_mmio ? (int)mmio_rw(R_RIRBWP) : -1;
    case HDA_INFO_RINTCNT:   return hd_mmio ? (int)mmio_rw(R_RINTCNT) : -1;
    case HDA_INFO_ICS:       return hd_mmio ? (int)mmio_rw(R_ICS) : -1;
    case HDA_INFO_INTSTS:    return hd_mmio ? (int)mmio_rl(R_INTSTS) : -1;
    case HDA_INFO_RIRBSTS:   return hd_mmio ? (int)mmio_rb(R_RIRBSTS) : -1;
    case HDA_INFO_VERB_RC:   return hd_dbg_verb_rc;
    case HDA_INFO_VERB_RESP: return (int)hd_dbg_verb_resp;
    case HDA_INFO_DONE:      return hd_done;
    case HDA_INFO_PTICKS:    return (int)hd_play_ticks;
    case HDA_INFO_ELAPSED:   return (int)(timer_ticks - hd_start_tick);
    case HDA_INFO_CTL:       return hd_mmio ? (int)mmio_rl(SD_BASE + SD_CTL) : -1;
    default:                 return -8;   /* ENOSYS */
    }
}
