/* dump_ch.c -- offline harness: assemble the real kernel ClientHello and dump
 * the TLS record bytes to /tmp/ch.bin.  Pulls the actual build_clienthello()
 * from kernel_v25/src/tls.c with all kernel calls stubbed out.
 *
 * Build (repo root):
 *   gcc -std=c11 -Ikernel_v25/include \
 *     artifacts/review/v298-tls/offline/dump_ch.c \
 *     kernel_v25/src/crypto.c kernel_v25/src/tls_aes.c kernel_v25/src/tls_p384.c \
 *     kernel_v25/src/inflate.c kernel_v25/src/third_party/uecc/uECC.c \
 *     kernel_v25/src/third_party/tiny-aes/aes.c -o /tmp/dump_ch -lcrypto
 *   /tmp/dump_ch
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
void *memcpy(void *dst, const void *src, unsigned int n);
void *memset(void *dst, int c, unsigned int n);
void *memmove(void *dst, const void *src, unsigned int n);
int memcmp(const void *a, const void *b, unsigned int n);
size_t strlen(const char *s);

int net_tcp_connect(const uint8_t *p, uint16_t port) { (void)p; (void)port; return -1; }
int net_tcp_send(const uint8_t *d, int n) { (void)d; (void)n; return -1; }
int net_tcp_recv(uint8_t *b, int m, long t) { (void)b; (void)m; (void)t; return -1; }
void net_tcp_reset(void) {}
void *kvmalloc(uint32_t size, uint32_t align) { (void)align; return malloc(size); }
void kvmfree(void *va) { free(va); }
void ser_putc(const char c) { (void)c; }
void ser_write(const char *s) { (void)s; }
#include "rtc.h"
void rtc_read(rtc_time_t *t) { if (t) memset(t, 0, sizeof(*t)); }
int rtc_get_tz_offset_hours(void) { return 0; }
#include "tls_roots.h"
const tls_root_t tls_roots[] = {};
const int tls_roots_n = 0;
#include "../../../../kernel_v25/src/tls.c"

int main(void) {
    const char *host = "10.0.2.2";
    uint8_t crandom[32];
    for (int i = 0; i < 32; i++) crandom[i] = (uint8_t)(i + 1);
    uint8_t ch[384];
    int cn = build_clienthello(host, crandom, ch, sizeof(ch));
    if (cn < 0) { printf("FAIL: overflow\n"); return 1; }
    uint8_t rec[5 + 4 + 384];
    rec[0] = 22; rec[1] = 3; rec[2] = 3;
    int hlen = 4 + cn;
    rec[3] = (uint8_t)(hlen >> 8); rec[4] = (uint8_t)hlen;
    rec[5] = 1; rec[6] = (uint8_t)(cn >> 16); rec[7] = (uint8_t)(cn >> 8); rec[8] = (uint8_t)cn;
    memcpy(rec + 9, ch, cn);
    int total = 5 + hlen;
    printf("CH body len=%d record len=%d\n", cn, total);
    FILE *f = fopen("/tmp/ch.bin", "wb"); fwrite(rec, 1, total, f); fclose(f);
    for (int i = 0; i < total; i++) printf("%02x", rec[i]);
    printf("\n");
    return 0;
}
