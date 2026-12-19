#include "fat.h"
#include "bootscan.h"    /* v2.91: boot-chosen root volume */
#include "boot_mode.h"   /* T-32 预览只读判定 */
#include "ro_mode.h"      /* T-31/T-32 只读会话闸门 */
#include "rtc.h"
#include "ata.h"
#include "io.h"
#include "vga.h"        /* boot-time fsck notice */
#include "hw.h"
#include "kvheap.h"
#include "serial_log.h"

/* ---------- fixed layout constants ---------- */
#define PART_START    1u        /* partition starts right after the MBR */
#define RESERVED      32u
#define NUM_FATS      2u
#define ROOT_CLUS     2u
#define DENT_SIZE     32

/* ---------- tiny freestanding helpers ---------- */
static void memz(void *d, int n) {
    unsigned char *p = (unsigned char *)d;
    while (n--) *p++ = 0;
}
static void memcpy_(void *d, const void *s, int n) {
    unsigned char *dp = (unsigned char *)d;
    const unsigned char *sp = (const unsigned char *)s;
    while (n--) *dp++ = *sp++;
}
static int slen_(const char *s) { int n = 0; while (s[n]) n++; return n; }
static char upper_(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static char lower_(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

/* ---------- on-disk directory entry ---------- */
struct __attribute__((packed)) dent {
    uint8_t  name[11];
    uint8_t  attr;
    uint8_t  ntres;
    uint8_t  crt_tenth;
    uint16_t crt_time;
    uint16_t crt_date;
    uint16_t acc_date;
    uint16_t clus_hi;
    uint16_t wrt_time;
    uint16_t wrt_date;
    uint16_t clus_lo;
    uint32_t size;
};

/* ---------- volume state (geometry is dynamic) ----------
 * P2: geometry lives in a per-volume slot; the FAT cache and the
 * write journal are shared and belong to the ACTIVE volume.  Switching
 * volumes (fat_activate) reloads that volume's FAT #1 from disk. */
typedef struct {
    uint8_t  d_drive;
    uint32_t d_start;        /* partition LBA */
    uint32_t d_fatsz;       /* sectors per FAT */
    uint32_t d_data;        /* LBA of cluster 2 */
    uint32_t d_root;        /* root directory cluster */
    uint32_t d_next;        /* allocation hint */
    uint32_t d_vcl;         /* usable clusters */
    uint32_t d_maxc;        /* FAT entries capacity */
    uint32_t d_vtot;        /* drive sectors (IDENTIFY) */
    uint32_t d_spc;         /* sectors per cluster */
    uint8_t  d_present;
} fat_vol_t;

static fat_vol_t g_vol[FAT_VOL_MAX];
static int       g_active = 0;
static fat_vol_t *V(void) { return &g_vol[g_active]; }

#define part_start   (V()->d_start)
#define fat_sz       (V()->d_fatsz)
#define data_start   (V()->d_data)
#define root_clus    (V()->d_root)
#define next_free    (V()->d_next)
#define vol_clusters (V()->d_vcl)
#define max_clus     (V()->d_maxc)
#define vol_total    (V()->d_vtot)
#define spc          (V()->d_spc)
#define cur_drive    (V()->d_drive)

static uint8_t  fat_cache[FAT_CACHE_MAX];   /* whole FAT #1 cached */
/* #48 deep fix (v2.5.4): per-entry FAT write journal.  fat_flush() used to
 * rewrite whole FAT sectors from the in-memory cache, silently wiping
 * host-side injected FAT entries that share a sector with kernel-modified
 * entries; the boot-time builtin installer then legitimately re-allocated
 * those clusters and overwrote the injected file.  Every fat_set() that
 * actually changes an entry now records it in fat_journal[]; fat_flush()
 * re-reads the affected sectors from disk and patches only the journaled
 * entries (read-modify-write), leaving entries the kernel never touched
 * byte-identical.  Also removes the 8 MiB-per-flush full-FAT rewrite. */
#define FAT_JOURNAL_MAX 4096
static uint32_t fat_journal[FAT_JOURNAL_MAX];         /* modified entries */
static uint8_t  fat_jsec[(FAT_CACHE_MAX / 512) / 8];  /* dirty sector map */
static int      fat_journal_n   = 0;
static int      fat_journal_ovf = 0;

/* one-slot data cluster cache: a repeated read of the same cluster skips the
 * IDE PIO round-trip.  Read-only snapshot, invalidated on any cluster write
 * and on volume switch.  BSS, one cluster sized, shared by all tasks. */
static uint32_t cc_clus = 0;
static uint8_t  cc_buf[FAT_CLUSTER_SZ_MAX];
static int      cc_valid = 0;

static uint32_t clus_lba(uint32_t c) { return data_start + (c - 2) * spc; }
/* v2.34 (#118): valid cluster numbers end at vol_clusters+1.  max_clus
 * is the FAT *table* capacity and on small volumes can be ~2x larger
 * than the data area -- allocating past the data end corrupts the
 * volume tail (and made df report free > total). */
static uint32_t clus_hi(void) { return vol_clusters + 2; }

uint32_t fat_cluster_size(void) { return spc * 512; }

/* Public cluster -> data LBA.  Returns 0 for clusters outside the data
 * area, so callers can refuse to write a bogus sector. */
uint32_t fat_cluster_lba(uint32_t c) {
    if (c < 2 || c >= clus_hi()) return 0;
    return clus_lba(c);
}

/* v2.34: df support */
uint32_t fat_total_clusters(void) { return vol_clusters; }
uint32_t fat_free_clusters(void) {
    uint32_t n = 0;
    for (uint32_t c = 3; c < clus_hi(); c++)
        if (fat_get(c) == 0) n++;
    return n;
}
uint32_t fat_disk_sectors(void) { return vol_total; }

/* ---------- FAT access ---------- */
uint32_t fat_get(uint32_t c) {
    if (c < 2 || c >= max_clus) return FAT_EOC;
    uint32_t off = c * 4;
    uint32_t v = (uint32_t)fat_cache[off]
               | ((uint32_t)fat_cache[off + 1] << 8)
               | ((uint32_t)fat_cache[off + 2] << 16)
               | ((uint32_t)fat_cache[off + 3] << 24);
    return v & 0x0FFFFFFF;
}

static void fat_set(uint32_t c, uint32_t v) {
    if (c < 2 || c >= max_clus) return;
    uint32_t off = c * 4;
    uint32_t old = (uint32_t)fat_cache[off]
                 | ((uint32_t)fat_cache[off + 1] << 8)
                 | ((uint32_t)fat_cache[off + 2] << 16)
                 | ((uint32_t)fat_cache[off + 3] << 24);
    if ((old & 0x0FFFFFFF) == (v & 0x0FFFFFFF)) return;   /* no change */
    fat_cache[off]     = (uint8_t)(v & 0xFF);
    fat_cache[off + 1] = (uint8_t)((v >> 8) & 0xFF);
    fat_cache[off + 2] = (uint8_t)((v >> 16) & 0xFF);
    fat_cache[off + 3] = (uint8_t)((v >> 24) & 0x0F);
    if (fat_journal_n < FAT_JOURNAL_MAX) {
        fat_journal[fat_journal_n++] = c;
        fat_jsec[c >> 10] |= (uint8_t)(1 << ((c >> 7) & 7));
    } else {
        fat_journal_ovf = 1;                 /* degrade to full rewrite */
    }
}

static void write_fat_region(uint32_t start) {
    uint32_t done = 0;
    while (done < fat_sz) {
        uint32_t n = fat_sz - done;
        if (n > 128) n = 128;
        ata_write(cur_drive, start + done, (uint8_t)n, fat_cache + done * 512);
        done += n;
    }
}

static int read_fat_region(void) {
    uint32_t done = 0;
    while (done < fat_sz) {
        uint32_t n = fat_sz - done;
        if (n > 128) n = 128;
        if (ata_read(cur_drive, part_start + RESERVED + done, (uint8_t)n,
                             fat_cache + done * 512) != 0) return -1;
        done += n;
    }
    /* cache now matches disk: nothing is dirty */
    fat_journal_n = 0;
    fat_journal_ovf = 0;
    memz(fat_jsec, sizeof(fat_jsec));
    return 0;
}

/* rewrite the FSInfo sector (free count + next-free hint).  It used to
 * be written once at mkfs and went permanently stale; Windows/Linux
 * mounters then suggest chkdsk. */
static void fsinfo_update(void) {
    uint8_t sec[512];
    memz(sec, sizeof(sec));
    sec[0] = 0x52; sec[1] = 0x52; sec[2] = 0x61; sec[3] = 0x41;   /* RRaA */
    sec[0x1E4] = 0x72; sec[0x1E5] = 0x72; sec[0x1E6] = 0x41; sec[0x1E7] = 0x61;   /* "rrAa" */
    uint32_t free = 0;
    for (uint32_t c = 2; c < clus_hi(); c++)
        if (fat_get(c) == 0) free++;
    sec[0x1E8] = (uint8_t)(free & 0xFF);
    sec[0x1E9] = (uint8_t)((free >> 8) & 0xFF);
    sec[0x1EA] = (uint8_t)((free >> 16) & 0xFF);
    sec[0x1EB] = (uint8_t)((free >> 24) & 0xFF);
    uint32_t nf = (next_free >= 3 && next_free < clus_hi()) ? next_free : 3;
    sec[0x1EC] = (uint8_t)(nf & 0xFF);
    sec[0x1ED] = (uint8_t)((nf >> 8) & 0xFF);
    sec[0x1EE] = (uint8_t)((nf >> 16) & 0xFF);
    sec[0x1EF] = (uint8_t)((nf >> 24) & 0xFF);
    sec[0x1FC] = 0x00; sec[0x1FD] = 0x00; sec[0x1FE] = 0x55; sec[0x1FF] = 0xAA;
    ata_write(cur_drive, part_start + 1, 1, sec);
}

/* patch one sector of one FAT with the journaled entries (RMW).  Returns
 * 0 ok / -1 read or write failure (journal is kept for a retry). */
static int fat_flush_sector(uint32_t fatbase, uint32_t sec) {
    uint8_t disk[512];
    if (ata_read(cur_drive, fatbase + sec, 1, disk) != 0) return -1;
    for (int j = 0; j < fat_journal_n; j++) {
        uint32_t c = fat_journal[j];
        if ((c >> 7) != sec) continue;
        uint32_t off = (c & 127) * 4;
        disk[off]     = fat_cache[c * 4];
        disk[off + 1] = fat_cache[c * 4 + 1];
        disk[off + 2] = fat_cache[c * 4 + 2];
        disk[off + 3] = fat_cache[c * 4 + 3];
    }
    return ata_write(cur_drive, fatbase + sec, 1, disk);
}

static void fat_flush(void) {
    if (fat_journal_ovf) {
        /* journal overflow (not expected: 4096 entries per write op):
         * fall back to the old full rewrite - safe, just slower. */
        write_fat_region(part_start + RESERVED);           /* FAT #1 */
        write_fat_region(part_start + RESERVED + fat_sz);  /* FAT #2 */
    } else if (fat_journal_n > 0) {
        for (uint32_t sec = 0; sec < fat_sz; sec++) {
            if (!(fat_jsec[sec >> 3] & (uint8_t)(1 << (sec & 7)))) continue;
            if (fat_flush_sector(part_start + RESERVED, sec) != 0) return;      /* retry later */
            if (fat_flush_sector(part_start + RESERVED + fat_sz, sec) != 0) return;
        }
    }
    fat_journal_n = 0;
    fat_journal_ovf = 0;
    memz(fat_jsec, sizeof(fat_jsec));
    fsinfo_update();
}

/* ---------- metadata undo WAL (crash consistency, item c) ----------
 *
 * One fixed reserved sector holds a single commit record for the most
 * recent directory-entry commit.  Only metadata (one 32-byte dirent) is
 * journaled; file data is never copied into the log.
 *
 * Record layout (512 bytes, all little-endian):
 *   0   magic   0x474C5743 ('CWLG')
 *   4   seq     monotonic commit sequence
 *   8   state   0=empty 1=pending 2=committed
 *   12  parent  parent directory cluster
 *   16  dclus   directory cluster holding the slot
 *   20  slot    slot index inside dclus
 *   24  old[32] pre-commit dirent (rollback image)
 *   56  new[32] post-commit dirent
 *   88  cksum   byte sum of bytes 0..87
 *
 * Protocol:
 *   1. before the dirent sector is overwritten: write state=pending with
 *      both old and new images, flush;
 *   2. write the committed dirent sector, flush;
 *   3. clear the record (state=empty).
 * A crash between 1 and 2 leaves state=pending; mount recovery restores the
 * old image.  A crash after 2 either left the committed dirent or tore the
 * sector, and the pending image is no longer needed, so the record is
 * cleared on next mount.
 *
 * The journal sector lives in the reserved region (LBA part_start+30),
 * away from DBR / FSInfo / DBR-backup / FATs / data area.  Every WAL ATA
 * failure is soft: the write path proceeds rather than aborting a save. */
#define WAL_MAGIC      0x474C5743u
#define WAL_STATE_EMPTY      0u
#define WAL_STATE_PENDING    1u
#define WAL_STATE_COMMITTED  2u
#define WAL_LBA_OFF         30u
#define WAL_REC_OLD          24
#define WAL_REC_NEW          56
#define WAL_REC_CKSUM        88

static uint32_t wal_cksum(const uint8_t *r) {
    uint32_t s = 0;
    for (int i = 0; i < WAL_REC_CKSUM; i++) s += r[i];
    return s;
}

static int wal_write_raw(const uint8_t *rec) {
    if (ata_write(cur_drive, part_start + WAL_LBA_OFF, 1, rec) != 0)
        return -1;
    return 0;   /* ata_write already issues CMD_FLUSH */
}

static void wal_clear(void) {
    uint8_t rec[512];
    memz(rec, sizeof(rec));
    wal_write_raw(rec);
}

/* Stage a pending record before the dirent commit.  Soft-fails: returns 0
 * even when the log could not be written (the save still proceeds). */
static void wal_pending(uint32_t parent, uint32_t dclus, uint32_t slot,
                        const uint8_t *oldb, const uint8_t *newb) {
    uint8_t rec[512];
    memz(rec, sizeof(rec));
    rec[0] = (uint8_t)(WAL_MAGIC & 0xFF);
    rec[1] = (uint8_t)((WAL_MAGIC >> 8) & 0xFF);
    rec[2] = (uint8_t)((WAL_MAGIC >> 16) & 0xFF);
    rec[3] = (uint8_t)((WAL_MAGIC >> 24) & 0xFF);
    rec[8] = (uint8_t)WAL_STATE_PENDING;
    rec[12] = (uint8_t)(parent & 0xFF);
    rec[13] = (uint8_t)((parent >> 8) & 0xFF);
    rec[14] = (uint8_t)((parent >> 16) & 0xFF);
    rec[15] = (uint8_t)((parent >> 24) & 0xFF);
    rec[16] = (uint8_t)(dclus & 0xFF);
    rec[17] = (uint8_t)((dclus >> 8) & 0xFF);
    rec[18] = (uint8_t)((dclus >> 16) & 0xFF);
    rec[19] = (uint8_t)((dclus >> 24) & 0xFF);
    rec[20] = (uint8_t)(slot & 0xFF);
    rec[21] = (uint8_t)((slot >> 8) & 0xFF);
    rec[22] = (uint8_t)((slot >> 16) & 0xFF);
    rec[23] = (uint8_t)((slot >> 24) & 0xFF);
    memcpy_(rec + WAL_REC_OLD, oldb, 32);
    memcpy_(rec + WAL_REC_NEW, newb, 32);
    uint32_t cs = wal_cksum(rec);
    rec[WAL_REC_CKSUM]      = (uint8_t)(cs & 0xFF);
    rec[WAL_REC_CKSUM + 1]  = (uint8_t)((cs >> 8) & 0xFF);
    rec[WAL_REC_CKSUM + 2]  = (uint8_t)((cs >> 16) & 0xFF);
    rec[WAL_REC_CKSUM + 3]  = (uint8_t)((cs >> 24) & 0xFF);
    wal_write_raw(rec);
}

/* Mount-time convergence: replay a pending record (roll back the torn
 * dirent), then clear the log.  Runs after the FAT mirror is repaired. */
static void wal_recover(void) {
    uint8_t rec[512];
    memz(rec, sizeof(rec));
    if (ata_read(cur_drive, part_start + WAL_LBA_OFF, 1, rec) != 0) return;
    uint32_t magic = (uint32_t)rec[0] | ((uint32_t)rec[1] << 8)
                   | ((uint32_t)rec[2] << 16) | ((uint32_t)rec[3] << 24);
    if (magic != WAL_MAGIC) return;                 /* empty / never used */
    uint32_t state = rec[8];
    uint32_t cs = (uint32_t)rec[WAL_REC_CKSUM]
                | ((uint32_t)rec[WAL_REC_CKSUM + 1] << 8)
                | ((uint32_t)rec[WAL_REC_CKSUM + 2] << 16)
                | ((uint32_t)rec[WAL_REC_CKSUM + 3] << 24);
    if (wal_cksum(rec) != cs) {                      /* corrupt log: drop it */
        wal_clear();
        return;
    }
    if (state == WAL_STATE_PENDING) {
        uint32_t dclus = (uint32_t)rec[16] | ((uint32_t)rec[17] << 8)
                       | ((uint32_t)rec[18] << 16) | ((uint32_t)rec[19] << 24);
        uint32_t slot  = (uint32_t)rec[20] | ((uint32_t)rec[21] << 8)
                       | ((uint32_t)rec[22] << 16) | ((uint32_t)rec[23] << 24);
        static uint8_t dbuf[FAT_CLUSTER_SZ_MAX];
        if (dclus >= 2 && dclus < clus_hi() &&
            fat_read_cluster(dclus, dbuf) == 0) {
            memcpy_(dbuf + slot * DENT_SIZE, rec + WAL_REC_OLD, 32);
            fat_write_cluster(dclus, dbuf);
        }
#ifdef CATOS_CRASH_INJECT
        ser_write("WAL:recovered pending dirent\n");
#endif
    }
    wal_clear();
}


uint32_t fat_alloc(void) {
    /* #48 deep fix: verify the candidate is really free ON DISK before
     * committing.  When the in-memory FAT cache is stale (a file was
     * injected host-side while the kernel was running), fat_get() sees 0
     * for an entry the host already allocated; allocating it would then
     * silently overwrite the injected file.  One ATA read of the entry's
     * sector tells the truth; on mismatch the cache is synced to disk and
     * the scan moves on. */
    uint32_t start = (next_free >= 3 && next_free < clus_hi()) ? next_free : 3;
    uint32_t c = start;
    for (int pass = 0; pass < 2; pass++) {
        for (; c < clus_hi(); c++) {
            if (fat_get(c) != 0) continue;
            uint8_t sec[512];
            if (ata_read(cur_drive, part_start + RESERVED + (c >> 7), 1, sec) != 0)
                break;                                  /* ATA trouble: stop allocating */
            uint32_t off = (c & 127) * 4;
            uint32_t dv = (uint32_t)sec[off]
                        | ((uint32_t)sec[off + 1] << 8)
                        | ((uint32_t)sec[off + 2] << 16)
                        | ((uint32_t)sec[off + 3] << 24);
            if ((dv & 0x0FFFFFFF) != 0) {               /* cache stale: host wrote it */
                fat_set(c, dv & 0x0FFFFFFF);            /* sync cache <- disk */
                continue;
            }
            fat_set(c, FAT_EOC); next_free = c + 1; return c;
        }
        c = 3;                                          /* wrap around */
    }
    return 0;                                  /* disk full */
}

void fat_free_chain(uint32_t clus) {
    uint32_t c = clus;
    while (c >= 2 && c < clus_hi() && fat_get(c) != FAT_EOC) {
        uint32_t n = fat_get(c);
        fat_set(c, 0);
        c = n;
    }
    if (c >= 2 && c < clus_hi()) fat_set(c, 0);
    fat_flush();
}

int fat_read_cluster(uint32_t clus, uint8_t *out) {
    if (clus < 2) return -1;
    uint32_t csz = (uint32_t)spc * 512;
    if (cc_valid && clus == cc_clus) {
        memcpy_(out, cc_buf, (int)csz);
        return 0;
    }
    if (ata_read(cur_drive, clus_lba(clus), (uint8_t)spc, cc_buf) != 0) return -1;
    cc_clus = clus;
    cc_valid = 1;
    memcpy_(out, cc_buf, (int)csz);
    return 0;
}

int fat_write_cluster(uint32_t clus, const uint8_t *buf) {
    if (clus < 2) return -1;
    cc_valid = 0;   /* stale snapshot must not survive a write */
    return ata_write(cur_drive, clus_lba(clus), (uint8_t)spc, buf);
}

/* ---------- names ---------- */
void fat_name83(const char *name, uint8_t out[11]) {
    for (int i = 0; i < 11; i++) out[i] = ' ';
    const char *dot = 0;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p;
    int nlen = dot ? (int)(dot - name) : slen_(name);
    if (nlen > 8) nlen = 8;
    for (int i = 0; i < nlen; i++) out[i] = (uint8_t)upper_(name[i]);
    if (dot) {
        const char *e = dot + 1;
        int el = slen_(e);
        if (el > 3) el = 3;
        for (int i = 0; i < el; i++) out[8 + i] = (uint8_t)upper_(e[i]);
    }
}

void fat_name_show(const uint8_t *n83, char *out) {
    int o = 0;
    for (int i = 0; i < 8 && n83[i] != ' '; i++) {
        uint8_t ch = n83[i];
        /* FAT spec: a 0x05 first byte stores a real 0xE5 character (the
         * 0xE5 marker is reserved for deleted entries, so a genuine 0xE5
         * on disk is escaped as 0x05 and must be mapped back for display). */
        if (i == 0 && ch == 0x05) ch = 0xE5;
        out[o++] = lower_(ch);
    }
    int ext = 0;
    for (int i = 8; i < 11 && n83[i] != ' '; i++) {
        if (!ext) { out[o++] = '.'; ext = 1; }
        out[o++] = lower_(n83[i]);
    }
    out[o] = 0;
}

/* v2.48: FAT/VFAT forbidden-character check.  Control codes and the eight
 * reserved punctuation marks may not appear in a directory entry name;
 * trailing spaces and dots are stripped by every FAT implementation and
 * must never reach disk.  Returns 1 = illegal. */
int fat_name_illegal(const char *name) {
    if (!name || !*name) return 1;
    int n = 0;
    for (const char *p = name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32) return 1;
        if (c == '"' || c == '*' || c == '/' || c == ':' || c == '<'
            || c == '>' || c == '?' || c == '\\' || c == '|') return 1;
        n++;
    }
    if (name[n - 1] == ' ' || name[n - 1] == '.') return 1;
    return 0;
}

/* ---------- v2.55: name sanity ------------------------------------ */
static int fat_reserved83(uint8_t c) {
    return c == '"' || c == '*' || c == '/' || c == ':' || c == '<'
        || c == '>' || c == '?' || c == '\\' || c == '|';
}

int fat_83_sane(const uint8_t n83[11]) {
    int used = 0;
    for (int i = 0; i < 11; i++) {
        uint8_t b = n83[i];
        if (b == ' ') continue;                 /* space padding */
        if (i == 0 && b == 0x05) continue;      /* legal 0xE5 escape */
        if (b == 0x00) return 0;               /* NUL inside the name */
        if (b < 0x20) return 0;                 /* control code */
        if (b > 0x7E) return 0;                 /* 8.3 is ASCII only */
        if (fat_reserved83(b)) return 0;
        used++;
    }
    return used > 0;
}

static int fat_lfn_str_sane(const char *s) {
    if (!s || !*s) return 1;                    /* no LFN attached: fine */
    for (const char *p = s; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c < 0x20 || c == 0x7F) return 0;
        if (fat_reserved83(c)) return 0;
        /* >=0x80 UTF-8 continuation/lead bytes are allowed in LFNs. */
    }
    return 1;
}

int fat_name_sane(const char *short83, const char *lfn) {
    if (!short83 || !*short83) return 0;
    for (const char *p = short83; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c < 0x20 || c > 0x7E || fat_reserved83(c)) return 0;
    }
    return fat_lfn_str_sane(lfn);
}

/* v2.48: NT reserved (lcase) byte for a lossless 8.3 entry.  0x10 marks a
 * lower-case base, 0x08 a lower-case extension; mixed-case or all-upper
 * leaves the bits clear, per the FAT specification.  LFN aliases are
 * uppercase, so their short entry always gets ntres = 0. */
static uint8_t ntres_from_name(const char *name) {
    uint8_t nt = 0;
    const char *dot = 0;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p;
    int bl = 0, bu = 0;
    for (const char *p = dot ? name : name; *p && p != dot; p++) {
        if (*p >= 'a' && *p <= 'z') bl = 1;
        else if (*p >= 'A' && *p <= 'Z') bu = 1;
    }
    if (bl && !bu) nt |= 0x10;
    if (dot) {
        int el = 0, eu = 0;
        for (const char *p = dot + 1; *p; p++) {
            if (*p >= 'a' && *p <= 'z') el = 1;
            else if (*p >= 'A' && *p <= 'Z') eu = 1;
        }
        if (el && !eu) nt |= 0x08;
    }
    return nt;
}

static int fat_mkdir_nt(uint32_t parent, const uint8_t *name83, uint8_t ntres);
static int fat_mkfile_nt(uint32_t parent, const uint8_t *name83, uint8_t ntres);

static int name83_eq(const uint8_t *a, const uint8_t *b) {
    for (int i = 0; i < 11; i++) if (a[i] != b[i]) return 0;
    return 1;
}

/* is this an 8.3 "." or ".." name? */
static int name83_dot(const uint8_t *n83, int *is_dotdot) {
    if (n83[0] == '.') {
        if (n83[1] == ' ') { *is_dotdot = 0; return 1; }
        if (n83[1] == '.' && n83[2] == ' ') { *is_dotdot = 1; return 1; }
    }
    return 0;
}

/* ---------- directory walking ---------- */
static int dir_walk(uint32_t dirclus,
                    int (*cb)(struct dent *, void *), void *arg) {
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    uint32_t c = dirclus;
    int per = (int)(spc * 512 / DENT_SIZE);
    while (c >= 2 && c < clus_hi()) {
        if (fat_read_cluster(c, buf) != 0) return 1;
        for (int i = 0; i < per; i++) {
            struct dent *e = (struct dent *)(buf + i * DENT_SIZE);
            if (e->name[0] == 0x00) return 1;      /* end of directory */
            if (e->name[0] == 0xE5) continue;      /* deleted */
            if (e->attr == 0x0F) continue;         /* LFN entry */
            if (e->attr & 0x08) continue;          /* volume label */
            if (cb(e, arg) == 0) return 0;
        }
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
    return 1;
}

struct find_arg { const uint8_t *n83; fat_dirent_t *out; int found; };

static int find_cb(struct dent *e, void *p) {
    struct find_arg *a = (struct find_arg *)p;
    if (name83_eq(e->name, a->n83)) {
        a->out->attr = e->attr;
        a->out->cluster = ((uint32_t)e->clus_hi << 16) | e->clus_lo;
        a->out->size = e->size;
        a->found = 1;
        return 0;                                  /* stop */
    }
    return 1;
}

int fat_lookup(uint32_t dirclus, const uint8_t *name83, fat_dirent_t *out) {
    int dotdot;
    if (name83_dot(name83, &dotdot)) {
        struct find_arg a;
        a.n83 = name83; a.out = out; a.found = 0;
        dir_walk(dirclus, find_cb, &a);
        if (!a.found && out) {
            out->attr = FAT_ATTR_DIR;
            out->cluster = dirclus;
            out->size = 0;
        }
        return 0;
    }
    struct find_arg a;
    a.n83 = name83; a.out = out; a.found = 0;
    dir_walk(dirclus, find_cb, &a);
    return a.found ? 0 : -1;
}

/* write a raw entry into dir at the first free slot (0x00 or 0xE5);
 * extends the directory with a new cluster if needed. */
static int dir_write_dent(uint32_t dirclus, const struct dent *nd) {
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    uint32_t c = dirclus, last = 0;
    int per = (int)(spc * 512 / DENT_SIZE);
    while (c >= 2 && c < clus_hi()) {
        last = c;
        if (fat_read_cluster(c, buf) != 0) return -1;
        for (int i = 0; i < per; i++) {
            struct dent *e = (struct dent *)(buf + i * DENT_SIZE);
            if (e->name[0] == 0x00 || e->name[0] == 0xE5) {
                memcpy_(e, nd, DENT_SIZE);
                return fat_write_cluster(c, buf);
            }
        }
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
    /* extend directory */
    uint32_t nc = fat_alloc();
    if (!nc) return -1;
    if (last) fat_set(last, nc);               /* flush deferred to caller */
    memz(buf, sizeof(buf));
    memcpy_(buf, nd, DENT_SIZE);
    if (fat_write_cluster(nc, buf) != 0) return -1;
    return 0;
}

/* FAT date/time from the RTC (files used to be stamped 1980-00-00) */
static void fat_stamp(uint16_t *dt, uint16_t *tm) {
    rtc_time_t t;
    rtc_read(&t);
    uint32_t y = t.year - 1980;
    if (y > 127) y = 0;
    *dt = (uint16_t)((y << 9) | ((t.month & 0xF) << 5) | (t.day & 0x1F));
    *tm = (uint16_t)(((t.hour & 0x1F) << 11) | ((t.minute & 0x3F) << 5)
                     | ((t.second / 2) & 0x1F));
}

static void dent_init(struct dent *d, const uint8_t *name83,
                      uint8_t attr, uint32_t clus, uint32_t size,
                      uint8_t ntres) {
    memz(d, sizeof(*d));
    memcpy_(d->name, name83, 11);
    d->attr = attr;
    d->ntres = ntres;
    d->clus_lo = (uint16_t)(clus & 0xFFFF);
    d->clus_hi = (uint16_t)(clus >> 16);
    d->size = size;
    fat_stamp(&d->crt_date, &d->crt_time);
    d->acc_date = d->crt_date;
    d->wrt_date = d->crt_date;
    d->wrt_time = d->crt_time;
}

/* ====================================================================
 * v2.18 VFAT long file names (LFN)
 *
 * Read side: LFN directory entries (attr 0x0F) directly precede their
 * short-name entry; each carries 13 UCS-2 characters plus a checksum
 * of the short name.  Write side: names that do not survive the 8.3
 * conversion without loss (stem >8, ext >3, multiple dots, non-ASCII)
 * get a unique "BODY~N.EXT" alias plus a run of LFN entries.
 * Lossless names (banner.sh, README.TXT, ...) stay plain 8.3, so the
 * on-disk layout of everything created before v2.18 is untouched.
 * ==================================================================== */

#define LFN_MAX_CHARS  240

static uint8_t lfn_checksum(const uint8_t *n83) {
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++)
        sum = (uint8_t)(((sum & 1) ? 0x80u : 0u) + (sum >> 1) + n83[i]);
    return sum;
}

/* UTF-8 -> UTF-16 (BMP only; 4-byte sequences become '?').  Returns
 * the number of units written. */
static int utf8_to_u16(const char *s, uint16_t *out, int maxn) {
    int n = 0;
    while (*s && n < maxn) {
        unsigned char c = (unsigned char)*s++;
        if (c < 0x80) { out[n++] = c; }
        else if ((c & 0xE0) == 0xC0 && (*s & 0xC0) == 0x80) {
            out[n++] = (uint16_t)(((c & 0x1F) << 6) | (*s++ & 0x3F));
        } else if ((c & 0xF0) == 0xE0 && (s[0] & 0xC0) == 0x80
                                        && (s[1] & 0xC0) == 0x80) {
            out[n++] = (uint16_t)(((c & 0x0F) << 12) | ((s[0] & 0x3F) << 6)
                                  | (s[1] & 0x3F));
            s += 2;
        } else {
            out[n++] = '?';
        }
    }
    return n;
}

static uint16_t u16_fold(uint16_t u) {
    if (u >= 'a' && u <= 'z') return (uint16_t)(u - 32);
    return u;
}

/* case-insensitive compare of an UTF-8 name against the collected
 * UCS-2 long name (truncated at the 0x0000 terminator) */
static int name_ieq_u16(const char *name, const uint16_t *u, int ulen) {
    uint16_t want[LFN_MAX_CHARS];
    int wn = utf8_to_u16(name, want, LFN_MAX_CHARS);
    /* strip 0xFFFF padding / stop at terminator */
    int eff = 0;
    while (eff < ulen && u[eff] != 0x0000 && u[eff] != 0xFFFF) eff++;
    if (eff != wn) return 0;
    for (int i = 0; i < eff; i++)
        if (u16_fold(u[i]) != u16_fold(want[i])) return 0;
    return 1;
}

/* does the component survive fat_name83() without information loss?
 * (length/charset only -- case folding is fine, display lowercases) */
static int name_lossless83(const char *name) {
    int body = 0, ext = 0, seen_dot = 0;
    for (const char *p = name; *p; p++) {
        if (*p == '.') {
            if (seen_dot) return 0;
            seen_dot = 1;
            continue;
        }
        if ((unsigned char)*p < 32 || (unsigned char)*p >= 127) return 0;
        if (!seen_dot) { if (++body > 8) return 0; }
        else           { if (++ext  > 3) return 0; }
    }
    return 1;
}

/* long-name accumulator fed with raw directory entries */
struct lfn_acc {
    uint16_t ucs[LFN_MAX_CHARS + 16];
    int      expect;      /* next expected sequence number, 0 = idle */
    uint8_t  sum;
    int      len;
};

static void lfn_acc_reset(struct lfn_acc *L) { L->expect = 0; L->len = 0; }

/* feed one attr==0x0F entry (raw 32 bytes); keeps the window valid */
static void lfn_acc_feed(struct lfn_acc *L, const uint8_t *b) {
    int seq = b[0] & 0x1F;
    if (seq == 0 || seq > 20) { lfn_acc_reset(L); return; }
    if (b[0] & 0x40) {                        /* last physical part: restart */
        L->len = 0;
        L->sum = b[13];
        L->expect = seq;
    } else if (seq != L->expect) {
        lfn_acc_reset(L);
        return;
    }
    if (L->expect) {
        int base = (seq - 1) * 13;
        static const int slot_of[13] = { 1,3,5,7,9, 14,16,18,20,22,24, 28,30 };
        for (int k = 0; k < 13; k++) {
            int o = base + k;
            if (o < LFN_MAX_CHARS)
                L->ucs[o] = (uint16_t)(b[slot_of[k]] | (b[slot_of[k] + 1] << 8));
        }
        if (base + 13 > L->len) L->len = base + 13;
        L->expect = seq - 1;
    }
}

/* extract the long name of the entry at raw bytes b (short entry) into
 * out (UTF-8, outn bytes); 0 = no valid LFN precedes it */
static int lfn_of_short(const struct lfn_acc *L, const uint8_t *b,
                        char *out, int outn) {
    if (L->expect != 0) return 0;
    if (lfn_checksum(b) != L->sum || L->len == 0) return 0;
    int o = 0;
    for (int i = 0; i < L->len && o < outn - 1; i++) {
        uint16_t u = L->ucs[i];
        if (u == 0x0000) break;
        if (u == 0xFFFF) break;
        if (u < 0x80) out[o++] = (char)u;
        else if (u < 0x800) {
            if (o > outn - 3) break;
            out[o++] = (char)(0xC0 | (u >> 6));
            out[o++] = (char)(0x80 | (u & 0x3F));
        } else {
            if (o > outn - 4) break;
            out[o++] = (char)(0xE0 | (u >> 12));
            out[o++] = (char)(0x80 | ((u >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (u & 0x3F));
        }
    }
    out[o] = 0;
    return o > 0;
}

/* full-name lookup: exact 8.3 first (legacy layout), then LFN match.
 * On success fills out and the *actual* 11-byte short name of the hit. */
int fat_lookup_name(uint32_t dirclus, const char *name,
                    fat_dirent_t *out, uint8_t out_n83[11]) {
    uint8_t n83[11];
    fat_name83(name, n83);
    fat_dirent_t e;
    if (fat_lookup(dirclus, n83, &e) == 0) {
        if (out) *out = e;
        if (out_n83) memcpy_(out_n83, n83, 11);
        return 0;
    }
    /* LFN walk: single pass, accumulate attr-0x0F windows */
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    struct lfn_acc L;
    lfn_acc_reset(&L);
    int per = (int)(spc * 512 / DENT_SIZE);
    for (uint32_t c = dirclus; c >= 2 && c < clus_hi(); ) {
        if (fat_read_cluster(c, buf) != 0) break;
        for (int i = 0; i < per; i++) {
            uint8_t *b = buf + i * DENT_SIZE;
            if (b[0] == 0x00) goto notfound;
            if (b[0] == 0xE5) { lfn_acc_reset(&L); continue; }
            if (b[11] == 0x0F) { lfn_acc_feed(&L, b); continue; }
            if (b[11] & 0x08) continue;               /* volume label */
            /* short entry: does the accumulated LFN match? */
            char lfn[FS_LFN_MAX];
            if (lfn_of_short(&L, b, lfn, sizeof(lfn)) &&
                name_ieq_u16(name, L.ucs, L.len)) {
                lfn_acc_reset(&L);
                if (out) {
                    out->attr = b[11];
                    /* clus_hi @20..21 (LE u16), clus_lo @26..27 */
                    out->cluster = ((uint32_t)b[20] << 16)
                                 | ((uint32_t)b[21] << 24)
                                 | (uint32_t)b[26]
                                 | ((uint32_t)b[27] << 8);
                    out->size = (uint32_t)b[28] | ((uint32_t)b[29] << 8)
                              | ((uint32_t)b[30] << 16) | ((uint32_t)b[31] << 24);
                }
                if (out_n83) memcpy_(out_n83, b, 11);
                return 0;
            }
            lfn_acc_reset(&L);
        }
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
notfound:
    return -1;
}

/* unique BODY~N.EXT alias for a name that needs an LFN.  The base takes
 * the first six characters of the uppercased stem with dots and spaces
 * removed (Windows short-name rule); every collision bumps ~N until free. */
static int make_alias83(uint32_t parent, const char *name, uint8_t out[11]) {
    for (int i = 0; i < 11; i++) out[i] = ' ';
    const char *dot = 0;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p;
    const char *stem_end = dot ? dot : name + slen_(name);
    int blen = 0;
    for (const char *p = name; p != stem_end && blen < 6; p++) {
        char c = *p;
        if (c == '.' || c == ' ') continue;       /* dots/spaces dropped */
        if ((unsigned char)c < 32 || (unsigned char)c > 126) c = '_';
        out[blen++] = (uint8_t)upper_(c);
    }
    if (blen == 0) { out[0] = 'N'; out[1] = 'E'; out[2] = 'W'; blen = 3; }
    if (dot) {
        int el = 0;
        for (const char *p = dot + 1; *p && el < 3; p++) {
            char c = *p;
            if (c == '.' || c == ' ') continue;
            if ((unsigned char)c < 32 || (unsigned char)c > 126) c = '_';
            out[8 + el++] = (uint8_t)upper_(c);
        }
    }
    fat_dirent_t tmp;
    for (int n = 1; n <= 99; n++) {
        out[blen] = '~';
        if (n < 10) {
            out[blen + 1] = (uint8_t)('0' + n);
            out[blen + 2] = ' ';
        } else {
            out[blen + 1] = (uint8_t)('0' + n / 10);
            out[blen + 2] = (uint8_t)('0' + n % 10);
        }
        /* 8.3 short namespace collision: an existing LFN entry keeps its
         * alias as the short entry, so fat_lookup() covers both layouts. */
        if (fat_lookup(parent, out, &tmp) != 0) return 0;
    }
    return -1;                                  /* 99 aliases taken */
}

/* write one LFN part into raw 32 bytes (13 UCS-2 chars at base) */
static void lfn_fill_part(uint8_t *b, const uint16_t *u, int total, int base) {
    static const int slot_of[13] = { 1,3,5,7,9, 14,16,18,20,22,24, 28,30 };
    for (int k = 0; k < 13; k++) {
        uint16_t v = 0xFFFF;
        if (base + k < total) v = u[base + k];
        else if (base + k == total) v = 0x0000;
        b[slot_of[k]] = (uint8_t)(v & 0xFF);
        b[slot_of[k] + 1] = (uint8_t)(v >> 8);
    }
}

/* write the LFN run + short entry at a (start_c, start_i) position that
 * may span directory clusters; every touched cluster is written back.
 * v2.48: a mid-write ATA failure or overrun tombstones every slot written
 * so far, so no dangling partial LFN run / half-written short entry stays
 * visible to the read side. */
#define PUTRUN_MAX_CL 32
static int dir_put_run(uint32_t start_c, int start_i, const uint16_t *ucs,
                       int n, int nent, const uint8_t *alias, uint8_t attr,
                       uint32_t clus, uint32_t size) {
    static uint8_t wbuf[FAT_CLUSTER_SZ_MAX];
    int per = (int)(spc * 512 / DENT_SIZE);
    uint32_t wc = start_c;
    int wi = start_i;
    int loaded = 0, dirty = 0;
    uint32_t touch_c[PUTRUN_MAX_CL];
    int      touch_i[PUTRUN_MAX_CL];
    int      touch_n[PUTRUN_MAX_CL];
    int      tnc = 0;
    uint8_t sum = lfn_checksum(alias);
    for (int k = 0; k <= nent; k++) {
        if (!loaded) {
            if (fat_read_cluster(wc, wbuf) != 0) goto fail;
            loaded = 1; dirty = 0;
            touch_c[tnc] = wc; touch_i[tnc] = wi; touch_n[tnc] = 0; tnc++;
        }
        uint8_t *b = wbuf + wi * DENT_SIZE;
        if (k < nent) {
            int seq = nent - k;                 /* descending on disk */
            memz(b, DENT_SIZE);
            b[0] = (uint8_t)((seq == nent ? 0x40 : 0) | seq);
            b[11] = 0x0F;
            b[12] = 0;
            b[13] = sum;
            lfn_fill_part(b, ucs, n, (seq - 1) * 13);
        } else {
            struct dent *se = (struct dent *)b;
            dent_init(se, alias, attr, clus, size, 0);  /* alias: upper */
        }
        touch_n[tnc - 1]++;
        dirty = 1;
        wi++;
        int last = (k == nent);
        if (wi >= per) {
            if (fat_write_cluster(wc, wbuf) != 0) goto fail;
            loaded = 0; dirty = 0;
            if (last) break;  /* run ends exactly at the cluster edge: a
                                 terminal EOC chain is correct, not an
                                 overrun.  The false failure used to abort
                                 the mkfs std-dir loop once the root
                                 cluster filled up, leaving appdevelop and
                                 later top-level dirs without root entries. */
            uint32_t nx = fat_get(wc);
            if (nx < 2 || nx >= 0x0FFFFFF0) goto fail;  /* run overran */
            wc = nx; wi = 0;
        }
    }
    if (dirty && fat_write_cluster(wc, wbuf) != 0) goto fail;
    return 0;

fail:
    for (int t = 0; t < tnc; t++) {
        static uint8_t rb[FAT_CLUSTER_SZ_MAX];
        if (fat_read_cluster(touch_c[t], rb) != 0) continue;
        for (int j = 0; j < touch_n[t]; j++) {
            uint8_t *p = rb + (touch_i[t] + j) * DENT_SIZE;
            p[0] = 0xE5;
        }
        fat_write_cluster(touch_c[t], rb);
    }
    return -1;
}

/* write alias + its LFN run into the first contiguous free window of
 * the directory (0x00 and 0xE5 slots are both usable; the window may
 * span cluster boundaries).  Extends the chain with zeroed clusters
 * when no window fits, so no 0x00 end marker is left mid-chain. */
static int dir_write_lfn(uint32_t dirclus, const char *name,
                         const uint8_t *alias, uint8_t attr,
                         uint32_t clus, uint32_t size) {
    static uint8_t zbuf[FAT_CLUSTER_SZ_MAX];
    uint16_t ucs[LFN_MAX_CHARS];
    int n = utf8_to_u16(name, ucs, LFN_MAX_CHARS);
    int nent = (n + 12) / 13;
    if (nent < 1) nent = 1;
    int total = nent + 1;
    int per = (int)(spc * 512 / DENT_SIZE);

    uint32_t start_c = 0;
    int start_i = 0;
    int run = 0;
    uint32_t c = dirclus;
    int guard = 0;
    while (c >= 2 && c < clus_hi() && guard++ < 65536) {
        if (fat_read_cluster(c, zbuf) != 0) return -1;
        for (int i = 0; i < per; i++) {
            uint8_t *en = zbuf + i * DENT_SIZE;
            if (en[0] == 0x00 || en[0] == 0xE5) {
                if (run == 0) { start_c = c; start_i = i; }
                if (++run == total)
                    return dir_put_run(start_c, start_i, ucs, n, nent,
                                       alias, attr, clus, size);
            } else run = 0;
        }
        uint32_t nx = fat_get(c);
        if (nx < 2 || nx >= 0x0FFFFFF0) {
            /* chain exhausted: append a zeroed cluster (all slots free)
             * and keep counting the run into it.  v2.48: a failed append
             * unlinks the new cluster and frees it instead of leaving an
             * orphan chain entry behind. */
            uint32_t tail = (nx >= 2 && nx < 0x0FFFFFF0) ? nx : FAT_EOC;
            uint32_t nc = fat_alloc();
            if (!nc) return -1;
            fat_set(c, nc);
            memz(zbuf, sizeof(zbuf));
            if (fat_write_cluster(nc, zbuf) != 0) {
                fat_set(c, tail);
                fat_free_chain(nc);
                return -1;
            }
            if (run == 0) { start_c = nc; start_i = 0; }
            c = nc;
            continue;
        }
        c = nx;
    }
    return -1;
}

/* shared create (file or dir) with full name; 0 = ok */
static int fat_create_nl(uint32_t parent, const char *name, uint8_t attr) {
    fat_dirent_t tmp;
    uint8_t rn[11];
    if (fat_lookup_name(parent, name, &tmp, rn) == 0) return -1;  /* exists */

    /* v2.48: reject FAT-forbidden names before any cluster/dir slot is
     * touched; the 8.3 conversion would otherwise embed reserved bytes. */
    if (fat_name_illegal(name)) return -1;

    if (name_lossless83(name)) {
        uint8_t n83[11];
        fat_name83(name, n83);
        uint8_t nt = ntres_from_name(name);
        if (attr == FAT_ATTR_DIR) return fat_mkdir_nt(parent, n83, nt);
        return fat_mkfile_nt(parent, n83, nt);
    }

    uint8_t alias[11];
    if (make_alias83(parent, name, alias) != 0) return -1;

    uint32_t nc = fat_alloc();
    if (!nc) return -1;
    static uint8_t zbuf[FAT_CLUSTER_SZ_MAX];
    if (attr == FAT_ATTR_DIR) {
        memz(zbuf, sizeof(zbuf));
        uint8_t dotname[11], dotdotname[11];
        for (int i = 0; i < 11; i++) { dotname[i] = ' '; dotdotname[i] = ' '; }
        dotname[0] = '.'; dotdotname[0] = '.'; dotdotname[1] = '.';
        struct dent *d0 = (struct dent *)zbuf;
        struct dent *d1 = (struct dent *)(zbuf + DENT_SIZE);
        dent_init(d0, dotname, FAT_ATTR_DIR, nc, 0, 0);
        dent_init(d1, dotdotname, FAT_ATTR_DIR, parent, 0, 0);
        if (fat_write_cluster(nc, zbuf) != 0) return -1;
    } else {
        memz(zbuf, sizeof(zbuf));
        if (fat_write_cluster(nc, zbuf) != 0) { fat_free_chain(nc); return -1; }
    }
    if (dir_write_lfn(parent, name, alias, attr, nc, 0) != 0) {
        fat_free_chain(nc);
        return -1;
    }
    fat_flush();
    return 0;
}

int fat_mkdir_name(uint32_t parent, const char *name) {
    return fat_create_nl(parent, name, FAT_ATTR_DIR);
}

int fat_mkfile_name(uint32_t parent, const char *name) {
    return fat_create_nl(parent, name, FAT_ATTR_FILE);
}

/* delete by full name: marks the short entry 0xE5 and any immediately
 * preceding LFN run with the same checksum */
int fat_delete_name(uint32_t dirclus, const char *name) {
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    uint8_t n83[11];
    fat_name83(name, n83);
    struct lfn_acc L;
    lfn_acc_reset(&L);
    int per = (int)(spc * 512 / DENT_SIZE);
    for (uint32_t c = dirclus; c >= 2 && c < clus_hi(); ) {
        if (fat_read_cluster(c, buf) != 0) return -1;
        int hit = -1;
        for (int i = 0; i < per; i++) {
            uint8_t *b = buf + i * DENT_SIZE;
            if (b[0] == 0x00) break;
            if (b[0] == 0xE5) { lfn_acc_reset(&L); continue; }
            if (b[11] == 0x0F) { lfn_acc_feed(&L, b); continue; }
            if (b[11] & 0x08) continue;
            int match = 0;
            if (name83_eq(b, n83)) match = 1;
            else {
                char lfn[FS_LFN_MAX];
                if (lfn_of_short(&L, b, lfn, sizeof(lfn)) &&
                    name_ieq_u16(name, L.ucs, L.len)) match = 1;
            }
            if (match) { hit = i; break; }
            lfn_acc_reset(&L);
        }
        if (hit >= 0) {
            uint8_t *b = buf + hit * DENT_SIZE;
            b[0] = 0xE5;
            uint8_t sum = lfn_checksum(b);
            for (int i = hit - 1; i >= 0; i--) {
                uint8_t *p = buf + i * DENT_SIZE;
                if (p[11] != 0x0F || p[13] != sum) break;
                p[0] = 0xE5;
            }
            fat_write_cluster(c, buf);
            fat_flush();
            return 0;
        }
        lfn_acc_reset(&L);
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
    return -1;
}

/* v2.55: raw enumerator behind fat_list_dir / ls --raw / tree --raw /
 * fs_enum_*.  Insane entries are skipped unless raw!=0. */
void fat_list_dir_view(uint32_t dirclus, fat_view_cb cb, void *ud,
                       int raw, int *hidden) {
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    struct lfn_acc L;
    lfn_acc_reset(&L);
    int per = (int)(spc * 512 / DENT_SIZE);
    int slot = 0, h = 0;
    for (uint32_t c = dirclus; c >= 2 && c < clus_hi(); ) {
        if (fat_read_cluster(c, buf) != 0) goto out;
        for (int i = 0; i < per; i++) {
            uint8_t *b = buf + i * DENT_SIZE;
            if (b[0] == 0x00) goto out;
            if (b[0] == 0xE5) { lfn_acc_reset(&L); continue; }
            if (b[11] == 0x0F) { lfn_acc_feed(&L, b); continue; }
            if (b[11] & 0x08) continue;
            char lfn[FS_LFN_MAX];
            const char *shown = 0;
            int has_lfn = lfn_of_short(&L, b, lfn, sizeof(lfn));
            if (has_lfn) shown = lfn;
            lfn_acc_reset(&L);
            char s83[16];
            if (!shown) {
                fat_name_show(b, s83);
                shown = s83;
            }
            int sane = fat_83_sane(b) && (!has_lfn || fat_lfn_str_sane(lfn));
            /* Skip the "." and ".." pseudo-entries; they are not real children.
             * They carry the 0x10 dir bit and a leading '.', and are legal 8.3
             * names, so the sanity check alone does not hide them. */
            int is_dot = (b[0] == '.');
            if (!is_dot && !sane) h++;
            if (is_dot || (!sane && !raw)) { slot++; continue; }
            uint32_t cl = ((uint32_t)b[20] << 16) | ((uint32_t)b[21] << 24)
                        | (uint32_t)b[26] | ((uint32_t)b[27] << 8);
            uint32_t sz = (uint32_t)b[28] | ((uint32_t)b[29] << 8)
                        | ((uint32_t)b[30] << 16) | ((uint32_t)b[31] << 24);
            fat_view_t v;
            v.name = shown; v.attr = b[11]; v.cluster = cl; v.size = sz;
            memcpy_(v.raw, b, 11);
            v.first = b[0]; v.insane = !sane; v.slot = slot;
            v.wtime = (uint16_t)(b[22] | ((uint16_t)b[23] << 8));
            v.wdate = (uint16_t)(b[24] | ((uint16_t)b[25] << 8));
            slot++;
            cb(&v, ud);
        }
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
out:
    if (hidden) *hidden = h;
}

static int g_dir_hidden = 0;
int fat_dir_hidden(void) { return g_dir_hidden; }

struct list_adapt {
    void (*cb)(const char *, uint8_t, uint32_t, uint32_t, void *);
    void *ud;
};
static void list_adapt_cb(const fat_view_t *v, void *ud) {
    struct list_adapt *a = (struct list_adapt *)ud;
    a->cb(v->name, v->attr, v->cluster, v->size, a->ud);
}

/* enumerate a directory calling cb for every entry with its display
 * name (long name when present, else 8.3 lower-case).  Insane entries
 * are hidden; count via fat_dir_hidden(). */
void fat_list_dir(uint32_t dirclus, void (*cb)(const char *name,
                  uint8_t attr, uint32_t clus, uint32_t size, void *ud),
                  void *ud) {
    struct list_adapt a = { cb, ud };
    int hidden = 0;
    fat_list_dir_view(dirclus, list_adapt_cb, &a, 0, &hidden);
    g_dir_hidden = hidden;
}

static int fat_mkdir_nt(uint32_t parent, const uint8_t *name83, uint8_t ntres) {
    fat_dirent_t tmp;
    if (fat_lookup(parent, name83, &tmp) == 0) return -1;   /* exists */

    uint32_t nc = fat_alloc();
    if (!nc) return -1;

    /* new directory: "." and ".." entries */
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    memz(buf, sizeof(buf));
    uint8_t dotname[11], dotdotname[11];
    for (int i = 0; i < 11; i++) { dotname[i] = ' '; dotdotname[i] = ' '; }
    dotname[0] = '.'; dotdotname[0] = '.'; dotdotname[1] = '.';
    struct dent *d0 = (struct dent *)buf;
    struct dent *d1 = (struct dent *)(buf + DENT_SIZE);
    dent_init(d0, dotname, FAT_ATTR_DIR, nc, 0, 0);
    dent_init(d1, dotdotname, FAT_ATTR_DIR, parent, 0, 0);
    if (fat_write_cluster(nc, buf) != 0) return -1;

    struct dent de;
    dent_init(&de, name83, FAT_ATTR_DIR, nc, 0, ntres);
    if (dir_write_dent(parent, &de) != 0) return -1;
    fat_flush();
    return 0;
}

int fat_mkdir(uint32_t parent, const uint8_t *name83) {
    return fat_mkdir_nt(parent, name83, 0);
}

static int fat_mkfile_nt(uint32_t parent, const uint8_t *name83, uint8_t ntres) {
    fat_dirent_t tmp;
    if (fat_lookup(parent, name83, &tmp) == 0) return -1;

    uint32_t nc = fat_alloc();
    if (!nc) return -1;
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    memz(buf, sizeof(buf));
    fat_write_cluster(nc, buf);

    struct dent de;
    dent_init(&de, name83, FAT_ATTR_FILE, nc, 0, ntres);
    if (dir_write_dent(parent, &de) != 0) { fat_free_chain(nc); return -1; }
    fat_flush();
    return 0;
}

int fat_mkfile(uint32_t parent, const uint8_t *name83) {
    return fat_mkfile_nt(parent, name83, 0);
}

int fat_update_entry(uint32_t dirclus, const uint8_t *name83,
                     uint32_t cluster, uint32_t size) {
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    uint32_t c = dirclus;
    int per = (int)(spc * 512 / DENT_SIZE);
    while (c >= 2 && c < clus_hi()) {
        if (fat_read_cluster(c, buf) != 0) return -1;
        for (int i = 0; i < per; i++) {
            struct dent *e = (struct dent *)(buf + i * DENT_SIZE);
            if (e->name[0] == 0x00) return -1;
            if (e->name[0] == 0xE5) continue;
            if (e->attr == 0x0F || (e->attr & 0x08)) continue;
            if (name83_eq(e->name, name83)) {
                uint8_t oldb[32], newb[32];
                memcpy_(oldb, e, 32);
                e->clus_lo = (uint16_t)(cluster & 0xFFFF);
                e->clus_hi = (uint16_t)(cluster >> 16);
                e->size = size;
                fat_stamp(&e->wrt_date, &e->wrt_time);
                e->acc_date = e->wrt_date;
                memcpy_(newb, e, 32);
                /* Two-phase dirent commit (item b): stage the undo image as
                 * pending before the sector is overwritten; clear the log
                 * only after the committed dirent is durable.  A crash in
                 * between rolls back to oldb at mount time. */
                wal_pending(dirclus, c, (uint32_t)i, oldb, newb);
                if (fat_write_cluster(c, buf) != 0) return -1;
                wal_clear();
                return 0;
            }
        }
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
    return -1;
}

/* ---------- file data ---------- */
int fat_read_file(uint32_t clus, uint32_t size, char *out) {
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    uint32_t c = clus, got = 0;
    uint32_t csz = spc * 512;
    if (size == 0) { out[0] = 0; return 0; }
    while (c >= 2 && c < clus_hi()) {
        if (fat_read_cluster(c, buf) != 0) return -1;
        uint32_t take = (size - got) < csz ? (size - got) : csz;
        memcpy_(out + got, buf, take);
        got += take;
        if (got >= size) break;
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
    out[got] = 0;
    return 0;
}

int fat_write_file(uint32_t clus, const char *data, uint32_t size) {
    uint32_t csz = spc * 512;
    uint32_t need = (size == 0) ? 1 : ((size + csz - 1) / csz);
    uint32_t c = (clus >= 2) ? clus : 0;
    uint32_t prev = 0;
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];

    /* undo log: on a mid-write failure the in-memory FAT used to keep the
     * half-finished chain links, which a LATER flush would persist.  Roll
     * every fat_set back so the FAT stays exactly as it was. */
    static struct { uint32_t clus, old; } undo[512];   /* static: a 4 KiB stack frame would pull in __chkstk_ms */
    int undo_n = 0;
    uint32_t c0 = c, prev0 = prev;

    for (uint32_t i = 0; i < need; i++) {
        memz(buf, sizeof(buf));
        uint32_t off = i * csz;
        uint32_t take = (size > off) ? ((size - off) < csz ? (size - off) : csz) : 0;
        if (take) memcpy_(buf, data + off, take);

        if (c < 2 || c >= max_clus) {           /* need a fresh cluster */
            uint32_t nc = fat_alloc();
            if (!nc) goto fail;
            if (prev && undo_n < 512) { undo[undo_n].clus = prev; undo[undo_n].old = fat_get(prev); undo_n++; }
            if (prev) fat_set(prev, nc);
            if (undo_n < 512) { undo[undo_n].clus = nc; undo[undo_n].old = 0; undo_n++; }
            c = nc;
        }
        if (fat_write_cluster(c, buf) != 0) goto fail;
        prev = c;
        c = fat_get(c);
    }

    /* Ordering barrier (item a): every data cluster is on the media before
     * the FAT chain links / EOC are committed below.  The FLUSH waits for the
     * drive write cache to drain, so metadata cannot be published ahead of
     * the data it describes. */
    ata_flush_cache(cur_drive);

    /* truncate the rest of the old chain */
    while (c >= 2 && c < clus_hi() && fat_get(c) != FAT_EOC) {
        uint32_t n = fat_get(c);
        if (undo_n < 512) { undo[undo_n].clus = c; undo[undo_n].old = fat_get(c); undo_n++; }
        fat_set(c, 0);
        c = n;
    }
    if (c >= 2 && c < clus_hi()) {
        if (undo_n < 512) { undo[undo_n].clus = c; undo[undo_n].old = fat_get(c); undo_n++; }
        fat_set(c, 0);
    }
    if (prev) {
        if (undo_n < 512) { undo[undo_n].clus = prev; undo[undo_n].old = fat_get(prev); undo_n++; }
        fat_set(prev, FAT_EOC);
    }
    fat_flush();
    return 0;

fail:
    (void)c0; (void)prev0;
    while (undo_n > 0) { undo_n--; fat_set(undo[undo_n].clus, undo[undo_n].old); }
    return -1;                                  /* FAT memory unchanged */
}

/* ---------- probe ---------- */
uint32_t fat_root(void) { return root_clus; }

/* Crash-consistency: FAT #2 must mirror FAT #1 everywhere the cached FAT #1
 * holds a non-zero entry.  A mismatch is a torn write from a previous
 * crash; FAT #1 is the copy fat_alloc() re-verifies against disk, so it is
 * the authority and FAT #2 gets repaired from it.  Only sectors with live
 * entries are read back, so the check is fast even on a large volume.
 * Returns sectors repaired, -1 on ATA failure.  fat_mirror_last keeps the
 * result for the shell's `fsck` command (-2 = not run yet). */
int fat_mirror_last = -2;

int fat_verify_mirror(void) {
    int fixed = 0;
    for (uint32_t sec = 0; sec < fat_sz; sec++) {
        int dirty = 0;
        for (uint32_t i = 0; i < 128; i++) {
            uint32_t c = sec * 128u + i;
            if (c >= max_clus) break;
            const uint8_t *e = &fat_cache[c * 4];
            if (e[0] | e[1] | e[2] | e[3]) { dirty = 1; break; }
        }
        if (!dirty) continue;
        uint8_t d1[512], d2[512];
        if (ata_read(cur_drive, part_start + RESERVED + sec, 1, d1) != 0) {
            fat_mirror_last = -1; return -1;
        }
        if (ata_read(cur_drive, part_start + RESERVED + fat_sz + sec, 1, d2) != 0) {
            fat_mirror_last = -1; return -1;
        }
        int same = 1;
        for (int k = 0; k < 512; k++) if (d1[k] != d2[k]) { same = 0; break; }
        if (same) continue;
        if (ata_write(cur_drive, part_start + RESERVED + fat_sz + sec, 1, d1) != 0) {
            fat_mirror_last = -1; return -1;
        }
        fixed++;
    }
    fat_mirror_last = fixed;
    return fixed;
}

/* Probe one FAT32 volume at `drive` LBA `part_lba` into volume slot
 * `slot`, activate it and cache its FAT #1.  0 ok / -1 failure. */
static int probe_volume(int slot, uint8_t drive, uint32_t part_lba) {
    uint8_t dbr[512];
    btime_mark("V0 probe_volume enter");
    g_active = slot;
    g_vol[slot].d_drive = drive;

    if (ata_read(drive, part_lba, 1, dbr) != 0) return -1;
    if (!(dbr[510] == 0x55 && dbr[511] == 0xAA)) return -1;

    uint16_t bps = (uint16_t)(dbr[0x0B] | (dbr[0x0C] << 8));
    if (bps != 512) return -1;
    uint32_t s = dbr[0x0D];
    if (s == 0) return -1;
    if (s * 512 > FAT_CLUSTER_SZ_MAX) return -1;   /* would overflow every
                                                      static cluster buffer */
    uint32_t rsvd = (uint32_t)(dbr[0x0E] | (dbr[0x0F] << 8));
    uint32_t nfats = dbr[0x10];
    uint32_t fatsz = (uint32_t)dbr[0x24]
                   | ((uint32_t)dbr[0x25] << 8)
                   | ((uint32_t)dbr[0x26] << 16)
                   | ((uint32_t)dbr[0x27] << 24);
    if (fatsz == 0 || fatsz * 512 > FAT_CACHE_MAX) return -1;
    uint32_t total32 = (uint32_t)dbr[0x20]
                     | ((uint32_t)dbr[0x21] << 8)
                     | ((uint32_t)dbr[0x22] << 16)
                     | ((uint32_t)dbr[0x23] << 24);
    uint32_t root = (uint32_t)dbr[0x2C]
                  | ((uint32_t)dbr[0x2D] << 8)
                  | ((uint32_t)dbr[0x2E] << 16)
                  | ((uint32_t)dbr[0x2F] << 24);

    if (root < 2) return -1;
    if (total32 <= rsvd + nfats * fatsz) return -1;  /* underflow guard */
    part_start = part_lba;
    spc = s;
    fat_sz = fatsz;
    data_start = part_lba + rsvd + nfats * fatsz;
    root_clus = root;
    max_clus = fatsz * 512 / 4;
    vol_total = total32 + part_lba;
    vol_clusters = (total32 - (rsvd + nfats * fatsz)) / spc;

    if (read_fat_region() != 0) return -1;
    btime_mark("V1 FAT cache loaded");

    /* find first free cluster as allocation hint */
    next_free = 3;
    for (uint32_t c = 3; c < clus_hi(); c++)
        if (fat_get(c) == 0) { next_free = c; break; }

    /* mount-time crash check: a previous unclean shutdown may have torn
     * the mirror write; repair FAT #2 from FAT #1 before anything else
     * can allocate through the stale copy. */
    if (fat_verify_mirror() > 0)
        vga_write("fsck: FAT mirror was inconsistent, repaired from FAT #1\n");
    /* Mount convergence (item c): roll back any dirent left mid-commit by
     * the undo WAL, then clear the log. */
    wal_recover();
    btime_mark("V2 mirror verify done");
    g_vol[slot].d_present = 1;
    return 0;
}

int fat_probe(void) {
    uint8_t mbr[512];

    /* discover the IDE slots first */
    if (ata_scan() == 0) return -1;

    /* v2.91: bootscan may have published an explicit CatOS install to boot;
     * mount that volume as root instead of the first FAT32 partition. */
    uint8_t bdrive = 0; uint32_t blba = 0;
    if (bootscan_choice(&bdrive, &blba)) {
        return probe_volume(0, bdrive, blba);
    }

    if (ata_read(0, 0, 1, mbr) != 0) return -1;
    if (!(mbr[510] == 0x55 && mbr[511] == 0xAA)) return -1;

    int found = -1;
    for (int i = 0; i < 4; i++) {
        uint8_t *e = mbr + 446 + i * 16;
        if (e[4] == 0x0B || e[4] == 0x0C) { found = i; break; }
    }
    if (found < 0) return -1;

    uint32_t part = (uint32_t)mbr[446 + found * 16 + 8]
                  | ((uint32_t)mbr[446 + found * 16 + 9] << 8)
                  | ((uint32_t)mbr[446 + found * 16 + 10] << 16)
                  | ((uint32_t)mbr[446 + found * 16 + 11] << 24);
    return probe_volume(0, 0, part);
}

int fat_mount_partition(uint8_t drive, uint32_t part_lba, uint32_t size,
                        int *out_slot) {
    (void)size;
    int slot = -1;
    for (int i = 1; i < FAT_VOL_MAX; i++) {
        if (!g_vol[i].d_present) { slot = i; break; }
    }
    if (slot < 0) return -1;
    if (probe_volume(slot, drive, part_lba) != 0) {
        g_vol[slot].d_present = 0;
        if (g_vol[0].d_present) fat_activate(0);
        return -1;
    }
    if (out_slot) *out_slot = slot;
    return 0;
}

void fat_activate(int slot) {
    if (slot < 0 || slot >= FAT_VOL_MAX || !g_vol[slot].d_present) return;
    if (g_active == slot) return;
    g_active = slot;
    cc_valid = 0;   /* cluster snapshot belongs to the previous volume */
    /* reload this volume's FAT #1 into the shared cache; reset journal */
    read_fat_region();
}

int fat_active_slot(void) { return g_active; }

/* #142+: does any probed volume slot (root slot 0 included) already own
 * this (drive, LBA) pair?  Mounting the same partition twice -- even the
 * root volume -- would open a second FAT cache over one LBA that can
 * diverge from the first. */
int fat_volume_owns(uint8_t drive, uint32_t part_lba) {
    for (int i = 0; i < FAT_VOL_MAX; i++)
        if (g_vol[i].d_present &&
            g_vol[i].d_drive == drive && g_vol[i].d_start == part_lba)
            return 1;
    return 0;
}

void fat_release_slot(int slot) {
    if (slot <= 0 || slot >= FAT_VOL_MAX) return;
    if (g_active == slot) g_active = 0;
    g_vol[slot].d_present = 0;
}

/* ---------- mkfs (geometry from ATA IDENTIFY) ---------- */
/* T-31 install-line: mkfs is bound to an explicit target drive instead of
 * hardcoded IDE drive 0.  The installer enumerates the ATA slots, rejects
 * the install media / zero-size / read-only devices, and passes the chosen
 * drive + its IDENTIFY sector count here. */
static uint8_t g_mkfs_drive = 0;

static int wsec_mkfs(uint32_t lba, const void *buf) {
    return ata_write(g_mkfs_drive, lba, 1, buf);
}
static int wsec_mkfs_n(uint32_t lba, uint8_t count, const void *buf) {
    return ata_write(g_mkfs_drive, lba, count, buf);
}

int fat_mkfs_drive(uint8_t drive, uint32_t sectors) {
    /* T-32 预览模式：只读会话绝不在任何盘上建卷（fs_format 已先拦一层）；
     * T-31 的安装路径也走这里，所以在目标盘入口再兜一次底。 */
    if (boot_mode_is_preview() || ro_mode_active()) {
        ro_mode_block("格式化磁盘 / format (mkfs)");
        return -1;
    }
    uint8_t mbr[512], sec[512];
    uint32_t i;
    cc_valid = 0;   /* cluster snapshot belongs to the old, wiped volume */
    g_mkfs_drive = drive;
    g_vol[0].d_drive = drive;
    vol_total = sectors;
    if (sectors <= 1) return -1;
    uint32_t part_sec = sectors - 1;

    /* pick sectors/cluster by volume size (FAT32 convention) */
    spc = 1;
    if (part_sec >= 524288u)      spc = 8;      /* >= 256 MiB */
    if (part_sec >= 16777216u)    spc = 16;     /* >= 8 GiB   */
    if (part_sec >= 33554432u)    spc = 32;     /* >= 16 GiB  */
    if (part_sec >= 67108864u)    spc = 64;     /* >= 32 GiB  */
    /* Floor at 8 sectors/cluster (4 KiB): a 16-entry root cluster is too
     * small for the 15 std dirs + boot dir that stage1 scans in ONE root
     * cluster.  Mirrors build/mkdisk.py (`if spc < 8: spc = 8`). */
    if (spc < 8) spc = 8;

    /* FAT size: iterate until it fits; grow SPC if it would exceed cache */
    for (;;) {
        uint32_t fatsz = 1;
        for (;;) {
            uint32_t data_sec = part_sec - RESERVED - NUM_FATS * fatsz;
            uint32_t nclus = data_sec / spc;
            uint32_t need = ((nclus + 2) * 4 + 511) / 512;
            if (need <= fatsz) break;
            fatsz = need;
        }
        if (fatsz * 512 <= FAT_CACHE_MAX) {
            fat_sz = fatsz;
            break;
        }
        spc *= 2;                              /* fewer clusters -> smaller FAT */
    }
    data_start = PART_START + RESERVED + NUM_FATS * fat_sz;
    root_clus = ROOT_CLUS;
    max_clus = fat_sz * 512 / 4;
    vol_clusters = (part_sec - RESERVED - NUM_FATS * fat_sz) / spc;

    /* 1) MBR with one FAT32 partition (type 0x0C) starting at LBA 1 */
    memz(mbr, sizeof(mbr));
    uint8_t *pe = mbr + 446;
    pe[0] = 0x00;                 /* not bootable */
    pe[4] = 0x0C;                 /* FAT32 LBA */
    pe[8] = PART_START & 0xFF;    /* LBA start = 1 */
    pe[9] = 0; pe[10] = 0; pe[11] = 0;
    pe[12] = (uint8_t)(part_sec & 0xFF);
    pe[13] = (uint8_t)((part_sec >> 8) & 0xFF);
    pe[14] = (uint8_t)((part_sec >> 16) & 0xFF);
    pe[15] = (uint8_t)((part_sec >> 24) & 0xFF);
    mbr[510] = 0x55; mbr[511] = 0xAA;
    wsec_mkfs(0, mbr);

    /* 2) DBR / BPB */
    memz(sec, sizeof(sec));
    sec[0] = 0xEB; sec[1] = 0x58; sec[2] = 0x90;
    const char *oem = "CATOS   ";                 /* 8 chars */
    for (i = 0; i < 8; i++) sec[3 + i] = (uint8_t)oem[i];
    sec[0x0B] = 0x00; sec[0x0C] = 0x02;           /* bytes/sector = 512 */
    sec[0x0D] = (uint8_t)spc;                     /* sectors/cluster */
    sec[0x0E] = RESERVED & 0xFF; sec[0x0F] = (RESERVED >> 8) & 0xFF;
    sec[0x10] = NUM_FATS;
    sec[0x11] = 0x00; sec[0x12] = 0x00;           /* root entries = 0 (FAT32) */
    sec[0x13] = 0x00; sec[0x14] = 0x00;           /* total16 = 0 */
    sec[0x15] = 0xF8;                             /* media */
    sec[0x16] = 0x00; sec[0x17] = 0x00;           /* fatsz16 = 0 */
    sec[0x18] = 0x3F; sec[0x19] = 0x00;           /* sectors/track = 63 */
    sec[0x1A] = 0xFF; sec[0x1B] = 0x00;           /* heads = 255 */
    sec[0x1C] = PART_START & 0xFF;                /* hidden sectors = 1 */
    sec[0x1D] = 0; sec[0x1E] = 0; sec[0x1F] = 0;
    sec[0x20] = (uint8_t)(part_sec & 0xFF);
    sec[0x21] = (uint8_t)((part_sec >> 8) & 0xFF);
    sec[0x22] = (uint8_t)((part_sec >> 16) & 0xFF);
    sec[0x23] = (uint8_t)((part_sec >> 24) & 0xFF);  /* total32 */
    sec[0x24] = (uint8_t)(fat_sz & 0xFF);
    sec[0x25] = (uint8_t)((fat_sz >> 8) & 0xFF);
    sec[0x26] = (uint8_t)((fat_sz >> 16) & 0xFF);
    sec[0x27] = (uint8_t)((fat_sz >> 24) & 0xFF);    /* fatsz32 */
    sec[0x2C] = ROOT_CLUS & 0xFF; sec[0x2D] = 0; sec[0x2E] = 0; sec[0x2F] = 0;  /* root clus = 2 */
    sec[0x30] = 0x01; sec[0x31] = 0x00;           /* FSInfo sector = 1 (LBA 2, volume-relative) */
    sec[0x32] = 0x06; sec[0x33] = 0x00;           /* backup boot = 6 */
    sec[0x40] = 0x80;                             /* drive number */
    sec[0x42] = 0x29;                             /* boot signature */
    sec[0x43] = 0x12; sec[0x44] = 0x34; sec[0x45] = 0x56; sec[0x46] = 0x78;  /* serial */
    const char *vol = "CATOSVOL   ";              /* 11 chars */
    for (i = 0; i < 11; i++) sec[0x47 + i] = (uint8_t)vol[i];
    const char *ft = "FAT32   ";                  /* 8 chars */
    for (i = 0; i < 8; i++) sec[0x52 + i] = (uint8_t)ft[i];
    sec[510] = 0x55; sec[511] = 0xAA;
    wsec_mkfs(PART_START, sec);        /* DBR at LBA 1 */
    wsec_mkfs(PART_START + 6, sec);    /* backup DBR at LBA 7 */

    /* 3) FSInfo */
    memz(sec, sizeof(sec));
    sec[0] = 0x52; sec[1] = 0x52; sec[2] = 0x61; sec[3] = 0x41;   /* "RRaA" */
    sec[0x1E4] = 0x72; sec[0x1E5] = 0x72; sec[0x1E6] = 0x61; sec[0x1E7] = 0x41; /* "rrAa" */
    sec[0x1FC] = 0x00; sec[0x1FD] = 0x00; sec[0x1FE] = 0x55; sec[0x1FF] = 0xAA;
    wsec_mkfs(PART_START + 1, sec);    /* FSInfo at LBA 2 */

    /* 4) reserved sectors 3..31 = 0 */
    memz(sec, sizeof(sec));
    for (i = 3; i < RESERVED; i++)
        wsec_mkfs(PART_START + i, sec);

    /* 5) FAT tables: cluster 0 = 0x0FFFFFF8, cluster 1 = EOC, cluster 2
     * (root) = EOC, the rest free */
    memz(fat_cache, FAT_CACHE_MAX);
    fat_cache[0] = 0xF8; fat_cache[1] = 0xFF; fat_cache[2] = 0xFF; fat_cache[3] = 0x0F;
    fat_cache[4] = 0xFF; fat_cache[5] = 0xFF; fat_cache[6] = 0xFF; fat_cache[7] = 0x0F;
    fat_cache[8] = 0xFF; fat_cache[9] = 0xFF; fat_cache[10] = 0xFF; fat_cache[11] = 0x0F;  /* root */
    write_fat_region(PART_START + RESERVED);
    write_fat_region(PART_START + RESERVED + fat_sz);
    next_free = 3;

    /* 6) root directory cluster 2: "." and ".." */
    {
        static uint8_t rbuf[FAT_CLUSTER_SZ_MAX];
        memz(rbuf, FAT_CLUSTER_SZ_MAX);
        uint8_t dotname[11], dotdotname[11];
        for (i = 0; i < 11; i++) { dotname[i] = ' '; dotdotname[i] = ' '; }
        dotname[0] = '.'; dotdotname[0] = '.'; dotdotname[1] = '.';
        struct dent *d0 = (struct dent *)rbuf;
        struct dent *d1 = (struct dent *)(rbuf + DENT_SIZE);
        dent_init(d0, dotname, FAT_ATTR_DIR, ROOT_CLUS, 0, 0);
        dent_init(d1, dotdotname, FAT_ATTR_DIR, ROOT_CLUS, 0, 0);
        wsec_mkfs_n(data_start, (uint8_t)spc, rbuf);   /* cluster 2 */
    }

    /* 7) standard Linux top-level directories (created inline so the FAT
     * is flushed only once at the end) */
    static const char *std_dirs[] = {
        "dev", "etc", "bin", "sbin", "lib", "usr",
        "home", "root", "tmp", "var", "proc", "sys",
        "mnt", "boot", "appdevelop"
    };
    {
        static uint8_t rbuf[FAT_CLUSTER_SZ_MAX];
        uint8_t n83[11];
        for (i = 0; i < sizeof(std_dirs) / sizeof(std_dirs[0]); i++) {
            fat_name83(std_dirs[i], n83);
            uint32_t nc = fat_alloc();
            if (!nc) break;
            memz(rbuf, sizeof(rbuf));
            uint8_t dotname[11], dotdotname[11];
            for (int k = 0; k < 11; k++) { dotname[k] = ' '; dotdotname[k] = ' '; }
            dotname[0] = '.'; dotdotname[0] = '.'; dotdotname[1] = '.';
            struct dent *d0 = (struct dent *)rbuf;
            struct dent *d1 = (struct dent *)(rbuf + DENT_SIZE);
            dent_init(d0, dotname, FAT_ATTR_DIR, nc, 0, 0);
            dent_init(d1, dotdotname, FAT_ATTR_DIR, ROOT_CLUS, 0, 0);
            if (fat_write_cluster(nc, rbuf) != 0) break;
            /* v2.68: write a real VFAT LFN so `appdevelop` is not
             * displayed as its truncated 8.3 alias `appdevel`. */
            if (dir_write_lfn(ROOT_CLUS, std_dirs[i], n83,
                              FAT_ATTR_DIR, nc, 0) != 0) break;
        }
    }
    write_fat_region(PART_START + RESERVED);           /* flush FAT #1 */
    write_fat_region(PART_START + RESERVED + fat_sz);  /* flush FAT #2 */
    /* mkfs has just rewritten the whole FAT: the disk matches the cache,
     * so the dirty journal accumulated by the std-dir allocations is void */
    fat_journal_n = 0;
    fat_journal_ovf = 0;
    memz(fat_jsec, sizeof(fat_jsec));

    /* 8) FSInfo free/next update */
    memz(sec, sizeof(sec));
    sec[0] = 0x52; sec[1] = 0x52; sec[2] = 0x61; sec[3] = 0x41;
    sec[0x1E4] = 0x72; sec[0x1E5] = 0x72; sec[0x1E6] = 0x41; sec[0x1E7] = 0x61;   /* "rrAa" */
    {
        uint32_t used = 1 + (uint32_t)(sizeof(std_dirs) / sizeof(std_dirs[0]));
        uint32_t freecnt = vol_clusters > used ? vol_clusters - used : 0;
        sec[0x1E8] = (uint8_t)(freecnt & 0xFF);
        sec[0x1E9] = (uint8_t)((freecnt >> 8) & 0xFF);
        sec[0x1EA] = (uint8_t)((freecnt >> 16) & 0xFF);
        sec[0x1EB] = (uint8_t)((freecnt >> 24) & 0xFF);
        sec[0x1EC] = (uint8_t)(next_free & 0xFF);
        sec[0x1ED] = (uint8_t)((next_free >> 8) & 0xFF);
        sec[0x1EE] = (uint8_t)((next_free >> 16) & 0xFF);
        sec[0x1EF] = (uint8_t)((next_free >> 24) & 0xFF);
    }
    sec[0x1FC] = 0x00; sec[0x1FD] = 0x00; sec[0x1FE] = 0x55; sec[0x1FF] = 0xAA;
    wsec_mkfs(PART_START + 1, sec);
    return 0;
}

/* Compatibility wrapper: format the primary IDE disk (drive 0), the
 * historical `format` command path.  The installer uses fat_mkfs_drive()
 * with an explicitly selected target. */
int fat_mkfs(void) {
    if (boot_mode_is_preview()) return -1;   /* T-32：预览态绝不建卷 */
    uint32_t tot = 0;
    if (ata_identify(&tot) != 0 || tot <= 1) return -1;
    return fat_mkfs_drive(0, tot);
}

/* ---- v2.5: append to an existing file (cluster-level, no full-file
 * read-back).  Walks the old chain, continues in the last cluster after
 * old_size, then appends fresh clusters.  Returns 0 or -1. */
int fat_append_file(uint32_t clus, uint32_t old_size, const char *data, uint32_t size) {
    if (size == 0) return 0;
    /* A2 undo log (v2.5.4): a mid-write failure used to leave the
     * half-built chain in the in-memory FAT, which the next fat_flush()
     * persisted - the file then grew garbage/leaked clusters.  Record
     * every FAT link we change and roll it back on failure.  fat_alloc()
     * only ever takes clusters whose old value was 0, so `old=0` is exact. */
    static struct { uint32_t clus, old; } aundo[512];
    int aundo_n = 0;
    uint32_t csz = spc * 512;
    /* walk to the last cluster of the old chain */
    uint32_t c = clus, prev = 0;
    while (c >= 2 && c < clus_hi()) {
        prev = c;
        uint32_t n = fat_get(c);
        if (n == FAT_EOC || n < 2 || n >= max_clus) break;
        c = n;
    }
    if (c < 2 || c >= max_clus) return -1;
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    uint32_t tail_off = old_size % csz;
    uint32_t written = 0;
    if (tail_off > 0) {
        /* continue inside the partial last cluster (read-modify-write) */
        if (fat_read_cluster(c, buf) != 0) return -1;
        uint32_t take = csz - tail_off; if (take > size) take = size;
        memcpy_(buf + tail_off, data, (int)take);
        if (fat_write_cluster(c, buf) != 0) return -1;
        written = take;
        prev = c;
        c = fat_get(c);
    } else if (old_size == 0) {
        /* v2.5.1 (FAIL-A1 fix): empty file - reuse the mkfile-preallocated
         * first cluster instead of skipping it (avoids zero prefix). */
        c = clus;
    } else {
        c = fat_get(c);
    }
    while (written < size) {
        if (c < 2 || c >= max_clus) {           /* need a fresh cluster */
            uint32_t nc = fat_alloc();
            if (!nc) goto a2fail;
            if (prev) {
                if (aundo_n < 512) { aundo[aundo_n].clus = prev; aundo[aundo_n].old = fat_get(prev); aundo_n++; }
                fat_set(prev, nc);
            }
            if (aundo_n < 512) { aundo[aundo_n].clus = nc; aundo[aundo_n].old = 0; aundo_n++; }
            c = nc;
        }
        memz(buf, sizeof(buf));
        uint32_t take = size - written; if (take > csz) take = csz;
        memcpy_(buf, data + written, (int)take);
        if (fat_write_cluster(c, buf) != 0) goto a2fail;
        written += take;
        prev = c;
        c = fat_get(c);
    }
    /* Ordering barrier (item a): appended data durable before the chain's
     * EOC link is committed to the FAT. */
    ata_flush_cache(cur_drive);
    if (prev) {
        if (aundo_n < 512) { aundo[aundo_n].clus = prev; aundo[aundo_n].old = fat_get(prev); aundo_n++; }
        fat_set(prev, FAT_EOC);
    }
    fat_flush();
    return 0;

a2fail:
    while (aundo_n > 0) { aundo_n--; fat_set(aundo[aundo_n].clus, aundo[aundo_n].old); }
    return -1;                                  /* FAT memory restored */
}

/* ---- v2.5: mark a directory entry deleted (0xE5) -------------------------- */
int fat_delete_entry(uint32_t dirclus, const uint8_t *name83) {
    static uint8_t buf[FAT_CLUSTER_SZ_MAX];
    uint32_t c = dirclus;
    while (c >= 2 && c < clus_hi()) {
        if (fat_read_cluster(c, buf) != 0) return -1;
        for (int i = 0; i < (int)(spc * 512 / 32); i++) {
            uint8_t *en = buf + i * 32;
            if (en[0] == 0x00) return -1;               /* end of dir */
            if (en[0] == 0xE5) continue;                /* deleted */
            if (en[11] == 0x0F) continue;               /* LFN */
            int same = 1;
            for (int k = 0; k < 11; k++) if (en[k] != name83[k]) { same = 0; break; }
            if (same) {
                en[0] = 0xE5;
                return fat_write_cluster(c, buf);
            }
        }
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
    return -1;
}

/* ---- v2.55: directory integrity scan (fsck) -------------------------- */

struct fsck_walk {
    fat_fsck_cb cb;
    void       *ud;
    int         purge;
    int         problems;
};

static void fsck_strcpy(char *dst, const char *src, int maxn) {
    int i = 0;
    while (src[i] && i < maxn - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void fsck_report(struct fsck_walk *W, const char *dirpath,
                        const uint8_t *b, int slot, int kind,
                        uint32_t cl, int repairable) {
    fat_fsck_t e;
    memz(&e, sizeof(e));
    fsck_strcpy(e.path, dirpath, sizeof(e.path));
    e.cluster = cl;
    e.slot = slot;
    e.first = b[0];
    e.attr = b[11];
    memcpy_(e.raw, b, 11);
    e.kind = kind;
    e.repairable = repairable;
    W->problems++;
    W->cb(&e, W->ud);
}

static void fsck_walk_dir(struct fsck_walk *W, uint32_t dirclus,
                          const char *dirpath, int depth) {
    /* one buffer per recursion level: the shared static buffer the plain
     * directory walker uses would be clobbered by the recursive call. */
    static uint8_t bufs[7][FAT_CLUSTER_SZ_MAX];
    uint8_t *buf = bufs[depth];
    if (depth > 6) return;
    struct lfn_acc L;
    lfn_acc_reset(&L);
    int per = (int)(spc * 512 / DENT_SIZE);
    int orphan_slot = -1;
    for (uint32_t c = dirclus; c >= 2 && c < clus_hi(); ) {
        if (fat_read_cluster(c, buf) != 0) return;
        for (int i = 0; i < per; i++) {
            uint8_t *b = buf + i * DENT_SIZE;
            if (b[0] == 0x00) return;
            if (b[0] == 0xE5) { lfn_acc_reset(&L); orphan_slot = -1; continue; }
            if (b[11] == 0x0F) {
                lfn_acc_feed(&L, b);
                orphan_slot = i;
                continue;
            }
            if (b[11] & 0x08) continue;
            uint32_t cl = ((uint32_t)b[20] << 16) | ((uint32_t)b[21] << 24)
                        | (uint32_t)b[26] | ((uint32_t)b[27] << 8);
            char lfn[FS_LFN_MAX];
            int has_lfn = lfn_of_short(&L, b, lfn, sizeof(lfn));
            int orphan = ((L.expect != 0 || L.len != 0) && !has_lfn);
            lfn_acc_reset(&L);
            orphan_slot = -1;

            int badname = !fat_83_sane(b) ||
                          (has_lfn && !fat_lfn_str_sane(lfn));
            int badclust = (cl < 2 || cl >= clus_hi());

            int kind = 0, repairable = 1;
            if (badclust)      { kind = FSCK_BADCLUST;    repairable = 0; }
            else if (badname)  { kind = FSCK_BADNAME;      repairable = 1; }
            else if (orphan)   { kind = FSCK_ORPHAN_LFN;  repairable = 1; }

            if (kind) {
                fsck_report(W, dirpath, b, i, kind, cl, repairable);
                if (W->purge && repairable) {
                    /* explicit purge only: the shell cb printed the entry
                     * first.  Tombstone the short slot and any preceding
                     * consecutive LFN slots (orphan runs carry a bad or
                     * missing checksum, so match on attr alone here). */
                    for (int k = i - 1; k >= 0; k--) {
                        uint8_t *p = buf + k * DENT_SIZE;
                        if (p[11] != 0x0F) break;
                        p[0] = 0xE5;
                    }
                    b[0] = 0xE5;
                    fat_write_cluster(c, buf);
                    fat_flush();
                }
            }

            /* recurse into sane subdirectories */
            if ((b[11] & FAT_ATTR_DIR) && b[0] != '.') {
                char leaf[FS_LFN_MAX];
                if (has_lfn) fsck_strcpy(leaf, lfn, sizeof(leaf));
                else         fat_name_show(b, leaf);
                char child[160];
                fsck_strcpy(child, dirpath, sizeof(child));
                int n = slen_(child);
                if (n > 1 && child[n - 1] != '/') { child[n++] = '/'; child[n] = 0; }
                fsck_strcpy(child + n, leaf, sizeof(child) - n);
                fsck_walk_dir(W, cl, child, depth + 1);
            }
        }
        uint32_t n = fat_get(c);
        if (n == FAT_EOC) break;
        c = n;
    }
    /* leftover LFN run with no short entry at the directory tail */
    if (L.expect != 0 || L.len != 0) {
        uint8_t zero[11];
        memz(zero, 11);
        fsck_report(W, dirpath, zero, orphan_slot, FSCK_ORPHAN_LFN, 0, 1);
    }
}

int fat_fsck_scan(uint32_t root_cluster, fat_fsck_cb cb, void *ud, int purge) {
    struct fsck_walk W;
    W.cb = cb; W.ud = ud; W.purge = purge; W.problems = 0;
    fsck_walk_dir(&W, root_cluster, "/", 0);
    return W.problems;
}

/* ---- v2.82: full-volume bitmap fsck (read-only, iterative) ---------- */
/*
 * This is the second fsck pass, independent of fat_fsck_scan's directory
 * tree walk.  It scans the FAT table itself:
 *   - an explicit-queue BFS collects which clusters the tree references;
 *   - chain traces from those clusters settle reachability and flag broken
 *     links and cycles;
 *   - allocated clusters never reached from the tree are lost clusters.
 *
 * No recursion, no per-walk static buffer: the bitmap, BFS queue and the
 * one cluster scratch buffer all come from the heap and are released on
 * every exit path.  The scan reads FAT entries and directory clusters only;
 * it never calls fat_set(), fat_write_cluster() or fat_flush().
 */
int fat_fsck_volume(fat_fsck_vol_t *out) {
    fat_fsck_vol_t zero;
    memz(&zero, sizeof(zero));
    if (out) *out = zero;

    uint32_t hi = clus_hi();
    if (hi <= 2) return 0;

    uint8_t  *refc  = 0;  /* entry first-cluster refcount, capped at 2     */
    uint8_t  *dseen = 0;  /* directory clusters visited by the BFS          */
    uint8_t  *reach = 0;  /* reachable from the tree through a chain        */
    uint8_t  *onpath = 0; /* per-trace walk stamp for cycle detection       */
    uint32_t *queue = 0;  /* directory cluster BFS queue                    */
    uint8_t  *buf   = 0;  /* one directory cluster scratch buffer          */
    uint32_t lost = 0, cross = 0, bad = 0, loop = 0;
    int       rc = -1;

    refc   = (uint8_t  *)kvmalloc(hi, 0);
    dseen  = (uint8_t  *)kvmalloc(hi, 0);
    reach  = (uint8_t  *)kvmalloc(hi, 0);
    onpath = (uint8_t  *)kvmalloc(hi, 0);
    queue  = (uint32_t *)kvmalloc(hi * sizeof(uint32_t), 0);
    buf    = (uint8_t  *)kvmalloc(FAT_CLUSTER_SZ_MAX, 0);
    if (!refc || !dseen || !reach || !onpath || !queue || !buf) goto fail;
    memz(refc, (int)hi);  memz(dseen, (int)hi);
    memz(reach, (int)hi); memz(onpath, (int)hi);

    /* Phase 1: iterative BFS over the directory tree.  Every referenced
     * first cluster gets a refcount; subdirectories are enqueued. */
    uint32_t qh = 0, qt = 0;
    dseen[root_clus] = 1;
    queue[qt++] = root_clus;
    int per = (int)(spc * 512 / DENT_SIZE);

    while (qh < qt) {
        uint32_t dc = queue[qh++];
        for (uint32_t c = dc; c >= 2 && c < hi; ) {
            if (fat_read_cluster(c, buf) != 0) break;
            for (int i = 0; i < per; i++) {
                uint8_t *b = buf + i * DENT_SIZE;
                if (b[0] == 0x00) break;
                if (b[0] == 0xE5) continue;
                if (b[11] == 0x0F) continue;
                if (b[11] & 0x08) continue;
                /* skip "." and ".." : they alias the directory itself /
                 * its parent and must not count as a second reference. */
                if (b[0] == '.' && (b[1] == ' ' || b[1] == '.')) continue;
                uint32_t cl = ((uint32_t)b[20] << 16) | ((uint32_t)b[21] << 24)
                            | (uint32_t)b[26] | ((uint32_t)b[27] << 8);
                if (cl >= 2 && cl < hi) {
                    if (refc[cl] < 2) refc[cl]++;
                } else {
                    bad++;                  /* entry first cluster out of range */
                }
                if ((b[11] & FAT_ATTR_DIR) && b[0] != '.') {
                    if (cl >= 2 && cl < hi && !dseen[cl]) {
                        dseen[cl] = 1;
                        if (qt < hi) queue[qt++] = cl;
                    }
                }
            }
            uint32_t n = fat_get(c);
            if (n == FAT_EOC || n >= 0x0FFFFFF8u) break;
            if (n == 0 || n < 2 || n >= hi) break;
            c = n;
        }
    }

    /* Phase 2: trace every referenced chain.  Mark reachability, flag broken
     * links and cycles.  `onpath` carries a monotonic walk stamp so the path
     * bitmap never needs clearing between traces. */
    uint8_t stamp = 0;
    for (uint32_t s = 2; s < hi; s++) {
        /* Trace every entry-referenced chain and every directory cluster
         * the BFS visited (the root directory itself has no parent entry). */
        if (refc[s] == 0 && !dseen[s]) continue;
        stamp++;
        if (stamp == 0) stamp = 1;
        uint32_t cur = s;
        for (;;) {
            if (cur < 2 || cur >= hi) { bad++; break; }
            /* cycle test first: a revisit on the current path must win over
             * the already-settled reach mark, or a loop would read as a
             * plain shared tail and never be reported. */
            if (onpath[cur] == stamp) { loop++; break; }
            if (reach[cur]) break;
            onpath[cur] = stamp;
            reach[cur] = 1;
            uint32_t v = fat_get(cur);
            if (v == 0) { bad++; break; }
            if (v >= 0x0FFFFFF8u) break;
            if (v < 2 || v >= hi) { bad++; break; }
            /* next cluster's own entry is free: this link dangles even if
             * that cluster was reached through some other chain. */
            if (fat_get(v) == 0) { bad++; break; }
            cur = v;
        }
    }

    /* Phase 3: lost = allocated but unreachable; cross = referenced twice. */
    for (uint32_t c = 2; c < hi; c++) {
        if (fat_get(c) != 0 && !reach[c]) lost++;
        if (refc[c] >= 2) cross++;
    }

    if (out) {
        out->lost = lost; out->cross = cross;
        out->bad = bad;   out->loop = loop;
    }
    rc = 0;

fail:
    if (buf)    kvmfree(buf);
    if (queue)  kvmfree(queue);
    if (onpath) kvmfree(onpath);
    if (reach)  kvmfree(reach);
    if (dseen)  kvmfree(dseen);
    if (refc)  kvmfree(refc);
    return rc;
}

/* ---- R17 shutdown flush / clean marker ---------------------------------- */
/* fs_sync_all(): journaled FAT entries + FSInfo rewrite for every mounted
 * volume.  Reads/writes go through the existing ATA PIO backend; no second
 * block driver is registered. */
void fs_sync_all(void) {
    int saved = g_active;
    for (int i = 0; i < FAT_VOL_MAX; i++) {
        if (!g_vol[i].d_present) continue;
        g_active = i;
        cc_valid = 0;
        fat_flush();
    }
    g_active = saved;
}

static void fat_ser_dec(int n) {
    char b[8]; int o = 0;
    if (n <= 0) { ser_putc('0'); return; }
    while (n > 0) { b[o++] = (char)('0' + (n % 10)); n /= 10; }
    while (o) ser_putc(b[--o]);
}

/* fat_mark_clean(): set the CatOS clean-shutdown marker in the FSInfo sector
 * of every mounted volume.  This FAT32 layout has no published BPB
 * clean-shutdown bit; the marker therefore lives in the reserved FSInfo byte
 * 0x1F0: 0x55 = clean, 0x00 = unclean/dirty.  Each volume's byte is read
 * back after the write and the compare result goes to the serial line as
 * `FAT:clean-mark=ok|fail vol=N`.
 * NOTE: this 0x1F0 marker has no boot-time consumer yet this round; the
 * crash check still relies on the /BOOTLOG.BIN clean record written by
 * diag.c.  A boot-time reader for this marker is a follow-up item.
 * Returns 0 when every mounted volume marked + readback matches, -1 when
 * no volume is mounted or any volume's ATA read/write failed. */
int fat_mark_clean(void) {
    int saved = g_active;
    int present = 0, fail = 0;
    for (int i = 0; i < FAT_VOL_MAX; i++) {
        if (!g_vol[i].d_present) continue;
        present++;
        g_active = i;
        uint8_t sec[512];
        uint8_t back[512];
        int ok = 0;
        if (ata_read(cur_drive, part_start + 1, 1, sec) == 0) {
            sec[0x1F0] = 0x55;
            if (ata_write(cur_drive, part_start + 1, 1, sec) == 0 &&
                ata_read(cur_drive, part_start + 1, 1, back) == 0 &&
                back[0x1F0] == 0x55)
                ok = 1;
        }
        ser_write("FAT:clean-mark=");
        ser_write(ok ? "ok" : "fail");
        ser_write(" vol=");
        fat_ser_dec(i);
        ser_write("\n");
        if (!ok) fail++;
    }
    g_active = saved;
    if (present == 0 || fail > 0) return -1;
    return 0;
}
