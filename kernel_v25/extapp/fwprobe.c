/* fwprobe.c -- T-2026-12-05-05 driver: ONE 16 KiB api->file_write() call.
 *
 * Why: SYS_FILE_WRITE used `sizeof(wbuf)` (a pointer == 4) as the chunk bound,
 * so a 16 KiB request became 4096 separate 4-byte appends, each doing its own
 * FAT read-modify-write + FLUSH.  tests/fw_chunk_probe.py needs a guest that
 * issues the write exactly once and reports enough for the host to judge:
 *
 *   FWPROBE rc=<n> size=<n> ms=<n> done
 *
 * Timing is measured in the guest (HW_UPTIME_MS, 10 ms ticks): the host's
 * screen polling is ~2 s coarse and cannot judge a 2 s threshold.
 * `calls=` is intentionally absent until the P2 fw_calls counter exists.
 */
#include "ce_app.h"

#define HW_UPTIME_MS 13        /* include/hw.h enum; re-check before relying */
#define FW_SIZE      16384

static unsigned char buf[FW_SIZE];

__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    catos_api_t *api = CE_API();
    const char *p = argc > 1 ? argv[1] : "/TMP/BIG.TXT";
    unsigned n = argc > 2 ? (unsigned)api->atoi(argv[2]) : (unsigned)FW_SIZE;
    int a, b, r, i;

    if (n > FW_SIZE) n = FW_SIZE;
    for (i = 0; i < (int)n; i++)
        buf[i] = (unsigned char)((i * 37 + (i >> 6)) & 0xFF);

    a = api->hw_num(HW_UPTIME_MS);
    r = api->file_write(p, (const char *)buf, (int)n, 0);
    b = api->hw_num(HW_UPTIME_MS);

    api->write("FWPROBE rc=");   api->print_int(r);
    api->write(" size=");        api->print_int((int)n);
    api->write(" ms=");          api->print_int(b - a);
    api->write(" done\n");
    /* P2: success returns bytes written (>0); only negative is a failure */
    return r >= 0 ? 0 : 1;
}
