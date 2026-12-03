/* k6cli.c -- K6 registry probe: consumer / negative-case driver.
 *
 * Modes (argv[1]):
 *   storm  lookup demo.echo, 1000 add() calls, kvheap watermark before/after,
 *          then the depth-1 reenter probe through method 1.
 *   esrch  call a stale handle after the provider exited -> ABI_ESRCH.
 *   full   register 16 ABIs, then a 17th -> ABI_ENOSPC.
 *   perm   cross-uid lookup/call against a non-public root-owned ABI.
 *
 * Build: sh extapp/build_ce.sh k6cli.c
 */
#include "ce_app.h"
#include "abi_client.h"

static void pi(int v) { __ce_api->print_int(v); }

static int eq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static void run_storm(void) {
    uint32_t ob0, by0, ob1, by1;
    int h = abi_lookup("demo.echo", 1);
    if (h < 0) {
        ce_write("K6:lookup rc="); pi(h); ce_write("\n"); return;
    }

    abi_stats(&ob0, &by0);
    int bad = 0;
    for (uint32_t i = 0; i < 1000u; i++) {
        abi_call_req_t req;
        req.handle = h; req.method = 0;
        req.a0 = i; req.a1 = 1; req.a2 = 0; req.a3 = 0;
        req.buf = 0; req.len = 0;
        int r = abi_call(&req);
        if (r != (int)(i + 1)) {
            bad = 1;
            if (i < 3u) {
                ce_write("K6:mismatch i="); pi((int)i);
                ce_write(" r="); pi(r); ce_write("\n");
            }
        }
    }
    abi_stats(&ob1, &by1);

    abi_log(ABI_LOG_LEAK, (int32_t)ob0, (int32_t)ob1,
            (int32_t)by0, (int32_t)by1);
    if (bad) ce_write("K6:mismatch bad=1\n");

    abi_call_req_t d;
    d.handle = h; d.method = 1;
    d.a0 = 0; d.a1 = 0; d.a2 = 0; d.a3 = 0;
    d.buf = 0; d.len = 0;
    int dr = abi_call(&d);
    abi_log(ABI_LOG_DEPTH, dr, 0, 0, 0);
}

static void run_esrch(void) {
    abi_call_req_t req;
    req.handle = 1; req.method = 0;
    req.a0 = 1; req.a1 = 1; req.a2 = 0; req.a3 = 0;
    req.buf = 0; req.len = 0;
    int r = abi_call(&req);
    abi_log(ABI_LOG_CALL, r, 0, 0, 0);
}

static void run_full(void) {
    char name[ABI_NAME_MAX];
    int handles[ABI_REG_MAX];
    for (int i = 0; i < (int)ABI_REG_MAX; i++) {
        name[0] = 'd'; name[1] = 'e'; name[2] = 'm'; name[3] = 'o';
        name[4] = '.'; name[5] = 'f';
        name[6] = (char)('0' + i); name[7] = 0;
        abi_method_t m; m.flags = 0; m.argc = 0; m.kind = 0; m.reserved = 0;
        abi_reg_req_t req;
        req.name = name; req.version = 1;
        req.methods = &m; req.n_methods = 0;
        req.dispatch_va = 0; req.flags = 0;
        handles[i] = abi_register(&req);
        if (handles[i] < 0) {
            ce_write("K6:full reg="); pi(i); ce_write(" rc=");
            pi(handles[i]); ce_write("\n");
            return;
        }
    }
    abi_reg_req_t req;
    req.name = "demo.f16"; req.version = 1;
    req.methods = 0; req.n_methods = 0;
    req.dispatch_va = 0; req.flags = 0;
    int r = abi_register(&req);
    abi_log(ABI_LOG_FULL, r, 0, 0, 0);
}

static void run_perm(void) {
    int h = abi_lookup("demo.echo", 1);
    if (h < 0) {
        abi_log(ABI_LOG_CALL, h, 0, 0, 0); return;
    }
    abi_call_req_t req;
    req.handle = h; req.method = 0;
    req.a0 = 1; req.a1 = 1; req.a2 = 0; req.a3 = 0;
    req.buf = 0; req.len = 0;
    int r = abi_call(&req);
    abi_log(ABI_LOG_CALL, r, 0, 0, 0);
}

__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    const char *mode = (argc > 1) ? argv[1] : "storm";
    if (eq(mode, "esrch")) run_esrch();
    else if (eq(mode, "full")) run_full();
    else if (eq(mode, "perm")) run_perm();
    else run_storm();
    return 0;
}
