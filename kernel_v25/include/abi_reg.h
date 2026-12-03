#ifndef ABI_REG_H
#define ABI_REG_H

/*
 * abi_reg.h -- K6: in-kernel registered ABI registry (slots 100..104).
 *
 * Kernel-mediated cross-process capability registry.  Consumers hold an
 * integer handle; the kernel validates ownership/visibility/depth, switches
 * address space, copies parameters and returns the provider's result.  No
 * naked function pointer is ever handed to a caller (see
 * docs/developer/93-设计规格/kernel/K6-ABI注册表设计-2026-12-02.md).
 *
 * Capacity: 16 ABIs x <=32 methods; single buf <= 64 KiB.  Control blocks
 * live in a small static table; method snapshots and the 64 KiB bounce buffer
 * live on the kvheap -- never on the 8 KiB kernel stack.
 */

#include <stdint.h>

struct task;   /* forward; defined in task.h */

#define ABI_REG_MAX      16u      /* == MAX_TASKS                         */
#define ABI_METHOD_MAX   32u
#define ABI_NAME_MAX     32u
#define ABI_BUF_MAX      65536u   /* == SYS_WRITE_MAX                     */

/* method flags */
#define ABI_MF_IN    0x01u        /* method reads a0..a3 / buf             */
#define ABI_MF_OUT   0x02u        /* method writes back buf                */
#define ABI_MF_BUF   0x04u        /* method allows a non-empty buf         */
/* ABI flags */
#define ABI_F_PUBLIC 0x01u        /* visible cross-uid (default: same uid)  */

/* ---- result codes (design K6 §4, empty segment -36..-41) --------------
 * Legacy negatives are reused as-is: -22 EINVAL, -14 EFAULT, -12 ENOMEM.
 * The POSIX values EPERM=1/ESRCH=3/ENOSPC=28/EINVAL=22 are already taken
 * by older local codes, so the K6 additions keep their POSIX semantics but
 * land in the unused -36..-41 range. */
#define ABI_EINVAL   (-22)
#define ABI_EFAULT   (-14)
#define ABI_ENOMEM   (-12)
#define ABI_ESRCH    (-36)  /* handle dead: provider exited/killed, unregistered */
#define ABI_ENOSPC   (-37)  /* registry full: 16 ABIs or 32 methods exhausted  */
#define ABI_EPERM    (-38)  /* reserved prefix / cross-uid / not owner          */
#define ABI_EEXIST   (-39)  /* same name + version still alive                  */
#define ABI_EDEADLK  (-40)  /* depth >1: provider re-enters abi_call            */
#define ABI_EMSGSIZE (-41)  /* len > 65536                                      */

/* ---- shared wire types (mirrored to extapp/abi_client.h) -------------- */

typedef struct {
    uint32_t flags;        /* ABI_MF_*                              */
    uint8_t  argc;         /* 0..4 uint32_t slot arguments          */
    uint8_t  kind;          /* reserved 0                            */
    uint16_t reserved;
} abi_method_t;

/* register request (copied from user space; pointers are user VAs) */
typedef struct {
    const char         *name;        /* <=31 chars NUL, [a-z0-9._-]     */
    int                 version;      /* >= 1, monotonic                  */
    const abi_method_t *methods;    /* <= ABI_METHOD_MAX entries         */
    int                 n_methods;
    uint32_t            dispatch_va;  /* provider-space entry; invisible   */
    uint32_t            flags;       /* ABI_F_PUBLIC                      */
} abi_reg_req_t;

/* call request (copied from user space) */
typedef struct {
    int          handle;
    int          method;
    uint32_t     a0, a1, a2, a3;
    void        *buf;        /* non-empty only for ABI_MF_BUF methods   */
    uint32_t     len;        /* <= ABI_BUF_MAX                          */
} abi_call_req_t;

/* info output (copied back to user space) */
typedef struct {
    char     name[ABI_NAME_MAX];
    int      version;
    uint16_t n_methods;
    int      owner_uid;
    uint32_t flags;
} abi_info_t;

/* probe diagnostic: app hands numeric results to the kernel, which formats
 * the fixed K6:* line onto COM1 (console writes do not mirror to serial). */
typedef struct {
    uint32_t code;
    int32_t  a, b, c, d;
} abi_log_req_t;

#define ABI_LOG_LEAK  1u   /* a=objs before/after, c=bytes before/after */
#define ABI_LOG_DEPTH 2u   /* a = rc */
#define ABI_LOG_CALL  3u   /* a = rc */
#define ABI_LOG_FULL  4u   /* a = rc */

/* ---- internal control block (static small table; snapshot on kvheap) - */

typedef struct abi_entry {
    int      used;
    int      dead;            /* unregistered / exited; drained then reclaimed */
    int      gen;             /* generation, bumps on slot reuse               */
    int      owner_tid;
    int      owner_uid;
    uint32_t flags;
    char     name[ABI_NAME_MAX];
    int      version;
    uint16_t n_methods;
    uint32_t dispatch_va;
    uint16_t in_call;         /* in-flight call count (re-entry gate)          */
    abi_method_t *methods;    /* kvmalloc snapshot; NULL when unreleased      */
} abi_entry_t;

/* resolve a handle to its live entry (0 if stale/dead/garbage). */
abi_entry_t *abi_reg_get(int handle);
/* visibility: same uid, or public, or caller root / CAP_SYS. */
int  abi_reg_visible(struct task *caller, abi_entry_t *e);

/* ---- kernel API -------------------------------------------------------- */

/* internal return trampoline VA inside the vsyscall page (built in task.c).
 * 0x2080000 = USER_VSYSCALL; 0xE00 is the free gap before the exit stub. */
#define ABI_RET_STUB_VA   0x2080E00u

/* registry core (abi_reg.c) */
int  abi_reg_register(struct task *caller, const abi_reg_req_t *ureq);
int  abi_reg_unregister(struct task *caller, int handle);
int  abi_reg_lookup(struct task *caller, const char *uname, int min_version);
int  abi_reg_info(struct task *caller, int handle, abi_info_t *out);
void abi_reg_task_cleanup(struct task *t);
uint32_t abi_reg_used_count(void);

/* call relay (abi_call.c).  `f` is the caller's current ISR frame, parked
 * while the provider services the request. */
struct int_frame;
int  abi_reg_call(struct task *caller, struct int_frame *f,
                  const abi_call_req_t *ureq);

/* probe diagnostic (abi_reg.c): format a fixed K6:* line onto COM1. */
void abi_reg_log(struct task *caller, const abi_log_req_t *ureq);

/* internal return trap: provider dispatch returned, hand result back to the
 * parked consumer.  Wired onto an internal syscall number in task.c. */
void abi_reg_return_trap(struct task *provider, uint32_t result);

#endif /* ABI_REG_H */
