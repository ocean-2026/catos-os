/*
 * abi_reg.c -- K6: registered ABI registry core.
 *
 * Static control-block table (16 entries); method snapshots live on the
 * kvheap.  All table access happens in a short preempt-disabled critical
 * section; the lock is released before any address-space switch into a
 * provider (see abi_call.c).  Design:
 * docs/developer/93-设计规格/kernel/K6-ABI注册表设计-2026-12-02.md §3.
 */

#include "abi_reg.h"
#include "task.h"
#include "kvheap.h"
#include "serial_log.h"
#include "kstring.h"
#include "user.h"

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif

static abi_entry_t abi_reg[ABI_REG_MAX];

/* ---- tiny freestanding string helpers -------------------------------- */

static int kstr_len(const char *s, int max) {
    int n = 0;
    while (n < max && s && s[n]) n++;
    return n;
}

static int kstr_eq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static int kstr_prefix(const char *s, const char *p) {
    while (*p) {
        if (*s != *p) return 0;
        s++; p++;
    }
    return 1;
}

static int name_charset_ok(const char *s) {
    for (const char *p = s; *p; p++) {
        char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) continue;
        if (c == '.' || c == '_' || c == '-') continue;
        return 0;
    }
    return 1;
}

/* serial decimal printer (per-module static, mirrors acpi.c/fat.c precedent) */
static void ser_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (v == 0) { ser_putc('0'); return; }
    while (v && n < 11) { b[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n--) ser_putc(b[n]);
}

/* ---- visibility -------------------------------------------------------- */

int abi_reg_visible(task_t *caller, abi_entry_t *e) {
    if (!caller || !e) return 0;
    if (caller->ring0 || caller->uid == UID_ROOT) return 1;
    if (caller->uid == e->owner_uid) return 1;
    if (e->flags & ABI_F_PUBLIC) return 1;
    if (caller->caps & CAP_SYS) return 1;
    return 0;
}

/* ---- handle encode/decode --------------------------------------------- */

static int enc_handle(int slot, int gen) {
    return ((gen & 0xFFFF) << 16) | (slot + 1);
}

abi_entry_t *abi_reg_get(int handle) {
    if (handle <= 0) return 0;
    int slot = (handle & 0xFFFF) - 1;
    int gen  = (handle >> 16) & 0xFFFF;
    if (slot < 0 || slot >= (int)ABI_REG_MAX) return 0;
    abi_entry_t *e = &abi_reg[slot];
    if (!e->used || e->dead || e->gen != gen) return 0;
    return e;
}

/* ---- internal helpers --------------------------------------------------- */

static int name_reserved(const char *n) {
    return kstr_prefix(n, "sys.") || kstr_prefix(n, "kernel.") ||
           kstr_prefix(n, "catos.");
}

static void entry_free_snapshot(abi_entry_t *e) {
    if (e->methods) { kvmfree(e->methods); e->methods = 0; }
    e->n_methods = 0;
    e->used = 0;
    e->dead = 0;
    e->in_call = 0;
    e->name[0] = 0;
}

/* ---- 100: abi_register -------------------------------------------------- */

int abi_reg_register(task_t *caller, const abi_reg_req_t *ureq) {
    if (!caller || !ureq) return ABI_EINVAL;
    if (validate_uaddr(caller, (uint32_t)ureq, sizeof(*ureq)) != 0)
        return ABI_EFAULT;

    abi_reg_req_t req;
    if (copy_from_user(caller, &req, ureq, sizeof(req)) != 0)
        return ABI_EFAULT;

    /* validate name (in a local copy) */
    char lname[ABI_NAME_MAX];
    memset(lname, 0, sizeof(lname));
    uint32_t name_va = (uint32_t)req.name;
    if (name_va == 0) return ABI_EINVAL;
    if (validate_uaddr(caller, name_va, ABI_NAME_MAX) != 0) return ABI_EFAULT;
    if (copy_from_user(caller, lname, (const void *)name_va,
                       ABI_NAME_MAX) != 0) return ABI_EFAULT;
    int nlen = kstr_len(lname, ABI_NAME_MAX - 1);
    if (nlen == 0 || nlen > 31) return ABI_EINVAL;
    if (!name_charset_ok(lname)) return ABI_EINVAL;
    if (name_reserved(lname)) return ABI_EPERM;

    if (req.version < 1) return ABI_EINVAL;
    if (req.n_methods < 0 || req.n_methods > (int)ABI_METHOD_MAX)
        return ABI_EINVAL;

    /* validate method descriptors before touching the table */
    abi_method_t mlocal[ABI_METHOD_MAX];
    if (req.n_methods > 0) {
        uint32_t mva = (uint32_t)req.methods;
        if (mva == 0) return ABI_EINVAL;
        uint32_t msz = (uint32_t)req.n_methods * sizeof(abi_method_t);
        if (validate_uaddr(caller, mva, msz) != 0) return ABI_EFAULT;
        if (copy_from_user(caller, mlocal, (const void *)mva, msz) != 0)
            return ABI_EFAULT;
        for (int i = 0; i < req.n_methods; i++)
            if (mlocal[i].argc > 4) return ABI_EINVAL;
    }

    preempt_disable();

    /* duplicate same name + version still alive? */
    for (uint32_t i = 0; i < ABI_REG_MAX; i++) {
        abi_entry_t *e = &abi_reg[i];
        if (!e->used || e->dead) continue;
        if (e->version == req.version && kstr_eq(e->name, lname)) {
            preempt_enable();
            return ABI_EEXIST;
        }
    }

    /* find a free slot */
    int slot = -1;
    for (uint32_t i = 0; i < ABI_REG_MAX; i++) {
        if (!abi_reg[i].used) { slot = (int)i; break; }
    }
    if (slot < 0) { preempt_enable(); return ABI_ENOSPC; }

    abi_entry_t *e = &abi_reg[slot];

    /* snapshot method table onto the kvheap */
    abi_method_t *snap = 0;
    if (req.n_methods > 0) {
        snap = (abi_method_t *)kvmalloc(
            (uint32_t)req.n_methods * sizeof(abi_method_t), 16);
        if (!snap) { preempt_enable(); return ABI_ENOMEM; }
        memcpy(snap, mlocal,
               (uint32_t)req.n_methods * sizeof(abi_method_t));
    }

    memset(e, 0, sizeof(*e));
    e->used = 1;
    e->dead = 0;
    e->gen = (e->gen + 1) & 0xFFFF;
    if (e->gen == 0) e->gen = 1;
    e->owner_tid = caller->tid;
    e->owner_uid = caller->uid;
    e->flags = req.flags;
    e->version = req.version;
    e->n_methods = (uint16_t)req.n_methods;
    e->dispatch_va = req.dispatch_va;
    e->in_call = 0;
    e->methods = snap;
    for (int i = 0; i < nlen; i++) e->name[i] = lname[i];
    e->name[nlen] = 0;

    preempt_enable();

    ser_write("K6:reg id="); ser_dec((uint32_t)enc_handle(slot, e->gen));
    ser_write(" methods="); ser_dec(e->n_methods);
    ser_write(" owner="); ser_dec((uint32_t)e->owner_uid);
    ser_write("\n");
    return enc_handle(slot, e->gen);
}

/* ---- 101: abi_unregister ---------------------------------------------- */

int abi_reg_unregister(task_t *caller, int handle) {
    if (!caller) return ABI_EINVAL;
    preempt_disable();
    abi_entry_t *e = abi_reg_get(handle);
    if (!e) { preempt_enable(); return ABI_ESRCH; }
    if (caller->tid != e->owner_tid && !caller->ring0 &&
        caller->uid != UID_ROOT && !(caller->caps & CAP_SYS)) {
        preempt_enable();
        return ABI_EPERM;
    }
    e->dead = 1;
    /* in-flight calls drain before the snapshot is released; if none are
     * in flight, reclaim immediately. */
    if (e->in_call == 0) entry_free_snapshot(e);
    preempt_enable();
    return 0;
}

/* ---- 102: abi_lookup --------------------------------------------------- */

int abi_reg_lookup(task_t *caller, const char *uname, int min_version) {
    if (!caller) return ABI_EINVAL;
    char lname[ABI_NAME_MAX];
    memset(lname, 0, sizeof(lname));
    uint32_t name_va = (uint32_t)uname;
    if (name_va == 0) return ABI_EINVAL;
    if (validate_uaddr(caller, name_va, ABI_NAME_MAX) != 0) return ABI_EFAULT;
    if (copy_from_user(caller, lname, (const void *)name_va,
                       ABI_NAME_MAX) != 0) return ABI_EFAULT;
    int nlen = kstr_len(lname, ABI_NAME_MAX - 1);
    if (nlen == 0) return ABI_EINVAL;

    preempt_disable();
    for (uint32_t i = 0; i < ABI_REG_MAX; i++) {
        abi_entry_t *e = &abi_reg[i];
        if (!e->used || e->dead) continue;
        if (e->version < min_version) continue;
        if (!kstr_eq(e->name, lname)) continue;
        if (!abi_reg_visible(caller, e)) continue;
        int h = enc_handle((int)i, e->gen);
        preempt_enable();
        return h;
    }
    preempt_enable();
    return ABI_ESRCH;
}

/* ---- 104: abi_info ------------------------------------------------------ */

int abi_reg_info(task_t *caller, int handle, abi_info_t *out) {
    if (!caller) return ABI_EINVAL;
    if (validate_uaddr(caller, (uint32_t)out, sizeof(*out)) != 0)
        return ABI_EFAULT;

    preempt_disable();
    abi_entry_t *e = abi_reg_get(handle);
    if (!e) { preempt_enable(); return ABI_ESRCH; }
    if (!abi_reg_visible(caller, e)) { preempt_enable(); return ABI_EPERM; }

    abi_info_t info;
    memset(&info, 0, sizeof(info));
    for (int i = 0; i < ABI_NAME_MAX - 1 && e->name[i]; i++)
        info.name[i] = e->name[i];
    info.version = e->version;
    info.n_methods = e->n_methods;
    info.owner_uid = e->owner_uid;
    info.flags = e->flags;
    preempt_enable();

    if (copy_to_user(caller, out, &info, sizeof(info)) != 0)
        return ABI_EFAULT;
    return 0;
}

/* ---- lifecycle: provider exit / kill ---------------------------------- */

void abi_reg_task_cleanup(task_t *t) {
    if (!t) return;
    preempt_disable();
    for (uint32_t i = 0; i < ABI_REG_MAX; i++) {
        abi_entry_t *e = &abi_reg[i];
        if (!e->used) continue;
        if (e->owner_tid != t->tid) continue;
        e->dead = 1;
        entry_free_snapshot(e);
    }
    preempt_enable();
}

uint32_t abi_reg_used_count(void) {
    uint32_t n = 0;
    preempt_disable();
    for (uint32_t i = 0; i < ABI_REG_MAX; i++)
        if (abi_reg[i].used && !abi_reg[i].dead) n++;
    preempt_enable();
    return n;
}

/* ---- probe diagnostic: fixed K6:* lines onto COM1 ------------------------ */

static void ser_sdec(int32_t v) {
    if (v < 0) { ser_putc('-'); ser_dec((uint32_t)(-v)); return; }
    ser_dec((uint32_t)v);
}

void abi_reg_log(task_t *caller, const abi_log_req_t *ureq) {
    if (!caller || !ureq) return;
    abi_log_req_t r;
    if (copy_from_user(caller, &r, ureq, sizeof(r)) != 0) return;

    switch (r.code) {
    case ABI_LOG_LEAK:
        ser_write("K6:leak objs="); ser_sdec(r.a); ser_write("/"); ser_sdec(r.b);
        ser_write(" bytes="); ser_sdec(r.c); ser_write("/"); ser_sdec(r.d);
        ser_write("\n");
        break;
    case ABI_LOG_DEPTH:
        ser_write("K6:depth rc="); ser_sdec(r.a); ser_write("\n");
        break;
    case ABI_LOG_CALL:
        ser_write("K6:call rc="); ser_sdec(r.a); ser_write("\n");
        break;
    case ABI_LOG_FULL:
        ser_write("K6:full rc="); ser_sdec(r.a); ser_write("\n");
        break;
    default:
        break;
    }
}
