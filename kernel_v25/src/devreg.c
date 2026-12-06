/* devreg.c - unified driver registry (feat/hw-1206 item 2).
 *
 * One table, one probe order: block (nvme, ahci) -> net (e1000) -> input
 * (usb-uhci).  The registry never calls a driver that reports itself bound,
 * and remembers a failed attempt (`tried`) so `devlist` does not re-run an
 * init sequence (e.g. USB port reset) on every invocation.
 */
#include "devreg.h"
#include "serial_log.h"
#include "vga.h"
#include "hw.h"
#include "nvme.h"
#include "ahci.h"
#include "e1000.h"
#include "usb.h"

static dev_drv_t g_drv[] = {
    { "nvme",     "block", nvme_probe,  nvme_ready, "read:lba512", 0, 0 },
    { "ahci",     "block", ahci_probe,  ahci_ready, "identify",    0, 0 },
    { "e1000",    "net",   e1000_init,  e1000_up,   "send/recv",   0, 0 },
    { "usb-uhci", "input", usb_start,   usb_ready,  "kbd/mouse",   0, 0 },
};

#define NDRV ((int)(sizeof(g_drv) / sizeof(g_drv[0])))

int devreg_count(void) { return NDRV; }
dev_drv_t *devreg_at(int i) { return (i >= 0 && i < NDRV) ? &g_drv[i] : 0; }

void devreg_probe_all(void) {
    for (int i = 0; i < NDRV; i++) {
        dev_drv_t *d = &g_drv[i];
        if (d->state && d->state()) { d->bound = 1; d->tried = 1; continue; }
        if (d->tried) { d->bound = 0; continue; }
        d->tried = 1;
        if (d->init) d->init();
        d->bound = (d->state && d->state()) ? 1 : 0;
    }
}

int devreg_bound_count(void) {
    int n = 0;
    for (int i = 0; i < NDRV; i++) if (g_drv[i].bound) n++;
    return n;
}

static int app(char *b, int n, int max, const char *s) {
    while (*s && n < max - 1) b[n++] = *s++;
    b[n] = 0;
    return n;
}
static int appdec(char *b, int n, int max, int v) {
    char t[12]; int k = 0;
    if (v == 0) t[k++] = '0';
    while (v > 0) { t[k++] = (char)('0' + v % 10); v /= 10; }
    while (k && n < max - 1) b[n++] = t[--k];
    b[n] = 0;
    return n;
}
static int apppad(char *b, int n, int max, const char *s, int width) {
    int len = 0;
    const char *p = s;
    while (*p++) len++;
    n = app(b, n, max, s);
    for (; len < width && n < max - 1; len++) b[n++] = ' ';
    b[n] = 0;
    return n;
}

int devreg_render(char *buf, int max) {
    int n = 0;
    n = app(buf, n, max, "devlist: ");
    n = appdec(buf, n, max, NDRV);
    n = app(buf, n, max, " drivers, ");
    n = appdec(buf, n, max, devreg_bound_count());
    n = app(buf, n, max, " bound\n");
    for (int i = 0; i < NDRV; i++) {
        dev_drv_t *d = &g_drv[i];
        n = app(buf, n, max, "  ");
        n = apppad(buf, n, max, d->name, 10);
        n = apppad(buf, n, max, d->kind, 6);
        n = app(buf, n, max, d->bound ? "bound=1 " : "bound=0 ");
        n = app(buf, n, max, "ops=");
        n = app(buf, n, max, d->ops);
        n = app(buf, n, max, "\n");
    }
    n = app(buf, n, max, "PCI:\n");
    {
        static char pci[2048];
        int r = hw_str(HW_PCI_LIST_S, pci, (int)sizeof(pci));
        if (r > 0) n = app(buf, n, max, pci);
        else       n = app(buf, n, max, "  (pci list unavailable)\n");
    }
    return n;
}

void devreg_dump(void) {
    static char b[3072];
    devreg_probe_all();
    devreg_render(b, (int)sizeof(b));
    ser_write(b);
    vga_write(b);
}
