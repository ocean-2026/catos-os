/* host_rsa_test.c -- host vectors for the kernel RSA PKCS#1 v1.5 SHA-256
 * verify (crypto.c rsa bignum).
 *
 * Generates an RSA-2048 keypair with libcrypto, signs a fixed digest with
 * the private key, then checks our crypto_rsa_pkcs1_sha256_verify:
 *   1. valid signature -> 0
 *   2. wrong digest     -> -1
 *   3. tampered signature -> -1
 *   4. other key's pubkey -> -1
 *
 * Build:
 *   gcc -std=c11 -fno-builtin -Ikernel_v25/include \
 *       tests/host/host_rsa_test.c kernel_v25/src/crypto.c \
 *       -o /tmp/host_rsa_test -lcrypto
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

    uint8_t digest[32];
    {
        const char *msg = "catos-tls-ske-params";
        EVP_MD_CTX *c = EVP_MD_CTX_new();
        EVP_DigestInit_ex(c, EVP_sha256(), NULL);
        EVP_DigestUpdate(c, msg, strlen(msg));
        EVP_DigestFinal_ex(c, digest, NULL);
        EVP_MD_CTX_free(c);
    }
    uint8_t sig[256]; unsigned int siglen = 0;
    if (RSA_sign(NID_sha256, digest, 32, sig, &siglen, rsa) != 1) {
        printf("FAIL: RSA_sign\n"); return 2;
    }
    printf("siglen=%d nlen=%d elen=%d\n", siglen, nlen, elen);

    /* 1. valid */
    check("valid PKCS#1 v1.5 SHA256 signature verifies",
          crypto_rsa_pkcs1_sha256_verify(n, nlen, e, elen, sig, siglen, digest) == 0);

    /* 2. wrong digest */
    uint8_t bad_digest[32];
    memcpy(bad_digest, digest, 32); bad_digest[0] ^= 0xFF;
    check("wrong digest rejected",
          crypto_rsa_pkcs1_sha256_verify(n, nlen, e, elen, sig, siglen, bad_digest) != 0);

    /* 3. tampered signature */
    uint8_t bad_sig[256];
    memcpy(bad_sig, sig, siglen); bad_sig[siglen - 1] ^= 0x40;
    check("tampered signature rejected",
          crypto_rsa_pkcs1_sha256_verify(n, nlen, e, elen, bad_sig, siglen, digest) != 0);

    /* 4. other key public key */
    check("foreign public key rejected",
          crypto_rsa_pkcs1_sha256_verify(n2b, n2len, e2b, e2len, sig, siglen, digest) != 0);

    RSA_free(rsa); RSA_free(rsa2);
    if (fail) { printf("RESULT: FAIL\n"); return 1; }
    printf("RESULT: PASS -- RSA PKCS#1 v1.5 SHA256 verify matches libcrypto\n");
    return 0;
}
