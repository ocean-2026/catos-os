/*
 * mouse.c -- v2.57 PS/2 auxiliary (mouse) driver, IRQ12 top half.
 *
 * Layout matches the existing interrupt-driven keyboard design: the ISR
 * only drains the 8042, reassembles the raw packet and enqueues an event;
 * all console-side work (selection, wheel scrolling, paste) happens in
 * normal kernel context when the console glue polls the queue.
 *
 * Boot sequence (standard 8042 bring-up):
 *   1. disable kbd + aux ports, flush the output buffer
 *   2. config byte: IRQ12 enabled (bit1), aux port not held disabled (bit5)
 *   3. enable aux port (0xA8)
 *   4. IntelliMouse negotiation: sample rate 200/100/80, identify device;
 *      an ID of 3 means the mouse speaks 4-byte wheel packets
 *   5. defaults + enable streaming, unmask IRQ12 at the PIC
 */
#include "mouse.h"
#include "io.h"
#include "intr.h"
#include "keyboard.h"
#include "task.h"
#include "cfg.h"
#include "serial_log.h"

/* GM-2026-12-04-01: pointer speed multiplier + cursor style, persisted
 * through the unified cfg layer in /etc/mouse.cfg.  The multiplier scales
 * the signed packet deltas BEFORE the existing absolute clamp; the clamp
 * itself keeps the same 0..m_max_x / 0..m_max_y semantics untouched. */
#define MOUSE_CFG_PATH "/etc/mouse.cfg"
#define MOUSE_SPEED_MIN 1
#define MOUSE_SPEED_MAX 3

static int      m_speed = 1;   /* delta multiplier (1 = legacy 1:1)       */
static int      m_style = 0;   /* 0 = default outline arrow, 1 = white  */

#define PS2_DATA   0x60
#define PS2_STATUS 0x64
#define PS2_CMD    0x64

/* 8042 status register bits */
#define ST_OUT_FULL  0x01
#define ST_IN_FULL   0x02
#define ST_AUX_DATA  0x20

/* Active pointer bounds, in pixels, on the live surface.  They start at the
 * legacy 800x600 gfx24 surface; mouse_clamp() re-syncs them on every mode
 * switch (text / gfx / vbe / vbe24), so the per-packet clamp follows the
 * actual pixel surface instead of a stale compile-time 799/599 ceiling.
 * v2.83 P0: the old build-time 799/599 constants trapped the pointer in
 * the top-left ~78% rectangle on the 1024x768 desktop.
 * v2.83 P3: the same runtime bounds cover the 1280x1024 surface (ceiling
 * 1279/1023); mouse_clamp(px_w, px_h) publishes px_w-1 / px_h-1. */
static int      m_max_x = 799;
static int      m_max_y = 599;

#define EVQ_SZ 32
/* 半帧停滞上限（毫秒）：中断流在半包中途停下时，超过该间隔即丢弃残缺包，
 * 回到 byte0 重新同步。PS/2 正常逐字节间隔在毫秒级，30ms 留足余量。 */
#define PS2_PKT_GAP_MS 30u
static mouse_event_t evq[EVQ_SZ];
static volatile uint32_t evq_head, evq_tail;

static int      abs_x = 400, abs_y = 300;
static uint8_t  last_buttons;
static int      wheel_mode;            /* 1 = 4-byte IntelliMouse packets */
static int      dev_id;                /* byte returned by 0xF2 identify     */
static volatile uint32_t pkt_count;    /* assembled packets (diagnostics)  */
static volatile uint32_t irq_count;    /* IRQ12 entries (diagnostics) */
static volatile uint32_t aux_bytes;    /* aux bytes drained (diagnostics) */
static volatile uint32_t kbd_bytes_irq12; /* kbd-routed bytes on line 12 */
static volatile int      g_wheel_pending; /* v2.62: notches awaiting scroll  */
static uint32_t          last_byte_ms;   /* 最近一个被接受 aux 字节的时刻     */

/* ---- GM-2026-12-04-01: cfg-backed speed / cursor style ------------------- */

static int m_eq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static void m_write_dec(int v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

static void m_cfg_log(void) {
    ser_write("MOUSE:cfg speed=");
    m_write_dec(m_speed);
    ser_write(" style=");
    ser_write(m_style ? "white" : "default");
    ser_write("\n");
}

int mouse_cfg_speed(void) { return m_speed; }
int mouse_cfg_style(void) { return m_style; }

/* Boot load: missing file and any rejected value fall back to the defaults
 * (speed=1, style=default); never aborts the rest of boot. */
void mouse_cfg_load(void) {
    m_speed = 1;
    m_style = 0;
    char val[16];
    if (cfg_get(MOUSE_CFG_PATH, "speed", val, sizeof(val)) == 1) {
        int v = 0, ok = val[0] != 0;
        for (const char *p = val; *p; p++) {
            if (*p < '0' || *p > '9') ok = 0;
            else v = v * 10 + (*p - '0');
        }
        if (ok && v >= MOUSE_SPEED_MIN && v <= MOUSE_SPEED_MAX) m_speed = v;
    }
    if (cfg_get(MOUSE_CFG_PATH, "style", val, sizeof(val)) == 1) {
        m_style = m_eq_ci(val, "white") ? 1 : 0;
    }
    m_cfg_log();
}

void mouse_cfg_set_speed(int speed) {
    if (speed < MOUSE_SPEED_MIN) speed = MOUSE_SPEED_MIN;
    if (speed > MOUSE_SPEED_MAX) speed = MOUSE_SPEED_MAX;
    m_speed = speed;
    char v[8]; int n = 0, t = speed;
    if (!t) v[n++] = '0';
    while (t) { v[n++] = (char)('0' + t % 10); t /= 10; }
    for (int i = 0, j = n - 1; i < j; i++, j--) {
        char c = v[i]; v[i] = v[j]; v[j] = c;
    }
    v[n] = 0;
    if (cfg_set(MOUSE_CFG_PATH, "speed", v) != 0)
        ser_write("MOUSE:cfg speed write-fail (session-only)\n");
    m_cfg_log();
}

void mouse_cfg_set_style(int style) {
    m_style = style ? 1 : 0;
    if (cfg_set(MOUSE_CFG_PATH, "style", m_style ? "white" : "default") != 0)
        ser_write("MOUSE:cfg style write-fail (session-only)\n");
    m_cfg_log();
}

int mouse_take_wheel(void) {
    int w = g_wheel_pending;
    g_wheel_pending = 0;
    return w;
}

/* packet reassembly */
static uint8_t  pkt[4];
static int      phase;
static int      pkt_size = 3;

/* ---- 8042 helpers ------------------------------------------------------- */

static void wait_in_empty(void) {
    int guard = 100000;
    while ((inb(PS2_STATUS) & ST_IN_FULL) && --guard > 0) { }
}
static void wait_out_full(void) {
    int guard = 100000;
    while (!(inb(PS2_STATUS) & ST_OUT_FULL) && --guard > 0) { }
}

static void aux_write(uint8_t cmd) {
    wait_in_empty();
    outb(PS2_CMD, 0xD4);               /* next 0x60 byte goes to aux */
    wait_in_empty();
    outb(PS2_DATA, cmd);
}

/* v2.73: bytes that belong to the mouse during bring-up must not be eaten by
 * the IRQ12 top half.  The 8042 reports the same "output full" condition from
 * both contexts, and IRQ12 is already unmasked here, so a plain inb() could
 * lose the ACK/ID byte to ps2_drain().  While init_mode is set, ps2_drain()
 * parks aux bytes in this tiny inbox and the init code consumes them here. */
static uint8_t init_inbox[16];
static volatile int init_in_head, init_in_tail;
static volatile int init_mode;

static void inbox_push(uint8_t b) {
    int n = (init_in_head + 1) % 16;
    if (n != init_in_tail) { init_inbox[init_in_head] = b; init_in_head = n; }
}

/* Read one byte from the aux device: inbox first, then the 8042, and keyboard
 * scancodes that happen to share the buffer are routed to the kbd driver
 * instead of being silently dropped.  0xFF = timeout. */
static uint8_t aux_read_byte(void) {
    for (int i = 0; i < 100000; i++) {
        if (init_in_tail != init_in_head) {
            uint8_t v = init_inbox[init_in_tail];
            init_in_tail = (init_in_tail + 1) % 16;
            return v;
        }
        if (inb(PS2_STATUS) & ST_OUT_FULL) {
            uint8_t st = inb(PS2_STATUS);
            uint8_t b  = inb(PS2_DATA);
            if (st & ST_AUX_DATA) return b;
            kbd_feed_byte(b);
            continue;
        }
    }
    return 0xFF;
}

/* 0xFA = ACK.  Devices that do not ACK at all are tolerated once, so a single
 * stray byte never desynchronises the whole negotiation. */
static int aux_read_ack(void) {
    uint8_t v = aux_read_byte();
    if (v == 0xFA) return 1;
    (void)aux_read_byte();
    return 0;
}

/* ---- packet reassembly --------------------------------------------------- */

static void enqueue_event(int dx, int dy, int dz, uint8_t buttons,
                          uint8_t is_abs, uint8_t synth) {
    uint8_t changed = last_buttons ^ buttons;
    mouse_event_t *e = &evq[evq_head];
    e->x = abs_x; e->y = abs_y;
    e->dx = dx; e->dy = dy; e->dz = dz;
    e->buttons = buttons;
    e->changed = changed;
    e->down = (uint8_t)(buttons & changed);
    e->abs = is_abs;
    e->synth = synth;
    uint32_t n = (evq_head + 1) % EVQ_SZ;
    if (n != evq_tail) evq_head = n;    /* drop oldest on overflow */
    last_buttons = buttons;
}

static void assemble_packet(void) {
    uint8_t b0 = pkt[0];
    uint8_t buttons = b0 & 0x07;

    int dx = pkt[1];
    if (b0 & 0x10) dx -= 256;           /* X sign extension */
    int dy = pkt[2];
    if (b0 & 0x20) dy -= 256;           /* Y sign extension */
    /* PS/2 Y grows upwards; the framebuffer Y grows downwards. */
    int sy = -dy;

    int dz = 0;
    if (wheel_mode && pkt_size == 4) {
        dz = pkt[3] & 0x0F;
        if (dz > 7) dz -= 16;           /* signed nibble */
    }

    /* GM-2026-12-04-01: speed multiplier scales the signed deltas; the
     * absolute clamp below keeps the legacy 0..ceiling semantics untouched. */
    if (m_speed > 1) { dx *= m_speed; sy *= m_speed; }
    abs_x += dx;
    abs_y += sy;
    if (abs_x < 0) abs_x = 0;
    if (abs_y < 0) abs_y = 0;
    if (abs_x > m_max_x) abs_x = m_max_x;
    if (abs_y > m_max_y) abs_y = m_max_y;

    pkt_count++;
    enqueue_event(dx, sy, dz, buttons, 0, 0);

    /* v2.62: buffer the wheel notch here in the IRQ12 top half.  The old
     * design only drained wheel events from the keyboard read loop
     * (con_mouse_poll in kb_readline/kb_next_scancode), so while a foreground
     * task ran and the shell was blocked in task_wait_child(), every wheel
     * notch piled up and scrolling appeared dead.  con_tick() now drains the
     * buffer at a render-safe point.  Clear dz in the queued event too so
     * con_mouse_poll() does not scroll a second time. */
    if (dz) {
        mouse_event_t *tail = &evq[(evq_head + EVQ_SZ - 1) % EVQ_SZ];
        if (tail->dz == dz) tail->dz = 0;
        g_wheel_pending += dz;
    }
}

uint32_t mouse_packet_count(void) { return pkt_count; }
uint32_t mouse_irq_count(void)    { return irq_count; }
uint32_t mouse_aux_bytes(void)    { return aux_bytes; }
uint32_t mouse_kbd_bytes_irq12(void) { return kbd_bytes_irq12; }

/* touch-1205: absolute-pointer entries.  Clamp to the live surface, publish
 * the maintained position, and queue an abs=1 event on the SAME ring the
 * PS/2 relative path feeds -- no second event channel. */
static int abs_clamp_x(int x) { if (x < 0) x = 0; if (x > m_max_x) x = m_max_x; return x; }
static int abs_clamp_y(int y) { if (y < 0) y = 0; if (y > m_max_y) y = m_max_y; return y; }

void mouse_inject_abs(int x, int y) {
    abs_x = abs_clamp_x(x);
    abs_y = abs_clamp_y(y);
    enqueue_event(0, 0, 0, last_buttons, 1, 0);
    ser_write("MOUSE:abs x="); m_write_dec(abs_x);
    ser_write(" y="); m_write_dec(abs_y); ser_write("\n");
}

void mouse_inject_click(int x, int y) {
    abs_x = abs_clamp_x(x);
    abs_y = abs_clamp_y(y);
    /* left press (absolute target), then left release (same target). */
    enqueue_event(0, 0, 0, (uint8_t)(last_buttons | MOUSE_BTN_LEFT), 1, 0);
    enqueue_event(0, 0, 0, (uint8_t)(last_buttons & ~MOUSE_BTN_LEFT), 1, 0);
    ser_write("MOUSE:click x="); m_write_dec(abs_x);
    ser_write(" y="); m_write_dec(abs_y); ser_write("\n");
}

/* ---- agent bridge synthetic pointer events (v2.96, synth=1) ------------ */
void mouse_synth_move(int x, int y) {
    abs_x = abs_clamp_x(x); abs_y = abs_clamp_y(y);
    enqueue_event(0, 0, 0, last_buttons, 1, 1);
}
void mouse_synth_button(int x, int y, uint8_t mask, int down) {
    abs_x = abs_clamp_x(x); abs_y = abs_clamp_y(y);
    uint8_t b = down ? (uint8_t)(last_buttons | mask) : (uint8_t)(last_buttons & ~mask);
    enqueue_event(0, 0, 0, b, 1, 1);
}
void mouse_synth_wheel(int x, int y, int dz) {
    abs_x = abs_clamp_x(x); abs_y = abs_clamp_y(y);
    enqueue_event(0, 0, dz, last_buttons, 1, 1);
}

static void mouse_feed(uint8_t b) {
    uint32_t now = uptime_ms();
    /* 半帧停滞看门狗：grab 释放 / 控制器复位 / 字节丢失都可能让中断流在半包
     * 中途停下。旧实现 phase 永久卡在中间态，且 phase!=0 后不再做 byte0 掩码
     * 重同步，后续字节被错位解释直到重启。间隔超过 PS2_PKT_GAP_MS 即丢弃
     * 残缺包，回到 byte0 重新同步。 */
    if (phase != 0 && now - last_byte_ms > PS2_PKT_GAP_MS) {
        phase = 0;
    }
    /* Byte 0 sanity: bit3 must be 1.  A desynchronised stream resyncs on
     * the next plausible byte0 instead of sliding the packet window. */
    /* Byte 0 must have bit3 set and bits 6-7 clear (0x08/0xC8 mask).  The old
     * test only looked at bit3, so a mis-framed 0xFF/0x00 stream still seeded
     * a packet and every delta came out as a 200+ pixel jump. */
    if (phase == 0) {
        if ((b & 0xC8) != 0x08) return;
        pkt[0] = b; phase = 1; last_byte_ms = now; return;
    }
    pkt[phase] = b;
    phase++;
    last_byte_ms = now;
    if (phase >= pkt_size) {
        assemble_packet();
        phase = 0;
    }
}

/* ---- public driver API -------------------------------------------------- */

int mouse_poll_event(mouse_event_t *e) {
    if (evq_tail == evq_head) return 0;
    *e = evq[evq_tail];
    evq_tail = (evq_tail + 1) % EVQ_SZ;
    return 1;
}

/* v2.92.4: depth of the pending event ring.  Used by the GUI idle loop to
 * shorten the frame gate while input is queued (interactive pacing), without
 * raising the steady-state idle frame rate.  Ring is single-producer IRQ12 /
 * single-consumer task, so a head/tail read here races the IRQ only on the
 * one slot being drained -- depth undercounts by at most 1, which is safe
 * for pacing. */
uint32_t mouse_queue_depth(void) {
    return (evq_head + EVQ_SZ - evq_tail) % EVQ_SZ;
}

void mouse_get_state(int *x, int *y, uint8_t *buttons) {
    if (x) *x = abs_x;
    if (y) *y = abs_y;
    if (buttons) *buttons = last_buttons;
}

/* 进出桌面边界清理：排空事件环、清按键位图与残缺半包、清积压滚轮；保留
 * 维护的绝对落点。不做按住按钮的超时自动释放——合法拖拽可持续数秒。 */
void mouse_state_reset(void) {
    evq_head = evq_tail = 0;
    last_buttons = 0;
    phase = 0;
    g_wheel_pending = 0;
    last_byte_ms = uptime_ms();
}

/* v2.73: expose what the device actually negotiated so `mouse` can show it:
 * dev id, wheel mode and the byte width we are parsing packets with. */
void mouse_dev_info(int *id, int *wheel, int *pkt) {
    if (id) *id = dev_id;
    if (wheel) *wheel = wheel_mode;
    if (pkt) *pkt = pkt_size;
}

/* Re-sync the pointer bounds to the active pixel surface, then pull any
 * already-out-of-range position back inside the new rectangle.  Called by
 * the console glue on every mode switch; the per-packet clamp in
 * assemble_packet() reads these same bounds, so the ceiling follows the
 * live resolution (1024x768 / 800x600 / 640x480 / text 640x400) rather
 * than a fixed 799/599.  Non-positive dimensions leave the old bound in
 * place rather than collapsing the surface to a 0/1-pixel edge.
 *
 * L1 concurrency guard: this runs in task context (switch_backend) while
 * the IRQ12 top half (assemble_packet) reads m_max_x/m_max_y and
 * abs_x/abs_y concurrently.  We save the original IF and mask IRQ12 for
 * the whole re-sync, in the fixed order: cli -> pull the position back
 * inside the new rectangle -> publish the new ceiling -> restore IF.
 * With the ISR blocked for that window it can never observe a torn middle
 * state: neither "new ceiling + old out-of-range position" nor "old
 * ceiling + already-pulled position".  The original IF is restored only
 * when it was set, so an already-disabled / nested caller is not
 * accidentally re-enabled. */
void mouse_clamp(int px_w, int px_h) {
    uint32_t efl;
    __asm__ volatile("pushfl; popl %0" : "=r"(efl));
    __asm__ volatile("cli");

    int nx = (px_w > 0) ? px_w - 1 : m_max_x;
    int ny = (px_h > 0) ? px_h - 1 : m_max_y;

    /* Pull the live position back inside the new rectangle first... */
    if (abs_x < 0) abs_x = 0;
    if (abs_y < 0) abs_y = 0;
    if (abs_x > nx) abs_x = nx;
    if (abs_y > ny) abs_y = ny;

    /* ...then publish the new ceiling, consistent with the pulled position. */
    m_max_x = nx;
    m_max_y = ny;

    if (efl & 0x200u) __asm__ volatile("sti");
}

/* IRQ12 top half.  Both the kbd and aux ISRs route through ps2_drain();
 * this entry point exists so intr.c mirrors kb_irq() cleanly. */
void mouse_irq(void) {
    irq_count++;
    ps2_drain();
    console_wake_all();
}

/* Shared 8042 drain: status bit5 says whether the pending 0x60 byte is an
 * aux (mouse) byte or a keyboard scancode.  Routing here keeps the two
 * consumers from ever stealing each other's bytes. */
void ps2_drain(void) {
    int guard = 64;
    while ((inb(PS2_STATUS) & ST_OUT_FULL) && guard-- > 0) {
        uint8_t st = inb(PS2_STATUS);
        uint8_t b  = inb(PS2_DATA);
        if (st & ST_AUX_DATA) {
            aux_bytes++;
            if (init_mode) inbox_push(b); else mouse_feed(b);
        }
        else                   { kbd_bytes_irq12++; kbd_feed_byte(b); }
    }
}

void mouse_init(void) {
    evq_head = evq_tail = 0;
    last_buttons = 0;
    phase = 0;
    last_byte_ms = 0;
    wheel_mode = 0;
    pkt_size = 3;

    /* 1. silence both ports, flush anything pending */
    wait_in_empty(); outb(PS2_CMD, 0xAD);   /* disable kbd */
    wait_in_empty(); outb(PS2_CMD, 0xA7);   /* disable aux */
    while (inb(PS2_STATUS) & ST_OUT_FULL) (void)inb(PS2_DATA);

    /* 2. config byte: enable IRQ12, keep aux port enabled */
    wait_in_empty(); outb(PS2_CMD, 0x20);
    wait_out_full();
    uint8_t cfg = inb(PS2_DATA);
    cfg |=  0x02;                           /* bit1: aux IRQ12 enable */
    cfg &= ~0x10;                           /* bit4: aux port clock enabled */
    wait_in_empty(); outb(PS2_CMD, 0x60);
    wait_in_empty(); outb(PS2_DATA, cfg);

    /* 3. enable the aux port */
    wait_in_empty(); outb(PS2_CMD, 0xA8);

    /* 4. IntelliMouse negotiation: the 200/100/80 sample-rate sequence
     * puts the device into wheel mode; 0xF2 identify returns 3 for a
     * wheel mouse.  A plain 3-byte mouse answers with ID 0 or 2 and we
     * stay on 3-byte packets. */
    init_mode = 1;
    init_in_head = init_in_tail = 0;
    uint8_t id = 0;
    /* Two identify attempts: the 200/100/80 sequence is stateful and some
     * controllers drop its last ACK, which used to leave the device in plain
     * 3-byte mode. */
    for (int attempt = 0; attempt < 2 && id != 3 && id != 4; attempt++) {
        aux_write(0xF3); aux_write(200); aux_read_ack();
        aux_write(0xF3); aux_write(100); aux_read_ack();
        aux_write(0xF3); aux_write(80);  aux_read_ack();
        aux_write(0xF2);                  /* identify: ACK then TELL ME ID */
        aux_read_ack();
        /* v2.73 ROOT CAUSE of the "wheel teleports the pointer to the
         * bottom-left corner" bug: the old code read ONE byte here and
         * treated it as the id.  That byte is the 0xFA ACK, so id never
         * equalled 3, wheel_mode stayed 0 / pkt_size stayed 3 while the
         * device had been switched to 4-byte wheel packets.  Every 4th
         * byte (the wheel nibble) was then parsed as the next packet's
         * flag byte, the following bytes as dx/dy -- a garbage 200+ pixel
         * jump straight into the clamped corner.  Read the ACK first, then
         * the actual device id (skipping any duplicated 0xFA). */
        id = 0xFF;
        for (int k = 0; k < 4; k++) {
            uint8_t v = aux_read_byte();
            if (v == 0xFF) break;
            if (v == 0xFA) continue;
            id = v;
            break;
        }
    }
    dev_id = (int)id;
    if (id == 3 || id == 4) { wheel_mode = 1; pkt_size = 4; }

    /* 5. defaults, enable streaming */
    aux_write(0xF6); aux_read_ack();
    aux_write(0xF4); aux_read_ack();
    init_mode = 0;
    init_in_head = init_in_tail = 0;
    phase = 0;

    /* Re-enable the keyboard port (disabled in step 1); otherwise every
     * scancode stays gated behind the 8042 and the shell sees no input. */
    wait_in_empty(); outb(PS2_CMD, 0xAE);

    while (inb(PS2_STATUS) & ST_OUT_FULL) (void)inb(PS2_DATA);

    intr_unmask_irq(12);
}
