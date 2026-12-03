/*
 * abi_client.h -- K6 user-side mirror of the registered ABI registry wire
 * types and inline wrappers (kernel contract: kernel_v25/include/abi_reg.h).
 *
 * The five registry slots are appended at the END of the vsyscall table
 * (100..104); SYS_ABI_STATS (106) is an internal probe diagnostic reached
 * through the raw table slot, not a declared api member.
 */
#ifndef ABI_CLIENT_H
#define ABI_CLIENT_H

#include "ce_abi.h"

#define ABI_REG_MAX      16u
#define ABI_METHOD_MAX   32u
#define ABI_NAME_MAX     32u
#define ABI_BUF_MAX      65536u

#define ABI_MF_IN    0x01u
#define ABI_MF_OUT   0x02u
#define ABI_MF_BUF   0x04u
#define ABI_F_PUBLIC 0x01u

/* result codes (must match abi_reg.h) */
#define ABI_EINVAL   (-22)
#define ABI_EFAULT   (-14)
#define ABI_ENOMEM   (-12)
#define ABI_ESRCH    (-36)
#define ABI_ENOSPC   (-37)
#define ABI_EPERM    (-38)
#define ABI_EEXIST   (-39)
#define ABI_EDEADLK  (-40)
#define ABI_EMSGSIZE (-41)

typedef struct abi_method {
    uint32_t flags;
    uint8_t  argc;
    uint8_t  kind;
    uint16_t reserved;
} abi_method_t;

typedef struct abi_reg_req {
    const char         *name;
    int                 version;
    const abi_method_t *methods;
    int                 n_methods;
    uint32_t            dispatch_va;
    uint32_t            flags;
} abi_reg_req_t;

typedef struct abi_call_req {
    int          handle;
    int          method;
    uint32_t     a0, a1, a2, a3;
    void        *buf;
    uint32_t     len;
} abi_call_req_t;

typedef struct abi_info {
    char     name[ABI_NAME_MAX];
    int      version;
    uint16_t n_methods;
    int      owner_uid;
    uint32_t flags;
} abi_info_t;

typedef struct abi_log_req {
    uint32_t code;
    int32_t  a, b, c, d;
} abi_log_req_t;

#define ABI_LOG_LEAK  1u
#define ABI_LOG_DEPTH 2u
#define ABI_LOG_CALL  3u
#define ABI_LOG_FULL  4u

static inline int abi_register(const abi_reg_req_t *r)
{ return __ce_api->abi_register(r); }

static inline int abi_unregister(int h)
{ return __ce_api->abi_unregister(h); }

static inline int abi_lookup(const char *n, int minv)
{ return __ce_api->abi_lookup(n, minv); }

static inline int abi_call(const abi_call_req_t *r)
{ return __ce_api->abi_call(r); }

static inline int abi_info(int h, abi_info_t *o)
{ return __ce_api->abi_info(h, o); }

/* internal probe diagnostic: read the kvheap watermark counters.  Slot 106
 * has no declared api member, so reach the thunk through the raw table. */
static inline void abi_stats(uint32_t *objs, uint32_t *bytes)
{
    typedef void (*stats_fn)(void *);
    stats_fn fn = *(stats_fn *)(CATOS_VS_TABLE + 4u * 106u);
    uint32_t st[2] = { 0u, 0u };
    if (fn) fn(st);
    *objs = st[0];
    *bytes = st[1];
}

/* internal probe diagnostic: hand numeric results to the kernel, which
 * formats the fixed K6:* line onto COM1.  Slot 107, raw table slot. */
static inline void abi_log(uint32_t code, int32_t a, int32_t b,
                           int32_t c, int32_t d)
{
    typedef void (*log_fn)(const abi_log_req_t *);
    log_fn fn = *(log_fn *)(CATOS_VS_TABLE + 4u * 107u);
    abi_log_req_t r;
    r.code = code; r.a = a; r.b = b; r.c = c; r.d = d;
    if (fn) fn(&r);
}

#endif /* ABI_CLIENT_H */
