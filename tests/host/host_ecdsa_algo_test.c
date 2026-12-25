/* host_ecdsa_algo_test.c -- host vectors for the kernel ECDSA P-256 verify
 * across digest algorithms added in v2.94.1: SHA-256 and SHA-384.
 *
 * An OpenSSL P-256 key signs a fixed message with ECDSA-SHA256 and
 * ECDSA-SHA384; the DER signature is decoded to raw r||s exactly the way
 * kernel_v25/src/tls.c ecdsa_decode_rs() does, then uECC_verify() (the same
 * primitive the kernel uses) checks it against the public key.  A tampered
 * digest must be rejected.
 *
 * Build:
 *   gcc -std=c11 -fno-builtin -Ikernel_v25/include -Ikernel_v25/src \
 *       tests/host/host_ecdsa_algo_test.c kernel_v25/src/crypto.c \
 *       kernel_v25/src/third_party/uecc/uECC.c \
 *       -o /tmp/host_ecdsa_algo_test -lcrypto
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/bn.h>
#include <openssl/obj_mac.h>

#include "../../kernel_v25/include/crypto.h"
#include "../../kernel_v25/src/third_party/uecc/uECC.h"

static int fail = 0;
static void check(const char *name, int cond) {
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", name);
    if (!cond) fail = 1;
}

/* Decode one DER INTEGER into a 32-byte left-padded buffer, tolerating a
 * leading 0x00 padding byte (r/s with top bit set are encoded with one). */
static int der_read_int(const uint8_t *sig, int *off, uint8_t out[32]) {
    if (sig[(*off)++] != 0x02) return -1;
    int len = sig[(*off)++];
    if (len > 33) return -1;
    if (len == 33 && sig[*off] == 0x00) { (*off)++; len--; }
    memset(out, 0, 32);
    if (len > 32) return -1;
    memcpy(out + 32 - len, sig + *off, len); *off += len;
    return 0;
}

/* Decode DER ECDSA signature into 64-byte r||s (mirrors tls.c). */
static int der_decode_rs(const uint8_t *sig, int siglen, uint8_t rs[64]) {
    int off = 0;
    if (sig[off++] != 0x30) return -1;
    int seqlen = sig[off++];
    (void)seqlen;
    uint8_t r[32], s[32];
    if (der_read_int(sig, &off, r) != 0) return -1;
    if (der_read_int(sig, &off, s) != 0) return -1;
    memcpy(rs, r, 32); memcpy(rs + 32, s, 32);
    return 0;
}

typedef struct {
    const char *name;
    int nid;
    int digest_len;
} ec_case_t;

int main(void) {
    EC_KEY *eck = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);
    if (!eck || EC_KEY_generate_key(eck) != 1) {
        printf("FAIL: EC keygen\n"); return 2;
    }
    const EC_POINT *pub = EC_KEY_get0_public_key(eck);
    const EC_GROUP *grp = EC_KEY_get0_group(eck);
    BIGNUM *bx = BN_new(), *by = BN_new();
    EC_POINT_get_affine_coordinates(grp, pub, bx, by, NULL);
    uint8_t pubkey[64];
    {
        uint8_t xp[32], yp[32];
        BN_bn2bin(bx, xp); BN_bn2bin(by, yp);
        /* BN_bn2bin returns leading-zero-stripped; pad to 32. */
        int xl = BN_num_bytes(bx), yl = BN_num_bytes(by);
        memset(pubkey, 0, 64);
        memcpy(pubkey + 32 - xl, xp, xl);
        memcpy(pubkey + 32 + 32 - yl, yp, yl);
    }

    static const ec_case_t cases[] = {
        { "ECDSA-P256-SHA256", NID_sha256, 32 },
        { "ECDSA-P256-SHA384", NID_sha384, 48 },
    };
    const char *msg = "catos-tls-cert-chain-params";
    uint8_t digest[64], sig[256];

    for (unsigned ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++) {
        const ec_case_t *c = &cases[ci];
        const EVP_MD *md = EVP_get_digestbynid(c->nid);
        EVP_MD_CTX *ctx = EVP_MD_CTX_new();
        unsigned int dl = 0;
        EVP_DigestInit_ex(ctx, md, NULL);
        EVP_DigestUpdate(ctx, msg, strlen(msg));
        EVP_DigestFinal_ex(ctx, digest, &dl);
        EVP_MD_CTX_free(ctx);
        if ((int)dl != c->digest_len) { printf("FAIL: digest len\n"); return 2; }

        unsigned int siglen = 0;
        if (ECDSA_sign(0, digest, c->digest_len, sig, &siglen, eck) != 1) {
            printf("FAIL: ECDSA_sign %s\n", c->name); return 2;
        }
        uint8_t rs[64];
        if (der_decode_rs(sig, siglen, rs) != 0) {
            printf("FAIL: DER decode %s\n", c->name); return 2;
        }
        unsigned hs = c->digest_len < 32 ? (unsigned)c->digest_len : 32u;
        check("valid signature verifies",
              uECC_verify(pubkey, digest, hs, rs, uECC_secp256r1()) == 1);

        uint8_t bad[64]; memcpy(bad, digest, c->digest_len); bad[0] ^= 0xFF;
        check("tampered digest rejected",
              uECC_verify(pubkey, bad, hs, rs, uECC_secp256r1()) == 0);
    }

    EC_KEY_free(eck); BN_free(bx); BN_free(by);
    if (fail) { printf("RESULT: FAIL\n"); return 1; }
    printf("RESULT: PASS -- ECDSA P-256 SHA256/SHA384 verify matches libcrypto\n");
    return 0;
}
