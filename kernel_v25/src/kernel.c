#include "vga.h"
#include "keyboard.h"
#include "shell.h"
#include "net.h"
#include "cpu.h"
#include "intr.h"
#include "paging.h"
#include "kvheap.h"
#include "render.h"
#include "task.h"
#include "fpu.h"
#include "hw.h"
#include "smp.h"
#include "snd.h"
#include "usb.h"
#include "mouse.h"
#include "ahci.h"
#include "boot_mode.h"   /* T-32：引导源判定（PREVIEW:mode= 探针行） */
#include "bootdev.h"     /* T-31：GRUB/磁盘 stage1 取证（BOOTDEV: 探针行） */
#include "ro_mode.h"     /* T-31/T-32：只读会话闸门，现由 boot_mode 驱动 */
#include "nvme.h"

extern void ser_write(const char *s);
#ifdef CATOS_BUILD_TAG
static const char *const BUILD_TAG = CATOS_BUILD_TAG;
#else
static const char *const BUILD_TAG = "iso-unknown";
#endif

uint32_t multiboot_info_ptr = 0;
uint32_t multiboot_flags = 0;

/* PCI scan results (filled by net_init) */
extern int      netdbg_pci_count;
extern uint16_t netdbg_pci_vend[8];
extern uint16_t netdbg_pci_dev[8];
extern int      net_fail_code;
extern int      net_env_vmware(void);

static void print_hex4(uint16_t v) {
    static const char *hex = "0123456789abcdef";
    vga_putc(hex[(v >> 12) & 0xF]);
    vga_putc(hex[(v >> 8) & 0xF]);
    vga_putc(hex[(v >> 4) & 0xF]);
    vga_putc(hex[v & 0xF]);
}

void kernel_main(uint32_t mb_magic, uint32_t mb_info) {
    multiboot_info_ptr = mb_info;
    /* T-32: decide "ISO/GRUB vs disk stage1" before anything else so the
     * judgement is the first line of the boot log, then arm preview mode
     * (the read-only session) from the same evidence + command line. */
    /* 顺序固定：先定模式（命令行/盘号在低内存，越早读越安全），再取证，
     * 最后由 boot_mode 驱动只读会话。三条串口行依次是
     *   PREVIEW:mode=... / BOOTDEV:... / ROMODE:... */
    boot_mode_init(mb_magic, mb_info);
    bootdev_init(mb_magic, mb_info);
    ro_mode_init();
    btime_mark("K0 kernel_main enter");
    /* 镜像指纹：串口首行 ISO:<tag>，区分探针/分辨率版本；默认分支不带标签。 */
    ser_write("ISO:"); ser_write(BUILD_TAG); ser_write("\n");

    vga_init();
    kb_init();
    btime_mark("K1 vga+kbd init");

    /* five-pillar boot order:
     *   1. paging (identity kernel map + frame allocator)
     *   2. GDT/IDT/PIC/PIT (interrupts still masked)
     *   3. task table (shell = task 0), THEN enable interrupts
     *   4. drivers + shell (shell_run never returns)              */
    typedef struct {
        uint32_t flags;
        uint32_t mem_lower, mem_upper;
    } mb_mem_t;
    mb_mem_t *mi = (mb_mem_t *)mb_info;
    uint32_t lo = (mi && (mi->flags & 1)) ? mi->mem_lower : 640;
    uint32_t hi = (mi && (mi->flags & 1)) ? mi->mem_upper : (63u << 10);

    paging_init(lo, hi);
    btime_mark("K2 paging");
    intr_init();
    tasks_init();
    fpu_init();                 /* Stage 1: CPUID FPU probe + CR0/CR4 lazy setup */
    paging_static_slot_guard_selftest();   /* #D11: prove static-slot overwrite is refused */
    kvheap_init();
    kvheap_selftest();                     /* 3A-1: page-backed contiguous heap probe */
    render_sb_heap_init();                 /* P1-a: 8 MiB scrollback off the .bss tail */
    intr_enable();
    btime_mark("K3 intr+tasks+sti");
    hw_mem_boot(lo, hi);
    hw_calibrate_cpu();      /* 100 ms: TSC vs PIT -> hw_num(HW_CPU_MHZ) */
    smp_init();              /* observe MADT/CPUID topology; AP stay deferred */
    btime_mark("K4 mem+cpu calibrate");

    /* Sound Blaster 16 (ISA, IRQ5).  Must come after intr_enable() --
     * snd_init() unmasks IRQ5 -- and before shell_run(), which never
     * returns.  A missing card is not fatal; the existing no-audio QEMU
     * regressions must keep booting unchanged.  To hear anything, add:
     *   -audiodev wav,id=snd0,path=snd.wav
     *   -device sb16,iobase=0x220,irq=5,dma=1,dma16=5,audiodev=snd0
     * (QEMU >= 7.1 removed -soundhw; -device is the only form now.) */
    if (snd_init() == 0) {
        /* 12-09: the old text claimed "Sound Blaster 16 ready" for every
         * non-ES1371 backend, including the PIT fallback -- users read that
         * as "the sound card is playing" when no card was ever touched.
         * Now the real backend name is printed, plus the per-probe bitmap
         * (hda/ac97/es1371/sb16/wss/opl2) that snd_init() collected. */
        int be = snd_info(SND_INFO_BACKEND);
        uint16_t pb = snd_probe_bits_get();
        vga_write("snd: backend=");
        vga_write(snd_backend_name());
        vga_write(" probe[hda=");   vga_write((pb & 1u)  ? "1" : "0");
        vga_write(" ac97=");        vga_write((pb & 2u)  ? "1" : "0");
        vga_write(" es1371=");      vga_write((pb & 4u)  ? "1" : "0");
        vga_write(" sb16=");        vga_write((pb & 8u)  ? "1" : "0");
        vga_write(" wss=");         vga_write((pb & 16u) ? "1" : "0");
        vga_write("]\n");
        if (be == 5)
            vga_write("snd: WARNING tone-only (PIT square wave); no PCM engine, "
                      "no PCI/ISA audio device answered\n");
        else if (be == 7)
            vga_write("snd: WARNING tone-only (OPL2 synth); no PCM engine\n");
    } else {
        vga_write("snd: no audio device detected (audio disabled)\n");
    }
    btime_mark("K5 snd_init");

    /* v2.26 USB (UHCI + HID keyboard).  Missing controller is NOT fatal:
     * PS/2 remains the primary input path and all regressions must boot
     * identically without -usb.  Port reset costs ~200ms only when a
     * device actually attaches. */
    if (usb_start() && usb_ready())
        vga_write("usb: UHCI ready, HID keyboard on port\n");
    btime_mark("K6 usb_start");

    if (net_init() < 0) {
        vga_write("net: no usable NIC");
        if (net_fail_code == 1) vga_write(" (no 1022:2000 in PCI)");
        else if (net_fail_code == 2) vga_write(" (open bus, no chip answering)");
        else if (net_fail_code == 3) vga_write(" (MAC unreadable)");
        else if (net_fail_code == 4) vga_write(" (INIT/START failed)");
        vga_write("\nPCI devices on bus 0: ");
        if (netdbg_pci_count == 0) {
            vga_write("none\n");
        } else {
            for (int i = 0; i < netdbg_pci_count; i++) {
                print_hex4(netdbg_pci_vend[i]);
                vga_putc(':');
                print_hex4(netdbg_pci_dev[i]);
                if (i < netdbg_pci_count - 1) vga_putc(' ');
            }
            vga_write("\n");
        }
        if (net_env_vmware())
            vga_write("VMware guest: set the VM network adapter to Intel E1000\n"
                      "  (e1000 driver is on the roadmap; PCnet only works if\n"
                      "   the adapter is switched to 'AMD PCnet')\n");
        else
            vga_write("QEMU: -netdev user,id=n0 -device pcnet,netdev=n0\n");
    } else {
        vga_write("net: AMD PCnet-PCI up\n");
    }
    btime_mark("K7 net_init");

    /* P0: read-only AHCI probe (IDENTIFY only, no block registration).
     * With no AHCI controller this prints one line and leaves the ATA PIO
     * disk path untouched. */
    ahci_probe();
    btime_mark("K7c ahci_probe");

    /* feat/hw-1206: read-only NVMe bring-up.  No controller -> one line. */
    nvme_probe();
    btime_mark("K7d nvme_probe");

    /* v2.57: PS/2 auxiliary mouse (IRQ12).  Must follow intr_enable() so
     * intr_unmask_irq(12) sticks; an absent mouse is non-fatal, the init
     * sequence simply sees no ACKs. */
    mouse_init();
    btime_mark("K7b mouse_init");

    /* #243 b39 方案①: 在任务0专属内核栈上进入 shell/GUI 主循环, 不再占用
     * boot 主栈; 主栈停在 idle 循环里(不再发生协作式切换). */
    {
        extern uint32_t task0_kstack_top_get(void);
        uint32_t sp0 = task0_kstack_top_get();
        ser_write("SCHED:task0-kstack\n");
        __asm__ __volatile__(
            "movl %0, %%esp\n\t"
            "xorl %%ebp, %%ebp\n\t"
            "call *%1\n\t"
            "1: hlt\n\t"
            "jmp 1b\n\t"
            :: "r"(sp0), "r"(shell_run) : "memory");
        for (;;) { __asm__ __volatile__("hlt"); }
    }
}
