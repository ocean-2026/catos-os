#include "part.h"
#include "ata.h"
#include "kstring.h"
#include "serial_log.h"

/* P2: MBR partition-table parser over the multi-drive ATA layer, with a
 * GPT path (protective MBR -> GUID header -> entry array, CRC32 validated).
 *
 * Parse-failure convention matches the legacy MBR path: a drive that
 * cannot be read, has no valid signature, or fails a GPT/CRC check is
 * rejected silently (no entries recorded), exactly as the old MBR path
 * skipped an unreadable LBA 0.
 */

static part_t g_part[PART_MAX];
static int    g_npart = 0;
static int    g_scanned = 0;

#ifdef CATOS_HOST_TEST
/* Host KAT hook: reset the cached table between fixtures.  Compiled out of
 * the release kernel. */
void part_test_reset(void) { g_npart = 0; g_scanned = 0; }
#endif

static int is_fat32_type(uint8_t t) { return t == 0x0B || t == 0x0C; }
static int is_extended_type(uint8_t t) {
    return t == 0x05 || t == 0x0F || t == 0x85 || t == 0xC5;
}

static int pnum(const char *s, int *out) {
    int n = 0;
    if (!s || !*s) return -1;
    while (*s >= '0' && *s <= '9') { n = n * 10 + (*s - '0'); s++; }
    if (*s) return -1;
    *out = n;
    return 0;
}

/* ---- GPT helpers ----------------------------------------------------- */

/* Protective MBR partition type byte (UEFI Spec 5.2.2). */
#define GPT_MBR_PROTECTIVE 0xEEu

/* GPT header offsets (UEFI 5.3). */
#define GPT_HDR_SIG       0x00u
#define GPT_HDR_SIZE      0x0Cu
#define GPT_HDR_CRC       0x10u
#define GPT_HDR_BAK_LBA   0x20u
#define GPT_HDR_ENTRY_LBA 0x48u
#define GPT_HDR_N_ENTRY   0x50u
#define GPT_HDR_ENTRY_SZ  0x54u
#define GPT_HDR_ENTRY_CRC 0x58u

/* GPT partition entry offsets (UEFI 5.3.3). */
#define GPT_ENT_TYPE_GUID 0x00u
#define GPT_ENT_FIRST     0x20u
#define GPT_ENT_LAST      0x28u

#define GPT_ENTRY_SIZE     128u
#define GPT_MAX_ENTRIES   128u      /* UEFI spec maximum; PART_MAX caps what we keep */

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}
static uint64_t rd_le64(const uint8_t *p) {
    return (uint64_t)rd_le32(p) | ((uint64_t)rd_le32(p + 4) << 32);
}

/* IEEE 802.3 reflected CRC32, bitwise, no table.  State persists across
 * chunks: init 0xFFFFFFFF, feed every chunk, finish with ~crc.  Same
 * polynomial/init/xor-out as hive.c / png.c. */
static uint32_t crc32_feed(uint32_t crc, const uint8_t *p, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        crc ^= (uint32_t)p[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
    }
    return crc;
}

static int gpt_sig_ok(const uint8_t *h) {
    return h[0] == 'E' && h[1] == 'F' && h[2] == 'I' && h[3] == ' ' &&
           h[4] == 'P' && h[5] == 'A' && h[6] == 'R' && h[7] == 'T';
}

/* Validate the header CRC32: over the first header-size bytes, with the
 * CRC field (0x10..0x13) zeroed.  1 ok / 0 bad. */
static int gpt_header_ok(const uint8_t *h) {
    uint32_t hsize = rd_le32(h + GPT_HDR_SIZE);
    uint32_t crc_stored = rd_le32(h + GPT_HDR_CRC);
    if (hsize < 92 || hsize > 512) return 0;

    uint8_t tmp[512];
    memcpy(tmp, h, 512);
    tmp[GPT_HDR_CRC]     = 0;
    tmp[GPT_HDR_CRC + 1] = 0;
    tmp[GPT_HDR_CRC + 2] = 0;
    tmp[GPT_HDR_CRC + 3] = 0;
    uint32_t crc = crc32_feed(0xFFFFFFFFu, tmp, hsize);
    return (~crc) == crc_stored;
}

/* FAT32 / basic-data type GUID: EBD0A0A2-B9E5-4433-87C0-68B6B72699C7,
 * stored on disk in mixed-endian form. */
static const uint8_t gpt_basic_data[16] = {
    0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
    0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7
};

static int guid_eq(const uint8_t *a, const uint8_t *b) {
    for (int i = 0; i < 16; i++) if (a[i] != b[i]) return 0;
    return 1;
}

/* Parse one GPT disk.  `mbr` is the already-read LBA 0 (signature checked
 * by the caller) and carries the protective 0xEE entry.  Fills g_part.
 * Returns 1 if a GPT disk was processed, 0 if rejected (bad header / CRC
 * / entry array / unreadable), -1 if this was not a GPT disk. */
static int gpt_parse_drive(int d, const uint8_t *mbr) {
    int prot = -1;
    for (int e = 0; e < 4; e++) {
        if (mbr[446 + e * 16 + 4] == GPT_MBR_PROTECTIVE) { prot = e; break; }
    }
    if (prot < 0) return -1;

    uint8_t hdr[512];
    if (ata_read(d, 1, 1, hdr) != 0) { ser_write("part: gpt hdr read fail\n"); return 0; }
    if (!gpt_sig_ok(hdr)) { ser_write("part: gpt bad signature\n"); return 0; }

    /* Primary header first; fall back to the backup mirror when the primary
     * header fails CRC.  The backup LBA field comes from the (possibly
     * damaged) primary header; a bad backup mirror is rejected below. */
    const uint8_t *cur = hdr;
    uint8_t bhdr[512];
    if (!gpt_header_ok(hdr)) {
        uint64_t bak = rd_le64(hdr + GPT_HDR_BAK_LBA);
        if (bak == 0 || bak > 0xFFFFFFFFu ||
            ata_read(d, (uint32_t)bak, 1, bhdr) != 0 ||
            !gpt_sig_ok(bhdr) || !gpt_header_ok(bhdr)) {
            ser_write("part: gpt header CRC fail\n");
            return 0;
        }
        cur = bhdr;
    }

    uint64_t entry_lba  = rd_le64(cur + GPT_HDR_ENTRY_LBA);
    uint32_t n_entry    = rd_le32(cur + GPT_HDR_N_ENTRY);
    uint32_t entry_sz   = rd_le32(cur + GPT_HDR_ENTRY_SZ);
    uint32_t entry_crc  = rd_le32(cur + GPT_HDR_ENTRY_CRC);
    if (entry_lba == 0 || entry_lba > 0xFFFFFFFFu ||
        n_entry == 0 || n_entry > GPT_MAX_ENTRIES ||
        entry_sz != GPT_ENTRY_SIZE) {
        ser_write("part: gpt entry array params reject\n");
        return 0;
    }

    /* Entry-array CRC32 over n_entry * entry_sz bytes, read sector by
     * sector (the array is up to 32 sectors / 16 KiB, too large for the
     * 8 KiB kernel stack; one sector buffer at a time). */
    uint32_t total = n_entry * entry_sz;
    uint8_t sec[512];
    uint32_t off = 0;
    uint32_t secno = (uint32_t)entry_lba;
    uint32_t crc = 0xFFFFFFFFu;
    while (off < total) {
        if (ata_read(d, secno, 1, sec) != 0) { ser_write("part: gpt entry read fail\n"); return 0; }
        uint32_t n = (total - off < 512u) ? (total - off) : 512u;
        crc = crc32_feed(crc, sec, n);
        off += n;
        secno++;
    }
    if ((~crc) != entry_crc) { ser_write("part: gpt entry array CRC fail\n"); return 0; }

    /* Second pass: enumerate entries.  Empty type GUID slots are skipped. */
    uint32_t last_sec = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n_entry && g_npart < PART_MAX; i++) {
        uint32_t ent_off  = i * entry_sz;
        uint32_t ent_sec  = (uint32_t)entry_lba + ent_off / 512u;
        uint32_t ent_in   = ent_off % 512u;
        if (ent_sec != last_sec) {
            if (ata_read(d, ent_sec, 1, sec) != 0) return 0;
            last_sec = ent_sec;
        }
        const uint8_t *ent = sec + ent_in;

        int all_zero = 1;
        for (int k = 0; k < 16; k++) if (ent[GPT_ENT_TYPE_GUID + k]) { all_zero = 0; break; }
        if (all_zero) continue;

        uint64_t first = rd_le64(ent + GPT_ENT_FIRST);
        uint64_t last  = rd_le64(ent + GPT_ENT_LAST);
        if (last < first) continue;
        if (first > 0xFFFFFFFFu || last > 0xFFFFFFFFu) continue;  /* 32-bit LBA width */

        part_t *p = &g_part[g_npart];
        p->drive    = (uint8_t)d;
        p->entry    = (uint8_t)i;
        p->type     = 0;
        p->active   = 0;
        p->start    = (uint32_t)first;
        p->size     = (uint32_t)(last - first + 1u);
        p->extended = 0;
        p->gpt      = 1;
        memcpy(p->type_guid, ent + GPT_ENT_TYPE_GUID, 16);
        p->fat32    = guid_eq(ent + GPT_ENT_TYPE_GUID, gpt_basic_data) ? 1 : 0;
        g_npart++;
    }
    return 1;
}

int part_scan(void) {
    if (g_scanned) return g_npart;
    g_npart = 0;

    int nd = ata_drive_count();
    uint8_t mbr[512];
    for (int d = 0; d < nd && g_npart < PART_MAX; d++) {
        if (ata_read(d, 0, 1, mbr) != 0) continue;
        if (!(mbr[510] == 0x55 && mbr[511] == 0xAA)) continue;  /* no MBR */

        /* Protective MBR -> GPT path; the legacy four-entry parse below only
         * runs on a plain MBR disk. */
        int prot = 0;
        for (int e = 0; e < 4; e++) {
            if (mbr[446 + e * 16 + 4] == GPT_MBR_PROTECTIVE) { prot = 1; break; }
        }
        if (prot) {
            gpt_parse_drive(d, mbr);
            continue;
        }

        for (int e = 0; e < 4 && g_npart < PART_MAX; e++) {
            const uint8_t *en = mbr + 446 + e * 16;
            uint8_t type = en[4];
            if (type == 0x00) continue;
            uint32_t start = (uint32_t)en[8]
                           | ((uint32_t)en[9] << 8)
                           | ((uint32_t)en[10] << 16)
                           | ((uint32_t)en[11] << 24);
            uint32_t size = (uint32_t)en[12]
                          | ((uint32_t)en[13] << 8)
                          | ((uint32_t)en[14] << 16)
                          | ((uint32_t)en[15] << 24);
            if (size == 0) continue;
            part_t *p = &g_part[g_npart];
            p->drive   = (uint8_t)d;
            p->entry   = (uint8_t)e;
            p->type    = type;
            p->active  = en[0];
            p->start   = start;
            p->size    = size;
            p->fat32   = is_fat32_type(type);
            p->extended = is_extended_type(type);
            p->gpt     = 0;
            memset(p->type_guid, 0, 16);
            g_npart++;
        }
    }
    g_scanned = 1;
    return g_npart;
}

int part_count(void) { return g_scanned ? g_npart : part_scan(); }

const part_t *part_get(int i) {
    if (i < 0 || i >= g_npart) return 0;
    return &g_part[i];
}

int part_lookup(const char *spec) {
    if (!spec || !*spec) return -1;
    /* hd<d>p<e> form */
    if (spec[0] == 'h' && spec[1] == 'd') {
        int di = 2;
        int drive = 0;
        while (spec[di] >= '0' && spec[di] <= '9') {
            drive = drive * 10 + (spec[di] - '0'); di++;
        }
        if (spec[di] != 'p') return -1;
        di++;
        int entry = 0;
        while (spec[di] >= '0' && spec[di] <= '9') {
            entry = entry * 10 + (spec[di] - '0'); di++;
        }
        if (spec[di] || entry < 1 || entry > 4) return -1;
        for (int i = 0; i < g_npart; i++) {
            if (g_part[i].drive == (uint8_t)drive &&
                g_part[i].entry == (uint8_t)(entry - 1)) return i;
        }
        return -1;
    }
    /* plain number: entry on drive 0, 1-based */
    int entry;
    if (pnum(spec, &entry) != 0 || entry < 1 || entry > 4) return -1;
    for (int i = 0; i < g_npart; i++) {
        if (g_part[i].drive == 0 &&
            g_part[i].entry == (uint8_t)(entry - 1)) return i;
    }
    return -1;
}

void part_devname(const part_t *p, char *buf, int bufsz) {
    if (!buf || bufsz < 12) return;
    int o = 0;
    buf[o++] = 'h'; buf[o++] = 'd';
    buf[o++] = (char)('0' + p->drive);
    buf[o++] = 'p';
    int e = p->entry + 1;
    if (e >= 10) buf[o++] = (char)('0' + e / 10);
    buf[o++] = (char)('0' + (e % 10));
    buf[o] = 0;
}
