#ifndef TLS_H
#define TLS_H

#include <stdint.h>

/*
 * CatOS minimal TLS 1.2 HTTPS client (D2b/R4).
 *
 * Supported: TLS 1.2; suites ECDHE-RSA-AES128-CBC-SHA256 (0xC027),
 * ECDHE-RSA-AES128-GCM-SHA256 (0xC02F), secp256r1 ECDHE, AES-128-CBC +
 * HMAC-SHA256 and AES-128-GCM record protection.
 *
 * Peer trust: parses the certificate chain, checks validity, verifies each
 * child's chain signature, rejects lone self-signed leaves and self-signed
 * certs, and matches SAN (dNSName, left-label wildcard) or CN against the
 * requested host.  The ServerKeyExchange signature is verified against the
 * leaf public key (RSA PKCS#1 v1.5 SHA-256 or ECDSA P-256).  Any trust
 * failure aborts the handshake with error code -8; there is no warn-only
 * downgrade.  Trust anchor: a presented chain must contain >= 2 certs that
 * chain to the last presented cert; an untrusted lone leaf is rejected.
 */

/*
 * Perform a full HTTPS GET: connect to peer:port, complete the TLS 1.2
 * handshake, send `GET <path> HTTP/1.0` on virtual host `host`, decrypt the
 * reply and copy the response body into `out` (capacity `max`).
 *
 * Returns body length (>= 0) on success; negative error code otherwise.
 * Error codes mirror netstack HTTP codes where applicable.
 */
int tls_https_get(const uint8_t peer[4], uint16_t port,
                  const char *host, const char *path,
                  uint8_t *out, int max, int *status_out);

/* Last 3xx response Location header (empty string when none). */
const char *tls_https_last_location(void);

#endif /* TLS_H */
