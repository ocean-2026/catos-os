/* snd.c -- unified PCM audio facade + SB16 (ISA) + PC speaker backends.
 *
 * v2.84 (audio-v3): the file is still the dispatcher, but the PCM path is
 * now format-aware.  Every backend receives data in its own native format
 * from snd_convert():
 *
 *   SB16     : U8/S16 x mono/stereo at 4 kHz..44.1 kHz  (8237 ch1 / ch5)
 *   ES1371   : S16 stereo, rate table {5512,11025,22050,44100}
 *   AC97     : S16 stereo, fixed 48 kHz
 *   HDA      : S16 stereo, fixed 48 kHz
 *   PC speaker: square wave only; snd_play_ex() measures the submitted
 *               block's fundamental and programs PIT channel 2
 *
 * Hardware notes cross-checked against QEMU 6.2 hw/audio/sb16.c:
 *   - reset -> DSP queues 0xAA; 0xE1 -> two version bytes
 *   - 0x41 -> output sample rate (high byte first)
 *   - 0x14 -> 8-bit single-cycle DMA DAC, (len-1) low then high
 *   - 0xB0 -> 16-bit single-cycle DMA DAC, (words-1) low then high
 *   - mixer 0x0E bit1 = stereo for BOTH depths, 0xD1 = speaker on
 *   - read 0x0E acks the 8-bit IRQ; read 0x0F acks the 16-bit IRQ
 *   - 16-bit DMA uses 8237 #2: ch5 addr 0xC4, count 0xC6, page 0x8B,
 *     mode 0xD6, flip-flop 0xD8, mask 0xD4; master cascade ch4 unmasked
 *     (0x0A <- 0x04); the address register counts 16-bit WORDS.
 *
 * Deliberate constraints: no floating point (-mno-80387), every port poll
 * bounded, playback asynchronous (int 0x80 enters with IF=0).
 */
/* v2.84: Intel HDA backend is compiled in (hda.c). */
#define SND_HAVE_HDA 1

#include "snd.h"
#include "io.h"
#include "intr.h"      /* intr_unmask_irq(), uptime_ms(), timer_ticks */
#include "es1371.h"    /* Ensoniq PCI backend                        */
#include "ac97.h"      /* Intel 82801AA AC97 backend                 */
#include "cs4231a.h"    /* Crystal CS4231A (ISA WSS) backend          */
#include "opl2.h"       /* Yamaha OPL2 / adlib tone backend           */
#ifdef SND_HAVE_HDA
#include "hda.h"
#endif

/* ---- DSP / mixer ports (base 0x220) ----------------------------------- */
#define DSP_RESET    (SND_IOBASE + 0x06)
#define DSP_READ     (SND_IOBASE + 0x0A)
#define DSP_WRITE    (SND_IOBASE + 0x0C)
#define DSP_RSTATUS  (SND_IOBASE + 0x0E)   /* bit7 = data available        */
#define DSP_ACK8     (SND_IOBASE + 0x0E)   /* read acks the 8-bit IRQ      */
#define DSP_ACK16    (SND_IOBASE + 0x0F)   /* read acks the 16-bit IRQ     */
#define MIXER_INDEX  (SND_IOBASE + 0x04)
#define MIXER_DATA   (SND_IOBASE + 0x05)
#define MIXER_OUTPUT_MODE 0x0E             /* bit1 = stereo                */
#define MIXER_MASTER_L    0x22

/* ---- 8237 DMA #1 (8-bit), channel 1 ---------------------------------- */
#define DMA_MASK_ALL 0x0Au
#define DMA_FLIPFLOP 0x0Cu
#define DMA_MODE     0x0Bu
#define DMA_ADDR     0x02u
#define DMA_COUNT    0x03u
#define DMA_PAGE     0x83u
#define DMA_MODE_CH1 0x49u     /* single / read(mem->IO) / incr / ch1     */
#define DMA_MASK_CH1 0x05u
#define DMA_UNMASK_1 0x01u

/* ---- 8237 DMA #2 (16-bit), channel 5 --------------------------------- */
#define DMA16_MASK     0xD4u
#define DMA16_MODE     0xD6u
#define DMA16_CLEARFF  0xD8u
#define DMA16_CLEARM   0xDCu   /* clear-mask: 1 bit per channel            */
#define DMA16_ADDR5    0xC4u
#define DMA16_COUNT5   0xC6u
#define DMA16_PAGE5    0x8Bu
#define DMA16_MODE_CH5 0x49u
#define DMA16_MASK_CH5 0x25u   /* bit2 set = masked, channel 5             */
#define DMA16_UNMASK5  0x20u

#define PIC_MASTER_IMR 0x21u

/* ---- PC speaker (PIT channel 2) -------------------------------------- */
#define PIT_CMD    0x43u
#define PIT_CH2    0x42u
#define PORT_61    0x61u
#define PIT_HZ     1193182u

#define DSP_POLL  20000u
#define DSP_GAP   128u

static uint8_t *const snd_buf = (uint8_t *)SND_DMA_PHYS;

static volatile int      snd_up;
static volatile int      snd_busy;
static volatile uint32_t snd_irq_count;
static volatile int      snd_last_err;
static int               snd_backend;
static const char *const snd_backend_names[8] = {
    "none", "SB16 (ISA)", "ES1370/1371 (PCI)", "AC97 (PCI)",
    "Intel HDA (PCI)", "PC speaker (PIT)", "CS4231A (ISA WSS)",
    "OPL2 (adlib synth)"
};

static uint16_t snd_version;
static uint32_t snd_rate = SND_RATE_DEFAULT;
static uint32_t snd_native_rate = SND_RATE_DEFAULT;
static uint32_t snd_last_frames;
static uint8_t  snd_irq_map;
static uint8_t  snd_dma_map;
static int      snd_sb16_16bit;
static int      snd_volume_pct = 100;

/* 12-09: per-probe outcome bitmap, so a booted VM can tell "no card" from
 * "card present but init failed".  bit0 hda 1 ac97 2 es1371 3 sb16 4 wss 5 opl2 */
static uint16_t snd_probe_bits;

/* 64 KiB staging buffer for callers; the conversion source, so it can
 * never alias the SB16 DMA destination. */
static uint8_t snd_in[SND_DMA_BUF_SZ];

/* PC speaker software deadline (timer_ticks, 100 Hz). */
static uint32_t snd_pcspk_end;

static const int8_t sine32[32] = {
      0,   25,   49,   71,   90,  106,  117,  125,
    127,  125,  117,  106,   90,   71,   49,   25,
      0,  -25,  -49,  -71,  -90, -106, -117, -125,
   -127, -125, -117, -106,  -90,  -71,  -49,  -25
};

const char *snd_backend_name(void) {
    return snd_backend_names[(snd_backend >= 0 && snd_backend <= 7)
                             ? snd_backend : 0];
}

/* =====================================================================
 * Integer-only down/up-mix, channel map, volume and linear resampler.
 * ===================================================================== */
/* 64/32 unsigned division.  The kernel is linked without libgcc, so the
 * compiler's __udivdi3 is unavailable; this shift/subtract loop is what
 * keeps the resampler 64-bit-clean. */
uint32_t snd_udiv64(uint64_t n, uint32_t d) {
    if (!d) return 0;
    uint64_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1u);
        if (r >= d) { r -= d; q |= (uint64_t)1 << i; }
    }
    return (uint32_t)q;
}

static inline int16_t clamp16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

static inline void src_frame(const void *src, int fmt, int ch, uint32_t i,
                             int16_t *l, int16_t *r) {
    if (fmt == SND_FMT_U8) {
        const uint8_t *p = (const uint8_t *)src;
        if (ch == 2) {
            *l = clamp16(((int)p[2u * i]     - 128) << 8);
            *r = clamp16(((int)p[2u * i + 1u] - 128) << 8);
        } else {
            /* mono: one byte per frame -- NOT 2*i (that skipped every
             * other sample and read past the block, heard as 2x pitch). */
            *l = *r = clamp16(((int)p[i] - 128) << 8);
        }
    } else {
        const int16_t *p = (const int16_t *)src;
        if (ch == 2) { *l = p[2u * i]; *r = p[2u * i + 1u]; }
        else         { *l = *r = p[i]; }
    }
}

uint32_t snd_convert(void *dst, uint32_t dst_bytes, int dst_fmt, int dst_ch,
                     uint32_t dst_rate, const void *src, uint32_t frames,
                     int src_fmt, int src_ch, uint32_t src_rate) {
    if (!dst || !src || !frames || !dst_rate || !src_rate) return 0;
    uint32_t bpf = (uint32_t)((dst_fmt == SND_FMT_S16) ? 2 : 1) *
                   (uint32_t)dst_ch;
    uint32_t cap = dst_bytes / bpf;
    uint64_t want64 = (uint64_t)frames * dst_rate + src_rate / 2u;
    uint32_t out = snd_udiv64(want64, src_rate);
    if (out > cap) out = cap;
    if (!out) return 0;

    uint64_t step = snd_udiv64((uint64_t)src_rate << 16, dst_rate);
    uint64_t pos = 0;
    int32_t gain = snd_volume_pct;
    uint32_t last = frames - 1u;

    for (uint32_t j = 0; j < out; j++) {
        uint32_t i0 = (uint32_t)(pos >> 16);
        uint32_t frac = (uint32_t)(pos & 0xFFFFu);
        if (i0 > last) i0 = last;
        uint32_t i1 = (i0 < last) ? i0 + 1u : last;
        int16_t l0, r0, l1, r1;
        src_frame(src, src_fmt, src_ch, i0, &l0, &r0);
        if (i1 != i0) src_frame(src, src_fmt, src_ch, i1, &l1, &r1);
        else { l1 = l0; r1 = r0; }
        int32_t l = l0 + (int32_t)(((int64_t)(l1 - l0) * (int32_t)frac) >> 16);
        int32_t r = r0 + (int32_t)(((int64_t)(r1 - r0) * (int32_t)frac) >> 16);
        l = (l * gain) / 100;
        r = (r * gain) / 100;
        if (dst_fmt == SND_FMT_S16) {
            int16_t *o = (int16_t *)dst;
            if (dst_ch == 2) { o[2u * j] = clamp16(l); o[2u * j + 1u] = clamp16(r); }
            else             { o[j] = clamp16((l + r) / 2); }
        } else {
            uint8_t *o = (uint8_t *)dst;
            if (dst_ch == 2) {
                o[2u * j]      = (uint8_t)(128 + ((int)clamp16(l) >> 8));
                o[2u * j + 1u] = (uint8_t)(128 + ((int)clamp16(r) >> 8));
            } else {
                o[j] = (uint8_t)(128 + ((int)clamp16((l + r) / 2) >> 8));
            }
        }
        pos += step;
    }
    return out;
}

uint32_t snd_estimate_freq(const void *pcm, uint32_t frames, uint32_t rate,
                           int fmt, int ch) {
    if (!pcm || frames < 2 || !rate) return 0;
    int prev = 0, have_prev = 0;
    uint32_t first = 0, last = 0, cross = 0;
    for (uint32_t i = 0; i < frames; i++) {
        int16_t l, r;
        src_frame(pcm, fmt, ch, i, &l, &r);
        int32_t m = (int32_t)l + r;
        int s = (m >= 0) ? 1 : -1;
        if (have_prev && s != prev) {
            if (!cross) first = i;
            last = i;
            cross++;
        }
        prev = s;
        have_prev = 1;
    }
    if (cross < 2) return 0;
    uint32_t span = last - first;
    if (!span) return 0;
    return snd_udiv64((uint64_t)cross * rate, 2u * span);
}

/* =====================================================================
 * Low-level SB16 helpers
 * ===================================================================== */
static void dsp_write(uint8_t v) {
    for (uint32_t i = 0; i < DSP_GAP && (inb(DSP_WRITE) & 0x80u); i++)
        io_wait();
    for (volatile uint32_t i = 0; i < 8; i++) io_wait();
    outb(DSP_WRITE, v);
}

static int dsp_read(uint8_t *out) {
    for (uint32_t i = 0; i < DSP_POLL; i++) {
        if (inb(DSP_RSTATUS) & 0x80u) {
            *out = inb(DSP_READ);
            return 0;
        }
        io_wait();
    }
    return -1;
}

static uint8_t mixer_read(uint8_t idx) {
    outb(MIXER_INDEX, idx);
    for (volatile uint32_t i = 0; i < 16; i++) io_wait();
    return inb(MIXER_DATA);
}

int snd_mixer_read(int reg) {
    if (snd_backend == SND_BACKEND_AC97) return ac97_mixer_read(reg);
    if (snd_backend != SND_BACKEND_SB16) return -1;
    if (reg < 0 || reg > 255) return -1;
    return (int)mixer_read((uint8_t)reg);
}

static void mixer_write(uint8_t idx, uint8_t val) {
    outb(MIXER_INDEX, idx);
    for (volatile uint32_t i = 0; i < 16; i++) io_wait();
    outb(MIXER_DATA, val);
}

/* ---- 8237 channel 1 (8-bit) ------------------------------------------ */
static void dma8_arm(uint32_t phys, uint32_t len) {
    uint32_t cnt = len - 1;
    outb(DMA_MASK_ALL, DMA_MASK_CH1);
    outb(DMA_FLIPFLOP, 0x00);
    outb(DMA_MODE, DMA_MODE_CH1);
    outb(DMA_ADDR,  (uint8_t)(phys & 0xFFu));
    outb(DMA_ADDR,  (uint8_t)((phys >> 8) & 0xFFu));
    outb(DMA_PAGE,  (uint8_t)((phys >> 16) & 0xFFu));
    outb(DMA_COUNT, (uint8_t)(cnt & 0xFFu));
    outb(DMA_COUNT, (uint8_t)((cnt >> 8) & 0xFFu));
    outb(DMA_MASK_ALL, DMA_UNMASK_1);
}
static void dma8_mask(void) { outb(DMA_MASK_ALL, DMA_MASK_CH1); }

/* ---- 8237 channel 5 (16-bit) ----------------------------------------- */
static void dma16_arm(uint32_t phys, uint32_t bytes) {
    uint32_t words = bytes / 2u;
    uint32_t cnt = words - 1u;
    outb(0x0Au, 0x04u);                    /* unmask cascade channel 4    */
    outb(DMA16_MASK, DMA16_MASK_CH5);      /* mask ch5                    */
    outb(DMA16_CLEARFF, 0x00);
    outb(DMA16_MODE, DMA16_MODE_CH5);
    outb(DMA16_ADDR5,   (uint8_t)((phys >> 1) & 0xFFu));
    outb(DMA16_ADDR5,   (uint8_t)(((phys >> 1) >> 8) & 0xFFu));
    outb(DMA16_PAGE5,   (uint8_t)((phys >> 16) & 0xFFu));
    outb(DMA16_COUNT5,  (uint8_t)(cnt & 0xFFu));
    outb(DMA16_COUNT5,  (uint8_t)((cnt >> 8) & 0xFFu));
    outb(DMA16_CLEARM, DMA16_UNMASK5);     /* write 1 = unmask ch5        */
}
static void dma16_mask(void) { outb(DMA16_MASK, DMA16_MASK_CH5); }

/* =====================================================================
 * Backend 1: Sound Blaster 16
 * ===================================================================== */
static int sb16_init(void) {
    uint8_t b = 0, lo = 0, hi = 0;

    snd_up = 0;
    snd_busy = 0;
    snd_last_err = 0;

    outb(DSP_RESET, 1);
    for (volatile uint32_t i = 0; i < 16; i++) io_wait();
    outb(DSP_RESET, 0);

    int found = 0;
    for (int tries = 0; tries < 32; tries++) {
        if (dsp_read(&b) != 0) break;
        if (b == 0xAAu) { found = 1; break; }
    }
    if (!found) { snd_last_err = 1; return -1; }

    dsp_write(0xE1);
    if (dsp_read(&lo) != 0 || dsp_read(&hi) != 0) {
        snd_last_err = 2;
        return -2;
    }
    snd_version = (uint16_t)(((uint16_t)hi << 8) | lo);

    mixer_write(MIXER_OUTPUT_MODE, 0x00);       /* mono, 8-bit voice       */
    mixer_write(MIXER_MASTER_L, 0x1Fu);         /* 0 dB                    */
    mixer_write(0x23u, 0x1Fu);
    dsp_write(0xD1);                            /* speaker on              */

    snd_irq_map = mixer_read(0x80);
    snd_dma_map = mixer_read(0x81);

    outb(PIC_MASTER_IMR, inb(PIC_MASTER_IMR) & ~(uint8_t)(1u << SND_IRQ_LINE));

    snd_sb16_16bit = 0;
    snd_rate = SND_RATE_DEFAULT;
    snd_up = 1;
    return 0;
}

static int sb16_play(const void *pcm, uint32_t frames, uint32_t rate,
                     int fmt, int ch) {
    int bit16  = (fmt == SND_FMT_S16);
    int stereo = (ch == 2);
    uint32_t drate = rate;
    if (drate < 4000u)  drate = 4000u;
    if (drate > 44100u) drate = 44100u;
    /* SB16 8-bit stereo: the DSP rate register counts BYTES per second, so
     * the driver programs 2x the frame rate (QEMU hw/audio/sb16.c does
     * `s->freq >>= s->fmt_stereo` in dma_cmd8, i.e. it expects exactly
     * that).  The DSP rate register tops out at 44100, which puts the
     * 8-bit-stereo ceiling at 22050 frames/s -- same limit as real SB16
     * without high-speed mode. */
    uint32_t prog_rate = drate;
    if (!bit16 && stereo) {
        if (drate > 22050u) drate = 22050u;
        prog_rate = drate * 2u;
    }

    uint32_t n = snd_convert(snd_buf, SND_DMA_BUF_SZ,
                             bit16 ? SND_FMT_S16 : SND_FMT_U8,
                             stereo ? 2 : 1, drate,
                             pcm, frames, fmt, ch, rate);
    if (!n) return -22;
    uint32_t bytes = n * (bit16 ? 2u : 1u) * (stereo ? 2u : 1u);

    /* Mixer 0x0E bit1 selects the stereo voice BEFORE the command. */
    mixer_write(MIXER_OUTPUT_MODE, stereo ? 0x02u : 0x00u);

    dsp_write(0xD0);
    dma8_mask();
    dma16_mask();

    snd_sb16_16bit = bit16;
    snd_rate = rate;
    snd_native_rate = drate;
    snd_last_frames = n;
    snd_last_err = 0;
    snd_busy = 1;

    /* The DSP length field is counted in *sample frames*: the hardware
     * multiplies by 2 for stereo and (for the 16-bit command) by 2 again.
     * QEMU hw/audio/sb16.c does exactly this in dma_cmd8()/dma_cmd(). */
    uint32_t len = (n > 0u) ? (n - 1u) : 0u;
    dsp_write(0x41);
    dsp_write((uint8_t)(prog_rate >> 8));
    dsp_write((uint8_t)(prog_rate & 0xFFu));
    dsp_write(0xD1);

    if (!bit16) {
        dma8_arm(SND_DMA_PHYS, bytes);          /* DMA count is in bytes */
        dsp_write(0x14);
        dsp_write((uint8_t)(len & 0xFFu));
    } else {
        /* 16-bit command needs a format byte: bit5 stereo, bit4 signed. */
        dma16_arm(SND_DMA_PHYS, bytes);
        dsp_write(0xB0);
        dsp_write((uint8_t)(0x10u | (stereo ? 0x20u : 0x00u)));
        dsp_write((uint8_t)(len & 0xFFu));
    }
    dsp_write((uint8_t)((len >> 8) & 0xFFu));
    return 0;
}

/* =====================================================================
 * Backend 5: PC speaker (PIT channel 2).  Tone-only.
 * ===================================================================== */
static void pcspk_off(void) {
    uint8_t v = inb(PORT_61);
    outb(PORT_61, (uint8_t)(v & ~0x03u));
}

static void pcspk_on(uint32_t freq) {
    if (!freq) { pcspk_off(); return; }
    uint32_t div = PIT_HZ / freq;
    if (div < 1) div = 1;
    if (div > 0xFFFFu) div = 0xFFFFu;
    outb(PIT_CMD, 0xB6u);                 /* ch2, lobyte/hibyte, mode 3   */
    outb(PIT_CH2, (uint8_t)(div & 0xFFu));
    outb(PIT_CH2, (uint8_t)((div >> 8) & 0xFFu));
    uint8_t v = inb(PORT_61);
    outb(PORT_61, (uint8_t)(v | 0x03u));
}

/* ---- PIT channel 2 readback probe -----------------------------------
 * QEMU has no capture path for the PC speaker (it drives -audiodev only
 * through a card voice), so a WAV capture can never prove this backend.
 * The objective substitute: program ch2 for a tone, then READ BACK (a)
 * the 0x61 gate bits and (b) the PIT counter through the latch command.
 * The implied frequency 1193182/count must match the request within
 * PCSPK_DIV_TOL ticks, i.e. <=0.5% at 440 Hz. */
/* Latch+read latency is a fixed few microseconds (~6 PIT ticks at 1.19
 * MHz), so the readback tolerance is an ABSOLUTE tick budget; the real
 * accuracy of the programmed tone comes from divisor quantisation, which
 * is checked separately (<= 0.5%). */
#define PCSPK_DIV_TOL 8u

uint32_t snd_pcspk_div(uint32_t freq) {
    if (!freq) return 0;
    uint32_t div = PIT_HZ / freq;
    if (div < 1u) div = 1u;
    if (div > 0xFFFFu) div = 0xFFFFu;
    return div;
}

int snd_pcspk_verify(uint32_t freq, uint32_t *div_out, uint32_t *cnt_out,
                     uint32_t *gate_out, uint32_t *implied_out) {
    if (!freq || freq > 20000u) return -22;
    uint32_t div = snd_pcspk_div(freq);

    outb(PIT_CMD, 0xB6u);                 /* ch2, lobyte/hibyte, mode 3 */
    outb(PIT_CH2, (uint8_t)(div & 0xFFu));
    outb(PIT_CH2, (uint8_t)((div >> 8) & 0xFFu));
    uint8_t gate = inb(PORT_61);
    outb(PORT_61, (uint8_t)(gate | 0x03u));   /* speaker data + ch2 gate */
    gate = inb(PORT_61);

    /* Latch the counter, then read the two halves back-to-back. */
    outb(PIT_CMD, 0x80u);                 /* latch ch2 */
    uint8_t lo = inb(PIT_CH2);
    uint8_t hi = inb(PIT_CH2);
    uint32_t cnt = ((uint32_t)hi << 8) | lo;

    if (div_out)     *div_out = div;
    if (cnt_out)     *cnt_out = cnt;
    if (gate_out)    *gate_out = gate;
    if (implied_out) *implied_out = cnt ? (PIT_HZ / cnt) : 0u;

    uint32_t q = div ? (PIT_HZ / div) : 0u;              /* exact tone Hz  */
    int qok = (q + q / 200u >= freq) && (q - q / 200u <= freq);  /* 0.5% */
    int ok = (cnt + PCSPK_DIV_TOL >= div) && (cnt <= div) &&
             ((gate & 0x03u) == 0x03u) && qok;
    if (!ok) { pcspk_off(); snd_last_err = 3; return -1; }
    /* Stop the tone again: the probe is not a playback request. */
    uint8_t v = inb(PORT_61);
    outb(PORT_61, (uint8_t)(v & ~0x03u));
    return 0;
}

static int pcspk_play(const void *pcm, uint32_t frames, uint32_t rate) {
    uint32_t f = snd_estimate_freq(pcm, frames, rate, SND_FMT_S16, 2);
    if (!f) f = snd_estimate_freq(pcm, frames, rate, SND_FMT_U8, 1);
    if (!f || f < 20u || f > 12000u) return -22;
    uint32_t ms = snd_udiv64((uint64_t)frames * 1000u, rate);
    if (!ms) ms = 1;
    snd_rate = rate;
    snd_native_rate = f;
    snd_last_frames = frames;
    pcspk_on(f);
    snd_pcspk_end = timer_ticks + (ms + 9u) / 10u + 1u;
    snd_busy = 1;
    snd_last_err = 0;
    return 0;
}

static int pcspk_playing(void) {
    if (!snd_busy) return 0;
    if ((int32_t)(timer_ticks - snd_pcspk_end) >= 0) {
        pcspk_off();
        snd_busy = 0;
        return 0;
    }
    return 1;
}

/* =====================================================================
 * Public API
 * ===================================================================== */
uint16_t snd_probe_bits_get(void) { return snd_probe_bits; }

int snd_init(void) {
    snd_backend = SND_BACKEND_NONE;
    snd_up = 0;
    snd_busy = 0;
    snd_last_err = 0;
    snd_irq_count = 0;
    snd_probe_bits = 0;

#ifdef SND_HAVE_HDA
    if (hda_probe()) snd_probe_bits |= 1u;   /* probe is idempotent */
    if (hda_probe() && hda_init() == 0) {
        snd_backend = SND_BACKEND_HDA;
        snd_up = 1;
        snd_rate = 48000u;
        snd_native_rate = 48000u;
        int irq = hda_irq_line();
        if (irq >= 0) intr_unmask_irq(irq);
        return 0;
    }
#endif
    if (ac97_probe()) snd_probe_bits |= 2u;   /* probe is idempotent */
    if (ac97_probe() && ac97_init() == 0) {
        snd_backend = SND_BACKEND_AC97;
        snd_up = 1;
        snd_rate = 48000u;
        snd_native_rate = 48000u;
        int irq = ac97_irq_line();
        if (irq >= 0) intr_unmask_irq(irq);
        return 0;
    }
    if (es1371_probe()) snd_probe_bits |= 4u;   /* probe is idempotent */
    if (es1371_probe() && es1371_init() == 0) {
        snd_backend = SND_BACKEND_ES1371;
        snd_up = 1;
        snd_rate = SND_RATE_DEFAULT;
        snd_native_rate = SND_RATE_DEFAULT;
        snd_last_err = 0;
        int irq = es1371_irq_line();
        if (irq >= 0) intr_unmask_irq(irq);
        return 0;
    }
    if (sb16_init() == 0) {
        snd_probe_bits |= 8u;
        snd_backend = SND_BACKEND_SB16;
        return 0;
    }
    /* ISA WSS codec (CS4231A / AD1848 class).  Polled completion, so the
     * codec's IRQ line is left masked; see cs4231a.c. */
    if (cs4231a_probe()) {
        snd_probe_bits |= 16u;
        snd_backend = SND_BACKEND_CS4231A;
        snd_up = 1;
        snd_rate = 44100u;
        snd_native_rate = 44100u;
        return 0;
    }
    /* OPL2 is a synthesiser, not a PCM engine: tone-only backend. */
    if (opl2_probe()) {
        snd_probe_bits |= 32u;
        snd_backend = SND_BACKEND_OPL2;
        snd_up = 1;
        snd_rate = 22050u;
        snd_native_rate = 0;      /* no PCM engine at all */
        return 0;
    }
    /* The PIT exists on every PC; last-resort tone backend. */
    snd_backend = SND_BACKEND_PCSPK;
    snd_up = 1;
    snd_rate = 22050u;
    snd_native_rate = 22050u;
    return 0;
}

void snd_irq(void) {
    if (snd_backend == SND_BACKEND_SB16) {
        if (!snd_up) return;
        (void)inb(DSP_ACK8);
        (void)inb(DSP_ACK16);
        snd_irq_count++;
        snd_busy = 0;
        return;
    }
    if (snd_backend == SND_BACKEND_AC97) { if (ac97_irq()) snd_irq_count++; return; }
#ifdef SND_HAVE_HDA
    if (snd_backend == SND_BACKEND_HDA)  { if (hda_irq())  snd_irq_count++; return; }
#endif
}

uint32_t snd_caps(void) {
    switch (snd_backend) {
    case SND_BACKEND_SB16:
        return SND_CAP_U8 | SND_CAP_S16 | SND_CAP_MONO | SND_CAP_STEREO |
               SND_CAP_HWVOLUME;
    case SND_BACKEND_ES1371:
        return SND_CAP_S16 | SND_CAP_MONO | SND_CAP_STEREO | SND_CAP_FIXEDRATE;
    case SND_BACKEND_AC97:
        return SND_CAP_S16 | SND_CAP_MONO | SND_CAP_STEREO | SND_CAP_FIXED48K |
               SND_CAP_HWVOLUME;
#ifdef SND_HAVE_HDA
    case SND_BACKEND_HDA:
        return SND_CAP_S16 | SND_CAP_MONO | SND_CAP_STEREO | SND_CAP_FIXED48K |
               SND_CAP_HWVOLUME;
#endif
    case SND_BACKEND_CS4231A:
        return SND_CAP_U8 | SND_CAP_S16 | SND_CAP_MONO | SND_CAP_STEREO |
               SND_CAP_FIXEDRATE;
    case SND_BACKEND_OPL2:
        return SND_CAP_TONEONLY | SND_CAP_MONO;
    case SND_BACKEND_PCSPK:
        return SND_CAP_TONEONLY | SND_CAP_MONO;
    default:
        return 0;
    }
}

int snd_volume(int pct) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    snd_volume_pct = pct;
    if (snd_backend == SND_BACKEND_AC97) ac97_volume(pct);
#ifdef SND_HAVE_HDA
    if (snd_backend == SND_BACKEND_HDA) hda_volume(pct);
#endif
    if (snd_backend == SND_BACKEND_SB16) {
        /* 0x1F is 0 dB on an SB16 mixer; scale 0..100 onto 0..0x1F. */
        uint8_t v = (uint8_t)((pct * 0x1F) / 100);
        mixer_write(MIXER_MASTER_L, v);
        mixer_write(0x23u, v);
    }
    return snd_volume_pct;
}

#ifdef SND_HAVE_HDA
/* hda_start() takes S16 stereo at 48 kHz only, so the facade does the
 * format/channel/rate conversion into the staging buffer (0x520000 is
 * free whenever HDA is the active backend: SB16 is not in use). */
static int hda_play_adapter(const void *pcm, uint32_t frames, uint32_t rate,
                            int fmt, int ch) {
    uint32_t cap_frames = HDA_CAP_FRAMES;
    uint32_t n = snd_convert(snd_buf, cap_frames * 4u, SND_FMT_S16, 2,
                             48000u, pcm, frames, fmt, ch, rate);
    if (!n) return -22;
    snd_rate = rate;
    snd_native_rate = 48000u;
    snd_last_frames = n;
    snd_last_err = 0;
    snd_busy = 1;
    int rc = hda_start(snd_buf, n, 48000u);
    if (rc < 0) snd_busy = 0;
    return rc;
}
#endif

void snd_note_last_frames(uint32_t n) { snd_last_frames = n; }

int snd_play_fmt(const void *pcm, uint32_t frames, uint32_t rate,
                 int fmt, int ch) {
    if (!snd_up) return -8;
    if (!pcm || !frames) return -22;
    if (fmt != SND_FMT_U8 && fmt != SND_FMT_S16) return -22;
    if (ch != 1 && ch != 2) return -22;
    if (rate < 4000u || rate > 96000u) return -22;
    if (snd_busy) {
        (void)snd_info(SND_INFO_PLAYING);
        if (snd_busy) return -16;
    }
    switch (snd_backend) {
    case SND_BACKEND_SB16:
        return sb16_play(pcm, frames, rate, fmt, ch);
    case SND_BACKEND_ES1371:
        return es1371_play_ex(pcm, frames, rate, fmt, ch);
    case SND_BACKEND_AC97:
        return ac97_play(pcm, frames, rate, fmt, ch);
#ifdef SND_HAVE_HDA
    case SND_BACKEND_HDA:
        return hda_play_adapter(pcm, frames, rate, fmt, ch);
#endif
    case SND_BACKEND_CS4231A:
        return cs4231a_play_ex(pcm, frames, rate, fmt, ch);
    case SND_BACKEND_OPL2: {
        /* Synthesise the block's fundamental; the synthesizer cannot play
         * arbitrary PCM, and snd_caps() advertises TONEONLY. */
        uint32_t f  = snd_estimate_freq(pcm, frames, rate, fmt, ch);
        uint32_t ms = snd_udiv64((uint64_t)frames * 1000u, rate);
        if (!ms) ms = 1;
        snd_last_frames = frames;
        snd_native_rate = 0;
        snd_rate = rate;
        int rc = opl2_tone(f, ms);
        snd_busy = (rc == 0);
        return rc;
    }
    case SND_BACKEND_PCSPK:
        return pcspk_play(pcm, frames, rate);
    default:
        return -8;
    }
}

int snd_play_ex(const void *pcm, uint32_t frames, uint32_t rate, int fmt_ch) {
    return snd_play_fmt(pcm, frames, rate, fmt_ch & 0xFF, (fmt_ch >> 8) & 0xFF);
}

int snd_play(const uint8_t *pcm, uint32_t len, uint32_t rate) {
    if (!snd_up)    return -8;
    if (!pcm || !len) return -22;
    if (len > SND_DMA_BUF_SZ) return -22;
    if (pcm != snd_in)
        for (uint32_t i = 0; i < len; i++) snd_in[i] = pcm[i];
    return snd_play_fmt(snd_in, len, rate, SND_FMT_U8, 1);
}

int snd_stop(void) {
    switch (snd_backend) {
    case SND_BACKEND_SB16:
        if (!snd_up) return -8;
        dsp_write(0xD0);
        dma8_mask();
        dma16_mask();
        snd_busy = 0;
        return 0;
    case SND_BACKEND_ES1371: return es1371_stop();
    case SND_BACKEND_AC97:   return ac97_stop();
#ifdef SND_HAVE_HDA
    case SND_BACKEND_HDA:    return hda_stop();
#endif
    case SND_BACKEND_CS4231A: return cs4231a_stop();
    case SND_BACKEND_OPL2:    { int rc = opl2_stop(); snd_busy = 0; return rc; }
    case SND_BACKEND_PCSPK:
        pcspk_off();
        snd_busy = 0;
        return 0;
    default: return -8;
    }
}

int snd_tone(uint32_t freq_hz, uint32_t ms) {
    if (!snd_up) return -8;
    if (freq_hz == 0 || freq_hz > 20000u || ms == 0) return -22;
    if (snd_backend == SND_BACKEND_ES1371) return es1371_tone(freq_hz, ms);
    if (snd_backend == SND_BACKEND_OPL2) {
        snd_last_frames = snd_udiv64((uint64_t)22050u * ms, 1000u);
        snd_native_rate = 0;
        int rc = opl2_tone(freq_hz, ms);
        snd_busy = (rc == 0);
        return rc;
    }

    uint32_t rate = SND_RATE_DEFAULT;
    uint32_t n = snd_udiv64((uint64_t)rate * ms, 1000u);
    if (n > SND_DMA_BUF_SZ) n = SND_DMA_BUF_SZ;

    uint32_t step = snd_udiv64((uint64_t)freq_hz << 16, rate);
    uint32_t phase = 0;
    for (uint32_t i = 0; i < n; i++) {
        int s = (int)sine32[(phase >> 16) & 31u];
        snd_in[i] = (uint8_t)(128 + (s * 90) / 127);
        phase += step;
    }
    return snd_play_fmt(snd_in, n, rate, SND_FMT_U8, 1);
}

int snd_info(int what) {
    if (what == SND_INFO_BACKEND) return snd_backend;
    if (what == SND_INFO_CAPS) return (int)snd_caps();
    if (what == SND_INFO_LASTFRAMES) return (int)snd_last_frames;
    if (what == SND_INFO_NATIVE_RATE) return (int)snd_native_rate;
    if (what == SND_INFO_VOLUME) return snd_volume_pct;

    switch (snd_backend) {
    case SND_BACKEND_ES1371:
        switch (what) {
        case SND_INFO_READY:   return es1371_info(ES1371_INFO_READY);
        case SND_INFO_VERSION: return es1371_info(ES1371_INFO_DEVICE);
        case SND_INFO_PLAYING: return es1371_info(ES1371_INFO_PLAYING);
        case SND_INFO_IRQS:    return es1371_info(ES1371_INFO_IRQS);
        case SND_INFO_ERROR:   return es1371_info(ES1371_INFO_ERROR);
        case SND_INFO_BUFSZ:   return es1371_info(ES1371_INFO_BUFSZ);
        case SND_INFO_RATE:    return (int)snd_rate;
        case SND_INFO_IRQSET:  return es1371_info(ES1371_INFO_IRQ);
        case SND_INFO_DMASET:  return es1371_info(ES1371_INFO_IOBASE);
        case SND_INFO_DEVICE:  return es1371_info(ES1371_INFO_DEVICE);
        case SND_INFO_UNDERRUNS: return 0;
        default: return -8;
        }
    case SND_BACKEND_AC97:
        switch (what) {
        case SND_INFO_READY:   return ac97_info(AC97_INFO_READY);
        case SND_INFO_VERSION: return ac97_info(AC97_INFO_CODEC);
        case SND_INFO_PLAYING: return ac97_info(AC97_INFO_PLAYING);
        case SND_INFO_IRQS:    return ac97_info(AC97_INFO_IRQS);
        case SND_INFO_ERROR:   return ac97_info(AC97_INFO_ERROR);
        case SND_INFO_BUFSZ:   return ac97_info(AC97_INFO_BUFSZ);
        case SND_INFO_RATE:    return (int)snd_rate;
        case SND_INFO_DEVICE:  return ac97_info(AC97_INFO_DEVICE);
        case SND_INFO_IRQSET:  return ac97_info(AC97_INFO_IRQ);
        case SND_INFO_DMASET:  return ac97_info(AC97_INFO_IOBASE);
        case SND_INFO_UNDERRUNS: return ac97_info(AC97_INFO_UNDERRUNS);
        default: return -8;
        }
#ifdef SND_HAVE_HDA
    case SND_BACKEND_HDA:
        switch (what) {
        case SND_INFO_READY:   return hda_info(HDA_INFO_READY);
        case SND_INFO_VERSION: return hda_info(HDA_INFO_CODEC_ID);
        case SND_INFO_PLAYING: return hda_info(HDA_INFO_PLAYING);
        case SND_INFO_IRQS:    return hda_info(HDA_INFO_IRQS);
        case SND_INFO_ERROR:   return hda_info(HDA_INFO_ERROR);
        case SND_INFO_BUFSZ:   return hda_info(HDA_INFO_BUFSZ);
        case SND_INFO_RATE:    return (int)snd_rate;
        case SND_INFO_DEVICE:  return hda_info(HDA_INFO_CODEC_ID);
        case SND_INFO_IRQSET:  return hda_irq_line();
        case SND_INFO_DMASET:  return hda_info(HDA_INFO_GCAP);
        case SND_INFO_UNDERRUNS: return hda_info(HDA_INFO_UNDERRUNS);
        default: return -8;
        }
#endif
    case SND_BACKEND_CS4231A:
        switch (what) {
        case SND_INFO_READY:   return cs4231a_info(CS4231A_INFO_READY);
        case SND_INFO_VERSION: return cs4231a_info(CS4231A_INFO_VERSION);
        case SND_INFO_PLAYING: return cs4231a_info(CS4231A_INFO_PLAYING);
        case SND_INFO_IRQS:    return cs4231a_info(CS4231A_INFO_IRQS);
        case SND_INFO_ERROR:   return cs4231a_info(CS4231A_INFO_ERROR);
        case SND_INFO_BUFSZ:   return cs4231a_info(CS4231A_INFO_BUFSZ);
        case SND_INFO_RATE:    return cs4231a_info(CS4231A_INFO_RATE);
        case SND_INFO_DEVICE:  return cs4231a_info(CS4231A_INFO_BASE);
        case SND_INFO_IRQSET:  return cs4231a_irq_line();
        case SND_INFO_DMASET:  return cs4231a_info(CS4231A_INFO_MODE_ID);
        case SND_INFO_UNDERRUNS: return 0;
        default: return -8;
        }
    case SND_BACKEND_OPL2:
        switch (what) {
        case SND_INFO_READY:   return opl2_info(OPL2_INFO_READY);
        case SND_INFO_VERSION: return opl2_info(OPL2_INFO_STATUS);
        case SND_INFO_PLAYING: return opl2_info(OPL2_INFO_PLAYING);
        case SND_INFO_IRQS:    return 0;
        case SND_INFO_ERROR:   return opl2_info(OPL2_INFO_ERROR);
        case SND_INFO_BUFSZ:   return 0;
        case SND_INFO_RATE:    return opl2_info(OPL2_INFO_FREQ);
        case SND_INFO_DEVICE:  return opl2_info(OPL2_INFO_PORT);
        case SND_INFO_IRQSET:  return opl2_info(OPL2_INFO_FNUM);
        case SND_INFO_DMASET:  return opl2_info(OPL2_INFO_BLOCK);
        case SND_INFO_UNDERRUNS: return 0;
        default: return -8;
        }
    case SND_BACKEND_PCSPK:
        switch (what) {
        case SND_INFO_READY:    return 1;
        case SND_INFO_VERSION:  return 0;
        case SND_INFO_PLAYING:  return pcspk_playing();
        case SND_INFO_IRQS:     return 0;
        case SND_INFO_ERROR:    return snd_last_err;
        case SND_INFO_BUFSZ:    return 0;   /* no PCM engine */
        case SND_INFO_RATE:     return (int)snd_rate;
        case SND_INFO_IRQSET:   return 0;
        case SND_INFO_DMASET:   return 0;
        case SND_INFO_DEVICE:   return 0;
        case SND_INFO_UNDERRUNS: return 0;
        default: return -8;
        }
    default:
        break;
    }
    switch (what) {
    case SND_INFO_READY:   return snd_up ? 1 : 0;
    case SND_INFO_VERSION: return (int)snd_version;
    case SND_INFO_PLAYING: return snd_busy ? 1 : 0;
    case SND_INFO_IRQS:    return (int)snd_irq_count;
    case SND_INFO_ERROR:   return snd_last_err;
    case SND_INFO_BUFSZ:   return (int)SND_DMA_BUF_SZ;
    case SND_INFO_RATE:    return (int)snd_rate;
    case SND_INFO_IRQSET:  return (int)snd_irq_map;
    case SND_INFO_DMASET:  return (int)snd_dma_map;
    case SND_INFO_DEVICE:  return 0;
    case SND_INFO_UNDERRUNS: return 0;
    default:               return -8;
    }
}

uint8_t *snd_dma_buffer(void) { return snd_in; }
