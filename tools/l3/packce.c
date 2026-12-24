/*
 * packce.c - L3 MVP CE01 flat-image packager (port of build/mkce.py).
 *
 * Wraps a raw flat binary (as produced by as386) with the 20-byte CE01
 * header consumed by the CatOS loader (task_spawn_ce / ce_load_into in
 * kernel_v25/src/task.c):
 *
 *   magic[4]  "CE01"
 *   entry     u32  (must be 0: image offset 0)
 *   bss_size  u32  (bytes of zeroed bss after the image)
 *   api_offset u32 (offset of the 4-byte API-pointer slot inside the image)
 *   image_size u32 (raw image bytes following the header)
 *
 * Limits mirror include/ce.h (CE_MAX_IMAGE / CE_MAX_BSS).  The constants
 * below are kept in sync with ce.h; mkce.py parses ce.h directly, while this
 * host C prototype hard-codes the fallback values with a comment -- the
 * self-hosted port must read the kernel header the way mkce.py does.
 *
 * usage: packce in.bin out.ce <bss> <api_offset>
 *   bss / api_offset accept decimal or 0x-hex (same as mkce.py).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CE_MAGIC0 'C'
#define CE_MAGIC1 'E'
#define CE_MAGIC2 '0'
#define CE_MAGIC3 '1'
#define CE_HEADER_SIZE 20

/* mirrors kernel_v25/include/ce.h (single source of truth there) */
#define CE_MAX_IMAGE 0x50000u   /* 320 KiB (mirror include/ce.h) */
#define CE_MAX_BSS   0x40000u   /* 256 KiB (combined image+bss <= 512 KiB) */

static uint32_t parse_u(const char *s) {
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return (uint32_t)strtoul(s + 2, 0, 16);
    return (uint32_t)strtoul(s, 0, 10);
}

static void die(const char *msg) { fprintf(stderr, "packce: %s\n", msg); exit(1); }

int main(int argc, char **argv) {
    if (argc != 5) {
        fprintf(stderr, "usage: packce in.bin out.ce <bss> <api_offset>\n");
        return 1;
    }
    const char *in = argv[1], *out = argv[2];
    uint32_t bss = parse_u(argv[3]);
    uint32_t api = parse_u(argv[4]);

    FILE *f = fopen(in, "rb");
    if (!f) die("cannot open input");
    fseek(f, 0, SEEK_END);
    long img = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (img < 0) die("input seek failed");
    if ((uint32_t)img > CE_MAX_IMAGE) {
        fprintf(stderr, "packce: image too big (%lu, max 0x%x)\n",
                (unsigned long)img, CE_MAX_IMAGE);
        return 1;
    }
    if (bss > CE_MAX_BSS) die("bss too big");
    if ((uint32_t)img + bss > 0x80000u) die("image+bss too big");
    if (api > (uint32_t)img - 4) die("api_offset + 4 > image size");

    uint8_t *data = (uint8_t *)malloc((size_t)img);
    if (!data) die("oom");
    if (fread(data, 1, (size_t)img, f) != (size_t)img) die("short read");
    fclose(f);

    uint8_t hdr[CE_HEADER_SIZE];
    hdr[0] = CE_MAGIC0; hdr[1] = CE_MAGIC1;
    hdr[2] = CE_MAGIC2; hdr[3] = CE_MAGIC3;
    uint32_t entry = 0;
    uint32_t size = (uint32_t)img;
    /* little-endian u32 writer */
    int i;
    uint32_t words[4] = { entry, bss, api, size };
    for (i = 0; i < 4; i++) {
        hdr[4 + i*4]     = (uint8_t)(words[i] & 0xff);
        hdr[4 + i*4 + 1] = (uint8_t)((words[i] >> 8) & 0xff);
        hdr[4 + i*4 + 2] = (uint8_t)((words[i] >> 16) & 0xff);
        hdr[4 + i*4 + 3] = (uint8_t)((words[i] >> 24) & 0xff);
    }

    FILE *o = fopen(out, "wb");
    if (!o) die("cannot write output");
    fwrite(hdr, 1, CE_HEADER_SIZE, o);
    fwrite(data, 1, (size_t)img, o);
    fclose(o);
    free(data);
    printf("packce: %s image=%d bss=0x%x api_off=0x%x\n",
           out, size, bss, api);
    return 0;
}
