/* nvme.c - minimal NVMe (NVM Express) read-only driver (2026-12-06, feat/hw-1206)
 *
 * Goal: prove that a PCIe NVMe controller can be driven far enough to read
 * LBA0, on QEMU's emulated NVMe (-device nvme).  Nothing here writes media:
 * the only commands issued are Identify (admin) and NVM Read (I/O).
 *
 * Flow:
 *   PCI scan (class 0x010802) -> BAR0/1 64-bit MMIO map -> controller reset
 *   -> admin SQ/CQ (depth 64) -> Identify CNS=1 (controller), CNS=2 (ns list)
 *   -> create I/O CQ/SQ qid=1 -> NVM Read LBA0 (1 block) -> hexdump 64 bytes.
 *
 * Every step reports to the serial log with a stable "nvme:" prefix so the
 * evidence file can be read without interpretation.
 */
#include "nvme.h"
#include "io.h"
#include "paging.h"
#include "serial_log.h"

/* ---- PCI config space (bare 0xCF8/0xCFC, same shape as ahci.c) ---------- */
static uint32_t pci_read(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    uint32_t a = 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)dev << 11)
               | ((uint32_t)fn << 8) | (off & 0xFCu);
    outl(0xCF8, a);
    return inl(0xCFC);
}
static void pci_write(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t v) {
    uint32_t a = 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)dev << 11)
               | ((uint32_t)fn << 8) | (off & 0xFCu);
    outl(0xCF8, a);
    outl(0xCFC, v);
}

/* ---- controller registers ---------------------------------------------- */
#define NV_CAP   0x00
#define NV_VS    0x08
#define NV_CC    0x14
#define NV_CSTS  0x1C
#define NV_AQA   0x24
#define NV_ASQ   0x28
#define NV_ACQ   0x30
#define NV_SQ0TDBL 0x1000

#define CC_EN     (1u << 0)
#define CSTS_RDY  (1u << 0)

#define ADM_QSIZE 64u
#define IO_QSIZE  16u

#define OP_ADMIN_CREATE_SQ 0x01
#define OP_ADMIN_CREATE_CQ 0x05
#define OP_ADMIN_IDENTIFY  0x06
#define OP_IO_READ         0x02

static volatile uint32_t *g_reg;      /* mapped BAR0 (controller regs + DBs) */
static uint32_t g_asq_pa, g_acq_pa, g_iosq_pa, g_iocq_pa;
static volatile uint32_t *g_asq, *g_acq, *g_iosq, *g_iocq;
static uint32_t g_cid;
static uint32_t g_adm_phase = 1, g_io_phase = 1;
static int g_ready;
static char g_model[41];

static uint32_t rd(uint32_t off) { return g_reg[off >> 2]; }
static void wr(uint32_t off, uint32_t v) { g_reg[off >> 2] = v; }
static uint32_t rd64lo(uint32_t off) { return g_reg[off >> 2]; }
static void wr64(uint32_t off, uint32_t lo, uint32_t hi) {
    g_reg[(off >> 2) + 1] = hi;
    g_reg[off >> 2] = lo;
}
static int wait_until(uint32_t off, uint32_t mask, int want) {
    for (uint32_t i = 0; i < 20000000u; i++)
        if (((rd(off) & mask) != 0) == (want != 0)) return 0;
    return -1;
}
static void hex2(uint8_t v) {
    const char *h = "0123456789abcdef";
    ser_putc(h[v >> 4]); ser_putc(h[v & 0xF]);
}
static void hex32(uint32_t v) {
    for (int s = 28; s >= 0; s -= 4) ser_putc("0123456789abcdef"[(v >> s) & 0xF]);
}

/* ---- admin command: returns NVMe status code (0 = success) -------------- */
static uint32_t adm_cmd(uint8_t opcode, uint32_t cdw10, uint32_t cdw11,
                        uint32_t prp1, uint32_t prp2) {
    volatile uint32_t *e = g_asq + (uint32_t)(g_cid % ADM_QSIZE) * 16u;
    for (int i = 0; i < 16; i++) e[i] = 0;
    e[0]  = (uint32_t)opcode | ((g_cid & 0xFFFFu) << 16);
    e[6]  = prp1;
    e[7]  = prp2;
    e[10] = cdw10;
    e[11] = cdw11;
    g_cid++;
    __asm__ volatile("sfence" ::: "memory");
    wr(NV_SQ0TDBL, g_cid % ADM_QSIZE);

    volatile uint32_t *cq = g_acq + (uint32_t)((g_cid - 1) % ADM_QSIZE) * 4u;
    for (uint32_t i = 0; i < 20000000u; i++) {
        uint32_t st = cq[3];           /* DW3: CID[15:0] | P:16 | SC[30:17] */
        if (((st >> 16) & 1u) == g_adm_phase) {
            wr(0x1004, (g_cid - 1) % ADM_QSIZE);   /* CQ0 head doorbell */
            return (st >> 17) & 0x7FFFu;
        }
    }
    return 0xFFFFu;
}

/* ---- I/O read: LBA -> one 512-byte block --------------------------------- */
static uint32_t io_read(uint32_t nsid, uint64_t lba, uint32_t prp1) {
    uint32_t slot = 0;
    volatile uint32_t *e = g_iosq + slot * 16u;
    for (int i = 0; i < 16; i++) e[i] = 0;
    e[0]  = OP_IO_READ | ((g_cid & 0xFFFFu) << 16);
    e[1]  = nsid;
    e[6]  = prp1;
    e[10] = (uint32_t)(lba & 0xFFFFFFFFu);
    e[11] = (uint32_t)(lba >> 32);
    e[12] = 0;                       /* NLB = 1 block (0-based) */
    g_cid++;
    __asm__ volatile("sfence" ::: "memory");
    wr(NV_SQ0TDBL + 8u, 1);          /* SQ1 tail = 1 */

    volatile uint32_t *cq = g_iocq + slot * 4u;
    for (uint32_t i = 0; i < 20000000u; i++) {
        uint32_t st = cq[3];
        if (((st >> 16) & 1u) == g_io_phase) {
            wr(0x1004 + 8u, 1);      /* CQ1 head = 1 */
            return (st >> 17) & 0x7FFFu;
        }
    }
    return 0xFFFFu;
}

int nvme_ready(void) { return g_ready; }

int nvme_probe(void) {
    if (g_ready) return 1;
    for (int bus = 0; bus < 8; bus++) {
        for (int dev = 0; dev < 32; dev++) {
            for (int fn = 0; fn < 8; fn++) {
                uint32_t id = pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0);
                if ((id & 0xFFFFu) == 0xFFFFu) continue;
                uint32_t cls = (pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x08) >> 8) & 0xFFFFFFu;
                if (cls != 0x010802u) continue;          /* NVMe */

                uint32_t cmd = pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x04);
                pci_write((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x04, cmd | 0x6u);

                uint32_t lo = pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x10) & ~0xFu;
                uint32_t hi = pci_read((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x14);
                uint32_t bar = lo;      /* QEMU places the 64-bit BAR < 4 GiB */
                if (!bar) { ser_write("nvme: BAR0 is zero\n"); continue; }
                /* Map the register page + the doorbell page as UC.  The LFB
                 * helper leaves plain WB attributes, which swallows MMIO
                 * writes in cache: QEMU never sees the SQ doorbell and the
                 * admin command times out with no completion. */
                paging_kmap(bar, bar, 1);
                paging_kmap(bar + 0x1000u, bar + 0x1000u, 1);
                g_reg = (volatile uint32_t *)bar;

                ser_write("nvme: ctrl ");
                hex2((uint8_t)(id & 0xFF)); hex2((uint8_t)((id >> 8) & 0xFF));
                ser_write(":"); hex2((uint8_t)(id >> 16)); hex2((uint8_t)((id >> 24) & 0xFF));
                ser_write(" bar=0x"); hex32(bar);
                ser_write(" cap=0x"); hex32(rd64lo(NV_CAP));
                ser_write("\n");

                /* reset: EN=0, wait RDY=0 */
                wr(NV_CC, 0);
                if (wait_until(NV_CSTS, CSTS_RDY, 0) != 0) {
                    ser_write("nvme: CC.EN=0 timeout\n"); continue;
                }
                g_asq_pa = frame_alloc(); g_acq_pa = frame_alloc();
                g_iosq_pa = frame_alloc(); g_iocq_pa = frame_alloc();
                if (!g_asq_pa || !g_acq_pa || !g_iosq_pa || !g_iocq_pa) {
                    ser_write("nvme: queue frame alloc failed\n"); continue;
                }
                g_asq = (volatile uint32_t *)g_asq_pa;
                g_acq = (volatile uint32_t *)g_acq_pa;
                g_iosq = (volatile uint32_t *)g_iosq_pa;
                g_iocq = (volatile uint32_t *)g_iocq_pa;
                for (uint32_t i = 0; i < 1024u; i++) {
                    g_asq[i] = 0; g_acq[i] = 0; g_iosq[i] = 0; g_iocq[i] = 0;
                }
                g_cid = 0;

                wr(NV_AQA, (ADM_QSIZE - 1u) | ((ADM_QSIZE - 1u) << 16));
                wr64(NV_ASQ, g_asq_pa, 0);
                wr64(NV_ACQ, g_acq_pa, 0);
                /* EN=1, IOSQES=6, IOCQES=4, MPS=0 (4 KiB), CSS=NVM */
                wr(NV_CC, CC_EN | (6u << 16) | (4u << 20));
                if (wait_until(NV_CSTS, CSTS_RDY, 1) != 0) {
                    ser_write("nvme: CC.EN=1 / CSTS.RDY timeout\n"); continue;
                }
                ser_write("nvme: controller ready\n");

                /* Identify controller -> model string at offset 24 */
                uint32_t idbuf = frame_alloc();
                if (!idbuf) { ser_write("nvme: id buffer alloc failed\n"); continue; }
                uint32_t st = adm_cmd(OP_ADMIN_IDENTIFY, 1u, 0, idbuf, 0);
                if (st != 0) {
                    ser_write("nvme: identify(CNS=1) failed sc=0x"); hex32(st);
                    ser_write("\n"); continue;
                }
                {
                    const uint8_t *p = (const uint8_t *)idbuf + 24;
                    int k = 0;
                    for (; k < 40 && p[k] && p[k] != ' '; k++) g_model[k] = (char)p[k];
                    g_model[k] = 0;
                }
                ser_write("nvme: model=");
                ser_write(g_model);
                ser_write(" ns=");
                {
                    uint8_t *ns = (uint8_t *)idbuf;
                    uint32_t n = *(uint32_t *)(ns + 516);   /* NN */
                    char b[12]; int k = 0;
                    if (!n) b[k++] = '0';
                    while (n) { b[k++] = (char)('0' + n % 10u); n /= 10u; }
                    while (k) ser_putc(b[--k]);
                }
                ser_write("\n");

                /* namespace list (CNS=2) -> nsid */
                uint32_t nsl = frame_alloc();
                st = adm_cmd(OP_ADMIN_IDENTIFY, 2u, 0, nsl, 0);
                uint32_t nsid = 1;
                if (st == 0) {
                    nsid = *(uint32_t *)nsl;
                    if (!nsid) nsid = 1;
                }
                ser_write("nvme: nsid=");
                {
                    char b[12]; int k = 0; uint32_t v = nsid;
                    if (!v) b[k++] = '0';
                    while (v) { b[k++] = (char)('0' + v % 10u); v /= 10u; }
                    while (k) ser_putc(b[--k]);
                }
                ser_write("\n");

                /* create I/O CQ qid=1, then SQ qid=1 (both PC=1) */
                st = adm_cmd(OP_ADMIN_CREATE_CQ, 1u | ((IO_QSIZE - 1u) << 16),
                             1u, g_iocq_pa, 0);
                if (st != 0) {
                    ser_write("nvme: create CQ failed sc=0x"); hex32(st);
                    ser_write(" csts=0x"); hex32(rd(NV_CSTS));
                    ser_write("\n");
                    continue;
                }
                st = adm_cmd(OP_ADMIN_CREATE_SQ, 1u | ((IO_QSIZE - 1u) << 16),
                             1u | (1u << 16), g_iosq_pa, 0);
                if (st != 0) {
                    ser_write("nvme: create SQ failed sc=0x"); hex32(st);
                    ser_write(" csts=0x"); hex32(rd(NV_CSTS));
                    ser_write("\n");
                    continue;
                }
                ser_write("nvme: io queues ready (qid=1 depth=");
                ser_write("16)\n");

                /* read LBA0 into a fresh frame, hexdump first 64 bytes */
                uint32_t buf = frame_alloc();
                if (!buf) { ser_write("nvme: data buffer alloc failed\n"); continue; }
                st = io_read(nsid, 0, buf);
                if (st != 0) {
                    ser_write("nvme: read LBA0 failed sc=");
                    for (int s = 12; s >= 0; s -= 4) hex2((uint8_t)((st >> s) & 0xF));
                    ser_write("\n");
                    continue;
                }
                {
                    const uint8_t *p = (const uint8_t *)buf;
                    ser_write("nvme: LBA0[0..63]=");
                    for (int i = 0; i < 64; i++) {
                        if (i && (i % 16) == 0) ser_write(" ");
                        hex2(p[i]);
                    }
                    ser_write("\n");
                    ser_write("nvme: mbr_sig55aa=");
                    ser_write((p[510] == 0x55 && p[511] == 0xAA) ? "yes" : "no");
                    ser_write("\n");
                }
                g_ready = 1;
                return 1;
            }
        }
    }
    ser_write("nvme: no controller\n");
    return 0;
}

int nvme_read_lba(uint64_t lba, void *buf) {
    if (!g_ready || !buf) return -1;
    return (int)io_read(1, lba, (uint32_t)buf);
}

const char *nvme_model(void) { return g_model; }
