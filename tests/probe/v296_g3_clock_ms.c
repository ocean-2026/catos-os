/* v2.96 G3: clock_ms() monotonic-clock CE probe.
 *
 * Slot 106 (append-only) exposes the kernel uptime-ms monotonic clock to CE
 * apps; the Northstar/GLib adapter maps g_get_monotonic_time() /
 * CLOCK_MONOTONIC onto it.  This probe:
 *   1. guards against a null slot pointer (old kernels return -8 / leave it
 *      zeroed); 89 = slot absent,
 *   2. reads two samples and asserts the second is never earlier than the
 *      first (monotonic, never rolls back); 90 = rollback detected,
 *   3. otherwise prints the marker and returns 91 (pass).
 *
 * Build:    sh kernel_v25/extapp/build_ce.sh tests/probe/v296_g3_clock_ms.c
 * Run (host sim, no QEMU):
 *   python3 tests/ce_sim.py <out>.ce
 * Expected: rc=91 and output line "G3 clock_ms OK".
 */
#include "ce_abi.h"

catos_api_t *__ce_api __attribute__((section(".ce_api")));

__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    catos_api_t *a = CE_API();
    uint32_t t1, t2;
    (void)argc; (void)argv;

    if (a == 0 || a->clock_ms == 0) {
        a->write("G3 clock_ms: slot absent\n");
        return 89;
    }
    t1 = a->clock_ms();
    t2 = a->clock_ms();
    if (t2 < t1) {
        a->write("G3 clock_ms: rollback\n");
        return 90;
    }
    a->write("G3 clock_ms OK\n");
    return 91;
}
