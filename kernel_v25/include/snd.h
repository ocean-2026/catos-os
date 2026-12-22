/* snd.h -- unified PCM audio facade for CatOS (v2.84, audio-v3).
 *
 * One ring3 API, five backends.  The public ABI (slots 57..60) is
 * unchanged: every caller that hands over 8-bit unsigned mono PCM keeps
 * working.  A new append-only entry point, snd_play_ex(), accepts
 * {U8,S16} x {mono,stereo} x 4 kHz..96 kHz and lets the KERNEL do the
 * format / channel / sample-rate conversion into whatever the detected
 * card wants.
 *
 * Backends, probed once in snd_init():
 *   1 SB16 (ISA, DSP 4.x, 8/16-bit, mono/stereo, 4k..44.1k via 8237 ch1/5)
 *   2 ES1370/ES1371 (PCI, DAC1 16-bit stereo, 11.025/22.05/44.1k table)
 *   3 AC97 (Intel 82801AA, bus-master, 16-bit stereo, fixed 48k)
 *   4 Intel HDA (ich6/ich9, CORB/RIRB + stream + BDL, fixed 48k)
 *   5 PC speaker (PIT channel 2 square wave, tone-only fallback)
 *   6 CS4231A (ISA WSS, 8-bit DMA, S16 stereo up to 48 kHz, polled)
 *   7 OPL2 / adlib (synthesiser: tone-only, one 10-bit F-Number channel)
 *
 * Order: HDA -> AC97 -> ES1371 -> SB16 -> CS4231A -> OPL2 -> PC speaker.
 *
 * Order: HDA -> AC97 -> ES1371 -> SB16 -> PC speaker.  PC speaker only
 * fakes TONES (no PCM engine), so snd_play_ex() on it measures the
 * fundamental of the submitted block and programs the PIT divider --
 * honest about what the hardware can do.
 *
 * DMA windows (identity-mapped low memory, physical == kernel pointer):
 *   0x500000..0x510000  PCnet rings
 *   0x520000..0x530000  SB16 ISA DMA (64 KiB, ends on a 64 KiB boundary)
 *   0x530000..0x549000  e1000 rings
 *   0x550000..0x560000  ES1371
 *   0x560000..0x570000  AC97
 *   0x580000..0x590000  HDA (BDL + stream buffers)
 */
#ifndef SND_H
#define SND_H

#include <stdint.h>

/* ---- SB16 hardware geometry (QEMU defaults == factory defaults) ------- */
#define SND_IOBASE        0x220u
#define SND_IRQ_LINE      5
#define SND_DMA8_CHAN     1
#define SND_RATE_DEFAULT  22050u
/* v2.84: the whole 64 KiB page 0x520000..0x530000 is ours.  It ends
 * exactly on a 64 KiB boundary, so a block of up to 64 KiB never crosses
 * one -- the hard requirement of the 8237 page register. */
#define SND_DMA_BUF_SZ    65536u
#define SND_DMA_PHYS      0x520000u

/* ---- sample formats for snd_play_ex() -------------------------------- */
#define SND_FMT_U8        0   /* unsigned 8-bit, 0x80 = silence          */
#define SND_FMT_S16       1   /* signed 16-bit little-endian             */

/* ---- backend ids (SND_INFO_BACKEND) ---------------------------------- */
#define SND_BACKEND_NONE   0
#define SND_BACKEND_SB16   1
#define SND_BACKEND_ES1371 2
#define SND_BACKEND_AC97   3
#define SND_BACKEND_HDA    4
#define SND_BACKEND_PCSPK  5
#define SND_BACKEND_CS4231A 6   /* Crystal CS4231A (ISA WSS compatible)    */
#define SND_BACKEND_OPL2   7   /* Yamaha OPL2 / adlib: tone-only synth    */

/* ---- snd_caps() bitmask ---------------------------------------------- */
#define SND_CAP_U8        0x01u
#define SND_CAP_S16       0x02u
#define SND_CAP_MONO      0x04u
#define SND_CAP_STEREO    0x08u
#define SND_CAP_FIXED48K  0x10u  /* converter runs at 48 kHz only          */
#define SND_CAP_FIXEDRATE 0x20u  /* rate table, kernel resamples           */
#define SND_CAP_TONEONLY  0x40u  /* PC speaker: no PCM engine              */
#define SND_CAP_HWVOLUME  0x80u  /* hardware volume register exists         */

/* ---- snd_info(what) selectors (mirrored in ce_abi.h) ----------------- */
#define SND_INFO_READY    0
#define SND_INFO_VERSION  1   /* SB16 DSP version 0xMMmm, else 0          */
#define SND_INFO_PLAYING  2
#define SND_INFO_IRQS     3
#define SND_INFO_ERROR    4
#define SND_INFO_BUFSZ    5   /* device PCM capacity in BYTES             */
#define SND_INFO_RATE     6   /* rate of the last play request            */
#define SND_INFO_IRQSET   7   /* SB16 mixer 0x80 IRQ bitmap (diagnostic)  */
#define SND_INFO_DMASET   8   /* SB16 mixer 0x81 DMA bitmap (diagnostic)  */
#define SND_INFO_BACKEND  9   /* 0 none 1 SB16 2 ES1371 3 AC97 4 HDA 5 PCSPK */
#define SND_INFO_DEVICE   10  /* PCI device id for PCI backends, else 0   */
/* v2.84 additions (append-only) */
#define SND_INFO_LASTFRAMES  11 /* frames the device engine actually got  */
#define SND_INFO_NATIVE_RATE 12 /* rate the device engine ran at          */
#define SND_INFO_UNDERRUNS   13 /* xrun counter (0 = no async refill)     */
#define SND_INFO_CAPS        14 /* same mask as snd_caps()                */
#define SND_INFO_VOLUME      15 /* current volume, 0..100                 */

const char *snd_backend_name(void);
uint16_t snd_probe_bits_get(void);  /* bit0 hda 1 ac97 2 es1371 3 sb16 4 wss 5 opl2 */
int  snd_mixer_read(int reg);
int  snd_init(void);
void snd_irq(void);

int  snd_info(int what);
/* Legacy: 8-bit unsigned mono PCM block, asynchronous. */
int  snd_play(const uint8_t *pcm, uint32_t len, uint32_t rate);
int  snd_stop(void);
int  snd_tone(uint32_t freq_hz, uint32_t ms);
uint8_t *snd_dma_buffer(void);

/* ---- v2.84 unified entry points (ABI slots 103..105) ----------------- */
/* The syscall thunk forwards four 32-bit arguments, so the format and
 * channel count travel packed: fmt_ch = SND_FMTCH(fmt, ch). */
#define SND_FMTCH(fmt, ch)  ((int)((fmt) | ((ch) << 8)))

/* pcm is interleaved `ch`-channel data in `fmt`, `frames` frames long,
 * sampled at `rate` Hz.  The kernel converts to the device's native
 * format/rate/channel count.  Asynchronous; poll SND_INFO_PLAYING. */
int      snd_play_ex(const void *pcm, uint32_t frames, uint32_t rate,
                     int fmt_ch);
/* Internal five-argument form every backend speaks. */
int      snd_play_fmt(const void *pcm, uint32_t frames, uint32_t rate,
                      int fmt, int ch);
uint32_t snd_caps(void);
int      snd_volume(int pct);       /* 0..100, applies software gain       */
/* v2.92.2: backend adapters that bypass snd_play_fmt's own frame accounting
 * (ES1371 / AC97 / CS4231A) report the frame count they actually queued so
 * SND_INFO_LASTFRAMES / `sndtest` reflects real playback instead of 0. */
void     snd_note_last_frames(uint32_t n);

/* Shared integer-only converter used by every backend.  Volume gain is
 * applied here so PCM devices that lack a mixer still obey snd_volume(). */
uint32_t snd_convert(void *dst, uint32_t dst_bytes, int dst_fmt, int dst_ch,
                     uint32_t dst_rate, const void *src, uint32_t frames,
                     int src_fmt, int src_ch, uint32_t src_rate);

/* Estimate the fundamental of a PCM block (PC speaker backend). */
uint32_t snd_estimate_freq(const void *pcm, uint32_t frames, uint32_t rate,
                           int fmt, int ch);

/* 64/32 unsigned division without libgcc (__udivdi3 is not linked). */
uint32_t snd_udiv64(uint64_t n, uint32_t d);
/* PC speaker has no audio capture path; verify the PIT programming instead. */
uint32_t snd_pcspk_div(uint32_t freq);
int      snd_pcspk_verify(uint32_t freq, uint32_t *div_out, uint32_t *cnt_out,
                          uint32_t *gate_out, uint32_t *implied_out);

#endif /* SND_H */
