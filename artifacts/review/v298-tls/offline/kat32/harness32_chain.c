/* Single-verify 32-bit freestanding harness: time one real-chain good verify.
 * Exit 0 if verify==1.  Used only to gauge -m32 codegen cost on native CPU. */
#include <stdint.h>
#include "tls_p384.h"

extern const uint8_t chain_root_pub[96];
extern const uint8_t chain_digest[48];
extern const uint8_t chain_r[48];
extern const uint8_t chain_s[48];

int harness_main(void) {
    int rc = tls_p384_ecdsa_verify(chain_root_pub, chain_digest, 48,
                                   chain_r, chain_s);
    return rc == 1 ? 0 : 1;
}
