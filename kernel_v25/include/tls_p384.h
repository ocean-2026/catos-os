/* tls_p384.h -- NIST P-384 (secp384r1) ECDSA verification for CatOS kernel TLS.
 *
 * Scope: standalone, freestanding, 32-bit fixed-width implementation of the
 * prime-field arithmetic, Jacobian point arithmetic and ECDSA verify for the
 * P-384 curve.  No libc, no recursion, no floating point, no static large
 * arrays; all working buffers live on the stack (well under the 8 KiB kernel
 * stack limit).
 *
 * Curve parameters (p, order n, base point G, curve coefficient b) are the
 * NIST FIPS 186-4 / SEC2 P-384 constants; cross-checked against the
 * pycryptodome P-384 group during host KAT generation.
 *
 * SPDX-License-Identifier: BSD-2-Clause (implementation written for CatOS;
 * algorithm formulas are public-domain textbook ECC: ANSI X9.62 / SEC1).
 */
#ifndef TLS_P384_H
#define TLS_P384_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Verify an ECDSA P-384 signature.
 *
 *   pub[0:48]  - public key affine X, big-endian (48 bytes)
 *   pub[48:96] - public key affine Y, big-endian (48 bytes)
 *   digest     - already computed message digest
 *   digest_len - digest length in bytes (32 or 48); per ANSI X9.62 the hash
 *                is leftmost min(384, hlen) bits, so a shorter digest is
 *                left-zero extended into the 384-bit z.
 *   r[48], s[48] - ECDSA signature scalars, big-endian.
 *
 * Returns:
 *    1  signature valid
 *    0  signature invalid (wrong digest/key, tampered r/s, wrong scalar)
 *   -1  malformed input: point off curve, point at infinity, r/s out of
 *       range, bad encoding.
 */
int tls_p384_ecdsa_verify(const uint8_t pub[96],
                           const uint8_t *digest, int digest_len,
                           const uint8_t r[48], const uint8_t s[48]);

#ifdef __cplusplus
}
#endif

#endif /* TLS_P384_H */
