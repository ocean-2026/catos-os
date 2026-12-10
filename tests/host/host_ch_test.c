/* host_ch_test.c -- host-side offline proof that the kernel ClientHello
 * carries the SNI (server_name) extension on the wire.
 *
 * Compiles the REAL kernel src/tls.c in this translation unit, calls the
 * extracted build_clienthello() with a fixed host + deterministic random,
 * then walks the produced bytes and asserts:
 *   * extension type 0x0000 (server_name) is present,
 *   * its host_name record matches the requested hostname,
 *   * the advertised cipher suite list still contains 0xC02F / 0xC027.
 *
 * This does NOT prove the guest emits it on the network; that verdict
 * needs a QEMU window (openssl s_server -servername side / packet dump).
 *
 * Build:
 *   gcc -std=c11 -Wall -Wextra -Ikernel_v25/include \
 *       tests/host/host_ch_test.c \
 *       kernel_v25/src/crypto.c kernel_v25/src/tls_aes.c \
 *       kernel_v25/src/third_party/uecc/uECC.c \
 *       kernel_v25/src/third_party/tiny-aes/aes.c -o /tmp/host_ch_test -lcrypto
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
/* Host freestanding-compatible decls (avoid host <string.h> ABI clash with
 * the kernel kstring.h prototypes). */
void *memcpy(void *dst, const void *src, unsigned int n);
void *memset(void *dst, int c, unsigned int n);
int memcmp(const void *a, const void *b, unsigned int n);
size_t strlen(const char *s);

/* ---- stubs for transport / serial hooks referenced by tls.c ------------ */
int net_tcp_connect(const uint8_t *peer, uint16_t port) { (void)peer; (void)port; return -1; }
int net_tcp_send(const uint8_t *data, int len) { (void)data; (void)len; return -1; }
int net_tcp_recv(uint8_t *buf, int max, long ticks) { (void)buf; (void)max; (void)ticks; return -1; }
void ser_putc(const char c) { (void)c; }
void ser_write(const char *s) { (void)s; }
#include "../../kernel_v25/include/rtc.h"
void rtc_read(rtc_time_t *t) { if (t) memset(t, 0, sizeof(*t)); }
int rtc_get_tz_offset_hours(void) { return 0; }

/* Pull in the real kernel source (build_clienthello is file-scope static). */
#include "../../kernel_v25/src/tls.c"

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static int hex_dump(const uint8_t *p, int n) {
    for (int i = 0; i < n; i++) printf("%02x", p[i]);
    return n;
}

int main(void) {
    const char *host = "example.com";
    uint8_t crandom[32];
    for (int i = 0; i < 32; i++) crandom[i] = (uint8_t)(i + 1);

    uint8_t ch[384];
    int cn = build_clienthello(host, crandom, ch, sizeof(ch));
    if (cn < 0) { printf("FAIL: build_clienthello overflow\n"); return 1; }
    printf("ClientHello body length: %d bytes\n", cn);

    int off = 0;
    /* version(2) + random(32) + session_id(1) */
    if (cn < 35) { printf("FAIL: header truncated\n"); return 1; }
    off = 35;

    /* cipher suites */
    int slen = be16(ch + off); off += 2;
    printf("cipher suite list len: %d\n", slen);
    int saw_2f = 0, saw_27 = 0;
    for (int i = 0; i < slen; i += 2) {
        uint16_t cs = be16(ch + off + i);
        if (cs == 0xC02F) saw_2f = 1;
        if (cs == 0xC027) saw_27 = 1;
    }
    off += slen;

    /* compression methods */
    int clen = ch[off]; off += 1 + clen;

    /* extensions length */
    int ext_len = be16(ch + off); off += 2;
    int ext_end = off + ext_len;
    printf("extensions length: %d\n", ext_len);

    int saw_sni = 0;
    const uint8_t *sni_name = NULL; int sni_nlen = 0;
    int saw_groups = 0, saw_alpn = 0;

    while (off + 4 <= ext_end) {
        uint16_t etype = be16(ch + off);
        int elen = be16(ch + off + 2);
        const uint8_t *ed = ch + off + 4;
        printf("  ext 0x%04X len=%d\n", etype, elen);
        if (etype == 0x0000) {
            saw_sni = 1;
            /* server_name list: list_len(2) entries { type(1), name_len(2), name } */
            int loff = 0;
            int list_len = be16(ed + loff); loff += 2;
            (void)list_len;
            uint8_t ntype = ed[loff]; loff += 1;
            sni_nlen = be16(ed + loff); loff += 2;
            sni_name = ed + loff;
            printf("    SNI type=%u name_len=%d name=\"", ntype, sni_nlen);
            fwrite(sni_name, 1, sni_nlen, stdout);
            printf("\"\n    SNI raw hex: ");
            hex_dump(ed, elen);
            printf("\n");
        } else if (etype == 0x000A) saw_groups = 1;
        else if (etype == 0x0010) saw_alpn = 1;
        off += 4 + elen;
    }

    int fail = 0;
    if (!saw_sni) { printf("FAIL: server_name extension absent\n"); fail = 1; }
    if (!saw_groups) { printf("FAIL: supported_groups absent\n"); fail = 1; }
    if (!saw_alpn) { printf("FAIL: ALPN absent\n"); fail = 1; }
    if (!saw_2f) { printf("FAIL: 0xC02F suite not offered\n"); fail = 1; }
    if (!saw_27) { printf("FAIL: 0xC027 suite not offered\n"); fail = 1; }
    if (sni_name && (sni_nlen != (int)strlen(host) ||
                      memcmp(sni_name, host, sni_nlen) != 0)) {
        printf("FAIL: SNI name mismatch, got \"%.*s\"\n", sni_nlen, sni_name);
        fail = 1;
    }

    if (fail) { printf("RESULT: FAIL\n"); return 1; }
    printf("RESULT: PASS -- SNI present on the assembled ClientHello wire bytes\n");
    return 0;
}
