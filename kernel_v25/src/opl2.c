/* opl2.c -- Yamaha OPL2 (YM3812 / adlib) tone driver, see opl2.h.
 *
 * Only what a single-channel tone needs is implemented: two operators of
 * channel 0 in additive-ish "carrier only" form (modulator silenced via
 * its total-level register so the carrier's sine is what we hear).
 *
 * Register write sequence (port = base / base+1):
 *   0x20 = 0x21   AM=0 VIB=0 EG=1 KSR=1 MULT=1 (modulator)
 *   0x23 = 0x21   same for the carrier
 *   0x40 = 0x3F   modulator total level = max attenuation (silent)
 *   0x43 = 0x00   carrier total level = 0 dB
 *   0x60 = 0xF0   modulator AR=15 (must be >0, else no sound), DR=0
 *   0x63 = 0xF0   carrier   AR=15, DR=0
 *   0x80 = 0x0F   modulator sustain/release
 *   0x83 = 0x0F   carrier sustain/release
 *   0xA0 = FNUM & 0xFF
 *   0xB0 = 0x20 | (BLOCK << 2) | ((FNUM >> 8) & 0x03)   (bit5 = KEY-ON)
 *   stop: rewrite 0xB0 with bit5 cleared.
 *
 * A write needs >= 3.3 us between accesses on real hardware (12 us for
 * the status read); port 0x80 is used as the classic I/O delay.
 */
#include <stdint.h>
#include <opl2.h>
#include <io.h>
#include <snd.h>
#include "task.h"

extern volatile uint32_t timer_ticks;

static int      opl_probed;
static int      opl_present;
static uint16_t opl_base;
static int      opl_busy;
static uint32_t opl_end_tick;
static uint32_t opl_fnum, opl_block, opl_freq;
static int      opl_last_err;

static void opl_iodelay(void) { (void)inb(0x80); }

static void opl_write(uint8_t reg, uint8_t val) {
    outb(opl_base, reg);
    for (volatile int i = 0; i < 3; i++) opl_iodelay();   /* >=3.3 us */
    outb((uint16_t)(opl_base + 1u), val);
    for (volatile int i = 0; i < 6; i++) opl_iodelay();   /* >=23 us  */
}

/* ---- probe: the standard adlib detection dance ---- */
int opl2_probe(void) {
    if (opl_probed) return opl_present;
    opl_probed = 1;
    opl_present = 0;

    uint16_t bases[2] = { OPL2_PORT_DEFAULT, OPL2_PORT_ALT };
    for (uint32_t b = 0; b < 2; b++) {
        opl_base = bases[b];
        /* Reset timers/IRQ, then read the status twice: bit7:6 clear and
         * the two reads identical => a YM3812 answered.  An absent ISA
         * port floats to 0xFF, whose high bits are set. */
        opl_write(0x04, 0x60);
        opl_write(0x04, 0x80);
        uint8_t s1 = inb(opl_base);
        uint8_t s2 = inb(opl_base);
        if ((s1 & 0xE0u) == 0x00u && s1 == s2) {
            opl_present = 1;
            return 1;
        }
    }
    opl_base = 0;
    opl_last_err = -6;
    return 0;
}

int opl2_ready(void) { return opl_present; }

/* ---- F-Number ---- */
static void calc_fnum(uint32_t f, uint32_t *fnum, uint32_t *block,
                      uint32_t *fout) {
    /* Find the highest block (largest 2^(19-b)) whose F-Number still fits
     * in 10 bits: larger block = finer resolution but fn must stay < 1024. */
    /* Lowest block whose F-Number still fits in 10 bits: block 7 is the
     * coarsest (12.1 Hz per step), block 0 the finest (0.095 Hz).  Taking
     * the lowest fitting block is what keeps the tone within +-1 %. */
    uint32_t b = 7u;
    for (uint32_t cand = 0u; cand <= 7u; cand++) {
        uint32_t shift = 19u - cand;     /* fn = f * 2^(19-b) / 49716 */
        uint32_t fn = snd_udiv64((uint64_t)f << shift, 49716u);
        if (fn < 1024u) { b = cand; break; }
    }
    uint32_t shift = 19u - b;
    uint32_t fn = snd_udiv64((uint64_t)f << shift, 49716u);
    if (fn > 1023u) fn = 1023u;
    *fnum = fn;
    *block = b;
    /* f_out computed from what we actually programmed, not from the wish. */
    *fout = snd_udiv64((uint64_t)fn * 49716u, 1u << shift);
}

int opl2_tone(uint32_t freq_hz, uint32_t ms) {
    if (!opl_present) return -6;
    if (freq_hz == 0 || freq_hz > 20000u || ms == 0) return -22;
    if (opl_busy) { (void)opl2_playing(); if (opl_busy) return -16; }

    calc_fnum(freq_hz, &opl_fnum, &opl_block, &opl_freq);

    opl_write(0x20, 0x21);
    opl_write(0x23, 0x21);
    opl_write(0x40, 0x3F);          /* modulator silent */
    opl_write(0x43, 0x00);          /* carrier 0 dB     */
    /* Attack rate must be non-zero: AR=0 means the envelope never rises
     * off zero, so the channel stays silent no matter how the carrier
     * level (0x43) is set.  This was the reason `opl2chk` returned rc=0
     * with correct F-Number yet QEMU captured pure digital silence.
     * AR=15 / DR=0 with EG-type sustained (0x20 bit5) gives a flat tone. */
    opl_write(0x60, 0xF0);
    opl_write(0x63, 0xF0);
    opl_write(0x80, 0x0F);
    opl_write(0x83, 0x0F);
    opl_write(0xBD, 0x00);          /* rhythm off, no tremolo/vibrato depth */
    opl_write(0xA0, (uint8_t)(opl_fnum & 0xFFu));
    /* KEY-ON lives in 0xB0 (bit5), not 0xA4.  Writing 0xA4 only touches
     * channel 3's F-Number low byte, so channel 0 never left key-off and
     * QEMU's OPL produced a perfectly silent WAV even with a correct
     * F-Number and a non-zero attack rate. */
    opl_write(0xB0, (uint8_t)(0x20u | (opl_block << 2) | ((opl_fnum >> 8) & 3u)));

    opl_end_tick = timer_ticks + (ms * 100u) / 1000u + 1u;
    opl_busy = 1;
    opl_last_err = 0;
    return 0;
}

int opl2_playing(void) {
    if (!opl_present || !opl_busy) return 0;
    if (timer_ticks >= opl_end_tick) {
        /* KEY-OFF: keep F-Number and block, clear bit5. */
        opl_write(0xB0, (uint8_t)((opl_block << 2) | ((opl_fnum >> 8) & 3u)));
        opl_busy = 0;
        return 0;
    }
    return 1;
}

int opl2_stop(void) {
    if (!opl_present) return -6;
    opl_write(0xB0, (uint8_t)((opl_block << 2) | ((opl_fnum >> 8) & 3u)));
    opl_busy = 0;
    return 0;
}

int opl2_info(int what) {
    switch (what) {
    case OPL2_INFO_READY:   return opl_present;
    case OPL2_INFO_PLAYING: return opl2_playing();
    case OPL2_INFO_STATUS:  return opl_present ? (int)inb(opl_base) : -1;
    case OPL2_INFO_FNUM:    return (int)opl_fnum;
    case OPL2_INFO_BLOCK:   return (int)opl_block;
    case OPL2_INFO_FREQ:    return (int)opl_freq;
    case OPL2_INFO_PORT:    return (int)opl_base;
    case OPL2_INFO_ERROR:   return opl_last_err;
    default:                return -8;
    }
}

int opl2_wr(int reg, int val) {
    if (!opl_present || reg < 0 || reg > 0xFF) return -1;
    opl_write((uint8_t)reg, (uint8_t)val);
    return 0;
}
int opl2_rd_status(void) { return opl_present ? (int)inb(opl_base) : -1; }
