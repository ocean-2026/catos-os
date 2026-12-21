/* intr.c - GDT / IDT / PIC / PIT: the interrupt pillar of CatOS.
 *
 * intr_init() builds the GDT (ring0 + ring3 + TSS), installs all gates,
 * remaps the PIC, starts the 100 Hz PIT and leaves interrupts masked off
 * until intr_enable() (called once the scheduler is up).
 *
 * Exceptions dump the frame and halt on ring0 faults; in a ring3 task
 * they kill the task instead of the system (isolation pillar).
 */

#include "cpu.h"
#include "io.h"
#include "vga.h"
#include "render.h"
#include "keyboard.h"
#include "snd.h"        /* IRQ5 top half for the SB16 audio driver */
#include "es1371.h"     /* v2.21 #56: ES1370/1371 PCI audio IRQ top half */
#include "ac97.h"
#include "hda.h"       /* v2.84: Intel 82801AA AC97 bus-master IRQ */
#include "e1000.h"      /* v2.21 #55: Intel e1000 PCI NIC IRQ top half */
#include "svga.h"       /* IRQ0 FIFO refresh for VMware SVGA II */
#include "mouse.h"      /* v2.57 PS/2 aux mouse, IRQ12 top half */
#include "task.h"
#include "fpu.h"
#include "usb.h"
#include "diag.h"       /* last-fault record for the faultinfo command */
#include "bsod.h"       /* v2.59 full-screen crash report on ring0 fault */
#include "serial_log.h" /* shared polled COM1 breadcrumb channel */

/* ---- GDT -------------------------------------------------------------- */

/* gdt/idt slots are reserved at the bottom of .bss by pe.ld (see KEY_TABLES
 * in tools/check_link_layout.py); do not define storage here. */
extern uint64_t gdt[7];

static void gdt_set(int i, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    gdt[i] =
        ((uint64_t)(limit & 0xFFFF)) |
        ((uint64_t)(base & 0xFFFFFF) << 16) |
        ((uint64_t)access << 40) |
        ((uint64_t)((limit >> 16) & 0x0F) << 48) |
        ((uint64_t)(gran & 0x0F) << 52) |
        ((uint64_t)((base >> 24) & 0xFF) << 56);
}

/* Rewrite the per-thread TLS data descriptor (index 6) base.  Legacy 32-bit
 * %gs addressing resolves the base from the GDT descriptor, not the GS_BASE
 * MSR, so the TLS base lives here and is refreshed on every context switch. */
void gdt_tls_set_base(uint32_t base) {
    gdt_set(6, base, 0xFFF, 0xF2, 0xC0);
}

/* descriptors in cpu.s: { uint16_t limit; uint32_t base; } */
typedef struct { uint16_t limit; uint32_t base; } __attribute__((packed)) desc_ptr_t;
extern desc_ptr_t gdt_desc;   /* = _gdt_desc in cpu.s */
extern desc_ptr_t idt_desc;

/* ---- IDT -------------------------------------------------------------- */

typedef struct {
    uint16_t off_lo, sel;
    uint8_t  zero, flags;      /* 0x8E = ring0 gate, 0xEE = ring3 gate */
    uint16_t off_hi;
} __attribute__((packed)) idt_entry_t;

extern idt_entry_t idt[256];

/* cpu.s exports a table of 49 stub addresses: 0..31 exceptions,
 * 32..47 IRQs, 48 = int 0x80 system call */
extern void (*isr_stub_table[49])(void);

static void idt_set(int v, uint32_t handler, uint8_t flags) {
    idt[v].off_lo = (uint16_t)(handler & 0xFFFF);
    idt[v].sel    = 0x08;
    idt[v].zero   = 0;
    idt[v].flags  = flags;
    idt[v].off_hi = (uint16_t)(handler >> 16);
}

/* ---- PIC / PIT -------------------------------------------------------- */

static void pic_remap(void) {
    outb(0x20, 0x11); outb(0xA0, 0x11);      /* ICW1: init, cascade */
    outb(0x21, 0x20); outb(0xA1, 0x28);      /* ICW2: vectors 0x20 / 0x28 */
    outb(0x21, 0x04); outb(0xA1, 0x02);      /* ICW3 */
    outb(0x21, 0x01); outb(0xA1, 0x01);      /* ICW4: 8086 mode */
    /* keep only cascade(2) enabled for now; timer(0)/kbd(1) are unmasked
     * in intr_enable() once the scheduler is ready */
    outb(0x21, (uint8_t)~(1 << 2));
    outb(0xA1, 0xFF);
}

void intr_timer_init(uint32_t hz) {
    uint32_t div = 1193182u / hz;
    outb(0x43, 0x36);                        /* ch0, lo/hi, mode 3 */
    outb(0x40, (uint8_t)(div & 0xFF));
    outb(0x40, (uint8_t)((div >> 8) & 0xFF));
}

void intr_enable(void) {
    outb(0x21, (uint8_t)~(1 << 0 | 1 << 1 | 1 << 2));  /* timer + kbd + cascade */
    __asm__ volatile ("sti");
}

void intr_unmask_irq(int irq) {
    if (irq < 0 || irq > 15) return;
    if (irq < 8) {
        outb(0x21, (uint8_t)(inb(0x21) & ~(uint8_t)(1u << irq)));
    } else {
        /* slave PIC lines 8..15 also need the master cascade (IRQ2) open */
        outb(0x21, (uint8_t)(inb(0x21) & ~(uint8_t)(1u << 2)));
        outb(0xA1, (uint8_t)(inb(0xA1) & ~(uint8_t)(1u << (irq - 8))));
    }
}

/* ---- ticks ------------------------------------------------------------ */

volatile uint32_t timer_ticks;
uint32_t timer_hz_v = 100;

uint32_t uptime_ms(void) { return timer_ticks * (1000u / timer_hz_v); }

void tss_set_kstack(uint32_t top) { tss.esp0 = top; }

/* ---- exception dump ---------------------------------------------------- */

static const char *exc_name[32];   /* forward: defined below */

/* v2.25 #115: minimal COM1 logger.  The VGA screen dies with a triple
 * fault, but QEMU `-serial file:...` keeps every byte, so every
 * exception leaves a breadcrumb even when -no-reboot kills the guest.
 * v2.59-crashscreen P0-1: the UART implementation moved to serial_log.c so
 * the crash screen can dual-output through the same polled channel. */
void ser_dbg(const char *s) { ser_write(s); }
static void ser_exc_log(int_frame_t *f) {
    ser_write("\n[intr] exc ");
    ser_write(f->intno < 32 ? exc_name[f->intno] : "?");
    ser_putc('\n');
    ser_hex("int=", f->intno); ser_hex("err=", f->err);
    ser_hex("eip=", f->eip);   ser_hex("cr2=", cpu_cr2_read());
    ser_hex("cr3=", cpu_cr3_read());
    ser_hex("cs=",  f->cs);    ser_hex("efl=", f->eflags);
    ser_hex("eax=", f->eax);   ser_hex("ecx=", f->ecx);
    ser_hex("edx=", f->edx);   ser_hex("ebx=", f->ebx);
    ser_hex("ebp=", f->ebp);   ser_hex("esi=", f->esi);
    ser_hex("edi=", f->edi);   ser_hex("esp=", f->esp_k);
    ser_write("\n");
}

/* PF:CR 崩态自抓（diag，BSOD 打点之前）。只读转储：不 abort、不改控制流、
 * 不改返回值；根因闭合后随探针一并摘除。范围越界的指针不解引用，避免二次 #PF。 */
static int pf_cr_valid(uint32_t a) {
    /* boot 主栈宽区间 + 内核 bss/任务区；其余按不可解引用处理。 */
    return (a >= 0x011d0000u && a < 0x01210000u) ||
           (a >= 0x01300000u && a < 0x01360000u);
}

static void pf_crash_dump(int_frame_t *f) {
    task_t *cur = task_current();
    uint32_t cr3 = cpu_cr3_read();
    uint32_t cr2 = cpu_cr2_read();
    /* 故障前 esp E：err 槽落在 E-0x10，故 E = &f->err + 0x10。
     * 转储段 [E-0x60, E+0x40)，标段基址；不按 esp 自己估帧锚。 */
    uint32_t E = (uint32_t)&f->err + 0x10u;
    uint32_t seg = E - 0x60u;

    ser_write("\nPF:CR ");
    ser_hex("cr3=", cr3); ser_hex(" cs=", f->cs);
    ser_hex(" eip=", f->eip); ser_hex(" cr2=", cr2);
    ser_hex(" E=", E); ser_hex(" seg=", seg);
    ser_write("\n");

    /* 一段 40 字 [seg .. seg+0x9c]，逐字标地址；越界指针不解引用。 */
    if (pf_cr_valid(seg)) {
        for (int i = 0; i < 64; i++) {
            uint32_t a = seg + 4u * (uint32_t)i;
            uint32_t v = pf_cr_valid(a) ? *(uint32_t *)a : 0u;
            ser_hex(" a=", a); ser_hex(" v=", v);
            if (i == 19 || i == 39 || i == 63) ser_write("\n");
        }
    } else {
        ser_write("PF:CR seg=bad\n");
    }

    if (cur) {
        uint32_t ksp = cur->ksp;
        ser_write("PF:CR task ");
        ser_hex("tid=", (uint32_t)cur->tid);
        ser_hex(" ksp=", ksp);
        ser_hex(" rf=", (uint32_t)cur->resume_frame);
        ser_hex(" space.dir=", cur->space.dir);
        ser_hex(" tss.esp0=", tss.esp0);
        ser_write("\n");
        if (pf_cr_valid(ksp)) {
            ser_write(" ksp帧:");
            for (int j = 0; j < 5; j++)
                ser_hex(" w=", *(uint32_t *)(ksp + 4u * (uint32_t)j));
            ser_write("\n");
        } else {
            ser_write(" ksp=bad\n");
        }
    } else {
        ser_write("PF:CR task=null\n");
    }
}

static const char *exc_name[32] = {
    "divide by zero", "debug", "nmi", "breakpoint", "overflow", "bound range",
    "invalid opcode", "device n/a", "double fault", "coproc seg", "invalid tss",
    "segment not present", "stack fault", "general protection fault", "page fault",
    "reserved", "x87 fp", "alignment", "machine check", "simd fp",
    "virt", "cp", "reserved", "reserved", "reserved", "reserved", "reserved",
    "reserved", "reserved", "reserved", "reserved", "reserved",
};

static void whex(uint32_t v) {
    static const char *h = "0123456789abcdef";
    char b[11];
    b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 8; i++) b[2 + i] = h[(v >> (28 - i * 4)) & 0xF];
    b[10] = 0;
    vga_write(b);
}

void exc_dump(int_frame_t *f) {
    vga_write("\n*** exception: ");
    vga_write(exc_name[f->intno < 32 ? f->intno : 31]);
    vga_write(" ***\n");
    vga_write("int=");   whex(f->intno);
    vga_write(" err=");  whex(f->err);
    vga_write(" eip=");  whex(f->eip);
    vga_write(" cr2=");  whex(cpu_cr2_read());
    vga_write(" cs=");   whex(f->cs);
    vga_write(" efl=");  whex(f->eflags);
    vga_write("\neax="); whex(f->eax);
    vga_write(" ebx=");  whex(f->ebx);
    vga_write(" ecx=");  whex(f->ecx);
    vga_write(" edx=");  whex(f->edx);
    vga_write(" esi=");  whex(f->esi);
    vga_write(" edi=");  whex(f->edi);
    vga_write(" esp=");  whex(f->esp_k);
    vga_write("\nstack:");
    for (int i = 0; i < 12; i++) { vga_write(" "); whex(((uint32_t *)f->esp_k)[i]); }
    vga_write("\n");
}

void isr_exception(int_frame_t *f) {
    /* P0-2 second-fault guard: already on the crash screen -> hard halt,
     * never recurse into the BSOD painter. */
    if (g_in_panic) {
        ser_write("[intr] nested fault while panicking -> halt\n");
        __asm__ volatile ("cli");
        for (;;) __asm__ volatile ("hlt");
    }
    ser_exc_log(f);                 /* #115: breadcrumb survives any reset */

    /* #NM (vector 7): coprocessor not available.  Lazy FPU switch -- restore
     * the current task's state and clts, then resume.  A ring0 #NM means the
     * soft-float kernel itself executed an FPU instruction: that is a kernel
     * bug, fall through to the ring0 BSOD path below. */
    if (f->intno == 7) {
        if ((f->cs & 3) == 3) {
            fpu_nm_trap(task_current());
            return;
        }
        ser_write("[fpu] ring0 #NM (kernel FPU misuse) -> bsod\n");
    }

    /* #AC (vector 17): alignment check.  Non-fatal policy matches the
     * generic isolation rule: ring3 task is terminated with an error,
     * ring0 panics with CR2/EIP.  Breadcrumb logged here; routing below. */
    if (f->intno == 17) {
        ser_write("[intr] #AC alignment check\n");
    }

    if ((f->cs & 3) == 3) {
        /* ring3 fault:
         *   - Page fault (INT 0x0E) may be recoverable via lazy VMA mapping.
         *     Otherwise kill the offending task.
         *   - All other faults kill the task immediately. */
        if (f->intno == 14) {
            if (task_page_fault(f) == 0) return;  /* fault handled, retry */
        }
        fault_record(f->intno, f->err, f->eip, cpu_cr2_read(),
                     f->cs, f->eflags);
        task_die_fault(f);
    }
    /* ring0 kernel fault: record it, then hand off to the full-screen
     * BSOD (v2.59).  The record stays queryable via `faultinfo`; the
     * serial breadcrumb above survives even a triple fault. */
    fault_record(f->intno, f->err, f->eip, cpu_cr2_read(), f->cs, f->eflags);
    if (f->intno == 14) pf_crash_dump(f);   /* PF:CR 崩态自抓（diag，BSOD 前） */
    ser_write("[intr] ring0 -> bsod\n");
    bsod_enter(exc_name[f->intno < 32 ? f->intno : 31], f, 0);
    /* unreachable: bsod_enter() does not return on a fatal ring0 entry */
}

/* ---- IRQ dispatch ------------------------------------------------------ */

void isr_irq(int_frame_t *f) {
    int irq = f->intno - 0x20;
    if (irq == 8) {
        uint8_t isr2 = inb(0xA0);            /* spurious IRQ15 check */
        if (!(isr2 & 0x80)) { outb(0x20, 0x20); return; }
    }
    if (irq == 7) {
        uint8_t isr1 = inb(0x20);            /* spurious IRQ7 check */
        if (!(isr1 & 0x80)) return;
    }
    switch (irq) {
    case 0:
        timer_ticks++;
        { static int once0; if (!once0) { ser_dbg("[intr] irq0 fired\n"); once0 = 1; } }
        { extern void task_stack_watch(const char *); task_stack_watch("irq0-a"); }
        usb_poll();                 /* v2.26 UHCI/HID keyboard polling */
        { extern void task_stack_watch(const char *); task_stack_watch("irq0-after-usb"); }
        svga_tick();                         /* SVGA II FIFO UPDATE (25 Hz) */
        con_tick();                          /* BLINK phase + software cursor */
        { extern void task_stack_watch(const char *); task_stack_watch("irq0-after-con"); }
        task_tick_wake();                    /* wake sleepers, set need_resched */
        { extern void task_stack_watch(const char *); task_stack_watch("irq0-end"); }
        break;
    case 1:
        kb_irq();                            /* PS/2 scancodes -> ring buffer */
        break;
    case 5:
        snd_irq();                           /* SB16 8/16-bit DMA done */
        es1371_irq();                        /* may share IRQ5 (VMware) */
        ac97_irq();                          /* self-guards on its SR    */
        hda_irq();                           /* self-guards on INTSTS    */
        e1000_irq();
        break;
    /* v2.21: PCI IRQ lines.  Both handlers inspect their own status
     * register and return immediately for a foreign source, so sharing a
     * line is safe.  intr_unmask_irq() is called by the driver at probe. */
    case 12:
        /* v2.57: PS/2 aux mouse top half; PCI NIC/audio can still share
         * this line, so their self-guarding handlers run afterwards. */
        mouse_irq();
        es1371_irq();
        ac97_irq();
        hda_irq();
        e1000_irq();
        break;
    case 9: case 10: case 11: case 13: case 14: case 15:
        es1371_irq();
        ac97_irq();
        hda_irq();
        e1000_irq();
        break;
    default:
        break;
    }
    if (irq >= 8) outb(0xA0, 0x20);          /* slave EOI */
    outb(0x20, 0x20);                        /* master EOI */
}

/* ---- init --------------------------------------------------------------- */

void intr_init(void) {
    ser_write("[intr] serial breadcrumb channel up\n");
    /* GDT: null, kcode, kdata, ucode, udata, tss */
    gdt_set(0, 0, 0, 0, 0);
    gdt_set(1, 0, 0xFFFFF, 0x9A, 0xCF);
    gdt_set(2, 0, 0xFFFFF, 0x92, 0xCF);
    gdt_set(3, 0, 0xFFFFF, 0xFA, 0xCF);      /* ring3 code */
    gdt_set(4, 0, 0xFFFFF, 0xF2, 0xCF);      /* ring3 data */
    gdt_set(5, (uint32_t)&tss, sizeof(tss_t) - 1, 0x89, 0x00);
    gdt_set(6, 0, 0xFFF, 0xF2, 0xC0);          /* ring3 TLS data, base set per switch */

    tss.ss0 = 0x10;
    tss.iomap_base = sizeof(tss_t);

    gdt_desc.limit = sizeof(gdt) - 1;
    gdt_desc.base  = (uint32_t)gdt;
    cpu_gdt_load();

    /* IDT: exceptions + IRQs + int 0x80 (DPL3 so ring3 can call) */
    for (int i = 0; i < 48; i++)
        idt_set(i, (uint32_t)isr_stub_table[i], 0x8E);
    idt_set(0x80, (uint32_t)isr_stub_table[48], 0xEE);

    idt_desc.limit = sizeof(idt) - 1;
    idt_desc.base  = (uint32_t)idt;
    pic_remap();
    intr_timer_init(100);
    cpu_idt_load();
}
