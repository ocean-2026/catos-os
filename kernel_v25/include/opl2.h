/* opl2.h -- Yamaha OPL2 (YM3812, "adlib") tone driver for CatOS.
 *
 * This is a SYNTHESISER, not a PCM engine: it produces one analogue
 * waveform per channel from an F-Number, so it cannot play an arbitrary
 * PCM block.  The facade treats it as a tone-only backend (like the PC
 * speaker): snd_play_ex() measures the fundamental of the submitted block
 * and programs channel 0 to that frequency.
 *
 * Verification criterion for the 05:00 run:
 *   captured fundamental vs the value computed from the F-Number we
 *   programmed, |delta| <= 1 %.  Whether the *audible* tone matches the
 *   submitted block is a separate, weaker claim (even-tempered sine).
 *
 * Register clock (QEMU hw/audio/adlib.c): OPLCreate(3579545, 44100), i.e.
 * master clock 3.579545 MHz.  For block b (0..7) and F-Number fn (0..1023):
 *     f_out = fn * (3579545 / 72) / 2^(19-b) = fn * 49716.0 / 2^(19-b)
 * so fn = round(f * 2^(19-b) / 49716).
 */
#ifndef OPL2_H
#define OPL2_H

#include <stdint.h>

#define OPL2_PORT_DEFAULT 0x388u    /* alternate 0x220 (QEMU iobase default) */
#define OPL2_PORT_ALT     0x220u

/* ---- opl2_info(what) ---- */
#define OPL2_INFO_READY   0
#define OPL2_INFO_PLAYING 1
#define OPL2_INFO_STATUS  2   /* raw status readback                        */
#define OPL2_INFO_FNUM    3   /* last F-Number programmed                   */
#define OPL2_INFO_BLOCK   4   /* last block (0..7)                         */
#define OPL2_INFO_FREQ    5   /* f_out computed from F-Number + block, Hz   */
#define OPL2_INFO_PORT    6
#define OPL2_INFO_ERROR   7

int      opl2_probe(void);
int      opl2_ready(void);
/* Program channel 0 to freq_hz and key it on; async, poll playing(). */
int      opl2_tone(uint32_t freq_hz, uint32_t ms);
int      opl2_playing(void);
int      opl2_stop(void);
int      opl2_info(int what);
/* Raw register access, for the paper timing table and the 05:00 sweep. */
int      opl2_wr(int reg, int val);
int      opl2_rd_status(void);

#endif /* OPL2_H */
