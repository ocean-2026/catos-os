/* 64-bit host check for the embedded real-chain vectors (chain_vec.c).
 * Verifies good==1, tampered-r==0, and times one good verify (host baseline).
 * Build: gcc -std=c99 -O1 -g -I<inc> chain64_main.c chain_vec.c <mod> -o /tmp/chain64
 */
#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <stdint.h>
#include <time.h>
#include <tls_p384.h>

extern const uint8_t chain_root_pub[96];
extern const uint8_t chain_digest[48];
extern const uint8_t chain_r[48];
extern const uint8_t chain_s[48];
extern const uint8_t chain_r_bad[48];

int main(void) {
    int good = tls_p384_ecdsa_verify(chain_root_pub, chain_digest, 48,
                                      chain_r, chain_s);
    printf("chain good verify=%d (expect 1)\n", good);

    int bad = tls_p384_ecdsa_verify(chain_root_pub, chain_digest, 48,
                                    chain_r_bad, chain_s);
    printf("chain tampered-r verify=%d (expect 0)\n", bad);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int rc = tls_p384_ecdsa_verify(chain_root_pub, chain_digest, 48,
                                   chain_r, chain_s);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 +
                (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("one good verify: %.3f ms (rc=%d)\n", ms, rc);

    if (good != 1 || bad != 0) { printf("FAIL\n"); return 1; }
    printf("PASS chain vectors\n");
    return 0;
}
