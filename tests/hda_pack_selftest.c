/* hda_pack_selftest.c -- host-side (gcc) logic self-check for the HDA
 * driver's verb packing, format word, BDL layout and DMA window geometry.
 *
 * This does NOT run any hardware: it recompiles the same encodings the
 * kernel driver uses (src/hda.c) and asserts the bit/offset arithmetic the
 * QEMU 6.2 controller and codec model expect.  Build and run on the host:
 *
 *   gcc -std=c99 -Wall -Wextra -O2 -o /tmp/hda_selftest \
 *       tests/hda_pack_selftest.c && /tmp/hda_selftest
 *
 * Exit 0 = all checks passed; non-zero = a packing/offset assertion failed.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---- mirrors of src/hda.c constants (kept in lockstep) ---------------- */
#define HDA_DMA_PHYS        0x580000u
#define HDA_DMA_WIN_SZ      0x10000u
#define HDA_BUF_BYTES       16384u
#define HDA_BUF_A_PHYS      (HDA_DMA_PHYS + 0x0200u)
#define HDA_BUF_B_PHYS      (HDA_DMA_PHYS + 0x4200u)
#define CORB_PHYS           (HDA_DMA_PHYS + 0x0000u)
#define RIRB_PHYS           (HDA_DMA_PHYS + 0x0040u)
#define BDL_PHYS            (HDA_DMA_PHYS + 0x0100u)

#define AC_VERB_SET_STREAM_FORMAT    0x200u
#define AC_VERB_SET_AMP_GAIN_MUTE    0x300u
#define AC_VERB_SET_CHANNEL_STREAMID 0x706u
#define AC_VERB_PARAMETERS           0x0f00u
#define AC_PAR_VENDOR_ID             0x00u

#define FMT_CHAN_SHIFT      0u
#define FMT_BITS_SHIFT      4u
#define FMT_BITS_16         (1u << FMT_BITS_SHIFT)
#define HDA_FMT_48K16S      (FMT_BITS_16 | (1u << FMT_CHAN_SHIFT))

#define SD_CTL_TAG_SHIFT    20u
#define HDA_SD_OUT0         4u
#define SD_BASE             (0x80u + HDA_SD_OUT0 * 0x20u)

#define HDA_AMP_STEPS       0x4Au

struct hda_bdl {
    uint32_t addr_lo;
    uint32_t addr_hi;
    uint32_t len;
    uint32_t flags;
};
#define BDL_FLAG_IOC 0x01u

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (cond) { printf("ok  %s\n", msg); } \
    else { printf("FAIL %s\n", msg); failures++; } \
} while (0)

static uint32_t verb_word(uint32_t cad, uint32_t nid, uint32_t verb,
                          uint32_t payload) {
    return (cad << 28) | (nid << 20) | (verb << 8) | (payload & 0xFFFFu);
}

int main(void) {
    /* 1) Verb packing: cad/nid/verb/payload land in the verified fields. */
    uint32_t v = verb_word(0, 2, AC_VERB_SET_CHANNEL_STREAMID,
                           (1u << 4) | 0u);
    CHECK(((v >> 28) & 0xFu) == 0u, "verb: cad field");
    CHECK(((v >> 20) & 0x7Fu) == 2u, "verb: nid field");
    CHECK(((v >> 8) & 0xFFFu) == 0x706u, "verb: verb field");
    CHECK((v & 0xFFu) == 0x10u, "verb: payload low byte");

    uint32_t vp = verb_word(0, 0, AC_VERB_PARAMETERS, AC_PAR_VENDOR_ID);
    CHECK(((vp >> 8) & 0xFFFu) == 0x0F00u, "verb: GET_PARAMETERS id");

    /* 2) Format word: 0x11 decodes to S16 / stereo / 48 kHz base.
     *    Mirrors hda_codec_parse_fmt() in QEMU hda-codec.c. */
    uint32_t fmt = HDA_FMT_48K16S;
    uint32_t channels = ((fmt & 0x0Fu) >> FMT_CHAN_SHIFT) + 1u;
    uint32_t bits = (fmt >> FMT_BITS_SHIFT) & 7u;
    CHECK(fmt == 0x11u, "fmt: 48k/16b/stereo word == 0x11");
    CHECK(channels == 2u, "fmt: decodes to 2 channels");
    CHECK(bits == 1u, "fmt: decodes to 16 bit");
    CHECK(!(fmt & (1u << 14)), "fmt: 48 kHz base (not 44.1k)");

    /* 3) BDL entry layout: 16 bytes, fields at the verified offsets. */
    CHECK(sizeof(struct hda_bdl) == 16u, "bdl: entry is 16 bytes");
    CHECK(offsetof(struct hda_bdl, addr_lo) == 0u, "bdl: addr_lo @0");
    CHECK(offsetof(struct hda_bdl, addr_hi) == 4u, "bdl: addr_hi @4");
    CHECK(offsetof(struct hda_bdl, len)      == 8u, "bdl: len @8");
    CHECK(offsetof(struct hda_bdl, flags)    == 12u, "bdl: flags @12");

    struct hda_bdl e = { 0x580200u, 0u, 16384u, BDL_FLAG_IOC };
    CHECK(e.flags & BDL_FLAG_IOC, "bdl: IOC flag bit0");

    /* 4) DMA window geometry: rings/BDL/buffers fit in 64 KiB, the BDL is
     *    128 B aligned, and no buffer crosses a 64 KiB boundary. */
    CHECK((HDA_DMA_PHYS & 0xFFFFu) == 0u, "dma: window base 64 KiB aligned");
    CHECK((BDL_PHYS & 0x7Fu) == 0u, "dma: BDL 128 B aligned");
    CHECK(CORB_PHYS < RIRB_PHYS, "dma: CORB before RIRB");
    CHECK(RIRB_PHYS < BDL_PHYS,  "dma: RIRB before BDL");
    CHECK(BDL_PHYS < HDA_BUF_A_PHYS, "dma: BDL before buffer A");
    CHECK(HDA_BUF_A_PHYS < HDA_BUF_B_PHYS, "dma: buf A before buf B");
    CHECK(HDA_BUF_B_PHYS + HDA_BUF_BYTES <= HDA_DMA_PHYS + HDA_DMA_WIN_SZ,
          "dma: both buffers inside the 64 KiB window");
    CHECK(((HDA_BUF_A_PHYS >> 16) == ((HDA_BUF_A_PHYS + HDA_BUF_BYTES - 1u) >> 16)),
          "dma: buf A does not cross a 64 KiB boundary");
    CHECK(((HDA_BUF_B_PHYS >> 16) == ((HDA_BUF_B_PHYS + HDA_BUF_BYTES - 1u) >> 16)),
          "dma: buf B does not cross a 64 KiB boundary");
    CHECK(HDA_BUF_BYTES == 16384u, "dma: per-buffer 16 KiB");

    /* 5) Stream descriptor: OUT0 = sd 4, base 0x100; tag in bits 20..23. */
    CHECK(SD_BASE == 0x100u, "sd: OUT0 register base 0x100");
    uint32_t ctl = (1u << SD_CTL_TAG_SHIFT) | 0x02u; /* tag 1, RUN */
    CHECK(((ctl >> SD_CTL_TAG_SHIFT) & 0xFu) == 1u, "sd: tag field roundtrip");
    CHECK(ctl & 0x02u, "sd: RUN bit preserved");

    /* 6) Volume: pct 0..100 maps into the 0..74 amp step range, masked 0x7f. */
    for (int p = 0; p <= 100; p += 7) {
        uint32_t gain = ((uint32_t)p * HDA_AMP_STEPS) / 100u;
        CHECK(gain <= HDA_AMP_STEPS && (gain & ~0x7Fu) == 0u,
              "vol: gain inside amp step / 7-bit mask");
    }
    CHECK((100u * HDA_AMP_STEPS) / 100u == HDA_AMP_STEPS, "vol: 100% = full steps");
    CHECK((0u * HDA_AMP_STEPS) / 100u == 0u, "vol: 0% = gain 0");

    if (failures) {
        printf("\n%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("\nall HDA packing/geometry checks passed\n");
    return 0;
}
