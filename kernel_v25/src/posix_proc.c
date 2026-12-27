/*
 * posix_proc.c -- v2.83 minimal POSIX process-compat layer (posix-1206).
 *
 * Implements the minimum closed loop on top of the existing task/scheduler
 * primitives.  This file holds the NEW process semantics; the legacy spawn,
 * wait, pipe and shell paths in task.c/shell.c are not changed.  Existing
 * syscall numbers keep their meaning; fork/exec/waitpid are appended slots.
 *
 *   fork()   : clone-variant child.  The user address space is shared
 *              copy-on-write (v2.98 COW): writable present pages stay with
 *              the same frame, mapped read-only in both spaces; a write
 *              faults and the kernel breaks COW into a private copy.
 *              Credentials are inherited.  The child resumes the same
 *              syscall return with eax=0; the parent receives the child tid.
 *   exec()   : replace the current task's image in place (task_exec_into_
 *              current, shared loader), then enter the new entry frame
 *              directly -- the old image is abandoned.
 *   waitpid(): reap a child and report either the normal exit status or a
 *              signal-terminated distinction (WIFEXITED / WIFSIGNALED).
 *
 * No capability/scheduler semantics from sec.c are modified here.
 */

#include "task.h"
#include "posix_proc.h"
#include "paging.h"
#include "vma.h"
#include "cpu.h"
#include "kstring.h"
#include <stdint.h>

/* per-slot kernel stack size; mirrors the static task_kstacks[][8192] in
 * task.c (kept local so this file does not reach that static array). */
#define POSIX_KSTACK_SZ 8192u

/* Clone the parent's user address space into `dst` (v2.98 fork COW).
 *
 * Present user-writable pages are NOT copied: parent and child share the same
 * physical frame, mapped read-only in both spaces.  The first ring3 write to
 * such a page faults on the present RO PTE; the fault path (vma.c) breaks
 * COW -- allocates a private copy, remaps RW in the faulting space, and
 * releases the shared frame.  Present read-only pages (code / vsyscall thunk)
 * keep the old private-copy behavior: they are never written, so sharing
 * them would add risk without a saving.
 *
 * The VMA list is mirrored node-for-node (writable flag preserved); the RO
 * PTE state is the COW marker, the VMA flag still describes the region. */
static int clone_user_space(task_t *dst, task_t *src) {
    for (uint32_t va = USER_IMAGE_BASE; va < USER_EXT_END; va += 4096u) {
        uint32_t pa = task_virt_to_phys(&src->space, va);
        if (!pa) continue;
        if (!task_page_is_user(&src->space, va)) continue;  /* supervisor mirror */

        if (!task_pte_writable(&src->space, va)) {
            /* RO page: private copy as before (no COW sharing).  Map the
             * copy RW in the child, matching the pre-COW clone behavior. */
            void *nf = kzalloc_frame();
            if (!nf) return -12;
            uint32_t npa = (uint32_t)nf;
            memcpy((void *)npa, (void *)pa, 4096u);
            if (task_map_page(&dst->space, va, npa, 1) != 0) {
                frame_free(npa);
                return -12;
            }
            continue;
        }

        /* RW page: share the frame.  Downgrade the parent PTE to RO first so
         * a parent store also faults and breaks COW; then install the same
         * frame RO in the child. */
        frame_share(pa);
        if (task_map_page(&src->space, va, pa, 0) != 0) {
            frame_free(pa);                 /* undo share: parent untouched */
            return -12;
        }
        if (task_map_page(&dst->space, va, pa, 0) != 0) {
            task_map_page(&src->space, va, pa, 1);  /* restore parent RW */
            frame_free(pa);                 /* undo share */
            return -12;
        }
    }
    for (vma_t *v = src->vm; v; v = v->next) {
        vma_t *nv = vma_new(v->start, v->end, v->kind, v->writable);
        if (!nv) return -12;
        dst->vm = vma_insert(dst->vm, nv);
    }
    return 0;
}

int posix_fork(task_t *cur, int_frame_t *f) {
    if (!cur || cur->ring0) return -1;          /* fork only from ring3 CE */

    task_t *ch = task_alloc_slot();
    if (!ch) return -1;

    if (task_space_create(&ch->space) != 0) return -1;
    ch->vm = 0;   /* free slot may carry a stale list head; start fresh */

    int rc = clone_user_space(ch, cur);
    if (rc != 0) {
        task_space_destroy(&ch->space);
        while (ch->vm) { vma_t *v = ch->vm; ch->vm = v->next; vma_free(v); }
        return rc;
    }

    int slot = ch->tid;
    uint8_t *ks = task_kstack_buf(slot);
    if (!ks) {
        task_space_destroy(&ch->space);
        return -1;
    }
    uint32_t ks_top = (uint32_t)ks + POSIX_KSTACK_SZ;
    memset(ks, 0, POSIX_KSTACK_SZ);

    /* credentials + resource inheritance */
    ch->uid = cur->uid;
    ch->gid = cur->gid;
    ch->caps = cur->caps;
    ch->ring0 = 0;
    ch->out_pipe = cur->out_pipe;
    ch->in_pipe = cur->in_pipe;
    memcpy(ch->out_file, cur->out_file, sizeof(ch->out_file));
    ch->out_append = cur->out_append;
    ch->bg_mode = 0;
    ch->daemon = 0;
    ch->pending_sig = 0;
    ch->heap_end = cur->heap_end;
    task_heap_root_set(slot, task_heap_root_get(cur->tid));

    /* thread scaffolding: this is a single-threaded child process */
    ch->proc = 0; ch->is_thread = 0; ch->detached = 0;
    ch->tls_va = 0; ch->thr_stack_va = 0; ch->thread_ret = 0;
    ch->waiter = 0; ch->kstack_va = 0;

    ch->parent = cur;
    ch->pgid = cur->pgid;
    ch->exit_code = 0;
    ch->exit_sig = 0;
    ch->wake_tick = 0;
    ch->fpu_used = 0;
    ch->ls_count = 0; ch->ls_step = 0;
    ch->cpu_ticks = 0;
    ch->log_head = 0; ch->log_tail = 0; ch->log_lost = 0;
    {
        int i = 0;
        while (cur->name[i] && i < 14) { ch->name[i] = cur->name[i]; i++; }
        ch->name[i] = 0;
    }

    /* clone the current syscall-return frame; the child resumes with eax=0.
     * NOTE: keep the full frame copy -- the TLS descriptor (%gs) and any
     * selector inherited from the parent must survive; normalizing the
     * segs to UDATA regresses the ring3 resume (TLS deref #PF). */
    int_frame_t *cf = (int_frame_t *)(ks_top - sizeof(int_frame_t) - 16u);
    memcpy(cf, f, sizeof(*cf));
    cf->eax = 0;
    ch->kstack_top = ks_top;
    ch->ksp = (uint32_t)cf;
    ch->resume_frame = 1;
    ch->state = T_READY;

    return slot;
}

int posix_exec_current(task_t *cur, const char *path, int argc, char **argv) {
    if (!cur || cur->ring0) return -1;

    int rc = task_exec_into_current(path, argc, argv, cur->uid);
    if (rc < 0) return rc;

    /* Enter the freshly loaded image directly on its own entry frame.
     * This never returns: the old image and its syscall frame are abandoned,
     * the same way a fresh spawned task is first entered through its frame.
     *
     * NOTE (posix-1206): the trap-frame-rewrite + normal-return variant from
     * RCA 4.3 was tried live and regressed (ring3 #PF entering the new
     * image); the working path keeps the loader frame resume.  The active-
     * stack overlap concern C1 is mitigated here by the kstack scrub guard
     * in ce_load_into (scrub only when t != cur_task). */
    cur->state = T_RUNNING;
    tss_set_kstack(cur->kstack_top);
    cpu_cr3_write(cur->space.dir);
    cpu_frame_resume(cur->ksp, cur->space.dir, cur->kstack_top);
    __builtin_unreachable();
}

int posix_waitpid(task_t *cur, int pid, uint32_t *status_u, int options) {
    (void)options;
    /* Raw slot lookup: the legacy background-job autoreap may have already
     * moved a killed child to T_UNUSED before we block; task_by_tid filters
     * those out, so read the retained status straight from the slot. */
    task_t *ch = task_slot_raw(pid);
    if (!ch || ch->tid != pid || ch->parent != cur) return -1;

    while (ch->state != T_ZOMBIE && ch->state != T_UNUSED)
        task_block(T_WAIT_CHILD);

    uint32_t st;
    if (ch->exit_sig)
        st = POSIX_W_SIGNALED | (uint32_t)(ch->exit_sig & 0x7Fu);
    else
        st = (uint32_t)(ch->exit_code & 0xFFu);

    if (status_u && copy_to_user(cur, status_u, &st, 4) != 0) return -3;

    ch->state = T_UNUSED;                 /* reap */
    return pid;
}
