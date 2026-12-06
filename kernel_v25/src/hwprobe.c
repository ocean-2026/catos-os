/* hwprobe.c - guest-side machine self-description (feat/hw-1206 item 3).
 *
 * Three sections, each prefixed with a stable tag so a host script can
 * slice the serial log:
 *   hwprobe: pci   - lspci-style inventory (reuses hw_str HW_PCI_LIST_S)
 *   hwprobe: acpi  - RSDP / FADT / MADT / DSDT presence + physical addrs
 *   hwprobe: e820  - multiboot memory map (type, base, length)
 *
 * The DSDT pointer lives in the FADT at offset 40; it is only dereferenced
 * when the FADT is inside the identity-mapped window (paging_map_top).
 */
#include "hwprobe.h"
#include "hw.h"
#include "acpi.h"
#include "paging.h"
#include "serial_log.h"
#include "vga.h"

typedef struct {
    uint32_t flags;
    uint32_t mem_lower, mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count, mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length, mmap_addr;
} mb_info_t;

extern uint32_t multiboot_info_ptr;

static char *g_b;
static int   g_n, g_max;

static void app(const char *s) {
    while (*s && g_n < g_max - 1) g_b[g_n++] = *s++;
    g_b[g_n] = 0;
}
static void appdec(uint32_t v) {
    char t[12]; int k = 0;
    if (!v) t[k++] = '0';
    while (v) { t[k++] = (char)('0' + v % 10); v /= 10; }
    while (k && g_n < g_max - 1) g_b[g_n++] = t[--k];
    g_b[g_n] = 0;
}
static void apphex(uint32_t v) {
    const char *h = "0123456789abcdef";
    app("0x");
    for (int s = 28; s >= 0; s -= 4) {
        if (g_n < g_max - 1) g_b[g_n++] = h[(v >> s) & 0xF];
    }
    g_b[g_n] = 0;
}
static void apphex64(uint64_t v) {
    apphex((uint32_t)(v >> 32));
    if (g_n < g_max - 1) g_b[g_n++] = ':';
    apphex((uint32_t)v);
}

void hwprobe_dump(void) {
    static char buf[4096];
    g_b = buf; g_n = 0; g_max = (int)sizeof(buf);

    app("hwprobe: begin\n");

    /* ---- PCI ---- */
    app("hwprobe: pci\n");
    {
        static char pci[2048];
        int r = hw_str(HW_PCI_LIST_S, pci, (int)sizeof(pci));
        if (r > 0) app(pci);
        else       app("  (unavailable)\n");
    }

    /* ---- ACPI ---- */
    app("hwprobe: acpi\n");
    {
        uint32_t rsdp = acpi_rsdp_phys();
        uint32_t fadt = acpi_fadt_phys();
        uint32_t dsdt = 0;
        app("  rsdp="); if (rsdp) apphex(rsdp); else app("absent"); app("\n");
        app("  fadt="); if (fadt) apphex(fadt); else app("absent"); app("\n");
        app("  madt="); if (acpi_madt_lapic_addr() || acpi_cpu_count())
                           app("present"); else app("absent"); app("\n");
        if (fadt && (fadt + 0x2Cu) < paging_map_top()) {
            dsdt = *(volatile uint32_t *)(fadt + 40u);
        }
        app("  dsdt="); if (dsdt) apphex(dsdt); else app("absent"); app("\n");
        app("  cpus="); appdec((uint32_t)acpi_cpu_count());
        app(" ioapics="); appdec((uint32_t)acpi_ioapic_count());
        app(" isos="); appdec((uint32_t)acpi_iso_count()); app("\n");
    }

    /* ---- E820 ---- */
    app("hwprobe: e820\n");
    {
        mb_info_t *mbi = (mb_info_t *)multiboot_info_ptr;
        if (!mbi || !(mbi->flags & (1u << 6))) {
            app("  (no mmap from bootloader)\n");
        } else {
            uint32_t p = mbi->mmap_addr, end = mbi->mmap_addr + mbi->mmap_length;
            int idx = 0;
            while (p + 24 <= end && idx < 32) {
                uint32_t size = *(volatile uint32_t *)p;
                uint32_t base_lo = *(volatile uint32_t *)(p + 4);
                uint32_t base_hi = *(volatile uint32_t *)(p + 8);
                uint32_t len_lo  = *(volatile uint32_t *)(p + 12);
                uint32_t len_hi  = *(volatile uint32_t *)(p + 16);
                uint32_t type    = *(volatile uint32_t *)(p + 20);
                app("  #"); appdec((uint32_t)idx);
                app(" type="); appdec(type);
                app(" base="); apphex64(((uint64_t)base_hi << 32) | base_lo);
                app(" len=");  apphex64(((uint64_t)len_hi  << 32) | len_lo);
                app("\n");
                idx++;
                p += size + 4;
            }
            app("  entries="); appdec((uint32_t)idx);
            app(" mem_lower_kb="); appdec(mbi->mem_lower);
            app(" mem_upper_kb="); appdec(mbi->mem_upper); app("\n");
        }
    }

    app("hwprobe: end\n");
    ser_write(buf);
    vga_write(buf);
}
