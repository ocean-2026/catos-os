/* tls.c -- minimal TLS 1.2 HTTPS client for CatOS (D2).
 *
 * Implements only what the 0xC027 acceptance path needs:
 *   - ECDHE secp256r1 (vendored micro-ecc)
 *   - AES-128-CBC + HMAC-SHA256 record protection (tiny-AES-c + crypto HMAC)
 *   - handshake: ClientHello, ServerHello, Certificate(skip),
 *     ServerKeyExchange(skip signature), ServerHelloDone, ClientKeyExchange,
 *     CCS, Finished (server Finished verify checked).
 *
 * NO certificate chain / hostname verification is performed; the SKE
 * signature is read and discarded.  Encryption only, MITM-exposed.  See
 * include/tls.h security note.
 */

#include "../include/tls.h"
#include "../include/tls_aes.h"
#include "../include/crypto.h"
#include "../include/kstring.h"
#include "../include/rtc.h"
#include "../include/tls_roots.h"
#ifdef CATOS_TLS_TEST_ROOT
/* 仅测试构建（-DCATOS_TLS_TEST_ROOT -I<chain 目录>）：把 tests/tls/gen_test_chain.py
 * 生成的测试根当第 116 个可信锚点。发布构建不带该宏，锚点集合与 115 根完全一致。
 * 用途：客态构造「受信根 + 主机名不符」的 SAN 负例与 P-384 正例（宿主无法持有真 CA 私钥）。 */
#include "tls_test_root.h"
#endif
#include "../include/deflate.h"
#include "serial_log.h"
#include "third_party/uecc/uECC.h"
#include "../include/tls_p384.h"

static int xstrlen(const char *s) { int n = 0; while (s[n]) n++; return n; }

#ifdef CERT_DBG
#include <stdio.h>
#define DBG(stage) fprintf(stderr, "cert dbg: %s (line %d)\n", stage, __LINE__)
#else
#define DBG(stage) do {} while (0)
#endif

/* ---- transport hooks provided by netstack.c ---- */
extern int net_tcp_connect(const uint8_t *peer, uint16_t port);
extern int net_tcp_send(const uint8_t *data, int len);
extern int net_tcp_recv(uint8_t *buf, int max, long ticks);

static int uecc_rng(uint8_t *dest, unsigned size) {
    crypto_random(dest, (int)size);
    return 1;
}

#define TLS_VERSION_0303 0x0303
#define CS_ECDHE_RSA_AES128_CBC_SHA256 0xC027
#define CS_ECDHE_RSA_AES128_GCM_SHA256 0xC02F   /* v2.78: modern-site suite */
#define CS_ECDHE_RSA_CHACHA20_POLY1305_SHA256   0xCCA8
#define CS_ECDHE_ECDSA_CHACHA20_POLY1305_SHA256 0xCCA9

/* ------------------------------------------------------------------ */
/* raw reader buffering                                                */
/* ------------------------------------------------------------------ */

static uint8_t rbuf[20480];
static int rlen, rpos;

static int reader_fill(void) {
    for (;;) {
        int n = net_tcp_recv(rbuf, sizeof(rbuf), 50000L);
        if (n > 0) { rlen = n; rpos = 0; return 0; }
        if (n < 0) return -1;
        /* timed out with no data; keep polling */
    }
}

static int reader_read(uint8_t *dst, int n) {
    int off = 0;
    while (off < n) {
        if (rpos >= rlen) { if (reader_fill() != 0) return -1; }
        int avail = rlen - rpos;
        int take = avail < (n - off) ? avail : (n - off);
        memcpy(dst + off, rbuf + rpos, take);
        rpos += take; off += take;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* transcript (handshake-only hash input)                              */
/* ------------------------------------------------------------------ */

static uint8_t transcript[8192];
static int tlen;

static void transcript_add(const uint8_t *msg, int n) {
    if (tlen + n <= (int)sizeof(transcript)) {
        memcpy(transcript + tlen, msg, n);
        tlen += n;
    }
}

/* ------------------------------------------------------------------ */
/* record send / receive framing                                       */
/* ------------------------------------------------------------------ */

static uint8_t g_recbuf[5 + 16384];

static int send_record(uint8_t type, const uint8_t *payload, int plen) {
    g_recbuf[0] = type; g_recbuf[1] = 0x03; g_recbuf[2] = 0x03;
    g_recbuf[3] = (uint8_t)(plen >> 8); g_recbuf[4] = (uint8_t)plen;
    memcpy(g_recbuf + 5, payload, plen);
    return net_tcp_send(g_recbuf, 5 + plen) < 0 ? -1 : 0;
}

static int recv_record(uint8_t *type, const uint8_t **payload, int *plen) {
    static uint8_t pbuf[16384];
    uint8_t hdr[5];
    if (reader_read(hdr, 5) != 0) return -1;
    *type = hdr[0];
    int len = ((int)hdr[3] << 8) | hdr[4];
    if (len > (int)sizeof(pbuf)) return -1;
    if (reader_read(pbuf, len) != 0) return -1;
    *payload = pbuf; *plen = len;
    return 0;
}

/* ---- handshake-message cursor over records -----------------------------
 * Real servers pack several handshake messages (Certificate +
 * ServerKeyExchange + ServerHelloDone) into ONE record.  hs_read used to
 * assume one message per record, so its second call re-framed the next
 * record (CCS / encrypted Finished) and mis-parsed it as a handshake body.
 * The cursor keeps the current record payload + offset and slices messages
 * out of it; a record holding N messages yields N successive hs_read calls
 * before the next recv_record(). */
static uint8_t  hs_rec_buf[16384];
static int      hs_rec_len, hs_rec_off;
static uint8_t  hs_scratch[16384];      /* reassembly for a split body */
static char     hs_host[96];
static uint16_t hs_port;

static void tls_dec(int v) {
    char tmp[12]; int n = 0; unsigned int u;
    if (v < 0) { ser_putc('-'); u = (unsigned int)(-(int)v); }
    else u = (unsigned int)v;
    if (u == 0) { ser_putc('0'); return; }
    while (u) { tmp[n++] = (char)('0' + u % 10); u /= 10; }
    while (n) ser_putc(tmp[--n]);
}

/* Count complete handshake messages framed inside one record payload. */
static int hs_record_msg_count(const uint8_t *p, int len) {
    int o = 0, cnt = 0;
    while (o + 4 <= len) {
        int m = ((int)p[o + 1] << 16) | ((int)p[o + 2] << 8) | p[o + 3];
        if (o + 4 + m > len) break;
        cnt++; o += 4 + m;
    }
    return cnt;
}

/* Pull the next record into hs_rec_buf.  Returns 1 = handshake record ready,
 * 0 = CCS skipped (caller loops), negative = alert / framing failure. */
static int hs_pull_record(void) {
    uint8_t type; const uint8_t *p; int len;
    if (recv_record(&type, &p, &len) != 0) return -1;
    if (type == 21) {
        ser_write("TLS:alert level="); tls_dec(len > 0 ? p[0] : -1);
        ser_write(" desc="); tls_dec(len > 1 ? p[1] : -1);
        ser_write(" host="); ser_write(hs_host); ser_write("\n");
        return -2;                 /* alert */
    }
    if (type == 20) return 0;                   /* CCS, plaintext */
    if (type != 22) return -1;
    if (len > (int)sizeof(hs_rec_buf)) return -1;
    memcpy(hs_rec_buf, p, len);
    hs_rec_len = len; hs_rec_off = 0;
    ser_write("TLS:rec msgs="); tls_dec(hs_record_msg_count(p, len));
    ser_write(" port="); tls_dec(hs_port);
    ser_write(" host="); ser_write(hs_host); ser_write("\n");
    return 1;
}

/* ------------------------------------------------------------------ */
/* negotiated keys / sequence numbers                                  */
/* ------------------------------------------------------------------ */

static tls_aes128_t en_cbc, de_cbc;
static uint8_t c_mac[32], s_mac[32];
static uint8_t c_key[16], s_key[16];
static uint8_t c_iv[16], s_iv[16];
static uint64_t cseq, sseq;

/* scratch for protection (single connection, single thread: file scope keeps
 * the 16 KiB blocks off the kernel stack). */
static uint8_t g_enc_in[16384], g_enc_out[16384];

/* ---- v2.78: AES-128-GCM record protection (0xC02F) --------------------
 * Added so `curl https://` can talk to sites that only offer AEAD suites
 * (baidu/qq/mozilla...).  GHASH uses the bitwise GF(2^128) multiply; the
 * AES-128 block primitive reuses tiny-AES's CBC path with a zero IV, which
 * is exactly one ECB block encrypt. */
static int gcm_on;
static int chacha_on;                 /* 0xCCA8/0xCCA9 record protection */
static uint8_t c_ckey[32], s_ckey[32]; /* ChaCha write keys */
static uint8_t c_civ[12], s_civ[12];    /* ChaCha write IVs (RFC 7905 12B fixed IV) */
static uint8_t c_salt[4], s_salt[4];

/* AES-128-GCM seal/open (0xC02F) lives in tls_aes.c: tls_gcm128_seal /
 * tls_gcm128_open.  The block primitive is a direct ECB encrypt; the old
 * CBC-zero-IV approximation was removed. */

/* MAC-then-encrypt one outbound record.  rec_type is the record content type
 * (22 handshake, 23 application_data).  Sends record via the transport. */
static int protect_record(int rec_type, const uint8_t *plain, int plen) {
    uint8_t mac[32], mac_hdr[13], seqbe[8], iv[16];
    int i;
    for (i = 0; i < 8; i++) seqbe[i] = (uint8_t)(cseq >> (56 - 8 * i));
    memcpy(mac_hdr, seqbe, 8);
    mac_hdr[8] = (uint8_t)rec_type;
    mac_hdr[9] = 0x03; mac_hdr[10] = 0x03;
    uint16_t l16 = (uint16_t)plen;
    mac_hdr[11] = (uint8_t)(l16 >> 8); mac_hdr[12] = (uint8_t)l16;

    if (chacha_on) {
        /* RFC 7905: nonce = 4 zero bytes || 8-byte record sequence number;
         * no explicit nonce on the wire, 16-byte Poly1305 tag appended. */
        uint8_t nonce[12], tag[16];
        for (int i = 0; i < 4; i++) nonce[i] = 0;
        memcpy(nonce + 4, seqbe, 8);
        for (int i = 0; i < 12; i++) nonce[i] ^= c_civ[i];
        tls_chacha_poly_seal(c_ckey, nonce, mac_hdr, 13, plain, plen,
                             g_enc_out, tag);
        int rn = 0;
        g_recbuf[rn++] = (uint8_t)rec_type;
        g_recbuf[rn++] = 0x03; g_recbuf[rn++] = 0x03;
        uint16_t rl = (uint16_t)(plen + 16);
        g_recbuf[rn++] = (uint8_t)(rl >> 8); g_recbuf[rn++] = (uint8_t)rl;
        memcpy(g_recbuf + rn, g_enc_out, plen); rn += plen;
        memcpy(g_recbuf + rn, tag, 16); rn += 16;
        if (net_tcp_send(g_recbuf, rn) < 0) return -1;
        cseq++;
        return 0;
    }

    if (gcm_on) {
        /* RFC 5288: explicit 8-byte nonce goes in the clear, tag appended. */
        static uint8_t gcm_ct[16384];
        uint8_t nonce[12], tag[16];
        memcpy(nonce, c_salt, 4);
        memcpy(nonce + 4, seqbe, 8);
        if (tls_gcm128_seal(c_key, nonce, mac_hdr, 13, plain, plen,
                            gcm_ct, tag) != 0) return -1;
        int rn = 0;
        g_recbuf[rn++] = (uint8_t)rec_type;
        g_recbuf[rn++] = 0x03; g_recbuf[rn++] = 0x03;
        uint16_t rl = (uint16_t)(8 + plen + 16);
        g_recbuf[rn++] = (uint8_t)(rl >> 8); g_recbuf[rn++] = (uint8_t)rl;
        memcpy(g_recbuf + rn, seqbe, 8); rn += 8;
        memcpy(g_recbuf + rn, gcm_ct, plen); rn += plen;
        memcpy(g_recbuf + rn, tag, 16); rn += 16;
        if (net_tcp_send(g_recbuf, rn) < 0) return -1;
        cseq++;
        return 0;
    }

    hmac_sha256(mac, c_mac, 32, mac_hdr, 13, plain, plen);

    int L = plen + 32;
    int pad = 16 - (L % 16);
    if (pad == 16) pad = 16;             /* PKCS#7: full block when aligned */
    int ct_len = L + pad;

    memcpy(g_enc_in, plain, plen);
    memcpy(g_enc_in + plen, mac, 32);
    for (i = 0; i < pad; i++) g_enc_in[plen + 32 + i] = (uint8_t)(pad - 1);

    crypto_random(iv, 16);
    tls_aes128_key(&en_cbc, c_key);
    tls_aes128_cbc_enc(&en_cbc, iv, g_enc_in, g_enc_out, ct_len / 16);

    int rn = 0;
    g_recbuf[rn++] = (uint8_t)rec_type; g_recbuf[rn++] = 0x03; g_recbuf[rn++] = 0x03;
    uint16_t rl = (uint16_t)(16 + ct_len);
    g_recbuf[rn++] = (uint8_t)(rl >> 8); g_recbuf[rn++] = (uint8_t)rl;
    memcpy(g_recbuf + rn, iv, 16); rn += 16;
    memcpy(g_recbuf + rn, g_enc_out, ct_len); rn += ct_len;
    if (net_tcp_send(g_recbuf, rn) < 0) return -1;

    cseq++;
    return 0;
}

static int app_send(const uint8_t *plain, int plen) {
    return protect_record(23, plain, plen);
}

/* ------------------------------------------------------------------ */
/* record protection: decrypt one inbound protected record             */
/* ------------------------------------------------------------------ */

static int app_recv(const uint8_t *payload, int plen, int rec_type,
                    uint8_t *out, int *outlen) {
    if (chacha_on) {
        if (plen < 16) return -1;
        int ct_len = plen - 16;
        uint8_t nonce[12], aad[13], seqbe[8];
        for (int i = 0; i < 8; i++) seqbe[i] = (uint8_t)(sseq >> (56 - 8 * i));
        for (int i = 0; i < 4; i++) nonce[i] = 0;
        memcpy(nonce + 4, seqbe, 8);
        for (int i = 0; i < 12; i++) nonce[i] ^= s_civ[i];
        memcpy(aad, seqbe, 8);
        aad[8] = (uint8_t)rec_type; aad[9] = 0x03; aad[10] = 0x03;
        aad[11] = (uint8_t)(ct_len >> 8); aad[12] = (uint8_t)ct_len;
        if (tls_chacha_poly_open(s_ckey, nonce, aad, 13, payload, ct_len,
                                 payload + ct_len, out) != 0) return -1;
        *outlen = ct_len;
        sseq++;
        return 0;
    }
    if (gcm_on) {
        if (plen < 8 + 16) return -1;
        int ct_len = plen - 8 - 16;
        uint8_t nonce[12], aad[13], seqbe[8];
        memcpy(nonce, s_salt, 4);
        memcpy(nonce + 4, payload, 8);
        for (int i = 0; i < 8; i++) seqbe[i] = (uint8_t)(sseq >> (56 - 8 * i));
        memcpy(aad, seqbe, 8);
        aad[8] = (uint8_t)rec_type; aad[9] = 0x03; aad[10] = 0x03;
        aad[11] = (uint8_t)(ct_len >> 8); aad[12] = (uint8_t)ct_len;
        if (tls_gcm128_open(s_key, nonce, aad, 13, payload + 8, ct_len,
                            payload + 8 + ct_len, out) != 0) return -1;
        *outlen = ct_len;
        sseq++;
        return 0;
    }
    if (plen < 17) return -1;
    int ct_len = plen - 16;
    if (ct_len % 16 != 0) return -1;

    static uint8_t cbc_dec[16384];
    uint8_t *dec = cbc_dec;
    tls_aes128_key(&de_cbc, s_key);
    tls_aes128_cbc_dec(&de_cbc, payload, payload + 16, dec, ct_len / 16);

    /* strip PKCS#7 padding first, then locate the MAC over plaintext. */
    int pad = dec[ct_len - 1] + 1;
    if (pad < 1 || pad > 16) return -1;
    int i;
    for (i = ct_len - pad; i < ct_len; i++)
        if (dec[i] != (uint8_t)(pad - 1)) return -1;

    int inner_len = ct_len - pad;
    if (inner_len < 32) return -1;
    int plain_len = inner_len - 32;
    const uint8_t *mac = dec + plain_len;

    /* verify MAC: seq||type||version||length||plaintext */
    uint8_t mac_hdr[13], seqbe[8], calc[32];
    for (i = 0; i < 8; i++) seqbe[i] = (uint8_t)(sseq >> (56 - 8 * i));
    memcpy(mac_hdr, seqbe, 8);
    mac_hdr[8] = (uint8_t)rec_type;
    mac_hdr[9] = 0x03; mac_hdr[10] = 0x03;
    uint16_t l16 = (uint16_t)plain_len;
    mac_hdr[11] = (uint8_t)(l16 >> 8); mac_hdr[12] = (uint8_t)l16;

    hmac_sha256(calc, s_mac, 32, mac_hdr, 13, dec, plain_len);

    /* constant-time compare */
    uint8_t diff = 0;
    for (i = 0; i < 32; i++) diff |= (uint8_t)(calc[i] ^ mac[i]);
    if (diff != 0) return -1;

    memcpy(out, dec, plain_len);
    *outlen = plain_len;
    sseq++;
    return 0;
}

/* ------------------------------------------------------------------ */
/* X.509 certificate parsing, chain / hostname verification           */
/* ------------------------------------------------------------------ */

static int der_child(const uint8_t *d, int len, int *off,
                     uint8_t *tag, int *voff, int *vlen) {
    int p = *off;
    if (p + 2 > len) return -1;
    *tag = d[p];
    int l = d[p + 1], h = 2;
    if (l & 0x80) {
        int n = l & 0x7f;
        if (n > 4 || p + 2 + n > len) return -1;
        l = 0;
        for (int i = 0; i < n; i++) l = (l << 8) | d[p + 2 + i];
        h = 2 + n;
    }
    if (p + h + l > len) return -1;
    *voff = p + h; *vlen = l; *off = p + h + l;
    return 0;
}

/* Pull one INTEGER from `d`, right-justified into 32 big-endian bytes. */
static int der_read_int(const uint8_t *d, int len, int *off, uint8_t out[32]) {
    uint8_t tag; int vo, vl;
    if (der_child(d, len, off, &tag, &vo, &vl) != 0 || tag != 0x02) return -1;
    int p = vo;
    while (vl > 1 && d[p] == 0) { p++; vl--; }
    if (vl > 32) return -1;
    for (int i = 0; i < 32; i++) out[i] = 0;
    memcpy(out + 32 - vl, d + p, vl);
    return 0;
}

/* Pull one INTEGER, right-justified into 48 big-endian bytes (P-384). */
static int der_read_int48(const uint8_t *d, int len, int *off, uint8_t out[48]) {
    uint8_t tag; int vo, vl;
    if (der_child(d, len, off, &tag, &vo, &vl) != 0 || tag != 0x02) return -1;
    int p = vo;
    while (vl > 1 && d[p] == 0) { p++; vl--; }
    if (vl > 48) return -1;
    for (int i = 0; i < 48; i++) out[i] = 0;
    memcpy(out + 48 - vl, d + p, vl);
    return 0;
}

static int oid_eq(const uint8_t *v, int vl, const uint8_t *oid, int ol) {
    return vl == ol && memcmp(v, oid, ol) == 0;
}

/* DER OID value bytes (content only, no 06 tag). */
static const uint8_t OID_RSA_ENC[]  = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x01};
static const uint8_t OID_SECP256R1[]= {0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07};
static const uint8_t OID_SECP384R1[]= {0x2b,0x81,0x04,0x00,0x22};          /* 1.3.132.0.34 secp384r1 */
static const uint8_t OID_EC_PUBKEY[]= {0x2a,0x86,0x48,0xce,0x3d,0x02,0x01};   /* 1.2.840.10045.2.1 id-ecPublicKey */
/* Certificate signatureAlgorithm OIDs (RSA PKCS#1 v1.5, ECDSA). */
static const uint8_t OID_RSA_SHA1[]   = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x05}; /* 1.2.840.113549.1.1.5 */
static const uint8_t OID_RSA_SHA256[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0b}; /* 1.2.840.113549.1.1.11 */
static const uint8_t OID_RSA_SHA384[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0c}; /* 1.2.840.113549.1.1.12 */
static const uint8_t OID_RSA_SHA512[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0d}; /* 1.2.840.113549.1.1.13 */
static const uint8_t OID_ECDSA_SHA256[] = {0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x02};  /* 1.2.840.10045.4.3.2 */
static const uint8_t OID_ECDSA_SHA384[] = {0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x03};  /* 1.2.840.10045.4.3.3 */
static const uint8_t OID_ECDSA_SHA512[] = {0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x04};  /* 1.2.840.10045.4.3.4 */

/* signatureAlgorithm class + digest, parsed from the certificate OID. */
enum {
    SIG_UNKNOWN = 0,
    SIG_RSA_SHA1, SIG_RSA_SHA256, SIG_RSA_SHA384, SIG_RSA_SHA512,
    SIG_ECDSA_SHA256, SIG_ECDSA_SHA384, SIG_ECDSA_SHA512
};
static const uint8_t OID_CN[]       = {0x55,0x04,0x03};
static const uint8_t OID_SAN[]      = {0x55,0x1d,0x11};   /* 2.5.29.17 id-ce-subjectAltName */
static const uint8_t OID_BC[]       = {0x55,0x1d,0x13};   /* 2.5.29.19 id-ce-basicConstraints */
static const uint8_t OID_KEYUSAGE[] = {0x55,0x1d,0x0f};  /* 2.5.29.15 id-ce-keyUsage */
static const uint8_t OID_EKU[]      = {0x55,0x1d,0x25};  /* 2.5.29.37 id-ce-extKeyUsage */
static const uint8_t OID_KP_SRV[]   = {0x2b,0x06,0x01,0x05,0x05,0x07,0x03,0x01}; /* 1.3.6.1.5.5.7.3.1 serverAuth */

#define TLS_MAX_CERTS 3
#define TLS_SAN_MAX   4

typedef struct {
    int      is_rsa;
    uint8_t  rsa_n[256]; int rsa_nlen;
    uint8_t  rsa_e[8];   int rsa_elen;
    uint8_t  ec_pub[64];                       /* ECDSA P-256 X||Y */
    int      ec_is_p384;                        /* 1: ec_pub384 holds a P-384 key; 0: P-256 ec_pub */
    uint8_t  ec_pub384[96];                    /* ECDSA P-384 X||Y (48+48) */
    uint8_t  subj_hash[32];                    /* SHA256 over Name DER */
    uint8_t  issuer_hash[32];
    char     cn[96];
    char     san[TLS_SAN_MAX][64]; int san_n;
    int64_t  not_before, not_after;
    uint8_t  tbs[2048]; int tbs_len;           /* signed TBSCertificate bytes */
    uint8_t  cert_sig[256]; int cert_siglen;
    int      cert_sig_rsa;
    int      sig_alg;            /* SIG_* signatureAlgorithm of this cert */
    /* X.509 extensions parsed for chain validation. */
    int      has_bc;       /* BasicConstraints present */
    int      is_ca;        /* BasicConstraints cA TRUE */
    int      ku_present;   /* KeyUsage present */
    int      ku_digital_signature;
    int      ku_key_cert_sign;
    int      eku_present;  /* ExtKeyUsage present */
    int      eku_server_auth;
} tls_cert_t;

static tls_cert_t certs[TLS_MAX_CERTS];
static int cert_n;

/* Days since 1970-01-01 (civil calendar, proleptic Gregorian). */
static int64_t civil_days(int y, int m, int d) {
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* Parse UTCTime / GeneralizedTime to epoch seconds (UTC). */
static int parse_x509_time(const uint8_t *p, int len, int64_t *epoch) {
    int y, mo, d, hh, mm, ss;
    if (len >= 15) {                       /* GeneralizedTime YYYYMMDDHHMMSS */
        if (len < 15) return -1;
        y = (p[0]-48)*1000+(p[1]-48)*100+(p[2]-48)*10+(p[3]-48);
        mo = (p[4]-48)*10+(p[5]-48); d = (p[6]-48)*10+(p[7]-48);
        hh = (p[8]-48)*10+(p[9]-48); mm = (p[10]-48)*10+(p[11]-48);
        ss = (p[12]-48)*10+(p[13]-48);
    } else {                               /* UTCTime YYMMDDHHMMSS */
        if (len < 13) return -1;
        int yy = (p[0]-48)*10+(p[1]-48);
        y = yy < 50 ? 2000 + yy : 1900 + yy;
        mo = (p[2]-48)*10+(p[3]-48); d = (p[4]-48)*10+(p[5]-48);
        hh = (p[6]-48)*10+(p[7]-48); mm = (p[8]-48)*10+(p[9]-48);
        ss = (p[10]-48)*10+(p[11]-48);
    }
    if (mo < 1 || mo > 12 || d < 1 || d > 31) return -1;
    *epoch = civil_days(y, mo, d) * 86400 + hh * 3600 + mm * 60 + ss;
    return 0;
}

/* Extract CN + DN hash from a Name SEQUENCE region. */
static int name_extract(const uint8_t *seq, int seqlen, char *cn, int cnmax,
                        uint8_t dn_hash[32]) {
    sha256(dn_hash, seq, seqlen);
    cn[0] = 0;
    int off = 0;
    while (off < seqlen) {
        uint8_t set_tag; int set_vo, set_vl;
        if (der_child(seq, seqlen, &off, &set_tag, &set_vo, &set_vl) != 0) return -1;
        int aoff = set_vo;
        while (aoff < set_vo + set_vl) {
            uint8_t atv_tag; int at_vo, at_vl;
            if (der_child(seq, set_vo + set_vl, &aoff, &atv_tag, &at_vo, &at_vl) != 0)
                return -1;
            int ooff = at_vo;
            uint8_t oid_tag; int o_vo, o_vl;
            if (der_child(seq, at_vo + at_vl, &ooff, &oid_tag, &o_vo, &o_vl) != 0)
                return -1;
            if (oid_eq(seq + o_vo, o_vl, OID_CN, 3)) {
                uint8_t val_tag; int val_vo, val_vl;
                if (der_child(seq, at_vo + at_vl, &ooff, &val_tag, &val_vo, &val_vl) == 0) {
                    int n = val_vl < cnmax - 1 ? val_vl : cnmax - 1;
                    memcpy(cn, seq + val_vo, n); cn[n] = 0;
                }
            }
        }
    }
    return 0;
}

/* Read a DER INTEGER content (stripped of leading zero) into big-endian buf. */
static int spki_read_int(const uint8_t *d, int len, int *off, uint8_t *out, int outmax) {
    uint8_t tag; int vo, vl;
    if (der_child(d, len, off, &tag, &vo, &vl) != 0 || tag != 0x02) return -1;
    int p = vo;
    while (vl > 1 && d[p] == 0) { p++; vl--; }
    if (vl > outmax) return -1;
    for (int i = 0; i < outmax; i++) out[i] = 0;
    memcpy(out, d + p, vl);          /* start-aligned big-endian, BN_bn2bin style */
    return vl;
}

/* Parse the SPKI BIT STRING into RSA modulus/exponent or EC point. */
static int spki_parse(const uint8_t *spki, int spki_len, tls_cert_t *c) {
    int off = 0;
    uint8_t tag; int a_vo, a_vl, b_vo, b_vl;
    if (der_child(spki, spki_len, &off, &tag, &a_vo, &a_vl) != 0 || tag != 0x30) return -1;
    /* AlgorithmIdentifier: OID, then optional NULL parameter */
    int ooff = a_vo;
    uint8_t oid_tag; int o_vo, o_vl;
    if (der_child(spki, a_vo + a_vl, &ooff, &oid_tag, &o_vo, &o_vl) != 0) return -1;
    int is_rsa = oid_eq(spki + o_vo, o_vl, OID_RSA_ENC, 9);
    int is_ec   = oid_eq(spki + o_vo, o_vl, OID_EC_PUBKEY, 7);
    if (!is_rsa && !is_ec) return -1;
    {
        uint8_t pt; int pvo, pvl;   /* consume NULL (RSA) or namedCurve (EC) param if present */
        if (der_child(spki, a_vo + a_vl, &ooff, &pt, &pvo, &pvl) == 0 && is_ec && pt == 0x06) {
            if (oid_eq(spki + pvo, pvl, OID_SECP384R1, 5)) {
                c->ec_is_p384 = 1;
            } else if (oid_eq(spki + pvo, pvl, OID_SECP256R1, 8)) {
                c->ec_is_p384 = 0;
            } else {
                return -1;
            }
        }
    }
    /* subjectPublicKey BIT STRING (sibling after the alg SEQUENCE) */
    if (der_child(spki, spki_len, &off, &tag, &b_vo, &b_vl) != 0 || tag != 0x03) return -1;
    if (b_vl < 2 || spki[b_vo] != 0) return -1;
    const uint8_t *key = spki + b_vo + 1;
    int key_len = b_vl - 1;

    if (is_rsa) {
        int koff = 0;
        if (der_child(key, key_len, &koff, &tag, &a_vo, &a_vl) != 0 || tag != 0x30) return -1;
        int roff = a_vo;
        c->rsa_nlen = spki_read_int(key, a_vo + a_vl, &roff, c->rsa_n, 256);
        if (c->rsa_nlen < 0) return -1;
        c->rsa_elen = spki_read_int(key, a_vo + a_vl, &roff, c->rsa_e, 8);
        if (c->rsa_elen < 0) return -1;
        c->is_rsa = 1;
    } else if (c->ec_is_p384) {
        /* EC point: 0x04 || X(48) || Y(48) for secp384r1 */
        if (key_len != 97 || key[0] != 0x04) return -1;
        memcpy(c->ec_pub384, key + 1, 96);
        c->is_rsa = 0;
    } else {
        /* EC point OCTET STRING content: 0x04 || X(32) || Y(32) */
        if (key_len != 65 || key[0] != 0x04) return -1;
        memcpy(c->ec_pub, key + 1, 64);
        c->is_rsa = 0;
    }
    return 0;
}

/* Parse SAN extension value into the cert's SAN list. */
static void san_parse_extension(const uint8_t *ext, int ext_len, tls_cert_t *c) {
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(ext, ext_len, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return;
    int eoff = vo;
    while (eoff < vo + vl) {
        uint8_t gtag; int g_vo, g_vl;
        if (der_child(ext, vo + vl, &eoff, &gtag, &g_vo, &g_vl) != 0) return;
        /* [2] dNSName: context tag 0x82, content is IA5 string */
        if (gtag == 0x82 && c->san_n < TLS_SAN_MAX) {
            int n = g_vl < 63 ? g_vl : 63;
            memcpy(c->san[c->san_n], ext + g_vo, n);
            c->san[c->san_n][n] = 0;
            c->san_n++;
        }
    }
}

/* Parse BasicConstraints extnValue: SEQUENCE { cA BOOLEAN default FALSE,
 * pathLenConstraint INTEGER optional }. */
static void bc_parse_extension(const uint8_t *ext, int ext_len, tls_cert_t *c) {
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(ext, ext_len, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return;
    c->has_bc = 1;
    int eo = vo;
    if (der_child(ext, vo + vl, &eo, &tag, &vo, &vl) == 0 && tag == 0x01) {
        c->is_ca = (vl >= 1 && ext[vo] != 0);
    }
}

/* Parse KeyUsage extnValue: a BIT STRING.  bit 0 digitalSignature, bit 5
 * keyCertSign (MSB-first within the first octet). */
static void ku_parse_extension(const uint8_t *ext, int ext_len, tls_cert_t *c) {
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(ext, ext_len, &off, &tag, &vo, &vl) != 0 || tag != 0x03) return;
    if (vl < 2) return;
    int unused = ext[vo];
    if (unused > 7) return;
    c->ku_present = 1;
    uint8_t b = ext[vo + 1];
    c->ku_digital_signature = (b & 0x80) != 0;
    c->ku_key_cert_sign     = (b & 0x04) != 0;
}

/* Parse ExtKeyUsage extnValue: SEQUENCE of KeyPurposeId OIDs; flag serverAuth. */
static void eku_parse_extension(const uint8_t *ext, int ext_len, tls_cert_t *c) {
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(ext, ext_len, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return;
    c->eku_present = 1;
    int eo = vo;
    while (eo < vo + vl) {
        uint8_t otag; int ovo, ovl;
        if (der_child(ext, vo + vl, &eo, &otag, &ovo, &ovl) != 0) return;
        if (oid_eq(ext + ovo, ovl, OID_KP_SRV, 8)) c->eku_server_auth = 1;
    }
}

/* Parse one DER certificate into c. Returns 0 / -1. */
static int cert_fail_code;

static int cert_parse_one(const uint8_t *cert, int certlen, tls_cert_t *c) {
    memset(c, 0, sizeof(*c));
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(cert, certlen, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return -__LINE__;
    int o_end = vo + vl;

    /* tbsCertificate (capture the full DER SEQUENCE: tag+length+content, as
     * the CA signature is computed over that encoded TBSCertificate). */
    int tbs_start = vo;
    int tbs_off = vo;
    if (der_child(cert, o_end, &tbs_off, &tag, &vo, &vl) != 0 || tag != 0x30) return -__LINE__;
    int tbs_raw_len = (vo + vl) - tbs_start;
    if (tbs_raw_len > (int)sizeof(c->tbs)) return -__LINE__;
    memcpy(c->tbs, cert + tbs_start, tbs_raw_len); c->tbs_len = tbs_raw_len;

    /* outer signatureAlgorithm OID (sibling of tbsCertificate) */
    int aoff = tbs_off;
    uint8_t alg_tag; int a_vo, a_vl;
    if (der_child(cert, o_end, &aoff, &alg_tag, &a_vo, &a_vl) != 0) return -__LINE__;
    int ooff = a_vo; uint8_t oid_tag; int o_vo, o_vl;
    if (der_child(cert, a_vo + a_vl, &ooff, &oid_tag, &o_vo, &o_vl) != 0) return -__LINE__;
    c->cert_sig_rsa = oid_eq(cert + o_vo, o_vl, OID_RSA_ENC, 9);
    c->sig_alg = SIG_UNKNOWN;
    if      (oid_eq(cert + o_vo, o_vl, OID_RSA_SHA1,   9)) c->sig_alg = SIG_RSA_SHA1;
    else if (oid_eq(cert + o_vo, o_vl, OID_RSA_SHA256, 9)) c->sig_alg = SIG_RSA_SHA256;
    else if (oid_eq(cert + o_vo, o_vl, OID_RSA_SHA384, 9)) c->sig_alg = SIG_RSA_SHA384;
    else if (oid_eq(cert + o_vo, o_vl, OID_RSA_SHA512, 9)) c->sig_alg = SIG_RSA_SHA512;
    else if (oid_eq(cert + o_vo, o_vl, OID_ECDSA_SHA256, 8)) c->sig_alg = SIG_ECDSA_SHA256;
    else if (oid_eq(cert + o_vo, o_vl, OID_ECDSA_SHA384, 8)) c->sig_alg = SIG_ECDSA_SHA384;
    else if (oid_eq(cert + o_vo, o_vl, OID_ECDSA_SHA512, 8)) c->sig_alg = SIG_ECDSA_SHA512;

    /* signatureValue BIT STRING */
    uint8_t bs_tag; int b_vo, b_vl;
    if (der_child(cert, o_end, &aoff, &bs_tag, &b_vo, &b_vl) != 0 || bs_tag != 0x03)
        return -__LINE__;
    if (b_vl < 2 || cert[b_vo] != 0) return -__LINE__;
    c->cert_siglen = b_vl - 1;
    if (c->cert_siglen > 256) return -__LINE__;
    memcpy(c->cert_sig, cert + b_vo + 1, c->cert_siglen);

    /* TBS children: version[0], serial, sigAlg, issuer, validity, subject,
     * SPKI, extensions[3] (optional). */
    int t = vo;
    uint8_t ttag; int tv, tl;
    if (der_child(cert, vo + vl, &t, &ttag, &tv, &tl) != 0) return -__LINE__;   /* version [0] */
    if (der_child(cert, vo + vl, &t, &ttag, &tv, &tl) != 0) return -__LINE__;   /* serial */
    if (der_child(cert, vo + vl, &t, &ttag, &tv, &tl) != 0) return -__LINE__;   /* sigAlg */

    /* issuer Name (DN hash only; issuer CN is not the subject CN) */
    char issuer_cn[96];
    if (der_child(cert, vo + vl, &t, &ttag, &tv, &tl) != 0) return -__LINE__;
    if (name_extract(cert + tv, tl, issuer_cn, sizeof(issuer_cn), c->issuer_hash) != 0) return -__LINE__;

    /* validity SEQUENCE { notBefore, notAfter } */
    if (der_child(cert, vo + vl, &t, &ttag, &tv, &tl) != 0) return -__LINE__;
    int voff = tv;
    uint8_t vtag; int v_vo, v_vl;
    if (der_child(cert, tv + tl, &voff, &vtag, &v_vo, &v_vl) != 0) return -__LINE__;
    if (parse_x509_time(cert + v_vo, v_vl, &c->not_before) != 0) return -__LINE__;
    if (der_child(cert, tv + tl, &voff, &vtag, &v_vo, &v_vl) != 0) return -__LINE__;
    if (parse_x509_time(cert + v_vo, v_vl, &c->not_after) != 0) return -__LINE__;

    /* subject Name (c->cn holds the subject CN) */
    if (der_child(cert, vo + vl, &t, &ttag, &tv, &tl) != 0) return -__LINE__;
    char subj_cn[96];
    if (name_extract(cert + tv, tl, subj_cn, sizeof(subj_cn), c->subj_hash) != 0) return -__LINE__;
    memcpy(c->cn, subj_cn, sizeof(subj_cn));

    /* SPKI */
    if (der_child(cert, vo + vl, &t, &ttag, &tv, &tl) != 0) return -__LINE__;
    if (spki_parse(cert + tv, tl, c) != 0) return -__LINE__;

    /* extensions [3] (optional): SEQUENCE { extnID OID, [critical BOOLEAN],
     * extnValue OCTET STRING } */
    if (der_child(cert, vo + vl, &t, &ttag, &tv, &tl) == 0 && (ttag & 0xA0) == 0xA0) {
        int eoff = tv;
        uint8_t etag; int e_vo, e_vl;
        /* [3] EXPLICIT wraps a SEQUENCE OF Extension: descend into that
         * SEQUENCE so the loop below walks every Extension (before v2.94.0
         * the loop stopped after the first one). */
        if (der_child(cert, tv + tl, &eoff, &etag, &e_vo, &e_vl) == 0 && etag == 0x30) {
            tv = e_vo; tl = e_vl;
        }
        eoff = tv;
        /* each Extension SEQUENCE: { extnID OID, [critical BOOLEAN], extnValue OCTET STRING } */
        while (der_child(cert, tv + tl, &eoff, &etag, &e_vo, &e_vl) == 0 && etag == 0x30) {
            /* Some encoders wrap { extnID, extnValue } in a nested SEQUENCE;
             * descend one level if the first child is itself a SEQUENCE. */
            int reg = e_vo, reglen = e_vl;
            uint8_t t1; int v1, l1;
            int off2 = e_vo;
            if (der_child(cert, e_vo + e_vl, &off2, &t1, &v1, &l1) == 0 && t1 == 0x30) {
                reg = v1; reglen = l1; off2 = v1;
            } else {
                off2 = e_vo;
            }
            uint8_t oid_tag; int o_vo, o_vl;
            if (der_child(cert, reg + reglen, &off2, &oid_tag, &o_vo, &o_vl) != 0) continue;
            int is_san = oid_eq(cert + o_vo, o_vl, OID_SAN, 3);
            int is_bc  = oid_eq(cert + o_vo, o_vl, OID_BC, 3);
            int is_ku  = oid_eq(cert + o_vo, o_vl, OID_KEYUSAGE, 3);
            int is_eku = oid_eq(cert + o_vo, o_vl, OID_EKU, 3);
            int after_oid = off2;
            /* optional critical BOOLEAN (tag 0x01) */
            uint8_t ctag; int c_vo, c_vl;
            if (!(der_child(cert, reg + reglen, &off2, &ctag, &c_vo, &c_vl) == 0 && ctag == 0x01))
                off2 = after_oid;   /* no BOOLEAN: rewind to the value child */
            uint8_t vtag; int val_vo, val_vl;
            if (der_child(cert, reg + reglen, &off2, &vtag, &val_vo, &val_vl) != 0)
                continue;
            if (is_san)      san_parse_extension(cert + val_vo, val_vl, c);
            else if (is_bc)  bc_parse_extension (cert + val_vo, val_vl, c);
            else if (is_ku)  ku_parse_extension (cert + val_vo, val_vl, c);
            else if (is_eku) eku_parse_extension(cert + val_vo, val_vl, c);
        }
    }
    return 0;
}

/* Certificate handshake message: 3-byte certs length, then per-cert
 * 3-byte length + DER.  Fills certs[]; returns count or -1. */
static int cert_parse_message(const uint8_t *body, int blen) {
    cert_n = 0;
    if (blen < 3) return -__LINE__;
    int total = ((int)body[0] << 16) | ((int)body[1] << 8) | body[2];
    int off = 3;
    if (total <= 0 || off + total > blen) return -__LINE__;
    int end = off + total;
    while (off + 3 <= end && cert_n < TLS_MAX_CERTS) {
        int clen = ((int)body[off] << 16) | ((int)body[off + 1] << 8) | body[off + 2];
        off += 3;
        if (clen <= 0 || off + clen > end) return -__LINE__;
        { int rv_ = cert_parse_one(body + off, clen, &certs[cert_n]); if (rv_ != 0) { cert_fail_code = -rv_; return -__LINE__; } }
        { ser_write("TLS:dbg parsed["); tls_dec(cert_n); ser_write("] bc="); tls_dec(certs[cert_n].has_bc);
          ser_write(" ca="); tls_dec(certs[cert_n].is_ca); ser_write(" ku="); tls_dec(certs[cert_n].ku_present);
          ser_write(" eku="); tls_dec(certs[cert_n].eku_present); ser_write(" san="); tls_dec(certs[cert_n].san_n);
          ser_write(" tbs="); tls_dec(certs[cert_n].tbs_len); ser_write("\n"); }
        cert_n++;
        off += clen;
    }
    if (cert_n <= 0) return -__LINE__; return cert_n;
}

/* ---- signature verification over a SHA-256 digest ------------------ */

/* Decode ECDSA DER signature into 64-byte r||s (big-endian). */
static int ecdsa_decode_rs(const uint8_t *sig, int siglen, uint8_t rs[64]) {
    int off = 0; uint8_t tag; int vo, vl;
    if (der_child(sig, siglen, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return -1;
    off = vo;   /* v2.91.1 #244: der_child leaves off past the TLV; rewind to SEQUENCE content */
    if (der_read_int(sig, siglen, &off, rs) != 0) return -1;
    if (der_read_int(sig, siglen, &off, rs + 32) != 0) return -1;
    return 0;
}

/* P-384: decode ECDSA signature SEQUENCE into two 48-byte scalars. */
static int ecdsa_decode_rs384(const uint8_t *sig, int siglen, uint8_t r[48], uint8_t s[48]) {
    int off = 0; uint8_t tag; int vo, vl;
    if (der_child(sig, siglen, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return -1;
    off = vo;   /* rewind to SEQUENCE content */
    if (der_read_int48(sig, siglen, &off, r) != 0) return -1;
    if (der_read_int48(sig, siglen, &off, s) != 0) return -1;
    return 0;
}

/* Compute the digest matching a certificate signatureAlgorithm; returns the
 * digest length (20/32/48/64).  Unknown algorithms fall back to SHA-256. */
static int sig_alg_digest(int alg, const uint8_t *data, int dlen, uint8_t *out) {
    switch (alg) {
    case SIG_RSA_SHA1:
        crypto_sha1(out, data, (uint32_t)dlen); return 20;
    case SIG_RSA_SHA384:
    case SIG_ECDSA_SHA384:
        crypto_sha384(out, data, (uint64_t)dlen); return 48;
    case SIG_RSA_SHA512:
    case SIG_ECDSA_SHA512:
        crypto_sha512(out, data, (uint64_t)dlen); return 64;
    case SIG_RSA_SHA256:
    case SIG_ECDSA_SHA256:
    case SIG_UNKNOWN:
    default:
        sha256(out, data, (uint32_t)dlen); return 32;
    }
}

static int verify_ecdsa(const uint8_t pub[64], const uint8_t *digest, int digest_len,
                        const uint8_t *sig, int siglen) {
    uint8_t rs[64];
    if (ecdsa_decode_rs(sig, siglen, rs) != 0) return -1;
    /* uECC P-256 internal state holds 32 bytes; truncate any longer digest
     * (ECDSA leftmost n-bit truncation, per ANSI X9.62). */
    unsigned hs = digest_len < 32 ? (unsigned)digest_len : 32u;
    return uECC_verify(pub, digest, hs, rs, uECC_secp256r1()) ? 0 : -1;
}

/* P-384 ECDSA verify (secp384r1) through the standalone tls_p384 module. */
static int verify_ecdsa_p384(const uint8_t pub[96], const uint8_t *digest, int digest_len,
                             const uint8_t *sig, int siglen) {
    uint8_t r[48], s[48];
    if (ecdsa_decode_rs384(sig, siglen, r, s) != 0) return -1;
    return tls_p384_ecdsa_verify(pub, digest, digest_len, r, s) == 1 ? 0 : -1;
}

/* RSA verify with the modulus zero-padded to the 256-byte RSA-2048 width so
 * the PKCS#1 v1.5 encoding length k matches the raw certificate signature. */
static int rsa_verify_padded(const tls_cert_t *k, const uint8_t *sig, int siglen,
                             const uint8_t *digest, int digest_len, int sig_alg) {
    uint8_t n256[256];
    if (k->rsa_nlen <= 0 || k->rsa_nlen > 256) return -1;
    for (int i = 0; i < 256; i++) n256[i] = 0;
    memcpy(n256 + 256 - k->rsa_nlen, k->rsa_n, k->rsa_nlen);
    switch (sig_alg) {
    case SIG_RSA_SHA1:
        return crypto_rsa_pkcs1_sha1_verify(n256, 256, k->rsa_e, k->rsa_elen,
                                            sig, siglen, digest);
    case SIG_RSA_SHA384:
        return crypto_rsa_pkcs1_sha384_verify(n256, 256, k->rsa_e, k->rsa_elen,
                                               sig, siglen, digest);
    case SIG_RSA_SHA512:
        return crypto_rsa_pkcs1_sha512_verify(n256, 256, k->rsa_e, k->rsa_elen,
                                               sig, siglen, digest);
    case SIG_RSA_SHA256:
    default:
        return crypto_rsa_pkcs1_sha256_verify(n256, 256, k->rsa_e, k->rsa_elen,
                                              sig, siglen, digest);
    }
}

/* Verify child's outer certificate signature with the parent public key. */
static int cert_signed_by(const tls_cert_t *child, const tls_cert_t *parent) {
    uint8_t digest[64];
    int dl = sig_alg_digest(child->sig_alg, child->tbs, child->tbs_len, digest);
    if (parent->is_rsa)
        return rsa_verify_padded(parent, child->cert_sig, child->cert_siglen,
                                 digest, dl, child->sig_alg);
    if (parent->ec_is_p384)
        return verify_ecdsa_p384(parent->ec_pub384, digest, dl,
                                 child->cert_sig, child->cert_siglen);
    return verify_ecdsa(parent->ec_pub, digest, dl, child->cert_sig, child->cert_siglen);
}

/* Verify the ServerKeyExchange signature with the leaf public key.  In TLS1.2
 * the SKE signature is computed over the handshake params with SHA-256 (the
 * fixed TLS1.2 transcript hash), independent of the leaf certificate's sigAlg. */
static int leaf_verify_ske(const tls_cert_t *leaf, const uint8_t *params, int plen,
                           const uint8_t *sig, int siglen) {
    uint8_t digest[32];
    sha256(digest, params, plen);
    if (leaf->is_rsa)
        return rsa_verify_padded(leaf, sig, siglen, digest, 32, SIG_RSA_SHA256);
    if (leaf->ec_is_p384)
        return verify_ecdsa_p384(leaf->ec_pub384, digest, 32, sig, siglen);
    return verify_ecdsa(leaf->ec_pub, digest, 32, sig, siglen);
}

/* ---- hostname matching (SAN dNSName, then CN; leftmost wildcard) ---- */

static int ci_label_eq(const char *a, int alen, const char *b) {
    for (int i = 0; i < alen; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return b[alen] == 0;
}

static const char *host_dot(const char *s) {
    for (int i = 0; s[i]; i++) if (s[i] == '.') return s + i;
    return 0;
}

static int host_match_one(const char *pat, const char *host) {
    if (pat[0] == '*' && pat[1] == '.') {
        const char *rest = pat + 2;
        const char *dot = host_dot(host);
        if (!dot) return 0;
        return ci_label_eq(rest, (int)xstrlen(rest), dot + 1);
    }
    return ci_label_eq(pat, (int)xstrlen(pat), host);
}

static int host_matches_leaf(const tls_cert_t *leaf, const char *host) {
    for (int i = 0; i < leaf->san_n; i++)
        if (host_match_one(leaf->san[i], host)) return 1;
    if (leaf->san_n == 0 && leaf->cn[0]) return host_match_one(leaf->cn, host);
    return 0;
}

static int64_t now_epoch(void) {
    rtc_time_t rt;
    rtc_read(&rt);
    int64_t e = civil_days(rt.year, rt.month, rt.day) * 86400 +
                rt.hour * 3600 + rt.minute * 60 + rt.second;
    e -= (int64_t)rtc_get_tz_offset_hours() * 3600;   /* local -> UTC */
    return e;
}

/* Extension / BasicConstraints / keyUsage / EKU policy for one certificate.
 * is_leaf=1 for the leaf endpoint, 0 for an intermediate/anchor CA. */
static int cert_ext_policy_ok(const tls_cert_t *c, int is_leaf) {
    if (is_leaf) {
        if (c->has_bc && c->is_ca) return -1;              /* leaf must be CA:FALSE */
        if (c->eku_present && !c->eku_server_auth) return -1;
        if (c->ku_present && !c->ku_digital_signature) return -1;
    } else {
        if (!c->is_ca) return -1;                          /* CA must be CA:TRUE */
        if (c->ku_present && !c->ku_key_cert_sign) return -1;
    }
    return 0;
}

static tls_cert_t g_root_parsed;

/* Full peer verification: validity, extension policy, chain signatures,
 * trusted-root anchor (subject-name hash + root public-key signature verify),
 * hostname.  Returns 0 trusted, -1 rejected (diagnostic written to serial). */
static int tls_verify_peer(const char *host) {
    if (cert_n <= 0) { ser_write("TLS:cert none host="); ser_write(host); ser_write("\n"); return -1; }
    tls_cert_t *leaf = &certs[0];
    int64_t now = now_epoch();

    /* Validity window for every presented certificate (leaf + intermediates). */
    for (int i = 0; i < cert_n; i++) {
        if (now < certs[i].not_before || now > certs[i].not_after) {
            ser_write("TLS:cert expired/not-yet-valid host="); ser_write(host); ser_write("\n");
            return -1;
        }
    }

    /* Extension policy: leaf endpoint, then intermediate CAs.  A CA that
     * omits EKU is treated as unrestricted (the gateway CA does so). */
    if (cert_ext_policy_ok(leaf, 1) != 0) {
        ser_write("TLS:cert EKU/keyUsage/basicConstraints reject host=");
        ser_write(host); ser_write("\n");
        ser_write("TLS:dbg leaf bc="); tls_dec(leaf->has_bc); ser_write(" ca="); tls_dec(leaf->is_ca);
        ser_write(" ku="); tls_dec(leaf->ku_present); ser_write(" ds="); tls_dec(leaf->ku_digital_signature);
        ser_write(" eku="); tls_dec(leaf->eku_present); ser_write(" sa="); tls_dec(leaf->eku_server_auth);
        ser_write("\n");
        return -1;
    }
    for (int i = 1; i < cert_n; i++) {
        if (cert_ext_policy_ok(&certs[i], 0) != 0) {
            ser_write("TLS:cert EKU/keyUsage/basicConstraints reject host=");
            ser_write(host); ser_write("\n");
            ser_write("TLS:dbg ca["); tls_dec(i); ser_write("] bc="); tls_dec(certs[i].has_bc);
            ser_write(" ca="); tls_dec(certs[i].is_ca); ser_write(" ku="); tls_dec(certs[i].ku_present);
            ser_write(" kc="); tls_dec(certs[i].ku_key_cert_sign); ser_write("\n");
            return -1;
        }
    }

    /* Chain signatures: each child issued/signed by the next presented cert. */
    for (int i = 0; i < cert_n - 1; i++) {
        if (cert_signed_by(&certs[i], &certs[i + 1]) != 0) {
            ser_write("TLS:cert chain signature verify failed host=");
            ser_write(host); ser_write("\n"); return -1;
        }
    }

    /* Trust anchor: the top presented certificate must match a built-in root:
     * subject-name hash equality, root in validity window, root CA:TRUE, and
     * the root public key verifies the top certificate signature. */
    tls_cert_t *top = &certs[cert_n - 1];
    const tls_root_t *anchor_root = 0;
    for (int r = 0; r < tls_roots_n; r++) {
        if (memcmp(top->subj_hash, tls_roots[r].subj, 32) == 0) { anchor_root = &tls_roots[r]; break; }
    }
#ifdef CATOS_TLS_TEST_ROOT
    static const tls_root_t g_test_root = {
        tls_test_root_der, tls_test_root_subj, tls_test_root_cn, tls_test_root_len
    };
    if (!anchor_root && memcmp(top->subj_hash, tls_test_root_subj, 32) == 0)
        anchor_root = &g_test_root;
#endif
    if (!anchor_root) {
        ser_write("TLS:cert no trusted root anchor host=");
        ser_write(host); ser_write("\n"); return -1;
    }
    if (cert_parse_one(anchor_root->der, anchor_root->len, &g_root_parsed) != 0) {
        ser_write("TLS:cert no trusted root anchor host=");
        ser_write(host); ser_write("\n"); return -1;
    }
    if (now < g_root_parsed.not_before || now > g_root_parsed.not_after) {
        ser_write("TLS:cert expired/not-yet-valid anchor host=");
        ser_write(host); ser_write("\n"); return -1;
    }
    if (!g_root_parsed.is_ca) {
        ser_write("TLS:cert EKU/keyUsage/basicConstraints reject anchor host=");
        ser_write(host); ser_write("\n"); return -1;
    }
    if (memcmp(top->issuer_hash, top->subj_hash, 32) != 0) {
        ser_write("TLS:cert no trusted root anchor host=");
        ser_write(host); ser_write("\n"); return -1;
    }
    if (cert_signed_by(top, &g_root_parsed) != 0) {
        ser_write("TLS:cert chain signature verify failed anchor host=");
        ser_write(host); ser_write("\n"); return -1;
    }

    if (!host_matches_leaf(leaf, host)) {
        ser_write("TLS:cert hostname mismatch host="); ser_write(host); ser_write("\n");
        return -1;
    }

    const char *anchor_cn = anchor_root->cn;
    ser_write("TLS:chain ok anchor=");
    ser_write(anchor_cn && anchor_cn[0] ? anchor_cn : "?");
    ser_write("\n");
    return 0;
}

/* ------------------------------------------------------------------ */
/* handshake message helpers                                           */
/* ------------------------------------------------------------------ */

static int hs_send(uint8_t type, const uint8_t *body, int blen) {
    uint8_t msg[4 + 512];
    if (blen > 508) return -1;
    msg[0] = type;
    msg[1] = (uint8_t)(blen >> 16); msg[2] = (uint8_t)(blen >> 8); msg[3] = (uint8_t)blen;
    memcpy(msg + 4, body, blen);
    transcript_add(msg, 4 + blen);
    return send_record(22, msg, 4 + blen);
}

/* Read the next handshake message; skips CCS/alert as directed.
 * Returns msg type, fills body/len.  Messages are sliced from the current
 * record cursor; a message body split across records is reassembled into
 * hs_msg.  A header split across records (or an oversize message) returns
 * -7 with a serial diagnostic instead of a silent generic -6. */
static int hs_read(uint8_t *msg_type, const uint8_t **body, int *blen) {
    for (;;) {
        if (hs_rec_off >= hs_rec_len) {
            int r;
            do { r = hs_pull_record(); if (r < 0) return r; } while (r == 0);
        }
        int rem = hs_rec_len - hs_rec_off;
        if (rem < 4) {
            ser_write("TLS:rec fragmented-header host="); ser_write(hs_host);
            ser_write(" port="); tls_dec(hs_port); ser_write("\n");
            return -7;
        }
        uint8_t mt = hs_rec_buf[hs_rec_off];
        int n = ((int)hs_rec_buf[hs_rec_off + 1] << 16) |
                ((int)hs_rec_buf[hs_rec_off + 2] << 8) |
                hs_rec_buf[hs_rec_off + 3];
        int need = 4 + n;
        if (n < 0 || need > (int)sizeof(hs_scratch)) {
            ser_write("TLS:rec oversize host="); ser_write(hs_host);
            ser_write(" msglen="); tls_dec(n); ser_write("\n");
            return -7;
        }
        if (rem >= need) {
            const uint8_t *m = hs_rec_buf + hs_rec_off;
            transcript_add(m, need);
            hs_rec_off += need;
            *msg_type = mt; *blen = n; *body = m + 4;
            return 0;
        }
        /* body spans records: copy what fits, then reassemble the rest. */
        memcpy(hs_scratch, hs_rec_buf + hs_rec_off, rem);
        int done = rem;
        hs_rec_off = hs_rec_len;
        while (done < need) {
            int r;
            do { r = hs_pull_record(); if (r < 0) return r; } while (r == 0);
            int take = need - done;
            if (take > hs_rec_len) take = hs_rec_len;
            memcpy(hs_scratch + done, hs_rec_buf, take);
            done += take; hs_rec_off = take;
        }
        transcript_add(hs_scratch, need);
        *msg_type = mt; *blen = n; *body = hs_scratch + 4;
        return 0;
    }
}

/* ------------------------------------------------------------------ */
/* ClientHello assembly (pure: no transport / RNG dependency)          */
/* ------------------------------------------------------------------ */

/* Assemble the TLS 1.2 ClientHello body into out[0..chmax).  `crandom` is
 * the 32-byte client random.  Returns body length (>=0) or -1 on overflow.
 *
 * Extensions offered: supported_groups, signature_algorithms, SNI
 * (server_name, host_name), ec_point_formats, session_ticket, ALPN,
 * renegotiation_info.  The SNI server_name record MUST be present on the
 * wire; the host harness tests/host/host_ch_test.c parses the produced
 * bytes and asserts it. */
static int build_clienthello(const char *host, const uint8_t crandom[32],
                             uint8_t *out, int chmax) {
    int cn = 0;
    int hl = 0;
    while (host[hl] && hl < 96) hl++;
#define CH_BYTE(b) do { if (cn >= chmax) return -1; out[cn++] = (uint8_t)(b); } while (0)
#define CH_BYTES(p, n) do { if (cn + (n) > chmax) return -1; memcpy(out + cn, (p), (n)); cn += (n); } while (0)

    CH_BYTE(0x03); CH_BYTE(0x03);                       /* version TLS1.2 */
    CH_BYTES(crandom, 32);
    CH_BYTE(0);                                         /* session id len */

    /* cipher suites: ECDSA-first, then RSA GCM, then legacy CBC. */
    CH_BYTE(0x00); CH_BYTE(0x0A);                       /* list length 10 */
    CH_BYTE(0xCC); CH_BYTE(0xA9);   /* ECDHE-ECDSA-CHACHA20-POLY1305 */
    CH_BYTE(0xC0); CH_BYTE(0x2B);   /* ECDHE-ECDSA-AES128-GCM-SHA256 */
    CH_BYTE(0xCC); CH_BYTE(0xA8);   /* ECDHE-RSA-CHACHA20-POLY1305 */
    CH_BYTE(0xC0); CH_BYTE(0x2F);   /* ECDHE-RSA-AES128-GCM-SHA256 */
    CH_BYTE(0xC0); CH_BYTE(0x27);   /* ECDHE-RSA-AES128-CBC-SHA256 */
    CH_BYTE(0x01); CH_BYTE(0x00);                       /* compression: null */

    int ext_len_pos = cn;
    CH_BYTE(0x00); CH_BYTE(0x00);                      /* extensions length */

    /* supported_groups: secp256r1 only. */
    CH_BYTE(0x00); CH_BYTE(0x0A);
    CH_BYTE(0x00); CH_BYTE(0x04);
    CH_BYTE(0x00); CH_BYTE(0x02);
    CH_BYTE(0x00); CH_BYTE(0x17);

    /* signature_algorithms: OpenSSL 3 default 20-algorithm set. */
    CH_BYTE(0x00); CH_BYTE(0x0D);
    CH_BYTE(0x00); CH_BYTE(0x2A);
    CH_BYTE(0x00); CH_BYTE(0x28);
    static const uint8_t sigalgs[40] = {
        0x04, 0x03, 0x05, 0x03, 0x06, 0x03, 0x08, 0x07,
        0x08, 0x08, 0x08, 0x09, 0x08, 0x0A, 0x08, 0x0B,
        0x08, 0x04, 0x08, 0x05, 0x08, 0x06, 0x04, 0x01,
        0x05, 0x01, 0x06, 0x01, 0x03, 0x03, 0x03, 0x01,
        0x03, 0x02, 0x04, 0x02, 0x05, 0x02, 0x06, 0x02
    };
    CH_BYTES(sigalgs, 40);

    /* SNI (server_name, 0x0000): virtual-host routing. */
    CH_BYTE(0x00); CH_BYTE(0x00);
    CH_BYTE(0x00); CH_BYTE((uint8_t)(5 + hl));          /* ext data len */
    CH_BYTE(0x00); CH_BYTE((uint8_t)(3 + hl));         /* list len */
    CH_BYTE(0x00);                                     /* host_name */
    CH_BYTE(0x00); CH_BYTE((uint8_t)hl);
    for (int i = 0; i < hl; i++) CH_BYTE(host[i]);

    /* ec_point_formats (0x000B): uncompressed only. */
    CH_BYTE(0x00); CH_BYTE(0x0B);
    CH_BYTE(0x00); CH_BYTE(0x02);
    CH_BYTE(0x01); CH_BYTE(0x00);

    /* session_ticket (0x0023): empty = no ticket. */
    CH_BYTE(0x00); CH_BYTE(0x23);
    CH_BYTE(0x00); CH_BYTE(0x00);

    /* ALPN (0x0010): http/1.1 + http/1.0. */
    CH_BYTE(0x00); CH_BYTE(0x10);
    CH_BYTE(0x00); CH_BYTE(0x14);
    CH_BYTE(0x00); CH_BYTE(0x12);
    CH_BYTE(0x08); CH_BYTE('h'); CH_BYTE('t'); CH_BYTE('t');
    CH_BYTE('p');  CH_BYTE('/'); CH_BYTE('1'); CH_BYTE('.');
    CH_BYTE('1');
    CH_BYTE(0x08); CH_BYTE('h'); CH_BYTE('t'); CH_BYTE('t');
    CH_BYTE('p');  CH_BYTE('/'); CH_BYTE('1'); CH_BYTE('.');
    CH_BYTE('0');

    /* renegotiation_info (0xFF01): empty secure-renegotiation answer. */
    CH_BYTE(0xFF); CH_BYTE(0x01);
    CH_BYTE(0x00); CH_BYTE(0x01);
    CH_BYTE(0x00);

    {
        int extlen = cn - ext_len_pos - 2;
        out[ext_len_pos]     = (uint8_t)(extlen >> 8);
        out[ext_len_pos + 1] = (uint8_t)extlen;
    }
#undef CH_BYTE
#undef CH_BYTES
    return cn;
}

/* ------------------------------------------------------------------ */
/* HTTP response decoding (Content-Length / chunked / gzip / deflate)  */
/* ------------------------------------------------------------------ */

static char g_location[256];

const char *tls_https_last_location(void) { return g_location; }

static int hdr_ci_eq(const char *line, int llen, const char *name) {
    int n = 0; while (name[n]) n++;
    if (llen < n) return 0;
    for (int i = 0; i < n; i++) {
        char a = line[i], b = name[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return 0;
    }
    return line[n] == ':';
}

/* Find a header value in the header block (before body_start).  Returns
 * pointer to the trimmed value, or 0. */
static const char *hdr_find(const uint8_t *resp, int hlen, const char *name) {
    int i = 0;
    while (i < hlen) {
        int eol = i;
        while (eol < hlen && resp[eol] != '\n') eol++;
        int llen = eol - i;
        if (llen > 2 && hdr_ci_eq((const char *)resp + i, llen, name)) {
            int v = i + (int)xstrlen(name) + 1;
            while (v < eol && (resp[v] == ' ' || resp[v] == '\t')) v++;
            return (const char *)resp + v;
        }
        i = eol + 1;
    }
    return 0;
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Dechunk a chunked body into out; returns decoded length or -1. */
static int http_dechunk(const uint8_t *body, int blen, uint8_t *out, int max) {
    int off = 0, outn = 0;
    for (;;) {
        int semi = off;
        while (semi < blen && body[semi] != '\r' && body[semi] != ';') semi++;
        int size = 0, hex = 0;
        for (int i = off; i < semi; i++) {
            int nib = hex_nibble((char)body[i]);
            if (nib < 0) return -1;
            size = size * 16 + nib; hex++;
        }
        if (hex == 0) return -1;
        off = semi;
        while (off < blen && body[off] != '\n') off++;
        if (off < blen) off++;
        if (size == 0) break;
        if (outn + size > max) return -1;
        if (off + size > blen) return -1;
        memcpy(out + outn, body + off, size);
        outn += size;
        off += size;
        if (off + 1 < blen && body[off] == '\r') off++;
        if (off < blen && body[off] == '\n') off++;
    }
    return outn;
}

typedef struct { const uint8_t *data; uint32_t len; } mem_src_t;
static int mem_read(void *ctx, uint32_t off, void *dst, uint32_t len) {
    mem_src_t *m = ctx;
    if (off >= m->len) return 0;
    uint32_t n = len;
    if (off + n > m->len) n = m->len - off;
    memcpy(dst, m->data + off, n);
    return (int)n;
}
typedef struct { uint8_t *out; int max; int len; } sink_t;
static int sink_cb(void *ctx, const uint8_t *b, uint32_t n) {
    sink_t *s = ctx;
    if (s->len + (int)n > s->max) return 1;
    memcpy(s->out + s->len, b, n); s->len += (int)n; return 0;
}

/* gzip: skip 10-byte header + optional fields; return deflate payload offset,
 * or -1.  Trailing CRC/ISIZE left to dfl_inflate? dfl_inflate expects zlib
 * trailer, so callers strip the 8 gzip trailer before decoding. */
static int gzip_skip_header(const uint8_t *g, int glen) {
    if (glen < 10 || g[0] != 0x1f || g[1] != 0x8b) return -1;
    int flg = g[3];
    int off = 10;
    if (flg & 0x04) {                          /* FEXTRA */
        if (off + 2 > glen) return -1;
        int xlen = g[off] | (g[off + 1] << 8); off += 2 + xlen;
    }
    if (flg & 0x08) {                          /* FNAME */
        while (off < glen && g[off]) off++;
        off++;
    }
    if (flg & 0x10) {                          /* FCOMMENT */
        while (off < glen && g[off]) off++;
        off++;
    }
    if (flg & 0x02) off += 2;                  /* FHCRC */
    return off;
}

/* Decode a gzip or zlib-wrapped deflate body.  Returns decoded length,
 * or -1 on unsupported/bad encoding. */
static int body_decode(const uint8_t *body, int blen, const char *enc,
                       uint8_t *out, int max) {
    if (!enc || !enc[0]) return blen > max ? max : blen;
    static uint8_t zbuf[24576];
    int zlen = 0;
    if (enc[0] == 'g' || enc[0] == 'G') {      /* gzip: raw deflate + synthetic zlib header */
        int off = gzip_skip_header(body, blen);
        if (off < 0) return -1;
        int payload_len = blen - off - 8;      /* strip CRC32 + ISIZE */
        if (payload_len <= 0 || payload_len > (int)sizeof(zbuf) - 2) return -1;
        zbuf[0] = 0x78; zbuf[1] = 0x01;        /* FCHECK-valid empty zlib header */
        memcpy(zbuf + 2, body + off, payload_len);
        zlen = payload_len + 2;
    } else if (enc[0] == 'd' || enc[0] == 'D') { /* deflate: zlib-wrapped, else raw */
        if (blen >= 2 && (body[0] & 0x0f) == 8 && ((body[0] * 256 + body[1]) % 31) == 0) {
            zlen = blen > (int)sizeof(zbuf) ? (int)sizeof(zbuf) : blen;
            memcpy(zbuf, body, zlen);
        } else {
            int n = blen > (int)sizeof(zbuf) - 2 ? (int)sizeof(zbuf) - 2 : blen;
            zbuf[0] = 0x78; zbuf[1] = 0x01;
            memcpy(zbuf + 2, body, n);
            zlen = n + 2;
        }
    } else {
        return blen > max ? max : blen;        /* identity / unknown */
    }
    mem_src_t ms = { zbuf, (uint32_t)zlen };
    dfl_src src = { &ms, mem_read, 0, (uint32_t)zlen };
    sink_t sk = { out, max, 0 };
    int rc = dfl_inflate(&src, sink_cb, &sk, (uint32_t)max);
    /* The synthetic trailer is absent (gzip CRC/ISIZE instead of adler32),
     * so the stream ends early / check fails after all data was flushed:
     * accept the decoded bytes when dfl_inflate produced output. */
    if (rc != DFL_OK &&
        !((rc == DFL_E_TRUNC || rc == DFL_E_CHECK || rc == DFL_E_IO ||
           rc == DFL_E_CAP) && sk.len > 0)) return -1;
    return sk.len;
}

/* ------------------------------------------------------------------ */
/* main HTTPS GET entry point                                          */
/* ------------------------------------------------------------------ */

int tls_https_get(const uint8_t peer[4], uint16_t port,
                  const char *host, const char *path,
                  uint8_t *out, int max, int *status_out) {
    if (!peer || !host || !path || !out || max <= 0) return -1;
    if (status_out) *status_out = 0;

    uECC_set_rng(uecc_rng);
    tlen = 0; cseq = 0; sseq = 0; gcm_on = 0;
    chacha_on = 0; cert_n = 0;
    g_location[0] = 0;
    hs_rec_len = 0; hs_rec_off = 0;
    hs_port = port;
    {
        int i = 0;
        while (host[i] && i < (int)sizeof(hs_host) - 1) { hs_host[i] = host[i]; i++; }
        hs_host[i] = 0;
    }

    /* ---- TCP connect ---- */
    if (net_tcp_connect(peer, port) != 0) return -3;

    /* ---- our ECDHE keypair ---- */
    uint8_t our_pub[64], our_priv[32];
    uECC_Curve curve = uECC_secp256r1();
    if (!uECC_make_key(our_pub, our_priv, curve)) return -6;

    /* ---- ClientHello ---- */
    uint8_t crandom[32]; crypto_random(crandom, 32);
    uint8_t ch[384];
    int cn = build_clienthello(host, crandom, ch, sizeof(ch));
    if (cn < 0 || hs_send(1, ch, cn) != 0) return -6;

    /* ---- ServerHello ---- */
    uint8_t mtype; const uint8_t *body; int blen;
    if (hs_read(&mtype, &body, &blen) != 0) return -6;
    if (mtype != 2 || blen < 34) return -6;
    if (body[0] != 0x03 || body[1] != 0x03) return -6;
    uint8_t srandom[32]; memcpy(srandom, body + 2, 32);
    {
        int sid_len = body[34];
        int off = 35 + sid_len;
        if (off + 1 >= blen) return -6;
        uint16_t suite = ((uint16_t)body[off] << 8) | body[off + 1];
        if (suite == 0xC02B) { gcm_on = 1; }
        else if (suite == CS_ECDHE_RSA_AES128_GCM_SHA256) { gcm_on = 1; }
        else if (suite == CS_ECDHE_RSA_AES128_CBC_SHA256) { gcm_on = 0; }
        else if (suite == CS_ECDHE_RSA_CHACHA20_POLY1305_SHA256) { chacha_on = 1; }
        else if (suite == CS_ECDHE_ECDSA_CHACHA20_POLY1305_SHA256) {
            chacha_on = 1;
        }
        else return -6;                        /* no shared suite */
    }

    /* ---- Certificate: parse chain (leaf first).  Parse failure aborts. ---- */
    if (hs_read(&mtype, &body, &blen) != 0) return -6;
    if (mtype != 11) return -6;
    cert_fail_code = 0;
    { int rc_ = cert_parse_message(body, blen); if (rc_ < 0) { ser_write("TLS:certfail code="); tls_dec(-rc_); ser_write(" inner="); tls_dec(cert_fail_code); ser_write(" blen="); tls_dec(blen); ser_write("\n"); } if (rc_ < 0) {
        ser_write("TLS:cert parse failed host="); ser_write(hs_host); ser_write("\n");
        net_tcp_reset();
        return -9;
    } }

    /* ---- ServerKeyExchange: parse curve + peer pub, verify signature ---- */
    if (hs_read(&mtype, &body, &blen) != 0) return -6;
    if (mtype != 12) return -6;
    if (blen < 4) return -6;
    if (body[0] != 3) return -6;
    uint16_t curve_id = ((uint16_t)body[1] << 8) | body[2];
    if (curve_id != 23) return -6;
    uint8_t peer_pub[64];
    int plen_pub = body[3];
    /* ECDHE point: 1-byte 0x04 (uncompressed) + 64-byte X||Y = 65 bytes. */
    if (plen_pub != 65 || body[4] != 0x04 || blen < 5 + 64) return -6;
    memcpy(peer_pub, body + 5, 64);

    /* Verify the SKE signature over client_random || server_random || ECDHE
     * params, using the leaf public key (RSA or ECDSA per the leaf cert).
     * A bad signature aborts the handshake -- no warn-only downgrade. */
    {
        int off = 5 + 64;                       /* = 69 */
        if (blen < off + 2) return -6;
        off += 2;                               /* signature_algorithm */
        if (off + 2 > blen) return -6;
        int siglen = ((int)body[off] << 8) | body[off + 1];
        off += 2;
        if (siglen <= 0 || off + siglen > blen) return -6;
        /* SignedParams = ClientRandom(32) || ServerRandom(32) ||
         * ServerECDHParams(69: curve_type 1 + curve 2 + pubkey-len 1 + point 65). */
        uint8_t sparam[32 + 32 + 69];
        memcpy(sparam, crandom, 32);
        memcpy(sparam + 32, srandom, 32);
        memcpy(sparam + 64, body, 69);
        if (leaf_verify_ske(&certs[0], sparam, (int)sizeof(sparam),
                            body + off, siglen) != 0) {
            ser_write("TLS:ske signature verify failed host=");
            ser_write(hs_host); ser_write("\n");
            net_tcp_reset();
            return -9;
        }
    }

    /* ---- ServerHelloDone ---- */
    if (hs_read(&mtype, &body, &blen) != 0) return -6;
    if (mtype != 14) return -6;

    /* Full peer trust check: validity, chain signatures, self-signed / lone
     * leaf rejection, hostname match.  Failure aborts the connection. */
    if (tls_verify_peer(host) != 0) { net_tcp_reset(); return -9; }

    /* ---- ECDH shared secret ---- */
    uint8_t pre_master[32];
    if (!uECC_shared_secret(peer_pub, our_priv, pre_master, curve)) return -6;

    /* ---- master secret + key block ---- */
    uint8_t master[48];
    uint8_t rand64[64];
    memcpy(rand64, crandom, 32); memcpy(rand64 + 32, srandom, 32);
    tls_prf(master, 48, pre_master, 32, "master secret", rand64, 64);

    uint8_t kb[128];
    uint8_t rand64b[64];
    memcpy(rand64b, srandom, 32); memcpy(rand64b + 32, crandom, 32);
    if (chacha_on) {
        /* ChaCha20-Poly1305: 32-byte key + 12-byte fixed IV per direction
         * (RFC 7905: fixed_iv_length = 12, record_iv_length = 0). */
        tls_prf(kb, 88, master, 48, "key expansion", rand64b, 64);
        memcpy(c_ckey, kb + 0, 32);  memcpy(s_ckey, kb + 32, 32);
        memcpy(c_civ, kb + 64, 12);  memcpy(s_civ, kb + 76, 12);
    } else if (gcm_on) {
        /* AEAD: 16-byte key + 4-byte implicit IV per direction, no MAC keys. */
        tls_prf(kb, 40, master, 48, "key expansion", rand64b, 64);
        memcpy(c_key, kb + 0, 16);  memcpy(s_key, kb + 16, 16);
        memcpy(c_salt, kb + 32, 4); memcpy(s_salt, kb + 36, 4);
    } else {
        tls_prf(kb, 128, master, 48, "key expansion", rand64b, 64);
        memcpy(c_mac, kb + 0, 32);  memcpy(s_mac, kb + 32, 32);
        memcpy(c_key, kb + 64, 16); memcpy(s_key, kb + 80, 16);
        memcpy(c_iv, kb + 96, 16);  memcpy(s_iv, kb + 112, 16);
    }

    /* ---- ClientKeyExchange: 1-byte 0x04 prefix + 64-byte X||Y = 65 bytes. */
    uint8_t cke[66];
    cke[0] = 65; cke[1] = 0x04; memcpy(cke + 2, our_pub, 64);
    if (hs_send(16, cke, 66) != 0) return -6;

    /* ---- ChangeCipherSpec ---- */
    {
        uint8_t ccs[1] = { 1 };
        if (send_record(20, ccs, 1) != 0) return -6;
    }

    /* ---- client Finished ---- */
    uint8_t tmphash[32];
    sha256(tmphash, transcript, tlen);
    uint8_t cli_verify[12];
    tls_prf(cli_verify, 12, master, 48, "client finished", tmphash, 32);
    {
        uint8_t fin[4 + 12];
        fin[0] = 20; fin[1] = 0; fin[2] = 0; fin[3] = 12;
        memcpy(fin + 4, cli_verify, 12);
        transcript_add(fin, 16);
        if (protect_record(22, fin, 16) != 0) return -6;
    }
    /* The server Finished verify_data is PRF over the transcript that
     * includes our own client Finished message (RFC 5246 7.4.9). */
    /* ---- server CCS then encrypted server Finished ---- */
    int srv_ccs = 0;
    for (;;) {
        uint8_t type; const uint8_t *p; int len;
        if (recv_record(&type, &p, &len) != 0) return -6;
        if (type == 20) { srv_ccs = 1; continue; }   /* server CCS */
        if (type != 22) return -6;
        if (!srv_ccs) {
            /* Plaintext handshake before CCS (OpenSSL sends NewSessionTicket
             * here).  It belongs to the transcript the server hashed over,
             * so feed it in rather than trying to decrypt it. */
            transcript_add(p, len);
            continue;
        }
        /* encrypted handshake record: decrypt then parse Finished */
        uint8_t srvhash[32];
        sha256(srvhash, transcript, tlen);
        static uint8_t inner[16384]; int ilen;
        if (app_recv(p, len, 22, inner, &ilen) != 0) return -6;
        if (ilen < 4 || inner[0] != 20) return -6;
        int vlen = ((int)inner[1] << 16) | ((int)inner[2] << 8) | inner[3];
        if (vlen != 12 || ilen < 16) return -6;
        uint8_t srv_verify[12];
        tls_prf(srv_verify, 12, master, 48, "server finished", srvhash, 32);
        uint8_t diff = 0;
        for (int i = 0; i < 12; i++) diff |= (uint8_t)(srv_verify[i] ^ inner[4 + i]);
        if (diff != 0) return -6;
        break;
    }

    /* ---- send HTTP GET over TLS ---- */
    uint8_t req[600];
    int rn = 0;
#define TLS_APP(S) do { const char *_q = (S); while (*_q && rn < 598) req[rn++] = (uint8_t)*_q++; } while (0)
    TLS_APP("GET "); TLS_APP(path); TLS_APP(" HTTP/1.0\r\nHost: ");
    TLS_APP(host); TLS_APP("\r\n");
    TLS_APP("User-Agent: CatOS-curl/1.0\r\nAccept: */*\r\n"
            "Accept-Encoding: gzip, deflate\r\nConnection: close\r\n\r\n");
#undef TLS_APP
    if (app_send(req, rn) != 0) return -6;

    /* ---- collect decrypted application data ---- */
    static uint8_t resp[20480];
    int resp_len = 0;
    for (int k = 0; k < 60; k++) {
        uint8_t type; const uint8_t *p; int len;
        if (recv_record(&type, &p, &len) != 0) break;
        if (type == 21) break;                 /* alert: end of stream */
        if (type == 22) {                      /* encrypted handshake (ticket etc):
                                                  consume the seq number quietly */
            uint8_t junk[16384]; int jlen;
            if (app_recv(p, len, 22, junk, &jlen) != 0) break;
            continue;
        }
        if (type != 23) continue;
        static uint8_t frag[16384]; int flen;

        if (app_recv(p, len, 23, frag, &flen) != 0) return -6;
        if (resp_len + flen > (int)sizeof(resp)) break;
        memcpy(resp + resp_len, frag, flen);
        resp_len += flen;
    }
    if (resp_len <= 0) return -5;

    /* ---- HTTP response parse ---- */
    int code = 0;
    if (resp_len >= 12 && resp[0] == 'H' && resp[4] == '/')
        code = (resp[9] - '0') * 100 + (resp[10] - '0') * 10 + (resp[11] - '0');
    if (status_out) *status_out = code;

    int body_start = -1;
    for (int i = 0; i < resp_len - 3; i++) {
        if (resp[i] == '\r' && resp[i+1] == '\n' &&
            resp[i+2] == '\r' && resp[i+3] == '\n') { body_start = i + 4; break; }
    }
    if (body_start < 0) {
        if (code < 200 || code >= 400) return -4;
        return 0;
    }

    int hlen = body_start;
    const char *loc = hdr_find(resp, hlen, "Location");
    if (loc) {
        int li = 0;
        while (*loc == ' ' || *loc == '\t') loc++;
        while (*loc && *loc != '\r' && *loc != '\n' &&
               li < (int)sizeof(g_location) - 1)
            g_location[li++] = *loc++;
        g_location[li] = 0;
    }

    const char *te = hdr_find(resp, hlen, "Transfer-Encoding");
    const char *ce = hdr_find(resp, hlen, "Content-Encoding");
    const char *clh = hdr_find(resp, hlen, "Content-Length");

    int body_len = resp_len - body_start;
    if (clh) {
        int cl = 0; const char *p = clh;
        while (*p >= '0' && *p <= '9') { cl = cl * 10 + (*p - '0'); p++; }
        if (cl < body_len) body_len = cl;
    }

    if (code < 200 || code >= 400) return -4;

    int dec_len;
    int chunked = (te && (te[0] == 'c' || te[0] == 'C'));
    if (chunked) {
        static uint8_t dchunk[24576];
        int dn = http_dechunk(resp + body_start, body_len, dchunk, (int)sizeof(dchunk));
        if (dn < 0) {
            int raw = body_len; if (raw > max) raw = max;
            memcpy(out, resp + body_start, raw);
            return raw;
        }
        if (ce && ce[0]) {
            dec_len = body_decode(dchunk, dn, ce, out, max);
            if (dec_len < 0) { dec_len = dn > max ? max : dn; memcpy(out, dchunk, dec_len); }
        } else {
            dec_len = dn > max ? max : dn;
            memcpy(out, dchunk, dec_len);
        }
    } else {
        dec_len = body_decode(resp + body_start, body_len, ce, out, max);
    }
    if (dec_len < 0) {
        /* Decode failed: fall back to the raw, truncated body rather than
         * dropping the response outright. */
        int raw = body_len; if (raw > max) raw = max;
        memcpy(out, resp + body_start, raw);
        dec_len = raw;
    }
    return dec_len;
}
