#ifndef SMP_H
#define SMP_H

/*
 * smp.h -- platform SMP diagnostics for CatOS.
 *
 * Status: the scheduler is still UP.  v2.86 added a *minimal AP release*:
 * when MADT lists more than one ENABLED processor, `smp_init()` starts one
 * AP through LAPIC INIT-SIPI-SIPI and the 16->32 bit trampoline at physical
 * 0x8000; the AP reports its own APIC ID on the serial line and parks in
 * cli;hlt.  There is no IOAPIC remap, no per-core GDT/TSS and no multi-core
 * task parallelism -- that remains a rewrite-level change (identity map /
 * per-core stack / preemptive scheduler) tracked separately.
 *
 * Deliverable of v2.86 (`-smp 2`):  `[smp] AP apic_id=1 online`.
 *
 * The `smp` shell command dumps: firmware-present CPUs, BSP APIC ID, each
 * MADT entry's state, LAPIC/IOAPIC addresses, and the alive-task count.
 */

void smp_init(void);

int  smp_firmware_cpus(void);   /* ENABLED CPUs in MADT (1 if no MADT)  */
int  smp_online_cpus(void);     /* 2 once the AP reported in, else 1    */

void smp_dump(void);            /* shell `smp` diagnostic               */

#endif /* SMP_H */
