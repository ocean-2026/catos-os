/*
 * abi_call.c -- K6: synchronous cross-process ABI call relay.
 *
 * Flow (design K6 §2.3 / §5):
 *   1 validate request, resolve handle, ownership/visibility, depth-1 gate
 *   2 copy the caller's buf into the kvheap bounce (never the 8 KiB stack)
 *   3 park the consumer, snapshot the provider's saved ring3 frame, build a
 *     one-shot dispatch frame on the provider kernel stack
 *   4 switch CR3 to the provider and resume it at its dispatch_va
 *   5 the provider dispatch returns to the return trampoline, which traps the
 *     internal SYS_ABI_RETURN; the trap handler restores both sides and
 *     resumes the consumer with the provider's result in frame->eax.
 *
 * The kernel holds no lock across the address-space switch: the table lookups
 * run in a short preempt-disabled section, released before resuming the
 * provider.  Depth is capped at 1: a provider servicing a request that issues
 * another abi_call is rejected with ABI_EDEADLK.
 */

#include "abi_reg.h"
#include "task.h"
#include "kvheap.h"
#include "cpu.h"
#include "vma.h"
#include "user.h"
#include "kstring.h"
#include "paging.h"

/* 64 KiB bounce, lazy-allocated on the first buffered call (kvheap extent). */
static void *g_bounce = 0;

/* one in-flight RPC (single-processor, non-preemptive kernel). */
static struct {
    int            active;
    task_t        *consumer;
    task_t        *provider;
    int            provider_tid;
    abi_entry_t   *entry;
    int_frame_t    prov_old;        /* provider's saved frame, restored after */
    uint32_t       prov_old_ksp;
    int            prov_old_resume;
    int            prov_old_state;
    int32_t        result;
} g_rpc;

/* ---- 103: abi_call ------------------------------------------------------- */

int abi_reg_call(task_t *caller, int_frame_t *f, const abi_call_req_t *ureq) {
    if (!caller || !f || !ureq) return ABI_EINVAL;

    /* depth-1 gate (before any user-memory touch): the provider currently
     * servicing this RPC must not re-enter abi_call from its dispatch.  This
     * needs no user access, so it must run ahead of validate/copy so a nested
     * call is rejected cleanly instead of faulting on the staged frame. */
    if (g_rpc.active &&
        (g_rpc.provider == caller || g_rpc.provider_tid == caller->tid)) {
        return ABI_EDEADLK;
    }

    if (validate_uaddr(caller, (uint32_t)ureq, sizeof(*ureq)) != 0)
        return ABI_EFAULT;
    abi_call_req_t req;
    if (copy_from_user(caller, &req, ureq, sizeof(req)) != 0)
        return ABI_EFAULT;

    if (req.handle <= 0) return ABI_EINVAL;
    if (req.method < 0) return ABI_EINVAL;
    if (req.len > ABI_BUF_MAX) return ABI_EMSGSIZE;

    preempt_disable();
    abi_entry_t *e = abi_reg_get(req.handle);
    if (!e) { preempt_enable(); return ABI_ESRCH; }
    if (!abi_reg_visible(caller, e)) { preempt_enable(); return ABI_EPERM; }
    if (req.method >= (int)e->n_methods) { preempt_enable(); return ABI_EINVAL; }

    const abi_method_t *m = &e->methods[req.method];
    int want_buf = (m->flags & ABI_MF_BUF) != 0;
    if (!want_buf && req.buf != 0) { preempt_enable(); return ABI_EINVAL; }
    if (want_buf && req.len > 0) {
        if (req.buf == 0) { preempt_enable(); return ABI_EINVAL; }
        preempt_enable();
        if (validate_uaddr(caller, (uint32_t)req.buf, req.len) != 0)
            return ABI_EFAULT;
        if (!g_bounce) {
            g_bounce = kvmalloc(ABI_BUF_MAX, 16);
            if (!g_bounce) return ABI_ENOMEM;
        }
        if (copy_from_user(caller, g_bounce, req.buf, req.len) != 0)
            return ABI_EFAULT;
    } else {
        preempt_enable();
    }

    task_t *prov = task_by_tid(e->owner_tid);
    if (!prov || prov->state == T_ZOMBIE || prov->state == T_UNUSED ||
        prov->ring0) {
        return ABI_ESRCH;
    }

    /* ---- park consumer, snapshot provider context ---------------------- */
    preempt_disable();

    /* Snapshot the provider's saved kernel-context bookkeeping.  The parked
     * provider may hold EITHER an ISR frame (resume_frame=1) OR a cooperative
     * cpu_switch_to context (resume_frame=0); only the former carries a valid
     * int_frame_t / user esp. */
    int_frame_t *old = (int_frame_t *)prov->ksp;
    g_rpc.prov_old = *old;
    g_rpc.prov_old_ksp = prov->ksp;
    g_rpc.prov_old_resume = prov->resume_frame;
    g_rpc.prov_old_state = prov->state;

    /* build the one-shot dispatch frame on the provider kernel stack */
    int_frame_t *fr = (int_frame_t *)(prov->kstack_top -
                                      sizeof(int_frame_t) - 16);
    memset(fr, 0, sizeof(*fr));
    fr->eip = e->dispatch_va;
    fr->cs = SEL_UCODE;
    fr->eflags = 0x202;
    fr->ss = SEL_UDATA;
    fr->ds = fr->es = fr->fs = SEL_UDATA;
    fr->gs = SEL_TLS;

    /* cdecl argument frame on the provider user stack:
     *   [ret=stub][method][a0][a1][a2][a3][buf][len]
     * Use a fresh high slot inside the provider's stack VMA: a cooperative
     * parked context has no saved user esp, so it cannot be derived from the
     * old frame.  The slot is reused only after dispatch has returned. */
    uint32_t new_usp = (USER_STACK_TOP - 0x400u) & ~15u;
    uint32_t buf_va = want_buf ? (uint32_t)g_bounce : 0u;
    uint32_t words[8] = {
        ABI_RET_STUB_VA,
        (uint32_t)req.method,
        req.a0, req.a1, req.a2, req.a3,
        buf_va, req.len,
    };
    if (copy_to_user(prov, (void *)new_usp, words, sizeof(words)) != 0) {
        preempt_enable();
        return ABI_EFAULT;
    }
    fr->esp = new_usp;

    /* park the consumer on its current kernel stack frame */
    caller->ksp = (uint32_t)f;
    caller->resume_frame = 1;
    caller->state = T_WAIT_CHILD;

    e->in_call++;
    g_rpc.active = 1;
    g_rpc.consumer = caller;
    g_rpc.provider = prov;
    g_rpc.provider_tid = prov->tid;
    g_rpc.entry = e;
    g_rpc.result = 0;

    prov->ksp = (uint32_t)fr;
    prov->resume_frame = 1;
    prov->state = T_RUNNING;

    preempt_enable();

    /* switch into the provider address space and enter its dispatch.  This
     * does not return; the consumer resumes from the return trap below. */
    task_rpc_enter(prov);
    cpu_cr3_write(prov->space.dir);
    tss_set_kstack(prov->kstack_top);
    cpu_frame_resume((uint32_t)fr, prov->space.dir, prov->kstack_top);
    /* unreachable */
    return ABI_ESRCH;
}

/* ---- internal return trap (SYS_ABI_RETURN) ------------------------------ */

void abi_reg_return_trap(task_t *provider, uint32_t result) {
    if (!g_rpc.active || g_rpc.provider != provider) {
        /* stray return trap: nothing to hand back */
        return;
    }
    task_t *cons = g_rpc.consumer;
    abi_entry_t *e = g_rpc.entry;

    g_rpc.result = (int32_t)result;

    /* restore the provider's saved context.  Only an ISR-frame provider has a
     * real int_frame_t to write back; a cooperative cpu_switch_to context holds
     * 4 saved registers at ksp, so overwriting it with the snapshot would
     * corrupt it -- restore the bookkeeping pointers only. */
    if (g_rpc.prov_old_resume == 1) {
        int_frame_t *old = (int_frame_t *)g_rpc.prov_old_ksp;
        *old = g_rpc.prov_old;
    }
    provider->ksp = g_rpc.prov_old_ksp;
    provider->resume_frame = g_rpc.prov_old_resume;
    provider->state = g_rpc.prov_old_state;

    if (e) {
        if (e->in_call) e->in_call--;
        if (e->dead && e->in_call == 0) {
            if (e->methods) { kvmfree(e->methods); e->methods = 0; }
            e->n_methods = 0; e->used = 0; e->dead = 0;
        }
    }

    g_rpc.active = 0;
    g_rpc.provider = 0;
    g_rpc.consumer = 0;
    g_rpc.entry = 0;

    if (!cons || cons->state == T_UNUSED) return;

    /* hand the result to the parked consumer frame */
    int_frame_t *cf = (int_frame_t *)cons->ksp;
    cf->eax = result;
    cons->state = T_READY;

    task_rpc_enter(cons);
    cpu_cr3_write(cons->space.dir);
    tss_set_kstack(cons->kstack_top);
    cpu_frame_resume(cons->ksp, cons->space.dir, cons->kstack_top);
}
