#ifndef CRYPTO_H
#define CRYPTO_H

#include <stdint.h>

/*
 * CatOS v2.71 SSH cryptography primitives.
 *
 * Everything the kernel SSH-2 server needs, self-contained (no libc):
 *   - SHA-256            (exchange hash H, key derivation)
 *   - HMAC-SHA256        (packet MAC, hmac-sha2-256)
 *   - SHA-512            (Ed25519 internals; TweetNaCl-derived)
 *   - AES-128-CTR        (aes128-ctr, RFC 4344 SDCTR: continuous
 *                         big-endian 128-bit counter keystream that
 *                         must persist across packets)
 *   - X25519             (curve25519-sha256 KEX; TweetNaCl-derived)
 *   - Ed25519            (ssh-ed25519 host key; TweetNaCl-derived)
 *
 * The curve code is a trimmed port of tweetnacl.c (D. J. Bernstein,
 * Wesley Janssen, Peter Schwachse, Daniel J. Bernstein et al., public
 * domain).  The same file compiles on the host for self-testing
 * (gcc -DCRYPTO_SELFTEST) and inside the kernel.
 */

/* ---- SHA-256 / HMAC-SHA256 ---- */
void sha256(uint8_t out[32], const void *in, uint32_t n);
void sha256_2(uint8_t out[32], const uint8_t *a, uint32_t la,
              const uint8_t *b, uint32_t lb);   /* SHA-256(a || b), no copy */

/* v2.78: streaming SHA-256 for digests over data too large to hold in RAM
 * (streamed .catpkg downloads).  Opaque context, caller allocates. */
typedef struct {
    uint32_t h[8];
    uint8_t  blk[64];
    uint32_t n;
    uint64_t total;
} sha256_stream_t;
void sha256_stream_init(sha256_stream_t *c);
void sha256_stream_update(sha256_stream_t *c, const uint8_t *p, uint32_t len);
void sha256_stream_final(sha256_stream_t *c, uint8_t out[32]);
void hmac_sha256(uint8_t out[32], const uint8_t *key, uint32_t klen,
                 const uint8_t *m1, uint32_t l1,
                 const uint8_t *m2, uint32_t l2);
/* hmac_sha256 computes HMAC over m1 || m2 (m2 may be 0/NULL). */

/* ---- SHA-512 (Ed25519 internals; also handy) ---- */
void crypto_sha512(uint8_t out[64], const uint8_t *m, uint64_t n);

/* ---- SHA-384 (FIPS 180-4; truncated SHA-512, 48 bytes) ---- */
void crypto_sha384(uint8_t out[48], const uint8_t *m, uint64_t n);

/* ---- SHA-1 (legacy; 20 bytes, RSA PKCS#1 v1.5 signature verification) ---- */
void crypto_sha1(uint8_t out[20], const void *in, uint32_t n);

/* ---- X25519 ---- */
void crypto_x25519_pub(uint8_t pub[32], const uint8_t priv[32]);
void crypto_x25519(uint8_t shared[32], const uint8_t priv[32],
                   const uint8_t peer[32]);

/* ---- Ed25519 ---- */
void crypto_ed25519_keypair(uint8_t pk[32], uint8_t sk[64]);
void crypto_ed25519_sign(uint8_t sig[64], const uint8_t *m, uint32_t n,
                         const uint8_t sk[64]);
/* m must be <= 96 bytes (the exchange hash H is 32). */

/* ---- AES-128-CTR (continuous keystream across packets) ---- */
typedef struct {
    uint8_t rk[176];      /* expanded key (11 round keys) */
    uint8_t ctr[16];      /* big-endian 128-bit counter, persists */
    uint8_t ks[16];       /* buffered keystream */
    int     ks_len;       /* bytes of ks not yet consumed */
} aes128_ctr_t;

void crypto_aes128_ctr_init(aes128_ctr_t *c, const uint8_t key[16],
                            const uint8_t iv[16]);
void crypto_aes128_ctr_crypt(aes128_ctr_t *c, uint8_t *buf, uint32_t len);

/* ---- kernel RNG (rdtsc-mixed xorshift; demo-grade entropy) ---- */
void crypto_random(uint8_t *buf, int n);

/* ---- RSA PKCS#1 v1.5 signature verification (TLS cert/SKE) --------- */
/* Hash algorithm used by the PKCS#1 v1.5 DigestInfo prefix. */
typedef enum {
    RSA_DI_SHA1 = 0,
    RSA_DI_SHA256,
    RSA_DI_SHA384,
    RSA_DI_SHA512
} rsa_di_t;

/* Generic PKCS#1 v1.5 verify over a raw digest.  di is the full ASN.1
 * DigestInfo prefix for the chosen hash; digest_len is the digest length.
 * n/e are big-endian public parameters; sig is raw BE, length nlen.
 * Returns 0 on valid signature, -1 otherwise. */
int crypto_rsa_pkcs1_verify(const uint8_t *n, int nlen,
                             const uint8_t *e, int elen,
                             const uint8_t *sig, int siglen,
                             const uint8_t *digest, int digest_len,
                             rsa_di_t di);

/* Per-hash wrappers (kept for back-compat with the SSH/host harnesses). */
int crypto_rsa_pkcs1_sha1_verify(const uint8_t *n, int nlen,
                                 const uint8_t *e, int elen,
                                 const uint8_t *sig, int siglen,
                                 const uint8_t digest[20]);
int crypto_rsa_pkcs1_sha256_verify(const uint8_t *n, int nlen,
                                   const uint8_t *e, int elen,
                                   const uint8_t *sig, int siglen,
                                   const uint8_t digest[32]);
int crypto_rsa_pkcs1_sha384_verify(const uint8_t *n, int nlen,
                                  const uint8_t *e, int elen,
                                  const uint8_t *sig, int siglen,
                                  const uint8_t digest[48]);
int crypto_rsa_pkcs1_sha512_verify(const uint8_t *n, int nlen,
                                   const uint8_t *e, int elen,
                                   const uint8_t *sig, int siglen,
                                   const uint8_t digest[64]);

#endif
