#ifndef DL_H
#define DL_H

/* dl.h -- CSO1 (CatOS Shared Object v1) runtime dynamic-linker interface.
 *
 * CSO1 is a deliberately small shared-library format: a flat PE-style image
 * linked at a FIXED virtual base inside USER_LIB_BASE..USER_LIB_END, plus an
 * export table and a string blob that the kernel reads at dlopen() time.
 * No relocation engine is required -- the linker base IS the load address.
 *
 * File layout (all integers little-endian):
 *
 *   offset  size   field
 *   0       4      magic "CSO1"
 *   4       4      version (1)
 *   8       4      load base VA (page aligned, in the library zone)
 *   12      4      image_size (code+data bytes, > 0)
 *   16      4      bss_size (zeroed bytes following the image)
 *   20      4      api_offset (offset of the 4-byte API pointer slot,
 *                   0xFFFFFFFF = none)
 *   24      4      export_off (file offset of the export table)
 *   28      4      export_cnt
 *   ...    8*cnt   export entries: { name_off, func_off }
 *   ...    N       name blob (NUL-terminated export names)
 *   ...    image_size  raw image bytes
 *
 * The kernel injects the vsyscall table pointer into the API slot at load
 * time (same mechanism as CE01), so a library calls the OS through exactly
 * the same append-only catos_api_t table a normal .ce program uses.
 *
 * Only the raw image is copied into the task's address space.  The export
 * metadata lives in a kernel frame so dlsym() never has to read user memory.
 */

#include <stdint.h>
#include "paging.h"
#include "fs.h"

#define CSO_MAGIC0 'C'
#define CSO_MAGIC1 'S'
#define CSO_MAGIC2 'O'
#define CSO_MAGIC3 '1'
#define CSO2_MAGIC3 '2'
#define CSO_VERSION  1u
#define CSO2_VERSION 2u

/* R_386 relocation types (mirror ELF32 i386 codes).  2C-2 implements
 * 1/2/6/7/8; every other code is rejected explicitly by the loader.
 * Type 8 R_386_RELATIVE is a base-relative fixup (`*slot = base + old`),
 * which a PIC -shared library always emits; approved for support. */
#define R_386_32        1u
#define R_386_PC32      2u
#define R_386_GLOB_DAT  6u
#define R_386_JMP_SLOT  7u
#define R_386_RELATIVE  8u
#define R_386_IRELATIVE 42u  /* x86-32 IFUNC: resolver VA in slot; call, store result */

#define CSO_NO_API   0xFFFFFFFFu

/* Build-time/runtime limits (kernel rejects anything larger). */
#define CSO_MAX_IMAGE    0x10000u   /* 64 KiB of code+data per library */
#define CSO_MAX_BSS      0x10000u   /* 64 KiB of bss */
#define CSO_MAX_EXPORTS  128u
#define CSO_MAX_NAMES    2048u
#define CSO_MAX_FILE     (0x10000u + 0x10000u + 0x4000u)
#define MAX_DL_MODULES   16
#define DL_MAX_RO_PAGES  16          /* image <= 64 KiB => <= 16 RO frames */

typedef struct {
    uint8_t  magic[4];
    uint32_t version;
    uint32_t base;
    uint32_t image_size;
    uint32_t bss_size;
    uint32_t api_offset;
    uint32_t export_off;
    uint32_t export_cnt;
    /* CSO2 v2 fields (zero / absent for CSO1 v1 files). */
    uint32_t rela_off;        /* file offset of rela table, 0 = none */
    uint32_t rela_cnt;
    uint32_t text_end;        /* RO span end offset from base (text+rodata) */
    uint32_t data_end;        /* RW .data end offset from base; bss follows */
    uint32_t init_array_off;  /* offset from base; 0 = none */
    uint32_t init_array_cnt;
    uint32_t fini_array_off;
    uint32_t fini_array_cnt;
} cso_header_t;                     /* 64 bytes v2; first 32 shared with v1 */

/* CSO2 rela entry (12 bytes, LE). */
typedef struct {
    uint32_t r_offset;       /* offset from base where the reloc applies */
    uint32_t r_info;         /* type: low16, sym_idx: high16 */
    int32_t  r_addend;
} cso_rela_t;

typedef struct {
    uint32_t name_off;              /* offset into the name blob */
    uint32_t sym_off;               /* offset from the library base VA (function or data symbol) */
} cso_export_t;                     /* 8 bytes */

typedef struct dl_shared dl_shared_t;

/* Global shared state for one loaded library (2C-3 block ③).  Keyed by the
 * source file's first cluster (NOT by task/pid): the same library mapped into
 * several tasks shares one set of read-only physical frames and one metadata
 * frame.  The [0,text_end) RO span is mapped read-only into every opener;
 * the [text_end,data_end) .data span and .bss stay private per task. */
struct dl_shared {
    int      used;
    uint32_t cluster;
    uint32_t base;
    uint32_t image_size;
    uint32_t bss_size;
    uint32_t span;                  /* image+bss, page-rounded */
    uint32_t text_end;              /* RO span offset from base */
    uint32_t data_end;              /* RW .data end offset from base */
    uint32_t api_offset;
    uint32_t rela_off;
    uint32_t rela_cnt;
    uint32_t export_cnt;
    uint32_t init_off;
    uint32_t init_cnt;
    uint32_t fini_off;
    uint32_t fini_cnt;
    uint32_t fsize;
    uint32_t image_off;
    char     path[FS_NAME_MAX];
    int      refcnt;                /* tasks currently holding this library */
    int      ro_cnt;
    uint32_t ro_pa[DL_MAX_RO_PAGES]; /* shared RO physical frames */
    uint8_t *meta;                  /* shared exports + names kernel frame */
    uint32_t meta_bytes;
    uint8_t *rela;                  /* shared rela kernel frame (0 = none) */
};

typedef struct {
    int      used;
    int      handle;                /* small positive integer, 1..N */
    int      owner_tid;
    uint32_t base;
    uint32_t span;
    uint32_t export_cnt;
    dl_shared_t *sh;                /* back-pointer to the global shared state */
} dl_module_t;

/* Return codes (negative errno, matching the rest of the syscall ABI). */
#define DL_OK            0
#define DL_ERR_NOENT    -1
#define DL_ERR_INVAL    -3
#define DL_ERR_FULL     -4
#define DL_ERR_NOMEM   -12
#define DL_ERR_BADH    -22          /* bad handle / unknown symbol */
#define DL_ERR_RELOC    -8          /* unsupported / rejected relocation */

/* Shared relocation engine (2C-1 block ①).  Applies one resolved relocation
 * to the mapped task space.  base is the load VA; loc_off is the offset from
 * base of the slot; sym_val is the resolved symbol VA (0 if the reloc has no
 * symbol); addend is the ELF/CSO2 addend.  Returns 0 on success,
 * DL_ERR_RELOC on an unsupported type or out-of-range slot.  Used by both
 * the CSO2 dlopen path and the ELF executable loader. */
int dl_reloc_apply(struct task_space *sp, uint32_t base, uint32_t img_size,
                   uint32_t loc_off, uint32_t type, uint32_t sym_val,
                   int32_t addend);

struct task;

int   dl_open(struct task *t, const char *path);
void *dl_sym(struct task *t, int handle, const char *name);
int   dl_close(struct task *t, int handle);
/* Release only the kernel-side metadata of every module owned by t; the
 * caller (task_cleanup) unmaps/frees the user pages via task_space_destroy. */
void  dl_close_all(struct task *t);

#endif /* DL_H */
