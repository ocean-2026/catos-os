/*
 * smp.c -- SMP topology observation + AP release (see include/smp.h).
 *
 * v2.86: MADT/CPUID enumeration, BSP LAPIC base/MSR inspection, and a
 * MINIMAL AP release: one AP is started through the real LAPIC
 * INIT-SIPI-SIPI path with a 16->32 bit trampoline at physical 0x8000
 * (src/cpu.s, _smp_tramp_*).  The AP reads its own APIC ID, prints one
 * serial line and parks in cli;hlt.
 *
 * Still NOT done on purpose: no IOAPIC reprogramming, no per-core GDT/TSS,
 * no scheduler changes -- the BSP keeps running every task (UP schedule).
 */

#include "smp.h"
#include "acpi.h"
#include "task.h"
#include "paging.h"
#include "cpu.h"
#include "intr.h"
#include "vga.h"
#include "serial_log.h"
#include <stdint.h>

static int      fw_cpus;
static int      online_cpus;
static uint8_t  bsp_apic_id;
static uint32_t lapic_base;
static int      lapic_enabled;
static int      apic_feature;

static void cpuid1(uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    __asm__ volatile ("cpuid"
                      : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                      : "a"(1));
}

static uint64_t rdmsr(uint32_t msr) {
    uint32_t lo, hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

/* ---- minimal console printers ---------------------------------------- */
static void wh(uint32_t v) {
    static const char h[] = "0123456789abcdef";
    char b[11]; b[0]='0'; b[1]='x';
    for (int i = 0; i < 8; i++) b[2+i] = h[(v >> (28 - i*4)) & 0xF];
    b[10] = 0; vga_write(b);
}

static void wdec(uint32_t v) {
    char b[12]; int i = 11; b[i--] = 0;
    if (!v) { vga_write("0"); return; }
    while (v && i >= 0) { b[i--] = '0' + (v % 10); v /= 10; }
    vga_write(b + i + 1);
}

/* ---- v2.86: minimal AP release (INIT-SIPI-SIPI -> trampoline @0x8000) ----
 * Scope guard: the AP only proves the release path works -- it reads its
 * own LAPIC ID, publishes it, prints one serial line and parks in cli;hlt.
 * No scheduler / GDT-TSS / IOAPIC changes; BSP keeps running alone. */
#define LAPIC_ID_REG    0x020u
#define LAPIC_SVR       0x0F0u
#define LAPIC_ICR_LO    0x300u
#define LAPIC_ICR_HI    0x310u
#define TRAMP_PHYS      0x8000u

extern uint8_t  smp_tramp_start[], smp_tramp_end[];
extern uint32_t smp_tramp_cr3, smp_tramp_cr4, smp_tramp_entry, smp_tramp_stack;

static uint8_t  ap_stack[4096] __attribute__((aligned(16)));
volatile int      smp_ap_online;
volatile uint32_t smp_ap_apic_id = 0xFFFFFFFFu;

static uint32_t lapic_rd(uint32_t off) { return *(volatile uint32_t *)(lapic_base + off); }
static void     lapic_wr(uint32_t off, uint32_t v) { *(volatile uint32_t *)(lapic_base + off) = v; }

static void smp_ser_u32(const char *tag, uint32_t v) {
    char b[16]; int i = 15; b[i] = 0;
    if (!v) b[--i] = '0';
    while (v && i > 0) { b[--i] = (char)('0' + (v % 10)); v /= 10; }
    ser_write(tag); ser_write(b + i);
}

/* Runs on the AP (32-bit protected mode, paging on, own stack). */
void smp_ap_entry(void) {
    uint32_t id = 0xFFFFFFFFu;
    if (lapic_base) id = lapic_rd(LAPIC_ID_REG) >> 24;
    smp_ap_apic_id = id;
    /* Publish the "online" flag only AFTER the line is out.  Serial output
     * has no lock: if the BSP sees the flag first it starts printing its
     * own [smp] lines and the two cores interleave byte-wise, which makes
     * the gate's substring assertions flaky. */
    smp_ser_u32("[smp] AP apic_id=", id);
    ser_write(" online (BSP untouched)\n");
    __asm__ volatile ("" ::: "memory");
    smp_ap_online = 1;
    __asm__ volatile ("" ::: "memory");
    for (;;) __asm__ volatile ("cli; hlt");
}

static void smp_delay_ms(uint32_t ms) {
    /* Busy-wait: uptime_ms() advances only on PIT IRQs and the INIT IPI
     * may park IRQ delivery while the AP is in reset; a volatile loop
     * never depends on timer state.  ~200k iters/ms on QEMU TCG. */
    volatile uint32_t n = ms * 400000u;
    while (n) n--;
}

static int smp_ipi_sent;
static int smp_ipi_online_id = -1;

static void smp_release_aps(void) {
    if (!lapic_base || !lapic_enabled) return;
    if (fw_cpus <= 1) return;
    /* LAPIC MMIO page must be reachable: 0xFEE00000 is outside installed
     * RAM, so the identity PSE map does not cover it. */
    paging_kmap(lapic_base, lapic_base, 1);
    lapic_wr(LAPIC_SVR, lapic_rd(LAPIC_SVR) | 0x1FFu);

    /* Copy the trampoline blob to low memory and patch its 3 data slots. */
    uint32_t n = (uint32_t)(smp_tramp_end - smp_tramp_start);
    if (n == 0 || n > 4080u) return;
    uint8_t *d = (uint8_t *)TRAMP_PHYS;
    for (uint32_t i = 0; i < n; i++) d[i] = smp_tramp_start[i];
    uint32_t cr3 = cpu_cr3_read();
    uint32_t cr4 = 0;
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    *(uint32_t *)(d + ((const uint8_t *)&smp_tramp_cr4   - smp_tramp_start)) = cr4;
    *(uint32_t *)(d + ((const uint8_t *)&smp_tramp_cr3   - smp_tramp_start)) = cr3;
    *(uint32_t *)(d + ((const uint8_t *)&smp_tramp_entry - smp_tramp_start)) = (uint32_t)(uintptr_t)&smp_ap_entry;
    *(uint32_t *)(d + ((const uint8_t *)&smp_tramp_stack - smp_tramp_start)) = (uint32_t)(uintptr_t)(ap_stack + sizeof(ap_stack) - 16u);

    int ncpu = acpi_cpu_count();
    for (int i = 0; i < ncpu; i++) {
        const acpi_cpu_t *c = acpi_cpu(i);
        if (c->apic_id == bsp_apic_id) continue;
        /* flags bit0 = enabled.  Real firmware often ships disabled LAPIC
         * records; sending INIT-SIPI to one of those just burns the 2 s
         * timeout. */
        if (!(c->flags & 1u)) continue;
        uint32_t hi = ((uint32_t)c->apic_id) << 24;
        lapic_wr(LAPIC_ICR_HI, hi);
        lapic_wr(LAPIC_ICR_LO, 0x0000C500u);      /* INIT assert */
        smp_delay_ms(10);
        lapic_wr(LAPIC_ICR_HI, hi);
        lapic_wr(LAPIC_ICR_LO, 0x00008500u);      /* INIT de-assert */
        smp_delay_ms(10);
        lapic_wr(LAPIC_ICR_HI, hi);
        lapic_wr(LAPIC_ICR_LO, 0x00004608u);      /* SIPI vector 0x08 -> 0x8000 */
        smp_delay_ms(2);
        lapic_wr(LAPIC_ICR_HI, hi);
        lapic_wr(LAPIC_ICR_LO, 0x00004608u);      /* 2nd SIPI (standard) */
        smp_ipi_sent = 1;
        uint32_t t0 = uptime_ms();
        while (!smp_ap_online && uptime_ms() - t0 < 2000u) { }
        if (smp_ap_online) smp_ipi_online_id = (int)smp_ap_apic_id;
        break;                                    /* one AP is the proof */
    }
}

void smp_init(void) {
    acpi_init();

    uint32_t a, b, c, d;
    cpuid1(&a, &b, &c, &d);
    bsp_apic_id  = (uint8_t)(b >> 24);
    apic_feature = (d >> 9) & 1;

    /* IA32_APIC_BASE MSR (0x1B): base addr [12..31], bit 11 = enable. */
    uint64_t base = rdmsr(0x1B);
    lapic_base   = (uint32_t)(base & 0xFFFFF000u);
    lapic_enabled= (int)((base >> 11) & 1);

    /* fw_cpus counts ENABLED processors only (MADT flags bit0).  The raw
     * acpi_cpu_count() also returns disabled records on real firmware. */
    int n = 0;
    for (int i = 0; i < acpi_cpu_count(); i++) {
        const acpi_cpu_t *c = acpi_cpu(i);
        if (c && (c->flags & 1u)) n++;
    }
    fw_cpus = n > 0 ? n : 1;
    online_cpus = 1;   /* UP scheduler: only the BSP runs tasks        */

    ser_write("[smp] fw_cpus="); ser_putc('0' + (fw_cpus % 10));
    ser_write(" bsp_apic="); ser_putc('0' + bsp_apic_id);
    ser_write(" lapic="); ser_hex("", lapic_base); ser_write("\n");

    /* v2.86: release one AP through the real LAPIC INIT-SIPI path. */
    if (fw_cpus > 1) {
        smp_release_aps();
        if (smp_ap_online) online_cpus = 2;
        ser_hex("[smp] ap_ipi_sent=", (uint32_t)smp_ipi_sent);
        ser_hex("[smp] ap_online=", (uint32_t)smp_ap_online);
        ser_hex("[smp] ap_id=", smp_ap_apic_id);
        ser_hex("[smp] online_cpus=", (uint32_t)online_cpus);
    }
}

int smp_firmware_cpus(void) { return fw_cpus; }
int smp_online_cpus(void)  { return online_cpus; }

void smp_dump(void) {
    vga_write("smp: firmware CPUs="); wdec((uint32_t)fw_cpus);
    vga_write(" online="); wdec((uint32_t)online_cpus); vga_write("\n");

    vga_write("  BSP APIC ID="); wdec(bsp_apic_id);
    vga_write("  APIC feature="); vga_write(apic_feature ? "yes" : "no");
    vga_write("  LAPIC="); wh(lapic_base);
    vga_write(" enabled="); vga_write(lapic_enabled ? "yes" : "no");
    vga_write("\n");

    if (acpi_madt_lapic_addr()) {
        vga_write("  MADT LAPIC addr="); wh(acpi_madt_lapic_addr()); vga_write("\n");
    }
    for (int i = 0; i < acpi_ioapic_count(); i++) {
        const acpi_ioapic_t *io = acpi_ioapic(i);
        vga_write("  IOAPIC "); wdec(io->ioapic_id);
        vga_write(" addr="); wh(io->addr);
        vga_write(" base="); wdec(io->irq_base); vga_write("\n");
    }

    vga_write("  per-CPU state:\n");
    int n = acpi_cpu_count();
    if (n == 0) {
        vga_write("    CPU "); wdec(bsp_apic_id);
        vga_write("  online (BSP, no MADT entries)\n");
    }
    for (int i = 0; i < n; i++) {
        const acpi_cpu_t *cpu = acpi_cpu(i);
        vga_write("    CPU "); wdec(cpu->apic_id);
        vga_write("  ");
        if (cpu->apic_id == bsp_apic_id)
            vga_write("online (BSP)");
        else if (smp_ap_online && (uint32_t)cpu->apic_id == smp_ap_apic_id)
            vga_write("online (AP released, id printed, parked in hlt)");
        else
            vga_write("deferred (AP not released; UP scheduler)");
        vga_write("\n");
    }

    vga_write("  scheduler: alive tasks="); wdec((uint32_t)task_count());
    vga_write("  idle ticks="); wdec(task_idle_ticks()); vga_write("\n");
}
