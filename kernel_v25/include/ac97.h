/* ac97.h -- Intel 82801AA (ICH) AC'97 audio, PCM-out bus master.
 *
 * QEMU 6.2 exposes the codec as `-device AC97` (8086:2415).  The
 * controller has two I/O BARs: BAR0 = AC'97 mixer (NAM, 16-bit words),
 * BAR1 = bus-master engine (NABM, 8/16/32-bit registers).  Descriptors
 * live in a Buffer Descriptor List in guest memory; the engine fetches
 * PCM from guest memory by PCI bus-master DMA, which QEMU gates behind
 * PCI_COMMAND_MASTER.
 *
 * QEMU's AC'97 voice is fixed at 16-bit stereo 48 kHz: the rate variable
 * registers are accepted in the mixer but the voice never changes, so
 * this driver converts everything to S16/stereo/48k in the kernel.  This
 * is a documented device limitation, not an assumption: snd_caps()
 * advertises SND_CAP_FIXED48K.
 */
#ifndef AC97_H
#define AC97_H

#include <stdint.h>

#define AC97_INFO_READY      0
#define AC97_INFO_PLAYING    1
#define AC97_INFO_IRQS       2
#define AC97_INFO_ERROR      3
#define AC97_INFO_BUFSZ      4
#define AC97_INFO_RATE       5
#define AC97_INFO_IOBASE     6   /* NAM (mixer) base                       */
#define AC97_INFO_IRQ        7
#define AC97_INFO_DEVICE     8
#define AC97_INFO_CODEC      9   /* vendor/device packed 0xVVVVDDDD        */
#define AC97_INFO_UNDERRUNS 10

/* 64 KiB window 0x560000..0x570000 (see snd.h). */
#define AC97_DMA_PHYS   0x560000u
#define AC97_BDL_PHYS   0x560000u    /* 4 KiB: up to 512 descriptors       */
#define AC97_BUF_PHYS   0x561000u
#define AC97_BUF_SZ     0x0F000u     /* 60 KiB PCM staging                 */

int      ac97_probe(void);
int      ac97_init(void);
int      ac97_play(const void *pcm, uint32_t frames, uint32_t rate,
                   int fmt, int ch);
int      ac97_stop(void);
int      ac97_irq(void);          /* 1 = this card's interrupt           */
int      ac97_irq_line(void);
int      ac97_info(int what);
int      ac97_mixer_read(int reg);
int      ac97_volume(int pct);

#endif /* AC97_H */
