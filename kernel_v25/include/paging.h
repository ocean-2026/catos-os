#ifndef PAGING_H
#define PAGING_H

#include <stdint.h>

/* paging.c - frame allocator + per-task address spaces (see cpu.h for the
 * descriptor/interrupt side).
 *
 * v2.6 P0: VMA (virtual memory area) infrastructure replaces the old
 * fixed layout (image/heap/stack at hardcoded offsets).  Each ring3
 * task now carries a sorted linked list of VMA descriptors describing
 * every mapped region in its address space.  The CE loader still lays
 * out image/vsyscall/stack at the legacy offsets so all existing .ce
 * binaries keep working unchanged; new ELF loaders will build VMA lists
 * from PT_LOAD entries instead.
 */

void     paging_init(uint32_t mem_lower_kb, uint32_t mem_upper_kb);
uint32_t paging_kdir(void);
uint32_t paging_phys_top(void);   /* v2.67: end of the identity-mapped window */
uint32_t paging_map_top(void);    /* end of the identity-mapped PSE window */

uint32_t frame_alloc(void);
void     frame_stats(uint32_t *total, uint32_t *used);   /* 4 KiB frames */
void     frame_free(uint32_t pa);
void     frame_share(uint32_t pa);    /* fork COW: another space maps this frame */
uint8_t  frame_ref(uint32_t pa);      /* current refcount (1 = single-owned) */
void    *kzalloc_frame(void);          /* one zeroed frame, kernel-virtual */

typedef struct task_space {
    uint32_t dir;
    uint32_t pt;        /* user page table for PDE 8  (0x2000000..0x2400000) */
    uint32_t pt2;       /* user page table for PDE 9  (0x2400000..0x2800000),
                         * ELF images and anonymous mmap live here */
    uint32_t pt3;       /* user page table for PDE 10 (0x2800000..0x2C00000),
                         * Linux ELF anonymous mmap/brk spillover; lazily
                         * allocated on first Linux mmap (CE tasks stay 0). */
    uint32_t pt4;       /* user page table for PDE 512/513 (0x08000000..
                         * 0x08800000), static non-PIE ELF loaded at its
                         * link base; lazily allocated on first ET_EXEC map. */
} task_space_t;

int      task_space_create(task_space_t *s);
int      task_space_ensure_pt3(task_space_t *s);  /* lazy PDE 10 PT install */
int      task_space_ensure_pt4(task_space_t *s);  /* lazy PDE 512/513 PT install */
int      task_map_page(task_space_t *s, uint32_t vaddr, uint32_t pa, int user_writable);
int      task_unmap_page(task_space_t *s, uint32_t vaddr);   /* frees the frame */
/* Stage 2B: clear the user PTE without freeing the frame (shared file cache). */
void     task_scrub_page(task_space_t *s, uint32_t vaddr);
uint32_t task_virt_to_phys(task_space_t *s, uint32_t vaddr);
int      task_page_is_user(task_space_t *s, uint32_t vaddr);
int      task_pte_writable(task_space_t *s, uint32_t vaddr);
void     task_space_destroy(task_space_t *s);
/* #D11 guard self-test: verify a user map cannot overwrite a supervisor-only
 * mirror of a kernel static frame. Prints a [guard] result line to COM1. */
void     paging_static_slot_guard_selftest(void);

/* Stage 3A-1: supervisor-only high-window map/unmap (kvheap backing). */
void     paging_kmap(uint32_t va, uint32_t pa, int uc);
uint32_t paging_kunmap(uint32_t va);   /* returns old frame PA, 0 if absent */

/* ---- VMA type and management ----------------------------------------- */
/* vma_kind values for vma_new(). */
#define VMA_IMAGE  0        /* program code/data (read-write or read-only) */
#define VMA_VSYSCALL 1      /* per-task syscall thunk page (read-only) */
#define VMA_ANON   2        /* anonymous: heap, stack, mmap'd pages */
#define VMA_MMAP   3        /* file-backed mmap (future ELF loader) */
#define VMA_LIB    4        /* CSO1 fixed-base shared object (Stage 2A) */

typedef struct vma {
    uint32_t  start;     /* inclusive */
    uint32_t  end;       /* exclusive */
    uint8_t   kind;
    uint8_t   writable;  /* 0 = read-only (e.g. code page, vsyscall) */
    uint8_t   guard_pages; /* leading pages kept unmapped (mmap only) */
    uint8_t   ref_count;    /* for future COW / shared maps */
    struct vma *next;    /* sorted by start ascending */
} vma_t;

/* allocate an empty VMA node (kernel heap; never fails under normal load) */
vma_t *vma_new(uint32_t start, uint32_t end, uint8_t kind, uint8_t writable);
/* destroy a VMA node and free its (optional) frame(s) if the VMA is empty */
void   vma_free(vma_t *v);
/* insert `v` into `list` in address-order; asserts no overlap with
 * existing VMAs (caller must check before calling).  Returns the new
 * head of the list. */
vma_t *vma_insert(vma_t *list, vma_t *v);
/* remove `v` from `list`; returns the new head. */
vma_t *vma_remove(vma_t *list, vma_t *v);
/* find the VMA containing `addr`; returns NULL if not in any region. */
vma_t *vma_find(const vma_t *list, uint32_t addr);
/* walk `list` and call `fn(user_data, vma)` for every entry. */
void   vma_foreach(const vma_t *list,
                   void (*fn)(void *ud, const vma_t *v), void *ud);

/* check whether `addr` lies in any VMA in the list. */
int    vma_contains(const vma_t *list, uint32_t addr);

/* ---- legacy layout constants (kept for CE compat only; new loaders
 *      must not depend on them) ---------------------------------------- */
#define USER_IMAGE_BASE 0x2000000u
#define USER_VSYSCALL   0x2080000u
#define USER_HEAP_BASE  0x2100000u
/* B1/v2.92.9: the per-task heap is raised so the self-hosting cc.ce can draw
 * its full source/token/code working set from the per-task heap instead of
 * falling back to the tiny static buffers.  The heap lives in PDE 8
 * (0x2100000..0x2400000) and must stay below USER_ARENA_END so it never
 * reaches the mmap extension arena in PDE 9.
 *
 * LAYOUT (v2.92.9 2026-12-24 -- heap 2.75 MiB, stack at top of PDE 8):
 * The heap VMA is [0x2100000, 0x23C0000) (0x2C0000 = 2.75 MiB).  The stack
 * VMA is [0x23E0000, 0x2400000) (128 KiB), with one guard page at 0x23D0000
 * and 128 KiB of slack between heap end and stack floor.  Stack top is
 * exactly USER_ARENA_END, the exclusive end of PDE 8; task.c maps the stack
 * from these macros only. */
#define USER_HEAP_MAX   0x2C0000u      /* 2.75 MiB (v2.92.9 2026-12-24) */
#define USER_STACK_TOP  0x2400000u
/* 128 KiB stack, relocated up (R9).
 * Floor 0x23E0000, top 0x2400000; inside PDE 8, clear of heap end 0x23C0000. */
#define USER_STACK_SZ   0x20000u       /* 128 KiB */
/* One unmapped page directly below the user stack.  A stack overflow that
 * steps past the last mapped stack page lands here, and the page-fault
 * path labels it STACK OVERFLOW instead of the generic "page fault". */
#define USER_STACK_GUARD (USER_STACK_TOP - USER_STACK_SZ - 0x1000u)
#define USER_ARENA_END  0x2400000u

/* ---- extension arena: PDE 9 (36..40 MiB, one 4 KiB page table) --------
 * Home of ELF images (PIE, ASLR-slid base) and anonymous mmap regions.
 * All of it is lazy-mapped: pages appear on first touch via the VMA
 * page-fault path. */
#define USER_EXT_BASE   0x2400000u
#define USER_EXT_END    0x2800000u
#define USER_EXT_SIZE   (USER_EXT_END - USER_EXT_BASE)
#define PDE_USER_EXT    9u

/* ---- Linux ELF anonymous-mmap spillover zone (PDE 10, 4 MiB) -----------
 * The PDE 9 anon zone is shared with ELF images and the CSO1 library
 * zone; a static i386 musl/glibc binary plus its mmap'd heap/thread
 * stacks needs headroom that PDE 9 cannot spare.  PDE 10 is a third
 * private page table, allocated lazily per Linux task; CE tasks never
 * touch it, so the legacy CE layout is unchanged. */
#define USER_MMAP_BASE  0x2800000u
#define USER_MMAP_END   0x2C00000u
#define PDE_USER_MMAP   10u

/* ---- static non-PIE ELF link-base zone (PDE 512/513, 128 MiB) -----------
 * ET_EXEC images are mapped at their link-time p_vaddr (typical static i386
 * at 0x08048000) instead of being slid into the extension arena.  Their own
 * absolute immediates/pointer slots are valid only against that fixed base,
 * so sliding them would break the image.  The zone spans 0x08000000..
 * 0x08800000; the private PT is allocated lazily on the first ET_EXEC map. */
#define USER_EXEC_BASE  0x08000000u
#define USER_EXEC_END   0x08800000u
#define PDE_USER_EXEC   32u      /* 0x08000000>>22 = 32; PDE 33 = 0x08400000 */

/* ---- CSO1 shared-object zone (Stage 2A) -------------------------------
 * Reserved at the TOP of PDE 9 so the anonymous mmap / PIE first-fit scan
 * never reaches it.  The base addresses are fixed at build time (CSO1 has
 * no relocation pass); the kernel must NOT raise USER_IMAGE_BASE /
 * CE_LOAD_BASE to make room.
 *
 *   0x2400000 .. 0x2700000  anonymous mmap + PIE images (3 MiB)
 *   0x2700000 .. 0x2780000  CSO1 fixed-base libraries (512 KiB)
 *   0x2780000 .. 0x2800000  reserved headroom (untouched)
 *
 * Per-module span is image(64 KiB) + bss(64 KiB) rounded to pages, so the
 * 512 KiB zone holds at most MAX_DL_MODULES=4 concurrent libraries; total
 * shared .text is capped by the same 512 KiB.  Cross-task text sharing and
 * reference counting are Stage 2C work (deferred); Stage 2A maps each
 * module into the opening task's own frames. */
#define USER_LIB_BASE   0x2700000u
#define USER_LIB_END    0x2780000u
#define USER_LIB_SIZE   (USER_LIB_END - USER_LIB_BASE)

/* ---- VBE linear framebuffer -------------------------------------------
 * Map a PCI MMIO framebuffer into the KERNEL page directory (identity,
 * supervisor-only, 4 KiB pages).  Returns the usable virtual address
 * (== phys) or 0 on failure.  The high PDEs are ALSO mirrored into
 * every ring3 directory as supervisor-only entries, so the kernel can
 * draw while running on a caller's CR3; user code still cannot reach
 * VRAM (no US bit), which keeps the framebuffer supervisor-only. */
void *vbe_lfb_map(uint32_t phys, uint32_t size);
/* Keep one ring3 directory in sync with the LFB PDEs (called at the top
 * of isr_syscall).  No-op once synchronised; flushes TLB on a change. */
void paging_sync_lfb_dir(uint32_t dir_phys);

#endif
