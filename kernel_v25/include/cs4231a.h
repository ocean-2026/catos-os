/* cs4231a.h -- Crystal CS4231A "WSS compatible" audio driver for CatOS.
 *
 * Device
 * ------
 *   QEMU : -device cs4231a,iobase=0x534,irq=9,dma=3   (ISA, 8-bit DMA ch3)
 *   Real : any AD1848/CS4231/CS4232 class codec on a WSS-compatible base.
 *
 * Port map (verified against QEMU v6.2.0 hw/audio/cs4231a.c, enum
 * Index_Address/Index_Data/Status/PIO_Data):
 *   base+0  index address   (write: register number; bit6 = MCE, bit5 = ?)
 *   base+1  index data      (read/write the selected indirect register)
 *   base+2  status          (read: bit0 INT, ...)
 *   base+3  PIO data        (write 0x00 = acknowledge INT and drop the IRQ line)
 *
 * Indirect registers used here (same numbers as the QEMU enum):
 *   6/7   Left/Right DAC output control (0x1F = max attenuation)
 *   8     FS and playback data format  (rate code | stereo | 16-bit)
 *   9     Interface configuration      (bit0 PEN = playback enable)
 *   10    Pin control                  (bit1 IEN = interrupt enable)
 *   12    MODE and ID                  (0x8A on CS4231A: MODE2 | ID 0x0A)
 *   14/15 Playback upper/lower base count (bytes >> shift)
 *   25    Version chip id              (0xA0)
 *
 * Playback format word (register 8), from cs_reset_voices():
 *   bit0     xtal       0 = 8/16/27.4/32/48 kHz bank, 1 = 5.5/11/18.9/22/37.8/
 *                       44.1/33/6.6 kHz bank
 *   bits3:1 freq index  into freqs[xtal][]
 *   bit4     1 = stereo
 *   bits6:5 format     0 = U8, 1 = mu-law, 2 = S16, 3 = A-law
 * rate table (Hz):  [0] 8000 16000 27420 32000 -  - 48000 9000
 *                   [1] 5510 11025 18900 22050 37800 44100 33075 6620
 *
 * The driver exposes S16 stereo (shift = 2) to the facade; snd.c converts
 * any caller format to that.  DMA is 8-bit single-cycle on the codec's
 * channel, so a block is capped at 64 KiB and must not cross a 64 KiB
 * boundary (buffer window 0x590000).
 */
#ifndef CS4231A_H
#define CS4231A_H

#include <stdint.h>

#define CS4231A_DMA_PHYS   0x590000u
#define CS4231A_DMA_BUF_SZ 65536u
#define CS4231A_MAX_FRAMES (CS4231A_DMA_BUF_SZ / 4u)   /* S16 stereo */

/* Probe bases, in the order the ISA WSS cards usually live. */
#define CS4231A_BASE_QEMU   0x534u
#define CS4231A_DMA_CHAN    3

/* ---- cs4231a_info(what) ---- */
#define CS4231A_INFO_READY      0
#define CS4231A_INFO_PLAYING    1
#define CS4231A_INFO_IRQS       2
#define CS4231A_INFO_ERROR      3
#define CS4231A_INFO_BUFSZ      4
#define CS4231A_INFO_RATE       5
#define CS4231A_INFO_BASE       6
#define CS4231A_INFO_MODE_ID    7   /* raw index 12 readback               */
#define CS4231A_INFO_VERSION    8   /* raw index 25 readback               */
#define CS4231A_INFO_FMTWORD    9   /* last format word written to reg 8    */
#define CS4231A_INFO_STATUS    10   /* raw base+2 readback                */
#define CS4231A_INFO_COUNT     11   /* last playback count written         */
#define CS4231A_INFO_LASTFMT   12   /* 1 = 16-bit stereo path              */

int      cs4231a_probe(void);
int      cs4231a_init(void);
int      cs4231a_ready(void);
int      cs4231a_play(const int16_t *stereo, uint32_t nframes, uint32_t rate);
int      cs4231a_play_ex(const void *pcm, uint32_t frames, uint32_t rate,
                         int fmt, int ch);
int      cs4231a_playing(void);
int      cs4231a_stop(void);
int      cs4231a_irq_line(void);
int      cs4231a_info(int what);
/* Diagnostics for the 05:00 hardware calibration: raw port/reg access. */
int      cs4231a_rd_port(int off);          /* off 0..3                   */
int      cs4231a_rd_reg(int idx);           /* indirect register read     */
int      cs4231a_wr_reg(int idx, int val);  /* indirect register write    */
/* Play a block with an explicit format word (register 8) so the host can
 * sweep rate codes and back-compute the real rate from the WAV duration. */
int      cs4231a_play_raw(const void *pcm, uint32_t bytes, int fmtword);
uint32_t cs4231a_rate_code(uint32_t rate, int *actual_out);  /* format word */
uint32_t cs4231a_fmt_rate(int fmtword);      /* codec rate for a format word  */

#endif /* CS4231A_H */
