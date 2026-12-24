/* vma.h -- anonymous mmap entry points (declared out of paging.h because
 * they take a task_t, which cannot be forward-declared: task.h typedefs
 * an anonymous struct; paging.h must stay includable from task.h). */
#ifndef VMA_H
#define VMA_H

#include "task.h"

/* anonymous mmap in the extension arena (PDE 9, 36..40 MiB).
 * len is rounded up to whole pages; the region is backed lazily by the
 * page-fault path.  Returns the user address (8 KiB past the VMA start,
 * so an underrun hits a guard page) or 0 on failure. */
uint32_t vma_mmap_anon(task_t *t, uint32_t len, int writable);

/* undo an mmap: unmap + free the pages in [addr, addr+len).  The range
 * must sit inside one anonymous mapping in the extension arena.
 * Returns 0, or a negative errno (-22 EINVAL). */
int      vma_munmap(task_t *t, uint32_t addr, uint32_t len);

/* Linux ELF anonymous mmap in the PDE 10 spillover zone (0x2800000..0x2C00000).
 * Lazily backed by the page-fault path; returns the user address (guard
 * past the VMA start) or 0 on OOM. */
uint32_t vma_lx_mmap_anon(task_t *t, uint32_t len, int writable);

/* undo a Linux mmap in the PDE 10 zone.  Returns 0, or -22 EINVAL. */
int      vma_lx_munmap(task_t *t, uint32_t addr, uint32_t len);

/* list ops (posix-1206 fork clones the parent's VMA list through these). */
vma_t    *vma_new(uint32_t start, uint32_t end, uint8_t kind, uint8_t writable);
void      vma_free(vma_t *v);
vma_t    *vma_insert(vma_t *list, vma_t *v);

#endif /* VMA_H */
