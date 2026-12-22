/* cs4231a.c -- Crystal CS4231A (WSS compatible) driver, see cs4231a.h.
 *
 * Register semantics were read off QEMU v6.2.0 hw/audio/cs4231a.c rather
 * than guessed:
 *   - writing register 8 (format) only takes effect when the index address
 *     register has MCE (bit 6) set; cs_write() calls cs_reset_voices(val)
 *     which (re)opens the voice and, if PEN is already set, starts DMA.
 *   - register 9 bit0 = PEN: setting it with a voice already configured
 *     calls hold_DREQ + AUD_set_active_out(1).
 *   - register 10 bit1 = IEN: without it cs_dma_read() never sets INT and
 *     never raises the PIC line (it still stops at the base count).
 *   - play count = ((reg14 << 8) | reg15) << shift, compared against bytes
 *     transferred; shift = 2 for S16 stereo, 0 for U8 mono.
 *   - status is cleared by WRITING the status port (base+3), not by reading.
 *
 * QEMU never stops the codec by itself, so completion is polled: status
 * bit0 (INT) means "base count reached"; a tick deadline (frames*100/rate
 * + 2) and a wedge guard (+6) keep a dead codec from hanging the shell.
 * IRQ line is deliberately NOT unmasked: the driver polls, and an
 * unacknowledged ISA IRQ would storm the PIC.
 */
#include <stdint.h>
#include <cs4231a.h>
#include <snd.h>
#include <io.h>
#include "task.h"

extern volatile uint32_t timer_ticks;

/* ---- ports ---- */
#define P_INDEX 0
#define P_DATA  1
#define P_STATUS 2
#define P_PIO   3

/* ---- indirect register numbers (QEMU enum order) ---- */
#define R_LEFT_DAC_OUT   6
#define R_RIGHT_DAC_OUT  7
#define R_FORMAT         8
#define R_IFACE_CFG      9
#define R_PIN_CTRL      10
#define R_MODE_ID       12
#define R_PB_UPPER      14
#define R_PB_LOWER      15
#define R_VERSION       25
#define R_MONO_IO       26

/* ---- bit fields ---- */
#define MCE        0x40   /* in the index address register               */
#define PEN        0x01   /* interface config: playback enable            */
#define IEN        0x02   /* pin control: interrupt enable                */
#define INT_BIT    0x01   /* status port: interrupt pending               */
#define FMT_STEREO 0x10
#define FMT_S16    0x40   /* bits6:5 = 2 (S16)                            */

/* ---- state ---- */
static int      cs_probed;
static int      cs_ready;
static int      cs_busy;
static uint16_t cs_base;
static int      cs_dma;
static uint32_t cs_rate;          /* actual codec rate of the last block  */
static uint32_t cs_fmtword;
static uint32_t cs_count;         /* count written to regs 14/15          */
static uint32_t cs_start_tick;
static uint32_t cs_deadline;      /* frames*100/rate + 2 ticks            */
static uint32_t cs_hard;          /* deadline + 4 ticks (wedge guard)      */
static int      cs_last_err;
static uint32_t cs_irqs;
static int      cs_mode_id;
static int      cs_version;
static int      cs_last_fmt16;

static uint8_t *const cs_buf = (uint8_t *)CS4231A_DMA_PHYS;

/* ---- raw port helpers ---- */
static inline void outp(uint16_t port, uint8_t v) { outb(port, v); }
static inline uint8_t inp(uint16_t port) { return inb(port); }

static void idx_write(uint8_t idx) { outp((uint16_t)(cs_base + P_INDEX), idx); }
static void reg_write(uint8_t idx, uint8_t val, int mce) {
    idx_write((uint8_t)(idx | (mce ? MCE : 0)));
    outp((uint16_t)(cs_base + P_DATA), val);
}
static uint8_t reg_read(uint8_t idx) {
    idx_write(idx);
    return inp((uint16_t)(cs_base + P_DATA));
}

/* ---- rate table (QEMU cs4231a.c freqs[2][8]) ---- */
static const uint32_t cs_freqs[2][8] = {
    { 8000u, 16000u, 27420u, 32000u,      0u,      0u, 48000u,  9000u },
    { 5510u, 11025u, 18900u, 22050u, 37800u, 44100u, 33075u,  6620u }
};

/* Nearest (xtal, index) pair for a requested rate; returns 0 if the
 * request cannot be met within 1%.  *actual_out gets the codec rate. */
uint32_t cs4231a_rate_code(uint32_t rate, int *actual_out) {
    uint32_t best = 0xFFFFFFFFu, bestd = 0xFFFFFFFFu, bestrate = 0;
    for (uint32_t x = 0; x < 2u; x++) {
        for (uint32_t i = 0; i < 8u; i++) {
            uint32_t f = cs_freqs[x][i];
            if (!f) continue;
            uint32_t d = (rate > f) ? (rate - f) : (f - rate);
            /* keep only within 1% so a request for 44.1k never silently
             * lands on 33.075k */
            if (d * 100u > f) continue;
            if (d < bestd) { bestd = d; best = x | (i << 1); bestrate = f; }
        }
    }
    if (actual_out) *actual_out = (int)bestrate;
    return best;
}

/* ---- 8237 channel 3, 8-bit single cycle playback ---- */
static void dma_arm(uint32_t phys, uint32_t bytes) {
    uint8_t ch = (uint8_t)cs_dma;           /* 3 */
    outb(0x0A, (uint8_t)(0x04 | ch));       /* mask                        */
    outb(0x0C, 0x00);                       /* clear flip-flop             */
    outb(0x0B, (uint8_t)(0x48 | ch));       /* single, mem->IO, increment  */
    outb((uint16_t)(0x00 | (ch << 1)), (uint8_t)(phys & 0xFFu));
    outb((uint16_t)(0x00 | (ch << 1)), (uint8_t)((phys >> 8) & 0xFFu));
    /* 8237 page registers are NOT linear in the channel number:
     *   8-bit ch0->0x87, ch1->0x83, ch2->0x81, ch3->0x82
     * (16-bit ch5->0x8B, ch6->0x89, ch7->0x8A).  The old "0x81 + ch"
     * form silently wrote 0x84 for channel 3, i.e. no page register at
     * all: the DMA engine then read through whatever page the BIOS had
     * left behind, which is why the first capture was BIOS-shaped noise
     * (constant 0xF000 in the right channel) instead of the sine. */
    static const uint8_t page_reg[4] = { 0x87u, 0x83u, 0x81u, 0x82u };
    outb(page_reg[ch & 3u], (uint8_t)((phys >> 16) & 0xFFu));     /* page */
    uint32_t cnt = bytes - 1u;
    outb((uint16_t)(0x01 | (ch << 1)), (uint8_t)(cnt & 0xFFu));
    outb((uint16_t)(0x01 | (ch << 1)), (uint8_t)((cnt >> 8) & 0xFFu));
    outb(0x0A, ch);                         /* unmask                      */
}
static void dma_mask(void) { outb(0x0A, (uint8_t)(0x04 | cs_dma)); }

/* ---- probe / init ---- */
static const uint16_t cs_bases[] = {
    0x534u, 0x538u, 0x530u, 0x520u, 0xE80u, 0xF40u
};

int cs4231a_probe(void) {
    if (cs_probed) return cs_ready;
    cs_probed = 1;
    cs_ready = 0;
    cs_base = 0;
    cs_last_err = 0;

    for (uint32_t b = 0; b < sizeof(cs_bases) / sizeof(cs_bases[0]); b++) {
        uint16_t base = cs_bases[b];
        cs_base = base;
        /* A dead ISA port reads back 0xFF (no device driving the bus). */
        idx_write(0x00);
        uint8_t ia = inp((uint16_t)(base + P_INDEX));
        if (ia == 0xFF) continue;
        cs_mode_id = reg_read(R_MODE_ID);
        /* In mode 1 only indirect registers 0..15 exist (cs_read masks the
         * index with 0x0f), so the version register (25) is reachable only
         * after setting MODE2 in register 12.  Probe on the ID nibble, then
         * read the version purely as a diagnostic: requiring it would make
         * a mode-1-only part look absent. */
        cs_version = 0;
        int id_ok = ((cs_mode_id & 0x0F) == 0x0A) || ((cs_mode_id & 0x8F) == 0x8A);
        if (id_ok) {
            reg_write(R_MODE_ID, 0xC0, 0);         /* MODE2 | MCE-ish */
            cs_version = reg_read(R_VERSION);
            reg_write(R_MODE_ID, (uint8_t)(cs_mode_id & 0x3F), 0);
            cs_ready = 1;
            return 1;
        }
    }
    cs_base = 0;
    cs_last_err = -6;   /* ENXIO: no WSS codec found */
    return 0;
}

int cs4231a_init(void) {
    if (!cs_ready) return -6;
    cs_dma = CS4231A_DMA_CHAN;

    /* 1) Known state: drop PEN, clear the interrupt latch. */
    reg_write(R_IFACE_CFG, 0x00, 0);
    outp((uint16_t)(cs_base + P_STATUS), 0x00);      /* ack/clear INT */

    /* 2) Unmute the DAC pair (0x00 on CS4231 = 0 dB, 0x1F = mute). */
    reg_write(R_LEFT_DAC_OUT, 0x00, 0);
    reg_write(R_RIGHT_DAC_OUT, 0x00, 0);
    /* Mono/IO control: leave the mono monitor path alone. */

    /* 3) Default format word: 44.1k S16 stereo (idx 5, xtal 1). */
    cs_fmtword = 0x0Bu | FMT_STEREO | FMT_S16;
    reg_write(R_FORMAT, (uint8_t)cs_fmtword, 1 /* MCE */);

    /* 4) Interrupt enable on the codec, but the PIC line stays masked:
     * the driver polls status and acknowledges by writing base+3. */
    reg_write(R_PIN_CTRL, IEN, 0);

    cs_ready = 1;
    cs_busy = 0;
    cs_rate = 44100u;
    return 0;
}

int cs4231a_ready(void) { return cs_ready; }

/* ---- playback ---- */
static int cs_start(uint32_t bytes, uint32_t nframes, int fmtword) {
    /* Derive the actual rate from the format word we are about to write. */
    uint32_t idx = ((uint32_t)fmtword >> 1) & 7u, x = (uint32_t)fmtword & 1u;
    uint32_t actual = 0;
    actual = cs_freqs[x][idx];
    if (!actual) return -22;

    cs_fmtword = (uint32_t)fmtword;
    reg_write(R_FORMAT, (uint8_t)fmtword, 1 /* MCE */);

    uint32_t shift = ((fmtword & FMT_STEREO) ? 2u : 0u);
    if (fmtword & FMT_S16) shift = ((fmtword & FMT_STEREO) ? 2u : 1u);
    uint32_t count = bytes >> shift;
    if (count == 0) count = 1;
    if (count > 0xFFFFu) return -22;
    reg_write(R_PB_UPPER, (uint8_t)((count >> 8) & 0xFFu), 0);
    reg_write(R_PB_LOWER, (uint8_t)(count & 0xFFu), 0);
    cs_count = count;

    dma_arm(CS4231A_DMA_PHYS, bytes);

    /* PEN last: cs_write() then holds DREQ and activates the voice. */
    reg_write(R_IFACE_CFG, PEN, 0);

    cs_rate = actual;
    cs_start_tick = timer_ticks;
    cs_deadline = (nframes * 100u) / actual + 2u;
    cs_hard = cs_deadline + 4u;
    cs_last_fmt16 = (fmtword & FMT_S16) ? 1 : 0;
    cs_busy = 1;
    cs_last_err = 0;
    return 0;
}

int cs4231a_play(const int16_t *stereo, uint32_t nframes, uint32_t rate) {
    if (!cs_ready) return -6;
    if (!stereo || !nframes) return -22;
    if (nframes > CS4231A_MAX_FRAMES) return -22;
    if (cs_busy) {
        (void)cs4231a_playing();
        if (cs_busy) return -16;
    }
    for (uint32_t i = 0; i < nframes * 2u; i++) cs_buf[i] = ((const uint8_t *)stereo)[i];

    int actual = 0;
    uint32_t code = cs4231a_rate_code(rate, &actual);
    if (code == 0xFFFFFFFFu || actual == 0) return -22;
    return cs_start(nframes * 4u, nframes,
                    (int)(code | FMT_STEREO | FMT_S16));
}

int cs4231a_play_ex(const void *pcm, uint32_t frames, uint32_t rate,
                    int fmt, int ch) {
    if (!cs_ready) return -6;
    if (!pcm || !frames) return -22;
    if (cs_busy) {
        (void)cs4231a_playing();
        if (cs_busy) return -16;
    }
    int actual = 0;
    uint32_t code = cs4231a_rate_code(rate, &actual);
    if (code == 0xFFFFFFFFu || actual == 0) return -22;
    uint32_t n = snd_convert(cs_buf, CS4231A_DMA_BUF_SZ, SND_FMT_S16, 2,
                             actual, pcm, frames, fmt, ch, rate);
    if (!n) return -22;
    if (n > CS4231A_MAX_FRAMES) n = CS4231A_MAX_FRAMES;
    int rc = cs_start(n * 4u, n, (int)(code | FMT_STEREO | FMT_S16));
    if (rc == 0) snd_note_last_frames(n);
    return rc;
}

/* Playback with an explicit format word (rate-code sweep for calibration).
 * `bytes` must be a whole number of frames: 4-byte S16 stereo frames. */
int cs4231a_play_raw(const void *pcm, uint32_t bytes, int fmtword) {
    if (!cs_ready) return -6;
    if (!pcm || !bytes || bytes > CS4231A_DMA_BUF_SZ) return -22;
    if (cs_busy) {
        (void)cs4231a_playing();
        if (cs_busy) return -16;
    }
    for (uint32_t i = 0; i < bytes; i++) cs_buf[i] = ((const uint8_t *)pcm)[i];
    uint32_t shift = ((fmtword & FMT_STEREO) ? 2u : 0u);
    if (fmtword & FMT_S16) shift = ((fmtword & FMT_STEREO) ? 2u : 1u);
    uint32_t frames = bytes >> shift;
    if (!frames) return -22;
    return cs_start(bytes, frames, fmtword);
}

static void cs_halt(void) {
    reg_write(R_IFACE_CFG, 0x00, 0);                 /* PEN = 0 */
    dma_mask();
    outp((uint16_t)(cs_base + P_STATUS), 0x00);      /* ack/clear */
}

int cs4231a_playing(void) {
    if (!cs_ready || !cs_busy) return 0;
    uint32_t now = timer_ticks;
    uint8_t st = inp((uint16_t)(cs_base + P_STATUS));

    if (st & INT_BIT) {
        cs_halt();
        cs_busy = 0;
        cs_irqs++;
        return 0;
    }
    /* QEMU raises INT as soon as the base count is transferred, which is
     * slightly ahead of the audible tail; one tick of grace is given by
     * the deadline instead of an immediate stop. */
    if ((now - cs_start_tick) >= cs_deadline) {
        cs_halt();
        cs_busy = 0;
        cs_last_err = 0;
        return 0;
    }
    if ((now - cs_start_tick) >= cs_hard) { cs_halt(); cs_busy = 0; }
    return cs_busy;
}

int cs4231a_stop(void) {
    if (!cs_ready) return -6;
    cs_halt();
    cs_busy = 0;
    return 0;
}

/* IRQ line: QEMU default 9; the caller must NOT unmask it (polled driver). */
int cs4231a_irq_line(void) { return cs_ready ? 9 : -1; }

int cs4231a_info(int what) {
    switch (what) {
    case CS4231A_INFO_READY:    return cs_ready;
    case CS4231A_INFO_PLAYING:  return cs4231a_playing();
    case CS4231A_INFO_IRQS:     return (int)cs_irqs;
    case CS4231A_INFO_ERROR:    return cs_last_err;
    case CS4231A_INFO_BUFSZ:    return (int)CS4231A_DMA_BUF_SZ;
    case CS4231A_INFO_RATE:     return (int)cs_rate;
    case CS4231A_INFO_BASE:     return (int)cs_base;
    case CS4231A_INFO_MODE_ID:  return cs_mode_id;
    case CS4231A_INFO_VERSION:  return cs_version;
    case CS4231A_INFO_FMTWORD:  return (int)cs_fmtword;
    case CS4231A_INFO_STATUS:
        return cs_ready ? (int)inp((uint16_t)(cs_base + P_STATUS)) : -1;
    case CS4231A_INFO_COUNT:    return (int)cs_count;
    case CS4231A_INFO_LASTFMT:  return cs_last_fmt16;
    default:                    return -8;
    }
}

/* Rate the codec will run for a given format word (0 if the code is
 * invalid).  Used by the host calibration sweep. */
uint32_t cs4231a_fmt_rate(int fmtword) {
    uint32_t idx = ((uint32_t)fmtword >> 1) & 7u, x = (uint32_t)fmtword & 1u;
    return cs_freqs[x][idx];
}

int cs4231a_rd_port(int off) {
    if (!cs_ready || off < 0 || off > 3) return -1;
    return (int)inp((uint16_t)(cs_base + off));
}
int cs4231a_rd_reg(int idx) {
    if (!cs_ready || idx < 0 || idx > 31) return -1;
    return (int)reg_read((uint8_t)idx);
}
int cs4231a_wr_reg(int idx, int val) {
    if (!cs_ready || idx < 0 || idx > 31) return -1;
    reg_write((uint8_t)idx, (uint8_t)val, (idx == R_FORMAT) ? 1 : 0);
    return 0;
}
