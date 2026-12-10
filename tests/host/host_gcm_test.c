/* host_gcm_test.c -- host-side vectors for the kernel AES-128-GCM AEAD.
 *
 * Compares tls_gcm128_seal/open (real kernel src/tls_aes.c) against the
 * system libcrypto EVP AES-128-GCM reference:
 *   1. RFC 5116 section 4.1 empty-plaintext / empty-AAD known-answer vector.
 *   2. Random key/nonce/AAD/PT: our seal tag == EVP tag; our open == PT.
 *   3. Tampered ciphertext and tampered tag must be rejected (open -> -1).
 *
 * Build:
 *   gcc -std=c11 -fno-builtin -Ikernel_v25/include -Ikernel_v25/src \
 *       tests/host/host_gcm_test.c kernel_v25/src/crypto.c \
 *       kernel_v25/src/tls_aes.c kernel_v25/src/third_party/tiny-aes/aes.c \
 *       -o /tmp/host_gcm_test -lcrypto
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include "../../kernel_v25/include/tls_aes.h"

static int fail = 0;

static void hex(const uint8_t *p, int n) {
    for (int i = 0; i < n; i++) printf("%02x", p[i]);
}

/* EVP reference seal. Returns 0 on success. */
static int evp_seal(const uint8_t *key, const uint8_t *nonce,
                    const uint8_t *aad, int alen,
                    const uint8_t *pt, int ptlen,
                    uint8_t *ct, uint8_t tag[16]) {
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    int len = 0, ok = 0;
    if (!ctx) return -1;
    do {
        if (!EVP_EncryptInit_ex(ctx, EVP_aes_128_gcm(), NULL, NULL, NULL)) break;
        if (!EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, NULL)) break;
        if (!EVP_EncryptInit_ex(ctx, NULL, NULL, key, nonce)) break;
        if (alen && !EVP_EncryptUpdate(ctx, NULL, &len, aad, alen)) break;
        if (!EVP_EncryptUpdate(ctx, ct, &len, pt, ptlen)) break;
        if (!EVP_EncryptFinal_ex(ctx, ct + len, &len)) break;
        if (!EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag)) break;
        ok = 1;
    } while (0);
    EVP_CIPHER_CTX_free(ctx);
    return ok ? 0 : -1;
}

static void check(const char *name, int cond) {
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", name);
    if (!cond) fail = 1;
}

int main(void) {
    /* ---- 1. RFC 5116 §4.1 known-answer vector ------------------------- */
    {
        uint8_t key[16]  = {0};
        uint8_t nonce[12] = {0};
        uint8_t tag[16], calc[16];
        const uint8_t expect[16] = {
            0x58,0xe2,0xfc,0xce,0xfa,0x7e,0x30,0x61,
            0x36,0x7f,0x1d,0x57,0xa4,0xe7,0x45,0x5a };
        tls_gcm128_seal(key, nonce, NULL, 0, NULL, 0, calc, tag);
        printf("vector 1 our tag: "); hex(tag, 16); printf("\n");
        check("RFC5116 4.1 empty PT/AAD tag matches",
              memcmp(tag, expect, 16) == 0);
    }

    /* ---- 2. Random round-trip vs EVP reference ----------------------- */
    {
        uint8_t key[16], nonce[12], aad[27], pt[137], evp_ct[137], our_ct[137];
        uint8_t evp_tag[16], our_tag[16], our_pt[137];
        RAND_bytes(key, 16); RAND_bytes(nonce, 12);
        RAND_bytes(aad, sizeof(aad)); RAND_bytes(pt, sizeof(pt));

        if (evp_seal(key, nonce, aad, sizeof(aad), pt, sizeof(pt),
                     evp_ct, evp_tag) != 0) {
            printf("FAIL: EVP reference seal failed\n"); return 2;
        }
        tls_gcm128_seal(key, nonce, aad, sizeof(aad), pt, sizeof(pt),
                        our_ct, our_tag);

        check("seal ciphertext matches EVP", memcmp(our_ct, evp_ct, sizeof(pt)) == 0);
        check("seal tag matches EVP", memcmp(our_tag, evp_tag, 16) == 0);

        /* our open over EVP-produced ct/tag -> plaintext */
        int rc = tls_gcm128_open(key, nonce, aad, sizeof(aad), evp_ct,
                                 sizeof(pt), evp_tag, our_pt);
        check("open EVP record decrypts to PT",
              rc == 0 && memcmp(our_pt, pt, sizeof(pt)) == 0);
    }

    /* ---- 3. Tamper detection ------------------------------------------ */
    {
        uint8_t key[16], nonce[12], aad[9], pt[64], ct[64], tag[16], out[64];
        RAND_bytes(key, 16); RAND_bytes(nonce, 12);
        RAND_bytes(aad, sizeof(aad)); RAND_bytes(pt, sizeof(pt));
        tls_gcm128_seal(key, nonce, aad, sizeof(aad), pt, sizeof(pt), ct, tag);

        /* flip one ciphertext byte */
        uint8_t saved = ct[10]; ct[10] ^= 0x01;
        check("tampered CT rejected",
              tls_gcm128_open(key, nonce, aad, sizeof(aad), ct, sizeof(pt),
                               tag, out) != 0);
        ct[10] = saved;

        /* flip one tag byte */
        tag[3] ^= 0x80;
        check("tampered tag rejected",
              tls_gcm128_open(key, nonce, aad, sizeof(aad), ct, sizeof(pt),
                               tag, out) != 0);
    }

    if (fail) { printf("RESULT: FAIL\n"); return 1; }
    printf("RESULT: PASS -- AES-128-GCM seal/open matches EVP, tamper rejected\n");
    return 0;
}
