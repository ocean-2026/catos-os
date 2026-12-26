/* sanitizer chain-level harness: real root->leaf DER through the P-384 verify
 * path, built with ASan+UBSan on 64-bit host.  Catches out-of-bounds
 * reads/writes and undefined behavior that would surface under -m32 as a
 * kernel fault.  (Host cannot link a -m32 binary: no multilib installed.)
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <openssl/sha.h>
#include <tls_p384.h>

static int failures = 0, passes = 0;

static int der_child(const uint8_t *d, int len, int *off,
                     uint8_t *tag, int *voff, int *vlen) {
    int p = *off;
    if (p + 2 > len) return -1;
    *tag = d[p];
    int l = d[p + 1], h = 2;
    if (l & 0x80) {
        int n = l & 0x7F;
        if (n > 4 || p + 2 + n > len) return -1;
        l = 0;
        for (int i = 0; i < n; i++) l = (l << 8) | d[p + 2 + i];
        h = 2 + n;
    }
    if (p + h + l > len) return -1;
    *voff = p + h; *vlen = l; *off = p + h + l;
    return 0;
}

static int spki_point(const uint8_t *tbs, int tbs_len, uint8_t pub[96]) {
    for (int i = 0; i + 2 <= tbs_len; i++) {
        if (tbs[i] != 0x03) continue;
        int l = tbs[i + 1], h = 2;
        if (l & 0x80) {
            int n = l & 0x7F;
            if (n > 4) continue;
            l = 0;
            for (int k = 0; k < n; k++) l = (l << 8) | tbs[i + 2 + k];
            h = 2 + n;
        }
        int body = i + h;
        if (l != 98 || body + 98 > tbs_len) continue;
        if (tbs[body] != 0x00 || tbs[body + 1] != 0x04) continue;
        memcpy(pub, tbs + body + 2, 96);
        return 0;
    }
    return -1;
}

static int cert_tbs_and_sig(const uint8_t *cert, int cert_len,
                            const uint8_t **tbs, int *tbs_len,
                            const uint8_t **sig, int *sig_len) {
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(cert, cert_len, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return -1;
    int tbs_start = vo;
    off = vo;
    if (der_child(cert, cert_len, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return -1;
    *tbs = cert + tbs_start;
    *tbs_len = (vo + vl) - tbs_start;
    if (der_child(cert, cert_len, &off, &tag, &vo, &vl) != 0) return -1;
    if (der_child(cert, cert_len, &off, &tag, &vo, &vl) != 0 || tag != 0x03) return -1;
    if (vl < 2 || cert[vo] != 0) return -1;
    *sig = cert + vo + 1;
    *sig_len = vl - 1;
    return 0;
}

static int der_sig_rs(const uint8_t *sig, int sig_len, uint8_t r[48], uint8_t s[48]) {
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(sig, sig_len, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return -1;
    off = vo;
    for (int half = 0; half < 2; half++) {
        uint8_t t2; int i_vo, i_vl;
        if (der_child(sig, sig_len, &off, &t2, &i_vo, &i_vl) != 0 || t2 != 0x02) return -1;
        const uint8_t *src = sig + i_vo;
        int len = i_vl;
        if (len > 49) return -1;
        if (src[0] == 0 && len > 1) { src++; len--; }
        if (len > 48) return -1;
        uint8_t *out = half == 0 ? r : s;
        memset(out, 0, 48);
        memcpy(out + 48 - len, src, len);
    }
    return 0;
}

static uint8_t *read_file(const char *path, int *len_out) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return NULL; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n);
    if (fread(buf, 1, n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *len_out = (int)n;
    return buf;
}

static void run_chain(const char *root_path, const char *leaf_path) {
    int rlen, llen;
    uint8_t *root = read_file(root_path, &rlen);
    uint8_t *leaf = read_file(leaf_path, &llen);
    if (!root || !leaf) { failures++; return; }

    uint8_t root_pub[96];
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(root, rlen, &off, &tag, &vo, &vl) != 0 || tag != 0x30) {
        printf("FAIL chain: root outer SEQUENCE\n"); failures++; goto done;
    }
    int root_tbs_off = vo;
    off = vo;
    if (der_child(root, rlen, &off, &tag, &vo, &vl) != 0) {
        printf("FAIL chain: root TBS\n"); failures++; goto done;
    }
    if (spki_point(root + root_tbs_off, (vo + vl) - root_tbs_off, root_pub) != 0) {
        printf("FAIL chain: root SPKI point\n"); failures++; goto done;
    }

    const uint8_t *tbs; int tbs_len;
    const uint8_t *sig; int sig_len;
    if (cert_tbs_and_sig(leaf, llen, &tbs, &tbs_len, &sig, &sig_len) != 0) {
        printf("FAIL chain: leaf TBS/sig parse\n"); failures++; goto done;
    }

    uint8_t digest[48];
    SHA384(tbs, tbs_len, digest);

    uint8_t r[48], s[48];
    if (der_sig_rs(sig, sig_len, r, s) != 0) {
        printf("FAIL chain: leaf signature DER decode\n"); failures++; goto done;
    }

    int rv = tls_p384_ecdsa_verify(root_pub, digest, 48, r, s);
    if (rv == 1) { printf("PASS chain: root->leaf verified\n"); passes++; }
    else { printf("FAIL chain: verify=%d (expected 1)\n", rv); failures++; }

    uint8_t br[48], bs[48];
    if (der_sig_rs(sig, sig_len, br, bs) == 0) {
        br[47] ^= 0x01;
        int rv2 = tls_p384_ecdsa_verify(root_pub, digest, 48, br, bs);
        if (rv2 == 0) { printf("PASS chain: mutated r rejected\n"); passes++; }
        else { printf("FAIL chain: mutated r accepted (%d)\n", rv2); failures++; }
    }
done:
    free(root); free(leaf);
}

int main(void) {
    run_chain("artifacts/review/v298-tls/chain/root.der",
              "artifacts/review/v298-tls/chain/leaf-ok.der");
    printf("\n=== sanitizer KAT summary: %d passed, %d failed ===\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
