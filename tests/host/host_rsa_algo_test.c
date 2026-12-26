/* host_rsa_algo_test.c -- host vectors for the kernel RSA PKCS#1 v1.5
 * signature verification across the digest algorithms added in v2.94.1:
 * SHA-1, SHA-256, SHA-384, SHA-512.
 *
 * Generates an RSA-2048 keypair with libcrypto, signs a fixed message digest
 * with each hash, then checks the corresponding crypto_rsa_pkcs1_*_verify:
 *   1. valid signature  -> 0
 *   2. tampered digest   -> -1
 *   3. tampered signature-> -1
 *   4. foreign public key-> -1
 *
 * Build:
 *   gcc -std=c11 -fno-builtin -Ikernel_v25/include \
 *       tests/host/host_rsa_algo_test.c kernel_v25/src/crypto.c \
 *       -o /tmp/host_rsa_algo_test -lcrypto
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/rsa.h>
#include <openssl/pem.h>
#include <openssl/bn.h>
#include <openssl/err.h>

#include "../../kernel_v25/include/crypto.h"

static int fail = 0;
static void check(const char *name, int cond) {
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", name);
    if (!cond) fail = 1;
}

typedef struct {
    const char *name;
    int nid;
    int digest_len;
    int (*verify)(const uint8_t *, int, const uint8_t *, int,
                  const uint8_t *, int, const uint8_t *);
} algo_case_t;

int main(void) {
    BIGNUM *e_word = BN_new(); BN_set_word(e_word, 65537);
    RSA *rsa = RSA_new();
    RSA *rsa2 = RSA_new();
    if (!rsa || !rsa2 || RSA_generate_key_ex(rsa, 2048, e_word, NULL) != 1 ||
        RSA_generate_key_ex(rsa2, 2048, e_word, NULL) != 1) {
        printf("FAIL: RSA keygen\n"); return 2;
    }

    const BIGNUM *rn, *re;
    RSA_get0_key(rsa, &rn, &re, NULL);
    const BIGNUM *n2, *e2;
    RSA_get0_key(rsa2, &n2, &e2, NULL);

    uint8_t n[256], e[8], n2b[256], e2b[8];
    int nlen = BN_bn2bin(rn, n);
    int elen = BN_bn2bin(re, e);
    int n2len = BN_bn2bin(n2, n2b);
    int e2len = BN_bn2bin(e2, e2b);

    static const algo_case_t cases[] = {
        { "RSA-PKCS1-SHA1",   NID_sha1,   20, crypto_rsa_pkcs1_sha1_verify },
        { "RSA-PKCS1-SHA256", NID_sha256, 32, crypto_rsa_pkcs1_sha256_verify },
        { "RSA-PKCS1-SHA384", NID_sha384, 48, crypto_rsa_pkcs1_sha384_verify },
        { "RSA-PKCS1-SHA512", NID_sha512, 64, crypto_rsa_pkcs1_sha512_verify },
    };

    const char *msg = "catos-tls-cert-chain-params";
    uint8_t digest[64];
    uint8_t sig[256]; unsigned int siglen = 0;

    for (unsigned ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++) {
        const algo_case_t *c = &cases[ci];
        EVP_MD_CTX *ctx = EVP_MD_CTX_new();
        const EVP_MD *md = EVP_get_digestbynid(c->nid);
        unsigned int dl = 0;
        EVP_DigestInit_ex(ctx, md, NULL);
        EVP_DigestUpdate(ctx, msg, strlen(msg));
        EVP_DigestFinal_ex(ctx, digest, &dl);
        EVP_MD_CTX_free(ctx);
        if ((int)dl != c->digest_len) {
            printf("FAIL: digest len %d != %d for %s\n", dl, c->digest_len, c->name);
            return 2;
        }
        if (RSA_sign(c->nid, digest, c->digest_len, sig, &siglen, rsa) != 1) {
            printf("FAIL: RSA_sign %s\n", c->name); return 2;
        }
        printf("%s siglen=%d nlen=%d elen=%d\n", c->name, siglen, nlen, elen);

        check("valid signature verifies",
              c->verify(n, nlen, e, elen, sig, siglen, digest) == 0);

        uint8_t bad_digest[64];
        memcpy(bad_digest, digest, c->digest_len); bad_digest[0] ^= 0xFF;
        check("wrong digest rejected",
              c->verify(n, nlen, e, elen, sig, siglen, bad_digest) != 0);

        uint8_t bad_sig[256];
        memcpy(bad_sig, sig, siglen); bad_sig[siglen - 1] ^= 0x40;
        check("tampered signature rejected",
              c->verify(n, nlen, e, elen, bad_sig, siglen, digest) != 0);

        check("foreign public key rejected",
              c->verify(n2b, n2len, e2b, e2len, sig, siglen, digest) != 0);
    }

    RSA_free(rsa); RSA_free(rsa2);
    if (fail) { printf("RESULT: FAIL\n"); return 1; }
    printf("RESULT: PASS -- RSA PKCS#1 v1.5 SHA1/256/384/512 verify matches libcrypto\n");
    return 0;
}
