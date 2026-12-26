/* Run the full KAT table through the module; exit code = number of mismatches.
 * 0 = all cases match expected result (1 valid / 0 invalid / -1 malformed). */
#include <stdint.h>
#include "tls_p384.h"

typedef struct {
    const uint8_t *pub;
    uint8_t dlen;
    const uint8_t *digest;
    const uint8_t *r;
    const uint8_t *s;
    int8_t expect;
} kat_t;

extern const kat_t KAT[];
extern const int KAT_N;

int harness_main(void) {
    int bad = 0;
    for (int i = 0; i < KAT_N; i++) {
        int rc = tls_p384_ecdsa_verify(KAT[i].pub, KAT[i].digest, KAT[i].dlen,
                                       KAT[i].r, KAT[i].s);
        if (rc != KAT[i].expect) bad++;
    }
    return bad;
}
