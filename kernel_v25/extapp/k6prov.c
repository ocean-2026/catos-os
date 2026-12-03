/* k6prov.c -- K6 registry probe: resident provider for demo.echo.
 *
 * Registers demo.echo v1 with two methods:
 *   method 0  add(a0,a1) -> a0+a1          (no buffer)
 *   method 1  reenter: calls the registry back into itself; the depth-1 gate
 *             must reject it with ABI_EDEADLK.
 *
 * Build: sh extapp/build_ce.sh k6prov.c
 * Run:   run /bin/k6prov.ce &
 */
#include "ce_app.h"
#include "abi_client.h"

static int g_handle = 0;

static void pi(int v) { __ce_api->print_int(v); }

static int dispatch(int method, uint32_t a0, uint32_t a1, uint32_t a2,
                    uint32_t a3, void *buf, uint32_t len) {
    (void)a2; (void)a3; (void)buf; (void)len;
    if (method == 0) return (int)(a0 + a1);
    if (method == 1) {
        abi_call_req_t req;
        req.handle = g_handle;
        req.method = 0;
        req.a0 = 1; req.a1 = 1; req.a2 = 0; req.a3 = 0;
        req.buf = 0; req.len = 0;
        return abi_call(&req);   /* depth >1: must be rejected */
    }
    return -1;
}

__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    (void)argc; (void)argv;

    static abi_method_t methods[2];
    methods[0].flags = ABI_MF_IN; methods[0].argc = 2;
    methods[0].kind = 0; methods[0].reserved = 0;
    methods[1].flags = ABI_MF_IN; methods[1].argc = 0;
    methods[1].kind = 0; methods[1].reserved = 0;

    abi_reg_req_t req;
    req.name = "demo.echo";
    req.version = 1;
    req.methods = methods;
    req.n_methods = 2;
    req.dispatch_va = (uint32_t)&dispatch;
    req.flags = 0;                       /* same-uid only (not public) */

    g_handle = abi_register(&req);
    if (g_handle < 0) {
        ce_write("K6:reg fail rc="); pi(g_handle); ce_write("\n");
        return 1;
    }

    for (;;) __ce_api->yield();
}
