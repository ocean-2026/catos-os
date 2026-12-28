/* host_gpt_test.c -- GPT / MBR partition parser host-side KAT.
 *
 * Compiles the REAL kernel src/part.c against a stub ATA layer that serves
 * crafted in-memory sector images, then asserts:
 *   S1  legacy MBR dual FAT32 partition regression (0x0C entries)
 *   S2  valid GPT: protective MBR 0xEE, primary header + entry array CRC,
 *       basic-data GUID recognised fat32, other GUID not
 *   S3  corrupted header CRC32  -> whole drive rejected (0 entries)
 *   S4  corrupted entry array  -> entry-array CRC mismatch, rejected
 *   S5  protective MBR but bad GPT signature -> rejected
 *   S6  bad primary header CRC, backup mirror also bad -> rejected
 *   S7  entry count boundary: zero / over-limit -> rejected
 *   S8  entries with >32-bit LBA / last<first are skipped, valid one kept
 *   S9  legacy MBR extended-type entries flagged extended, not fat32
 *
 * This does NOT prove the guest mounts a GPT volume on metal; that verdict
 * needs a QEMU raw image (see REPORT.md pending-QEMU list).
 *
 * Build:
 *   cc -std=c99 -Wall -Wextra -Werror -DCATOS_HOST_TEST -Ikernel_v25/include \
 *      tests/host/host_gpt_test.c kernel_v25/src/part.c -o /tmp/host_gpt_test
 */
#include <stdio.h>
#include <stdint.h>

/* Host freestanding-compatible decls (avoid host <string.h> ABI clash with
 * the kernel kstring.h prototypes), mirroring tests/host/host_ch_test.c. */
void *memcpy(void *dst, const void *src, unsigned int n);
void *memset(void *dst, int c, unsigned int n);
int   memcmp(const void *a, const void *b, unsigned int n);

#include "part.h"

/* ---- stub ATA layer (declared in ata.h, consumed by part.c) ---------- */
#define KAT_NDRIVE 2
#define KAT_NSEC   64
static uint8_t  g_disk[KAT_NDRIVE][KAT_NSEC][512];
static int      g_nd = 0;

int      ata_scan(void) { return g_nd; }
int      ata_drive_count(void) { return g_nd; }
uint32_t ata_drive_sectors(int d) { (void)d; return KAT_NSEC; }

int ata_read(int d, uint32_t lba, uint8_t count, void *buf) {
    if (d < 0 || d >= g_nd || lba + count > KAT_NSEC) return -1;
    for (uint8_t i = 0; i < count; i++)
        memcpy((uint8_t *)buf + i * 512, g_disk[d][lba + i], 512);
    return 0;
}
int ata_write(int d, uint32_t lba, uint8_t count, const void *buf) {
    (void)d; (void)lba; (void)count; (void)buf; return -1;
}
int ata_flush_cache(int d) { (void)d; return 0; }
int ata_read_sectors(uint32_t lba, uint8_t count, void *buf) {
    return ata_read(0, lba, count, buf);
}
int ata_write_sectors(uint32_t lba, uint8_t count, const void *buf) {
    return ata_write(0, lba, count, buf);
}
int ata_identify(uint32_t *sectors) { if (sectors) *sectors = KAT_NSEC; return 0; }
const char *ata_model_str(void) { return "kat-drive"; }
const char *ata_serial_str(void) { return "kat"; }
const char *ata_fw_str(void) { return "kat"; }
int         ata_lba48_sup(void) { return 0; }

void ser_write(const char *s) { (void)s; }
void ser_putc(const char c) { (void)c; }
int  ser_try_getc(void) { return -1; }
void ser_hex(const char *tag, uint32_t v) { (void)tag; (void)v; }
void crash_note(char tag, int32_t a, int32_t b, int32_t c) { (void)tag; (void)a; (void)b; (void)c; }
void crash_set_win(uint32_t id, uint32_t h, uint32_t w, uint32_t pool) { (void)id; (void)h; (void)w; (void)pool; }
uint32_t crash_win_id(void) { return 0; }
void crash_ring_dump(void) { }

/* ---- fixture helpers -------------------------------------------------- */

static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void put_le64(uint8_t *p, uint64_t v) {
    put_le32(p, (uint32_t)v);
    put_le32(p + 4, (uint32_t)(v >> 32));
}

/* IEEE 802.3 reflected CRC32, mirror of kernel part.c crc32_feed. */
static uint32_t kat_crc32(const uint8_t *p, uint32_t n) {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
    }
    return ~crc;
}

static void mbr_entry(uint8_t *mbr, int e, uint8_t type,
                      uint32_t start, uint32_t size) {
    uint8_t *en = mbr + 446 + e * 16;
    en[0] = 0; en[1] = 0; en[2] = 0; en[3] = 0; en[4] = type;
    en[8]  = (uint8_t)start;       en[9]  = (uint8_t)(start >> 8);
    en[10] = (uint8_t)(start>>16); en[11] = (uint8_t)(start>>24);
    en[12] = (uint8_t)size;        en[13] = (uint8_t)(size >> 8);
    en[14] = (uint8_t)(size>>16); en[15] = (uint8_t)(size>>24);
}

/* FAT32 basic-data type GUID EBD0A0A2-B9E5-4433-87C0-68B6B72699C7,
 * on-disk mixed-endian (must match gpt_basic_data in part.c). */
static const uint8_t GUID_BASIC[16] = {
    0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
    0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7
};
/* Linux filesystem GUID 0FC63DAF-8483-4772-8E79-3D69D8477DE4. */
static const uint8_t GUID_LINUX[16] = {
    0xAF, 0x3D, 0xC6, 0x0F, 0x83, 0x84, 0x72, 0x47,
    0x8E, 0x79, 0x3D, 0x69, 0xD8, 0x47, 0x7D, 0xE4
};

typedef struct { const uint8_t *type; uint64_t first, last; } g_ent;

#define KAT_N_ENTRY 4u   /* entry array = 4 x 128 B = one sector */

static void build_gpt(int d, const g_ent *ents, int nent) {
    memset(g_disk[d], 0, sizeof(g_disk[d]));

    /* Protective MBR at LBA 0. */
    uint8_t *mbr = g_disk[d][0];
    mbr[510] = 0x55; mbr[511] = 0xAA;
    mbr_entry(mbr, 0, 0xEE, 1, 0xFFFFFFFEu);

    /* Entry array at LBA 2. */
    uint8_t *arr = g_disk[d][2];
    for (int i = 0; i < nent; i++) {
        uint8_t *e = arr + i * 128;
        if (ents[i].type) memcpy(e + 0, ents[i].type, 16);
        else               memset(e + 0, 0, 16);
        put_le64(e + 32, ents[i].first);
        put_le64(e + 40, ents[i].last);
    }
    uint32_t arr_crc = kat_crc32(arr, KAT_N_ENTRY * 128u);

    /* GPT header at LBA 1. */
    uint8_t *h = g_disk[d][1];
    memcpy(h, "EFI PART", 8);
    put_le32(h + 8,  0x00010000u);   /* revision */
    put_le32(h + 12, 92u);           /* header size */
    put_le64(h + 24, 1u);            /* current LBA */
    put_le64(h + 32, 63u);           /* backup LBA */
    put_le64(h + 40, 34u);           /* first usable */
    put_le64(h + 48, 62u);           /* last usable */
    put_le64(h + 72, 2u);            /* entry array LBA */
    put_le32(h + 80, KAT_N_ENTRY);   /* entry count */
    put_le32(h + 84, 128u);          /* entry size */
    put_le32(h + 88, arr_crc);       /* entry array CRC */
    put_le32(h + 16, kat_crc32(h, 92u));   /* header CRC (field was 0) */
}

/* Recompute the primary header CRC after a field was patched by hand. */
static void fix_header_crc(int d) {
    uint8_t *h = g_disk[d][1];
    h[16] = h[17] = h[18] = h[19] = 0;
    put_le32(h + 16, kat_crc32(h, 92u));
}

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL %s\n", msg); g_fail = 1; } \
    else         { printf("ok   %s\n", msg); } \
} while (0)

int main(void) {
    /* ---- S1: legacy MBR dual FAT32 regression ------------------------ */
    g_nd = 1;
    memset(g_disk[0], 0, sizeof(g_disk[0]));
    uint8_t *mbr = g_disk[0][0];
    mbr[510] = 0x55; mbr[511] = 0xAA;
    mbr_entry(mbr, 0, 0x0C, 2048, 28672);
    mbr_entry(mbr, 1, 0x0C, 30720, 32768);
    part_test_reset();
    CHECK(part_scan() == 2, "S1 MBR two partitions enumerated");
    const part_t *p0 = part_get(0);
    const part_t *p1 = part_get(1);
    CHECK(p0 && p0->drive == 0 && p0->entry == 0 && p0->fat32 && !p0->extended && !p0->gpt,
          "S1 first entry FAT32 MBR flags");
    CHECK(p0 && p0->start == 2048 && p0->size == 28672, "S1 first entry LBA/size");
    CHECK(p1 && p1->start == 30720 && p1->size == 32768, "S1 second entry LBA/size");

    /* ---- S2: valid GPT, basic-data + Linux GUID ----------------------- */
    g_ent ents[2] = {
        { GUID_BASIC, 2048, 32767 },
        { GUID_LINUX, 32768, 65535 },
    };
    build_gpt(0, ents, 2);
    part_test_reset();
    CHECK(part_scan() == 2, "S2 GPT two entries enumerated");
    p0 = part_get(0); p1 = part_get(1);
    CHECK(p0 && p0->gpt && p0->fat32 && p0->start == 2048 && p0->size == 30720,
          "S2 basic-data entry fat32 + LBA/size");
    CHECK(p0 && memcmp(p0->type_guid, GUID_BASIC, 16) == 0, "S2 basic-data GUID recorded");
    CHECK(p1 && p1->gpt && !p1->fat32 && p1->start == 32768 && p1->size == 32768,
          "S2 Linux entry not fat32 + LBA/size");
    CHECK(p1 && memcmp(p1->type_guid, GUID_LINUX, 16) == 0, "S2 Linux GUID recorded");

    /* ---- S3: corrupted header CRC -> reject whole drive --------------- */
    build_gpt(0, ents, 2);
    g_disk[0][1][20] ^= 0xFF;   /* flip a header byte inside the CRC range */
    part_test_reset();
    CHECK(part_scan() == 0, "S3 bad header CRC rejected");

    /* ---- S4: corrupted entry array -> entry CRC mismatch ------------- */
    build_gpt(0, ents, 2);
    g_disk[0][2][16] ^= 0xFF;    /* flip a unique-GUID byte in entry 0 */
    part_test_reset();
    CHECK(part_scan() == 0, "S4 bad entry array CRC rejected");

    /* ---- S5: protective MBR but garbage GPT signature ------------------ */
    build_gpt(0, ents, 2);
    memset(g_disk[0][1], 0xA5, 512);   /* no "EFI PART" signature */
    part_test_reset();
    CHECK(part_scan() == 0, "S5 bad GPT signature rejected");

    /* ---- S6: primary header bad, backup mirror also bad ----------------- */
    build_gpt(0, ents, 2);
    g_disk[0][1][20] ^= 0xFF;        /* primary header CRC fails */
    memset(g_disk[0][63], 0, 512);   /* backup LBA 63: empty/garbage mirror */
    part_test_reset();
    CHECK(part_scan() == 0, "S6 bad backup header rejected");

    /* ---- S7: entry count boundary --------------------------------------- */
    build_gpt(0, ents, 2);
    put_le32(g_disk[0][1] + 80, 0);  /* n_entry = 0 */
    fix_header_crc(0);
    part_test_reset();
    CHECK(part_scan() == 0, "S7a zero entry count rejected");

    build_gpt(0, ents, 2);
    put_le32(g_disk[0][1] + 80, 129u); /* n_entry > 128 */
    fix_header_crc(0);
    part_test_reset();
    CHECK(part_scan() == 0, "S7b over-limit entry count rejected");

    /* ---- S8: out-of-range LBA entries skipped, valid one kept ------------ */
    g_ent ents8[4] = {
        { GUID_BASIC, 2048, 32767 },
        { GUID_LINUX, 0x100000000ull, 0x100000001ull },  /* >32-bit LBA */
        { GUID_LINUX, 40000, 30000 },                     /* last < first */
        { 0,          0, 0 },                             /* zero type GUID */
    };
    build_gpt(0, ents8, 4);
    part_test_reset();
    CHECK(part_scan() == 1, "S8 out-of-range entries skipped, valid kept");
    const part_t *q = part_get(0);
    CHECK(q && q->gpt && q->fat32 && q->start == 2048 && q->size == 30720,
          "S8 surviving entry is the basic-data one");

    /* ---- S9: legacy MBR extended-type entries --------------------------- */
    g_nd = 1;
    memset(g_disk[0], 0, sizeof(g_disk[0]));
    uint8_t *m9 = g_disk[0][0];
    m9[510] = 0x55; m9[511] = 0xAA;
    mbr_entry(m9, 0, 0x05, 1024, 1024);
    mbr_entry(m9, 1, 0x0F, 2048, 2048);
    mbr_entry(m9, 2, 0x0B, 4096, 28672);
    part_test_reset();
    CHECK(part_scan() == 3, "S9 MBR three entries enumerated");
    const part_t *e0 = part_get(0);
    const part_t *e1 = part_get(1);
    const part_t *e2 = part_get(2);
    CHECK(e0 && e0->extended && !e0->fat32 && !e0->gpt && e0->type == 0x05,
          "S9 0x05 extended, not fat32");
    CHECK(e1 && e1->extended && !e1->fat32 && e1->type == 0x0F,
          "S9 0x0F extended, not fat32");
    CHECK(e2 && !e2->extended && e2->fat32 && e2->type == 0x0B,
          "S9 0x0B FAT32, not extended");

    if (g_fail) { printf("HOST GPT KAT: FAIL\n"); return 1; }
    printf("HOST GPT KAT: PASS\n");
    return 0;
}
