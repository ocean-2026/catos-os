/* diag.c -- last-fault record + kernel panic hook.
 *
 * Before this, a ring0 fault printed a register dump and halted, and a
 * ring3 task death printed a single line; nothing was queryable after the
 * fact.  The exception dispatcher now records every fatal fault, so
 * `faultinfo` can show what happened -- including the page-fault
 * error-code bits -- even after the offending task is long gone.
 */
#include "diag.h"
#include "vga.h"
#include "intr.h"     /* timer_ticks */
#include "task.h"     /* task_current, task_t */
#include "bsod.h"     /* full-screen crash report */
#include "fs.h"
#include "fat.h"
#include "ata.h"
#include "serial_log.h"

fault_record_t g_fault_last;

static void dhex(uint32_t v);   /* defined below; used by bootlog_print_last */

/* ---- boot-lifetime record (see diag.h) -------------------------------- */
#define BOOTLOG_PATH  "/BOOTLOG.BIN"
#define BOOTLOG_MAGIC 0x54414243u    /* "CBAT" */
#define BOOTLOG_DIRTY 1u
#define BOOTLOG_CLEAN 0u

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t version;
    uint32_t state;      /* 0 clean, 1 dirty */
    uint32_t boot;       /* boot counter */
    uint32_t intno;      /* last fatal vector, 0 = none recorded */
    uint32_t err;
    uint32_t eip;
    uint32_t cr2;
    uint32_t ticks;
    char     msg[16];
    uint8_t  pad[512 - 9 * 4 - 16];
} bootlog_rec_t;

static uint32_t     g_boot_lba;     /* first sector of /BOOTLOG.BIN */
static uint32_t     g_boot_no;
static bootlog_rec_t g_boot_last;
static int          g_boot_last_valid;

static void br_zero(bootlog_rec_t *r) {
    uint8_t *p = (uint8_t *)r;
    for (uint32_t i = 0; i < sizeof(*r); i++) p[i] = 0;
}
static void br_seed(bootlog_rec_t *r) {
    br_zero(r);
    r->magic = BOOTLOG_MAGIC;
    r->version = 1;
    r->boot = g_boot_no;
}
static void br_msg(bootlog_rec_t *r, const char *s) {
    int i = 0;
    while (s[i] && i < (int)sizeof(r->msg) - 1) { r->msg[i] = s[i]; i++; }
    r->msg[i] = 0;
}

void bootlog_panic(int intno, uint32_t err, uint32_t eip, uint32_t cr2) {
    if (!g_boot_lba) return;
    bootlog_rec_t r;
    br_seed(&r);
    r.state = BOOTLOG_DIRTY;
    r.intno = (uint32_t)intno;
    r.err = err;
    r.eip = eip;
    r.cr2 = cr2;
    r.ticks = timer_ticks;
    br_msg(&r, "panic");
    /* Direct sector write: the FAT chain was fixed at boot and the file is
     * exactly one sector, so no metadata has to be updated in the crash
     * path.  ATA PIO is polled and safe with interrupts disabled. */
    ata_write_sectors(g_boot_lba, 1, &r);
}

void bootlog_mark_clean(void) {
    if (!g_boot_lba) return;
    bootlog_rec_t r;
    br_seed(&r);
    r.state = BOOTLOG_CLEAN;
    br_msg(&r, "clean");
    ata_write_sectors(g_boot_lba, 1, &r);
}

void bootlog_print_last(void) {
    if (!g_boot_last_valid) return;
    bootlog_rec_t *r = &g_boot_last;
    vga_write("boot: previous boot did not finish cleanly (boot #");
    dhex(r->boot);
    vga_write(")\n");
    ser_write("[boot] previous boot unclean");
    ser_hex(" #", r->boot);
    if (r->intno || r->eip) {
        ser_hex(" int=", r->intno);
        ser_hex(" eip=", r->eip);
        ser_hex(" cr2=", r->cr2);
        vga_write("  last crash: int=");
        dhex(r->intno);
        vga_write(" eip=");
        dhex(r->eip);
        vga_write(" cr2=");
        dhex(r->cr2);
        vga_write("\n");
    } else {
        ser_write(" (no fault record)\n");
    }
    ser_write("\n");
}

void bootlog_init(void) {
    if (!fs_fs_ready()) return;
    uint32_t clus = 0, size = 0;
    int have = (fs_resolve_file(BOOTLOG_PATH, &clus, &size) == 0 &&
                size >= 512 && clus >= 2);
    if (have) {
        g_boot_lba = fat_cluster_lba(clus);
        if (!g_boot_lba) have = 0;
    }
    if (!have) {
        bootlog_rec_t init;
        br_zero(&init);
        init.magic = BOOTLOG_MAGIC;
        init.version = 1;
        init.state = BOOTLOG_CLEAN;
        if (fs_write_raw(BOOTLOG_PATH, (const char *)&init, 512) != 0) return;
        clus = 0; size = 0;
        if (fs_resolve_file(BOOTLOG_PATH, &clus, &size) != 0 || clus < 2) return;
        g_boot_lba = fat_cluster_lba(clus);
        if (!g_boot_lba) return;
    }
    bootlog_rec_t r;
    if (ata_read_sectors(g_boot_lba, 1, &r) == 0 && r.magic == BOOTLOG_MAGIC) {
        g_boot_last = r;
        g_boot_last_valid = 1;
        g_boot_no = r.boot;
    }
    if (g_boot_last_valid && g_boot_last.state == BOOTLOG_DIRTY)
        bootlog_print_last();

    /* Mark this boot dirty now; a clean shutdown clears it.  If the machine
     * dies at any point after this, the next boot sees DIRTY. */
    g_boot_no++;
    bootlog_rec_t cur;
    br_seed(&cur);
    cur.state = BOOTLOG_DIRTY;
    br_msg(&cur, "boot");
    if (ata_write_sectors(g_boot_lba, 1, &cur) != 0)
        g_boot_lba = 0;             /* read-only volume: don't pretend */
}

static const char *dexc_name(int n) {
    static const char *nm[32] = {
        "div0", "debug", "nmi", "breakpoint", "overflow", "bounds",
        "invalid-op", "no-fpu", "double-fault", "seg-overflow", "invalid-tss",
        "seg-not-present", "stack-fault", "gpf", "page-fault", "reserved",
        "x87", "alignment", "machine-check", "simd-fp", "virt", "cp",
        "reserved", "reserved", "reserved", "reserved", "reserved",
        "reserved", "reserved", "reserved", "security", "reserved",
    };
    return nm[(n >= 0 && n < 32) ? n : 31];
}

static void dhex(uint32_t v) {
    static const char *h = "0123456789abcdef";
    char b[11];
    b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 8; i++) b[2 + i] = h[(v >> (28 - i * 4)) & 0xF];
    b[10] = 0;
    vga_write(b);
}

void fault_record(int intno, uint32_t err, uint32_t eip, uint32_t cr2,
                  uint32_t cs, uint32_t eflags) {
    task_t *t = task_current();
    int i;
    g_fault_last.valid = 1;
    g_fault_last.intno = intno;
    g_fault_last.ring = (int)(cs & 3);
    g_fault_last.tid = t ? (int)t->tid : -1;
    g_fault_last.task[0] = 0;
    if (t) {
        for (i = 0; i < 15 && t->name[i]; i++)
            g_fault_last.task[i] = t->name[i];
        g_fault_last.task[i] = 0;
    }
    g_fault_last.err = err;
    g_fault_last.eip = eip;
    g_fault_last.cr2 = cr2;
    g_fault_last.eflags = eflags;
    g_fault_last.ticks = timer_ticks;
}

void faultinfo_print(void) {
    fault_record_t *r = &g_fault_last;
    if (!r->valid) {
        if (g_boot_last_valid && g_boot_last.state == BOOTLOG_DIRTY) {
            bootlog_print_last();
            return;
        }
        vga_write("no fault recorded since boot\n");
        return;
    }
    vga_write("last fault: ");
    vga_write(dexc_name(r->intno));
    vga_write(" ring"); dhex((uint32_t)r->ring);
    vga_write(" task "); vga_write(r->task[0] ? r->task : "?");
    vga_write(" tid"); dhex((uint32_t)r->tid);
    vga_write("\neip="); dhex(r->eip);
    vga_write(" cr2="); dhex(r->cr2);
    vga_write(" err="); dhex(r->err);
    vga_write(" efl="); dhex(r->eflags);
    vga_write(" at tick "); dhex(r->ticks);
    vga_write("\n");
    if (r->intno == 14) {
        vga_write("pf bits: ");
        vga_write((r->err & 1) ? "present " : "not-present ");
        vga_write((r->err & 2) ? "write " : "read ");
        vga_write((r->err & 4) ? "user " : "supervisor ");
        if (r->err & 8) vga_write("rsvd ");
        if (r->err & 16) vga_write("instr-fetch ");
        vga_write("\n");
    }
}

void panic(const char *msg) {
    /* v2.59: full-screen BSOD.  The original message is carried onto the
     * crash report line; the screen then waits for a key / the idle
     * timeout and reboots (or halts) per /etc/panicmode.
     * P0-2: bsod_enter() itself checks g_in_panic and hard-halts on a
     * nested entry, so a second panic() cannot recurse here either. */
    bsod_enter(msg ? msg : "(no message)", 0, 0);
    for (;;) __asm__ volatile ("hlt");
}
