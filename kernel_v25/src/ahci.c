/* ahci.c - AHCI (SATA) probe + S2 DMA command-path skeleton (hardened).
 *
 * Source of the register map and start sequence: upstream CatOS-Next
 * SATA_SMP_NOTES.md (Apache-2.0).  Re-implemented against our own paging,
 * serial and frame allocator; no upstream code is copied.
 *
 * Safety boundary: the probe still does NOT register a block device, and
 * the ATA PIO driver remains the only disk backend FAT can reach.  The S2
 * transfer path below (READ/WRITE DMA EXT, LBA48 FIS, PRDT layout,
 * polled completion) is code-first: it programs command headers / command
 * tables / PRDT entries per spec, but every entry point refuses a request
 * when the port record, frames or bounce buffer are unavailable.  It has
 * not been QEMU/probe validated; no mount/FAT code may call it until the
 * block-layer registration and read-consistency probe land in a later
 * batch.
 *
 * This round: slot-0 allocation boundary, busy-slot guard, polled-completion
 * timeout vs device-error subdivision, and a scatter-gather segment array
 * sized for AHCI_PRDT_MAX entries (still one bounce segment transmitted).
 */

#include "ahci.h"
#include "io.h"
#include "paging.h"
#include "serial_log.h"
#include "vga.h"
#include "kstring.h"

/* ---- PCI config (bare 0xCF8/0xCFC) ---------------------------------- */
static uint32_t pci_read(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)dev << 11) | ((uint32_t)fn << 8) |
                    (off & 0xFCu);
    outl(0xCF8, addr);
    return inl(0xCFC);
}
static void pci_write(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t v) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)dev << 11) | ((uint32_t)fn << 8) |
                    (off & 0xFCu);
    outl(0xCF8, addr);
    outl(0xCFC, v);
}

/* ---- tiny output helpers -------------------------------------------- */
static void ohex(uint32_t v) {
    static const char *h = "0123456789abcdef";
    char b[11];
    b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 8; i++) b[2 + i] = h[(v >> (28 - i * 4)) & 0xF];
    b[10] = 0;
    vga_write(b);
    ser_write(b);
}
static void ohex4(uint32_t v) {
    static const char *h = "0123456789abcdef";
    char b[5];
    for (int i = 0; i < 4; i++) b[i] = h[(v >> (12 - i * 4)) & 0xF];
    b[4] = 0;
    vga_write(b);
    ser_write(b);
}
static void odec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) b[n++] = '0';
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    char o[13]; int k = 0;
    while (n) o[k++] = b[--n];
    o[k] = 0;
    vga_write(o);
    ser_write(o);
}
static void omsg(const char *s) { vga_write(s); ser_write(s); }

/* ---- AHCI register map (GHC is at 0x04, NOT 0x00: CAP is 0x00) ------ */
#define AHCI_CAP   0x00u
#define AHCI_GHC   0x04u
#define AHCI_IS    0x08u
#define AHCI_PI    0x0Cu
#define AHCI_VS    0x10u
#define GHC_AE     (1u << 31)
#define GHC_RST    (1u << 0)

#define PORT_BASE(p) (0x100u + (uint32_t)(p) * 0x80u)
#define PXCLB   0x00u
#define PXFB    0x08u
#define PXIS    0x10u
#define PXIE    0x14u
#define PXCMD   0x18u
#define PXTFD   0x20u
#define PXSIG   0x24u
#define PXSSTS  0x28u
#define PXCI    0x38u
#define CMD_ST  (1u << 0)
#define CMD_FRE (1u << 4)
#define CMD_FR  (1u << 14)
#define CMD_CR  (1u << 15)
#define GHC_IE  (1u << 1)

/* ---- Command header (32 B / slot) layout, AHCI spec 4.3.1 ------------- */
#define CHDR_CFL(x)    ((uint32_t)(x) & 0x0Fu)   /* command FIS length (dwords) */
#define CHDR_W         (1u << 5)                 /* write direction */
#define CHDR_C         (1u << 10)                /* clear busy on OK */
#define CHDR_PRDTL(x)  ((uint32_t)(x) << 16)     /* PRDT entries */
#define CHDR_CTBA      0x08u                     /* command table addr (DW2) */
#define CHDR_CTBAU     0x0Cu                     /* command table addr high (DW3) */

/* ---- Command table layout, AHCI spec 4.3.2 --------------------------- */
#define CT_FIS_OFF     0x00u    /* H2D FIS, 64 B */
#define CT_PRDT_OFF    0x80u    /* PRDT array, 16 B / entry */
#define PRD_DBA        0x00u
#define PRD_DBAU       0x04u
#define PRD_RES        0x08u
#define PRD_DBC        0x0Cu    /* DBC 0..15, IPC 16, PRD 17 */
#define PRD_DBC_MASK   0x0000FFFFu
#define PRD_IPC        (1u << 16)
#define PRD_PRDT       (1u << 17)

/* ATA command set used by the S2 path (LBA48). */
#define ATA_READ_DMA_EXT  0x25u
#define ATA_WRITE_DMA_EXT 0x35u

/* One bounce frame (4 KiB) holds 8 x 512 B sectors.  Multi-frame PRDT
 * scatter-gather and a DMA frame pool are a follow-up; this round keeps a
 * single-slot, single-segment transfer. */
#define AHCI_XFER_MAX     8u

/* Max PRDT entries per command header (reserve for scatter-gather).  The
 * command table frame is 4 KiB; the 0x80 PRDT region holds
 * AHCI_PRDT_MAX x 16 B = 128 B, leaving the rest of the frame reserved. */
#define AHCI_PRDT_MAX     8u

/* Transfer result codes.  Non-zero always means failure.
 *   AHCI_ENODEV (-1): no recorded/absent port, missing frame, or invalid args.
 *   AHCI_EIO    (-2): slot busy, LBA over-range, bounce alloc failure,
 *                      completion timeout, or device ERR status.
 * A missing/non-backend device still returns -1 (ENODEV); the ATA PIO
 * fallback is untouched. */
#define AHCI_ENODEV       (-1)
#define AHCI_EIO          (-2)

/* One scatter-gather segment (physical address + byte count), used to fill
 * a PRDT entry.  This round the caller supplies one segment per transfer;
 * the array shape below is the multi-frame reservation. */
typedef struct {
    uint32_t phys;
    uint32_t bytes;
} ahci_seg_t;

static uint32_t rd(uint32_t bar, uint32_t off) {
    return *(volatile uint32_t *)(bar + off);
}
static void wr(uint32_t bar, uint32_t off, uint32_t v) {
    *(volatile uint32_t *)(bar + off) = v;
    __asm__ volatile ("" ::: "memory");
}

/* R17: retain discovered controllers so the shutdown path can stop every
 * port without re-scanning PCI.  The BAR mappings installed by ahci_probe()
 * stay mapped; this driver never registered a block device. */
#define AHCI_MAX_CTRL 4
static uint32_t ahci_ctrl_bar[AHCI_MAX_CTRL];
static uint32_t ahci_ctrl_pi[AHCI_MAX_CTRL];
static int      ahci_nctrl  = 0;
static int      ahci_stopped = 0;

/* Per-port record filled by probe_port().  The command frames below are
 * retained for the S2 DMA command path; they are not wired to any block
 * device yet.  The ATA PIO path remains the only active disk backend. */
#define AHCI_MAX_PORT 8
typedef struct {
    uint32_t bar;
    uint8_t  ctrl;    /* controller index in ahci_ctrl_* */
    uint8_t  port;    /* SATA port number on the controller */
    uint8_t  present;
    uint8_t  nslots;  /* command slots this round: 1 (serial, no NCQ) */
    uint32_t sectors;
    char     model[41];
    uint32_t cl;   /* command list frame  (physical) */
    uint32_t fis;  /* FIS receive frame   (physical) */
    uint32_t ct;   /* command table frame (physical) */
    uint32_t buf;  /* IDENTIFY data frame (physical) */
    uint32_t xfer; /* DMA bounce frame    (physical) */
    uint8_t  busy; /* slot 0 occupied flag (single slot this round) */
} ahci_port_t;

static ahci_port_t g_port[AHCI_MAX_PORT];
static int         g_nport = 0;

/* Poll until (v & mask) == want, up to ~2e6 reads.  PIT-free so the probe
 * can run before/after interrupts without depending on timer_ticks. */
static int wait_bits(uint32_t bar, uint32_t off, uint32_t mask, uint32_t want) {
    for (uint32_t i = 0; i < 2000000u; i++) {
        uint32_t v = rd(bar, off);
        if ((v & mask) == want) return 0;
    }
    return -1;
}

static void model_string(const uint16_t *id, char out[41]) {
    int k = 0;
    for (int w = 27; w <= 46 && k < 40; w++) {
        out[k++] = (char)(id[w] >> 8);
        out[k++] = (char)(id[w] & 0xFF);
    }
    while (k > 0 && (out[k - 1] == ' ' || out[k - 1] == 0)) k--;
    out[k] = 0;
}

static void probe_port(uint32_t bar, int ctrl, int port) {
    uint32_t pb = PORT_BASE(port);
    uint32_t ssts = rd(bar, pb + PXSSTS);
    uint32_t sig  = rd(bar, pb + PXSIG);
    uint32_t det  = ssts & 0x0Fu;

    omsg("ahci: ctrl "); odec((uint32_t)ctrl);
    omsg(" port "); odec((uint32_t)port);
    omsg(" det="); odec(det);
    omsg(" sig0="); ohex(sig);
    omsg("\n");
    if (det != 3) return;                 /* no device / not ready */

    /* Stop the port before touching CLB/FB: ST first, then FRE.  Waiting
     * for FR=0 while FRE is still set would just burn the poll budget. */
    uint32_t cmd = rd(bar, pb + PXCMD);
    cmd &= ~CMD_ST;
    wr(bar, pb + PXCMD, cmd);
    (void)wait_bits(bar, pb + PXCMD, CMD_CR, 0);
    cmd &= ~CMD_FRE;
    wr(bar, pb + PXCMD, cmd);
    (void)wait_bits(bar, pb + PXCMD, CMD_FR, 0);

    uint32_t *cl  = (uint32_t *)kzalloc_frame();
    uint32_t *fis = (uint32_t *)kzalloc_frame();
    uint32_t *ct  = (uint32_t *)kzalloc_frame();
    uint32_t *buf = (uint32_t *)kzalloc_frame();
    if (!cl || !fis || !ct || !buf) {
        omsg("ahci: out of frames, probe skipped\n");
        return;
    }
    /* All four frames are 4 KiB aligned; 1 KiB CL and 256 B FIS/CT
     * alignment requirements are satisfied by that. */
    wr(bar, pb + PXCLB, (uint32_t)cl);
    wr(bar, pb + PXFB,  (uint32_t)fis);
    wr(bar, pb + PXIS,  0xFFFFFFFFu);
    cmd = rd(bar, pb + PXCMD);
    cmd |= CMD_FRE;
    wr(bar, pb + PXCMD, cmd);
    if (wait_bits(bar, pb + PXCMD, CMD_FR, CMD_FR) != 0) {
        omsg("ahci: FRE/FR timeout\n");
        return;
    }
    cmd |= CMD_ST;
    wr(bar, pb + PXCMD, cmd);
    if (wait_bits(bar, pb + PXCMD, CMD_CR, CMD_CR) != 0) {
        omsg("ahci: ST/CR timeout\n");
        return;
    }

    /* Command header: CFL=5 (20-byte H2D FIS), C=1, PRDTL=1.
     * FIS lives in the command table at CTBA, NOT in this header. */
    cl[0] = 5u | (1u << 10) | (1u << 16);
    cl[1] = 0;
    cl[2] = (uint32_t)ct;
    cl[3] = 0;

    uint8_t *cfis = (uint8_t *)ct;
    for (int i = 0; i < 64; i++) cfis[i] = 0;
    cfis[0] = 0x27;          /* H2D Register FIS */
    cfis[1] = 0x80;          /* C=1 */
    cfis[2] = 0xEC;          /* IDENTIFY DEVICE */
    cfis[7] = 0x00;          /* device: LBA, CHS bits zero */
    cfis[12] = 1;            /* count low */

    uint8_t *prdt = (uint8_t *)ct + 0x80;
    *(uint32_t *)(prdt + 0) = (uint32_t)buf;
    *(uint32_t *)(prdt + 4) = 0;
    *(uint32_t *)(prdt + 8) = 0;       /* reserved */
    *(uint32_t *)(prdt + 12) = 511u;   /* DBC = bytes - 1 */

    wr(bar, pb + PXIS, 0xFFFFFFFFu);
    wr(bar, pb + PXCI, 1u);
    if (wait_bits(bar, pb + PXCI, 1u, 0) != 0) {
        omsg("ahci: IDENTIFY timeout, IS="); ohex(rd(bar, pb + PXIS));
        omsg(" TFD="); ohex(rd(bar, pb + PXTFD)); omsg("\n");
        return;
    }
    uint32_t is = rd(bar, pb + PXIS);
    uint32_t tfd = rd(bar, pb + PXTFD);
    uint32_t sig_after = rd(bar, pb + PXSIG);
    if (tfd & 0x01u) {
        omsg("ahci: IDENTIFY failed, IS="); ohex(is);
        omsg(" TFD="); ohex(tfd); omsg("\n");
        return;
    }

    const uint16_t *id = (const uint16_t *)buf;
    char model[41];
    model_string(id, model);

    uint32_t lba28 = (uint32_t)id[60] | ((uint32_t)id[61] << 16);
    uint32_t lo = (uint32_t)id[100] | ((uint32_t)id[101] << 16);
    uint32_t hi = (uint32_t)id[102] | ((uint32_t)id[103] << 16);
    uint32_t sectors = (hi == 0) ? lo : 0;

    if (g_nport < AHCI_MAX_PORT) {
        ahci_port_t *ps = &g_port[g_nport];
        ps->bar     = bar;
        ps->ctrl    = (uint8_t)ctrl;
        ps->port    = (uint8_t)port;
        ps->present = 1;
        ps->nslots  = 1;
        ps->sectors = sectors;
        memcpy(ps->model, model, 40);
        ps->model[40] = 0;
        ps->cl  = (uint32_t)cl;
        ps->fis = (uint32_t)fis;
        ps->ct  = (uint32_t)ct;
        ps->buf = (uint32_t)buf;
        ps->xfer = 0;
        ps->busy = 0;
        g_nport++;
    }

    omsg("ahci: disk ctrl "); odec((uint32_t)ctrl);
    omsg("/port "); odec((uint32_t)port);
    omsg(" model=\""); omsg(model); omsg("\"");
    omsg(" sig="); ohex(sig_after);
    if (hi == 0) {
        omsg(" sectors="); odec(sectors);
        omsg(" ("); odec(sectors / 2048u); omsg(" MiB)");
    } else {
        omsg(" lba48hi="); ohex(hi);
        omsg(" lba48lo="); ohex(lo);
    }
    if (lba28 && hi == 0 && sectors == 0) { omsg(" lba28="); odec(lba28); }
    omsg("\n");
}

int ahci_probe(void) {
    if (ahci_stopped) return 0;   /* R17: post-shutdown, no new activity */
    int found = 0;
    for (int bus = 0; bus < 16 && found < 4; bus++) {
        for (int dev = 0; dev < 32 && found < 4; dev++) {
            for (int fn = 0; fn < 8 && found < 4; fn++) {
                uint32_t id = pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0);
                if ((id & 0xFFFFu) == 0xFFFFu) continue;
                uint32_t cls = (pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x08) >> 8) & 0xFFFFFFu;
                if (cls != 0x010601u) continue;      /* AHCI 1.0 */

                uint32_t cmd = pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x04);
                pci_write((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x04, cmd | 0x6u);

                uint32_t abar = pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x24) & ~0xFu;
                if (!abar) continue;
                void *m = vbe_lfb_map(abar, 0x2000);
                if (!m) {
                    omsg("ahci: BAR5 map failed\n");
                    continue;
                }
                uint32_t bar = (uint32_t)m;
                uint32_t cap = rd(bar, AHCI_CAP);
                uint32_t pi  = rd(bar, AHCI_PI);
                uint32_t vs  = rd(bar, AHCI_VS);

                omsg("ahci: ctrl "); odec((uint32_t)found);
                omsg(" "); ohex4(id & 0xFFFFu); omsg(":"); ohex4(id >> 16);
                omsg(" v"); ohex4(vs >> 16); omsg("."); ohex4(vs & 0xFFFFu);
                omsg(" cap="); ohex(cap);
                omsg(" pi="); ohex(pi); omsg("\n");

                /* AE -> RST -> AE.  The reset must complete before any
                 * port register is trusted. */
                uint32_t ghc = rd(bar, AHCI_GHC);
                wr(bar, AHCI_GHC, ghc | GHC_AE);
                wr(bar, AHCI_GHC, (ghc | GHC_AE) | GHC_RST);
                if (wait_bits(bar, AHCI_GHC, GHC_RST, 0) != 0) {
                    omsg("ahci: GHC.RST timeout\n");
                    continue;
                }
                wr(bar, AHCI_GHC, GHC_AE);
                pi = rd(bar, AHCI_PI);   /* reset may change implemented ports */

                if (ahci_nctrl < AHCI_MAX_CTRL) {
                    ahci_ctrl_bar[ahci_nctrl] = bar;
                    ahci_ctrl_pi[ahci_nctrl]  = pi;
                    ahci_nctrl++;
                }
                found++;
                /* First implemented port with a device; fall back to DET=3
                 * when PxSIG still reads 0xFFFFFFFF (QEMU ich9-ahci does
                 * this before the port is started). */
                int chosen = -1;
                for (int p = 0; p < 32; p++) {
                    if (!(pi & (1u << p))) continue;
                    uint32_t pb = PORT_BASE(p);
                    uint32_t sig = rd(bar, pb + PXSIG);
                    uint32_t det = rd(bar, pb + PXSSTS) & 0x0Fu;
                    if (det == 3 && (sig == 0x101u || sig == 0u || sig == 0xFFFFFFFFu)) {
                        chosen = p; break;
                    }
                }
                if (chosen < 0) {
                    omsg("ahci: ctrl "); odec((uint32_t)(found - 1));
                    omsg(" no ready port\n");
                } else {
                    probe_port(bar, found - 1, chosen);
                }
            }
        }
    }
    if (!found) omsg("ahci: no AHCI controller (ATA PIO remains the disk path)\n");
    return found;
}

/* ---- R17 shutdown: stop every discovered port -------------------------- */
static int stop_port(uint32_t bar, int port) {
    uint32_t pb  = PORT_BASE(port);
    uint32_t det = rd(bar, pb + PXSSTS) & 0x0Fu;
    uint32_t cmd = rd(bar, pb + PXCMD);
    /* ST first, then FRE -- same order as the IDENTIFY bring-down. */
    cmd &= ~CMD_ST;
    wr(bar, pb + PXCMD, cmd);
    int cr_to = wait_bits(bar, pb + PXCMD, CMD_CR, 0);
    cmd &= ~CMD_FRE;
    wr(bar, pb + PXCMD, cmd);
    int fr_to = wait_bits(bar, pb + PXCMD, CMD_FR, 0);
    uint32_t after = rd(bar, pb + PXCMD);
    uint32_t cr = (after & CMD_CR) ? 1u : 0u;
    uint32_t fr = (after & CMD_FR) ? 1u : 0u;
    uint32_t timeout = (cr_to != 0 || fr_to != 0) ? 1u : 0u;
    omsg("AHCI:stop port="); odec((uint32_t)port);
    omsg(" det="); odec(det);
    omsg(" cr="); odec(cr);
    omsg(" fr="); odec(fr);
    omsg(" timeout="); odec(timeout); omsg("\n");
    return (cr == 0 && fr == 0 && timeout == 0) ? 0 : -1;
}

int ahci_stop_all(void) {
    if (ahci_stopped) return 1;
    if (ahci_nctrl == 0) {
        /* Defensive fallback: if probe was never called (or moved/failed),
         * run one self-check before declaring "no AHCI", so a real
         * controller is not misreported as ahci=none. */
        ahci_probe();
    }
    if (ahci_nctrl == 0) {
        omsg("ahci=none\n");
        return 0;
    }
    int ok = 0, fail = 0;
    for (int c = 0; c < ahci_nctrl; c++) {
        uint32_t bar = ahci_ctrl_bar[c];
        uint32_t pi  = ahci_ctrl_pi[c];
        for (int p = 0; p < 32; p++) {
            if (!(pi & (1u << p))) continue;
            if (stop_port(bar, p) == 0) ok++; else fail++;
        }
    }
    /* A per-port failure does not change the overall result (the driver is
     * probe-only and has no queued commands), but it must be visible here. */
    omsg("AHCI:stop-all ok="); odec((uint32_t)ok);
    omsg(" fail="); odec((uint32_t)fail); omsg("\n");
    ahci_stopped = 1;
    return 1;
}

int ahci_is_stopped(void) { return ahci_stopped; }

/* ---- Block-backend skeleton (S2 command path, code-first) --------------
 * The probe records controller/port state but registers no block device.
 * The transfer helpers below program the command header, LBA48 FIS and
 * PRDT entry per spec; they refuse when the port record / frames / bounce
 * buffer are missing.  Completion is polled; interrupt enable (GHC.IE /
 * PxIE + ISR registration) is a follow-up.  Not QEMU-validated yet: keep
 * the ATA PIO path as the only FAT-reachable backend. */

static ahci_port_t *port_find(int ctrl, int port) {
    for (int i = 0; i < g_nport; i++)
        if (g_port[i].ctrl == (uint8_t)ctrl && g_port[i].port == (uint8_t)port)
            return &g_port[i];
    return 0;
}

/* Program slot 0: command header, LBA48 H2D FIS and PRDT entries from the
 * segment array, then poll PxCI for completion.  Single slot this round;
 * nseg <= AHCI_PRDT_MAX.  Returns 0 ok / AHCI_ENODEV / AHCI_EIO. */
static int ahci_submit(ahci_port_t *ps, uint8_t cmd, uint32_t lba,
                       uint8_t count, const ahci_seg_t *segs, uint32_t nseg,
                       int write) {
    const uint32_t slot = 0;
    if (slot >= ps->nslots || nseg == 0 || nseg > AHCI_PRDT_MAX)
        return AHCI_EIO;

    uint32_t pb = PORT_BASE(ps->port);
    volatile uint32_t *cl = (volatile uint32_t *)ps->cl;
    uint8_t *ct = (uint8_t *)ps->ct;

    for (int i = 0; i < 256; i++) ct[i] = 0;

    /* Command header, slot 0: CFL=5 dword FIS, C=1, PRDTL=nseg, W=write. */
    cl[0] = CHDR_CFL(5) | CHDR_C | CHDR_PRDTL(nseg) | (write ? CHDR_W : 0u);
    cl[1] = 0;
    cl[2] = ps->ct;
    cl[3] = 0;

    /* LBA48 H2D register FIS (20 bytes, padded into the 64 B FIS area). */
    uint8_t *fis = ct + CT_FIS_OFF;
    fis[0]  = 0x27;
    fis[1]  = 0x80;                       /* C=1 */
    fis[2]  = cmd;
    fis[3]  = 0;                          /* feature low */
    fis[4]  = count;                      /* sector count low */
    fis[5]  = 0;                          /* sector count high */
    fis[6]  = (uint8_t)(lba & 0xFFu);
    fis[7]  = (uint8_t)((lba >> 8)  & 0xFFu);
    fis[8]  = (uint8_t)((lba >> 16) & 0xFFu);
    fis[9]  = 0x40;                       /* device: LBA mode */
    fis[10] = (uint8_t)((lba >> 24) & 0xFFu);
    fis[11] = 0;                          /* LBA 40..47 high (32-bit LBA this round) */
    fis[12] = 0;
    fis[13] = 0;                          /* feature high */

    /* PRDT entries: one segment each; the last entry carries PRD=1. */
    for (uint32_t i = 0; i < nseg; i++) {
        uint8_t *pr = ct + CT_PRDT_OFF + i * 16u;
        *(uint32_t *)(pr + PRD_DBA)  = segs[i].phys;
        *(uint32_t *)(pr + PRD_DBAU) = 0;
        *(uint32_t *)(pr + PRD_RES) = 0;
        uint32_t dbc = segs[i].bytes - 1u;
        uint32_t prd = (i + 1u == nseg) ? PRD_PRDT : 0u;
        *(uint32_t *)(pr + PRD_DBC) = (dbc & PRD_DBC_MASK) | prd;
    }

    wr(ps->bar, pb + PXIS, 0xFFFFFFFFu);
    wr(ps->bar, pb + PXCI, 1u << slot);

    /* Completion: polled fallback.  AHCI interrupts are not enabled this
     * round; PxIE/GHC.IE stay cleared and no ISR is registered.  Timeout
     * and device ERR are both EIO, with IS/TFD dumped for the serial log. */
    if (wait_bits(ps->bar, pb + PXCI, 1u << slot, 0) != 0) {
        omsg("ahci: DMA timeout IS="); ohex(rd(ps->bar, pb + PXIS));
        omsg(" TFD="); ohex(rd(ps->bar, pb + PXTFD)); omsg("\n");
        return AHCI_EIO;
    }
    uint32_t tfd = rd(ps->bar, pb + PXTFD);
    if (tfd & 0x01u) {
        omsg("ahci: DMA ERR IS="); ohex(rd(ps->bar, pb + PXIS));
        omsg(" TFD="); ohex(tfd); omsg("\n");
        return AHCI_EIO;
    }
    return 0;
}

static int ahci_xfer(int ctrl, int port, uint32_t lba, uint8_t count,
                     void *buf, int write) {
    if (ahci_stopped || count == 0 || count > AHCI_XFER_MAX || !buf)
        return AHCI_ENODEV;
    ahci_port_t *ps = port_find(ctrl, port);
    if (!ps || !ps->present || !ps->cl || !ps->ct) return AHCI_ENODEV;
    if (ps->busy) return AHCI_EIO;
    if (ps->sectors && (uint64_t)lba + count > ps->sectors) return AHCI_EIO;

    if (!ps->xfer) {
        void *f = kzalloc_frame();
        if (!f) return AHCI_EIO;
        ps->xfer = (uint32_t)f;
    }
    uint8_t *xfer = (uint8_t *)ps->xfer;

    if (write) memcpy(xfer, buf, (uint32_t)count * 512u);

    ahci_seg_t seg;
    seg.phys  = ps->xfer;
    seg.bytes = (uint32_t)count * 512u;

    ps->busy = 1;
    int rc = ahci_submit(ps, write ? ATA_WRITE_DMA_EXT : ATA_READ_DMA_EXT,
                         lba, count, &seg, 1u, write);
    ps->busy = 0;

    if (rc == 0 && !write) memcpy(buf, xfer, (uint32_t)count * 512u);
    return rc;
}

int ahci_disk_count(void) { return g_nport; }

const char *ahci_disk_model(int i) {
    if (i < 0 || i >= g_nport) return "";
    return g_port[i].model;
}

uint32_t ahci_disk_sectors(int i) {
    if (i < 0 || i >= g_nport) return 0;
    return g_port[i].sectors;
}

int ahci_read_sectors(int ctrl, int port, uint32_t lba, uint8_t count, void *buf) {
    return ahci_xfer(ctrl, port, lba, count, buf, 0);
}

int ahci_write_sectors(int ctrl, int port, uint32_t lba, uint8_t count, const void *buf) {
    return ahci_xfer(ctrl, port, lba, count, (void *)buf, 1);
}
