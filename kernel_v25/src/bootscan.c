/*
 * bootscan.c -- v2.91 boot-time CatOS install discovery (see bootscan.h).
 */
#include "bootscan.h"
#include "part.h"
#include "ata.h"
#include "fat.h"
#include "fs.h"
#include "vga.h"
#include "keyboard.h"
#include "serial_log.h"

#define BS_MAX 8

static int      g_count;
static uint8_t  g_drive[BS_MAX];
static uint32_t g_lba[BS_MAX];
static char     g_label[BS_MAX][16];

static uint8_t  g_sel_drive;
static uint32_t g_sel_lba;
static int      g_has_choice;

static void ser_dec(uint32_t v) {
    char b[12]; int o = 0;
    if (v == 0) { ser_write("0"); return; }
    while (v && o < 11) { b[o++] = '0' + (v % 10); v /= 10; }
    while (o--) ser_putc(b[o]);
}

static int volume_is_catos(uint8_t drive, uint32_t lba) {
    int slot = -1;
    if (fat_mount_partition(drive, lba, 0, &slot) != 0) return 0;
    char ib[40];
    int n = fs_read_text("/etc/install.ok", ib, (int)sizeof(ib) - 1);
    int ok = n > 0;
    /* An uninitialized-but-present system also keeps a /etc/passwd; treat a
     * volume with the account store as an install too, so a first-boot volume
     * is still listed rather than skipped. */
    if (!ok) {
        char pw[40];
        ok = fs_read_text("/etc/passwd", pw, (int)sizeof(pw) - 1) > 0;
    }
    fat_release_slot(slot);
    return ok;
}

int bootscan_discovery(void) {
    g_count = 0;
    g_has_choice = 0;
    int np = part_count();
    for (int i = 0; i < np && g_count < BS_MAX; i++) {
        const part_t *p = part_get(i);
        if (!p || !p->fat32) continue;
        if (!volume_is_catos(p->drive, p->start)) continue;
        g_drive[g_count] = p->drive;
        g_lba[g_count]   = p->start;
        part_devname(p, g_label[g_count], (int)sizeof(g_label[g_count]));
        g_count++;
    }
    ser_write("BOOTSCAN: installs=");
    ser_dec((uint32_t)g_count);
    ser_write("\n");
    return g_count;
}

int bootscan_count(void) { return g_count; }

void bootscan_get(int i, char *label, int cap,
                  uint8_t *out_drive, uint32_t *out_lba) {
    if (i < 0 || i >= g_count) return;
    if (label && cap > 0) {
        int o = 0;
        while (g_label[i][o] && o < cap - 1) { label[o] = g_label[i][o]; o++; }
        label[o] = 0;
    }
    if (out_drive) *out_drive = g_drive[i];
    if (out_lba)   *out_lba   = g_lba[i];
}

static void bs_draw_menu(int sel) {
    vga_clear();
    vga_write("CatOS boot -- select installed system\n\n");
    for (int i = 0; i < g_count; i++) {
        if (i == sel) vga_write("  > "); else vga_write("    ");
        vga_write(g_label[i]);
        vga_write("\n");
    }
    vga_write("\nUp/Down: select   Enter: boot   Esc: default\n");
}

void bootscan_menu(void) {
    if (g_count <= 0) return;
    if (g_count == 1) {
        g_sel_drive = g_drive[0];
        g_sel_lba   = g_lba[0];
        g_has_choice = 1;
        ser_write("BOOTSCAN: auto-select "); ser_write(g_label[0]); ser_write("\n");
        return;
    }
    int sel = 0;
    bs_draw_menu(sel);
    for (;;) {
        int k = kb_getkey_timed(100);
        if (k < 0) { bs_draw_menu(sel); continue; }
        if (k == KB_UP)    { sel = (sel + g_count - 1) % g_count; bs_draw_menu(sel); }
        else if (k == KB_DOWN) { sel = (sel + 1) % g_count; bs_draw_menu(sel); }
        else if (k == 27)  { ser_write("BOOTSCAN: Esc -> default volume\n"); return; }
        else if (k == 10 || k == 13) {
            g_sel_drive = g_drive[sel];
            g_sel_lba   = g_lba[sel];
            g_has_choice = 1;
            ser_write("BOOTSCAN: choose "); ser_write(g_label[sel]); ser_write("\n");
            return;
        }
    }
}

int bootscan_choice(uint8_t *drive, uint32_t *lba) {
    if (!g_has_choice) return 0;
    if (drive) *drive = g_sel_drive;
    if (lba)   *lba   = g_sel_lba;
    return 1;
}
