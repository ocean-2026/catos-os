/* serial_log.c -- polled COM1 (0x3F8) breadcrumb channel.
 *
 * v2.59-crashscreen P0-1: the exception dispatcher used to keep its own
 * private UART init/write pair in intr.c.  The crash screen needs the same
 * dual-output channel, so the shared implementation lives here.  On the
 * crash path every character waits on LSR.THRE (0x3F8+5 bit 5) with a cycle
 * guard; an unready UART loses that byte rather than blocking the panic
 * flow.  The init sequence mirrors the 115200 8N1 setup from intr.c.
 */
#include "serial_log.h"
#include "io.h"

#define SER_COM1      0x3F8
#define SER_LSR_THRE  0x20u
/* Per-character wait guard.  At 115200 baud a byte takes ~87 us; the guard
 * only has to survive a missing/ghost UART, so a few thousand spins suffice.
 */
#define SER_GUARD     4000

static int ser_inited;

static void ser_init(void) {
    outb(SER_COM1 + 1, 0x00);          /* no interrupts */
    outb(SER_COM1 + 3, 0x80);          /* DLAB */
    outb(SER_COM1 + 0, 0x01);          /* divisor 1 = 115200 */
    outb(SER_COM1 + 1, 0x00);
    outb(SER_COM1 + 3, 0x03);          /* 8N1 */
    ser_inited = 1;
}

void ser_putc(char c) {
    if (!ser_inited) ser_init();
    /* v2.96: agent bridge 的长响应（screen.capture RLE base64 ~100KB）在
     * QEMU chardev 流控下 THRE 会短暂拉低超过旧 guard，曾丢 1 字符导致
     * base64 坏掉；这里放宽到 SER_GUARD*256（UART 缺失时 LSR=0xFF 立即通过，
     * 不会挂死），只在真正无 UART 时才会走到超时分支。 */
    long guard = (long)SER_GUARD * 256L;
    while (!(inb(SER_COM1 + 5) & SER_LSR_THRE) && --guard > 0) { }
    if (guard <= 0) return;            /* timeout: drop, do not block */
    outb(SER_COM1, (uint8_t)c);
}

/* Non-blocking COM1 RX poll: -1 when nothing is pending.  Used by the
 * agent bridge (agentd.c) which reads line-oriented JSON-RPC requests
 * from the host over the same polled UART (no IRQ, no FIFO). */
int ser_try_getc(void) {
    if (!ser_inited) ser_init();
    if ((inb(SER_COM1 + 5) & 0x01u) == 0) return -1;
    return (int)(inb(SER_COM1) & 0xFFu);
}

void ser_write(const char *s) {
    if (!s) return;
    while (*s) ser_putc(*s++);
}

void ser_hex(const char *tag, uint32_t v) {
    static const char *h = "0123456789abcdef";
    ser_write(tag);
    for (int i = 7; i >= 0; i--) ser_putc(h[(v >> (i * 4)) & 0xF]);
    ser_putc(' ');
}

/* ---- T-2026-12-12-07 crash ring ---------------------------------------- */

#define CRASH_RING_N 32

typedef struct {
    uint32_t seq;
    uint8_t  tag;      /* 事件类别：O/C/R/S open/close/resize/scroll */
    int32_t  a, b, c;  /* 事件参数（w/h/step 等，调用方定义） */
    uint32_t win;      /* 事件发生时的窗口根块 id（0=无） */
} crash_rec_t;

static crash_rec_t s_cring[CRASH_RING_N];
static uint32_t s_cring_seq, s_cring_head;
static uint32_t s_cwin_id, s_cwin_w, s_cwin_h, s_cwin_pool, s_cwin_heap;
static int      s_cring_busy;

static void cring_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

void crash_note(char tag, int32_t a, int32_t b, int32_t c) {
    crash_rec_t *r = &s_cring[s_cring_head];
    r->seq = ++s_cring_seq;
    r->tag = (uint8_t)tag;
    r->a = a; r->b = b; r->c = c;
    r->win = s_cwin_id;
    s_cring_head = (s_cring_head + 1) % CRASH_RING_N;
}

void crash_set_win(uint32_t id, uint32_t w, uint32_t h,
                   uint32_t pool, uint32_t heap) {
    s_cwin_id = id; s_cwin_w = w; s_cwin_h = h;
    s_cwin_pool = pool; s_cwin_heap = heap;
}

uint32_t crash_win_id(void) { return s_cwin_id; }

void crash_ring_dump(void) {
    if (s_cring_busy) return;
    s_cring_busy = 1;
    uint32_t n = s_cring_seq < CRASH_RING_N ? s_cring_seq : CRASH_RING_N;
    ser_write("CRASH:ctx win="); cring_dec(s_cwin_id);
    ser_write(" w="); cring_dec(s_cwin_w);
    ser_write(" h="); cring_dec(s_cwin_h);
    ser_write(" pool="); cring_dec(s_cwin_pool);
    ser_write(" heap="); cring_dec(s_cwin_heap);
    ser_write("\nCRASH:ring n="); cring_dec(n);
    ser_write(" total="); cring_dec(s_cring_seq); ser_write("\n");
    /* 最旧一条 = head - n（模 N）；按时间顺序输出。 */
    uint32_t start = (s_cring_head + CRASH_RING_N - n) % CRASH_RING_N;
    for (uint32_t i = 0; i < n; i++) {
        crash_rec_t *r = &s_cring[(start + i) % CRASH_RING_N];
        ser_write("CRASH:r seq="); cring_dec(r->seq);
        ser_write(" tag="); ser_putc((char)r->tag);
        ser_write(" a="); cring_dec((uint32_t)r->a);
        ser_write(" b="); cring_dec((uint32_t)r->b);
        ser_write(" c="); cring_dec((uint32_t)r->c);
        ser_write(" win="); cring_dec(r->win);
        ser_write("\n");
    }
    s_cring_busy = 0;
}
