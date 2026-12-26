/* kat_main.c -- host KAT harness for kernel_v25/src/tls_p384.c
 *
 * Part 1: replay generated signature vectors (positive / negative / malformed).
 * Part 2: parse two real DER certificates (root.der -> leaf.der) with a small
 *         mirror of the tls.c DER walker, then verify the leaf signature with
 *         the root public key through tls_p384_ecdsa_verify().
 *
 * Build (see run_kat.sh): host gcc, links the kernel tls_p384.c unchanged.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <openssl/sha.h>

#include <tls_p384.h>

static int failures = 0;
static int passes = 0;

/* ---- minimal DER walker (mirror of kernel_v25/src/tls.c der_child) ------ */

static int der_child(const uint8_t *d, int len, int *off,
                     uint8_t *tag, int *voff, int *vlen) {
    int p = *off;
    if (p + 2 > len) return -1;
    *tag = d[p];
    int l = d[p + 1];
    int h = 2;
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

/* Find the SPKI BIT STRING point inside a TBSCertificate region by scanning
 * for the first 0x03 BIT STRING whose body holds a 0x04 uncompressed point. */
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
        /* body: unused-bits byte (0), then 0x04 + 96-byte point */
        if (tbs[body] != 0x00 || tbs[body + 1] != 0x04) continue;
        memcpy(pub, tbs + body + 2, 96);
        return 0;
    }
    return -1;
}

/* Extract TBS raw bytes (tag+len+content), signatureValue BIT STRING body. */
static int cert_tbs_and_sig(const uint8_t *cert, int cert_len,
                            const uint8_t **tbs, int *tbs_len,
                            const uint8_t **sig, int *sig_len) {
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(cert, cert_len, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return -1;
    /* child 1: tbsCertificate (keep raw DER from its tag) */
    int tbs_start = vo;
    off = vo;
    if (der_child(cert, cert_len, &off, &tag, &vo, &vl) != 0 || tag != 0x30) return -1;
    *tbs = cert + tbs_start;
    *tbs_len = (vo + vl) - tbs_start;
    /* child 2: signatureAlgorithm (skip) */
    if (der_child(cert, cert_len, &off, &tag, &vo, &vl) != 0) return -1;
    /* child 3: signatureValue BIT STRING */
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
    /* two INTEGERs, right-justified into 48 bytes */
    for (int half = 0; half < 2; half++) {
        uint8_t t2; int i_vo, i_vl;
        if (der_child(sig, sig_len, &off, &t2, &i_vo, &i_vl) != 0 || t2 != 0x02) return -1;
        /* DER INTEGER may carry a leading 0x00 pad when the high bit is set. */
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

static void run_vector_cases(const char *vec_path) {
    FILE *f = fopen(vec_path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", vec_path); exit(2); }
    uint32_t count;
    fread(&count, 4, 1, f);
    for (uint32_t i = 0; i < count; i++) {
        uint16_t nlen;
        fread(&nlen, 2, 1, f);
        char name[64];
        fread(name, 1, nlen, f);
        name[nlen] = 0;
        uint8_t pub[96], digest[48], r[48], s[48];
        uint8_t dlen;
        int8_t expect;
        fread(pub, 1, 96, f);
        fread(&dlen, 1, 1, f);
        fread(digest, 1, 48, f);
        fread(r, 1, 48, f);
        fread(s, 1, 48, f);
        fread(&expect, 1, 1, f);

        int rv = tls_p384_ecdsa_verify(pub, digest, dlen, r, s);
        if (rv == expect) {
            printf("PASS  %-22s verify=%d expect=%d\n", name, rv, expect);
            passes++;
        } else {
            printf("FAIL  %-22s verify=%d expect=%d\n", name, rv, expect);
            failures++;
        }
    }
    fclose(f);
}

static void run_chain(const char *root_path, const char *leaf_path) {
    int rlen, llen;
    uint8_t *root = read_file(root_path, &rlen);
    uint8_t *leaf = read_file(leaf_path, &llen);
    if (!root || !leaf) { failures++; return; }

    uint8_t root_pub[96];
    /* root TBS: first SEQUENCE inside root certificate */
    int off = 0;
    uint8_t tag; int vo, vl;
    if (der_child(root, rlen, &off, &tag, &vo, &vl) != 0 || tag != 0x30) {
        printf("FAIL  chain: root outer SEQUENCE\n"); failures++; goto done;
    }
    int root_tbs_off = vo;
    off = vo;
    if (der_child(root, rlen, &off, &tag, &vo, &vl) != 0) {
        printf("FAIL  chain: root TBS\n"); failures++; goto done;
    }
    if (spki_point(root + root_tbs_off, (vo + vl) - root_tbs_off, root_pub) != 0) {
        printf("FAIL  chain: root SPKI point\n"); failures++; goto done;
    }

    const uint8_t *tbs; int tbs_len;
    const uint8_t *sig; int sig_len;
    if (cert_tbs_and_sig(leaf, llen, &tbs, &tbs_len, &sig, &sig_len) != 0) {
        printf("FAIL  chain: leaf TBS/sig parse\n"); failures++; goto done;
    }

    uint8_t digest[48];
    SHA384(tbs, tbs_len, digest);

    uint8_t r[48], s[48];
    if (der_sig_rs(sig, sig_len, r, s) != 0) {
        printf("FAIL  chain: leaf signature DER decode\n"); failures++; goto done;
    }

    clock_t c0 = clock();
    int rv = tls_p384_ecdsa_verify(root_pub, digest, 48, r, s);
    clock_t c1 = clock();
    double ms = (double)(c1 - c0) * 1000.0 / CLOCKS_PER_SEC;

    if (rv == 1) {
        printf("PASS  chain: root -> leaf DER signature verified (host %.3f ms)\n", ms);
        passes++;
    } else {
        printf("FAIL  chain: verify=%d (expected 1)\n", rv);
        failures++;
    }

    /* negative on the chain: corrupt one signature byte, must be rejected */
    uint8_t bad_sig[256];
    memcpy(bad_sig, sig, sig_len);
    bad_sig[sig_len - 1] ^= 0x01;
    uint8_t br[48], bs[48];
    /* re-encode: reuse original rs but mutate r via raw r array instead */
    if (der_sig_rs(sig, sig_len, br, bs) == 0) {
        br[47] ^= 0x01;
        int rv2 = tls_p384_ecdsa_verify(root_pub, digest, 48, br, bs);
        if (rv2 == 0) { printf("PASS  chain: mutated r rejected\n"); passes++; }
        else { printf("FAIL  chain: mutated r accepted (%d)\n", rv2); failures++; }
    }

done:
    free(root); free(leaf);
}

int main(int argc, char **argv) {
    const char *vec = argc > 1 ? argv[1] : "vectors/vectors.bin";
    const char *root = argc > 2 ? argv[2] : "vectors/root.der";
    const char *leaf = argc > 3 ? argv[3] : "vectors/leaf.der";

    run_vector_cases(vec);
    run_chain(root, leaf);

    printf("\n=== KAT summary: %d passed, %d failed ===\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
