/* tls_p384.c -- NIST P-384 (secp384r1) ECDSA verification, freestanding.
 *
 * Implemented from textbook public-domain ECC arithmetic (ANSI X9.62 /
 * SEC1, FIPS 186-4): 384-bit prime-field arithmetic in 12x uint32_t limbs,
 * affine-coordinate point addition/doubling, double-and-add scalar
 * multiplication, and ECDSA verification.
 *
 * Constraints honored:
 *   - no libc, no recursion, no floating point, no SSE/x87;
 *   - no static large arrays (curve constants below are .rodata only);
 *   - all temporaries are stack locals; total frame stays well under 1 KiB.
 *
 * Curve parameters are the standard NIST P-384 constants, cross-checked
 * against the pycryptodome P-384 group during host KAT generation.
 *
 * Note: affine coordinates are used for the group operation, so each point
 * add/double performs one Fermat modular inversion.  This favours a short,
 * auditable point-group formula over raw speed; see REVIEW REPORT for the
 * measured host cost and the future Montgomery-Jacobian optimization.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include "../include/tls_p384.h"

#define LIMB 12
typedef struct { uint32_t v[LIMB]; } bw;

/* ---- NIST P-384 constants, limbs little-endian (least significant limb) */

/* p  = 2^384 - 2^128 - 2^96 + 2^32 + 1 */
static const uint32_t P[LIMB] = {
    0xFFFFFFFFu, 0x00000000u, 0x00000000u, 0xFFFFFFFFu,
    0xFFFFFFFEu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
    0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu
};
/* group order n */
static const uint32_t N[LIMB] = {
    0xCCC52973u, 0xECEC196Au, 0x48B0A77Au, 0x581A0DB2u,
    0xF4372DDFu, 0xC7634D81u, 0xFFFFFFFFu, 0xFFFFFFFFu,
    0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu
};
/* base point Gx */
static const uint32_t GX[LIMB] = {
    0x72760AB7u, 0x3A545E38u, 0xBF55296Cu, 0x5502F25Du,
    0x82542A38u, 0x59F741E0u, 0x8BA79B98u, 0x6E1D3B62u,
    0xF320AD74u, 0x8EB1C71Eu, 0xBE8B0537u, 0xAA87CA22u
};
/* base point Gy */
static const uint32_t GY[LIMB] = {
    0x90EA0E5Fu, 0x7A431D7Cu, 0x1D7E819Du, 0x0A60B1CEu,
    0xB5F0B8C0u, 0xE9DA3113u, 0x289A147Cu, 0xF8F41DBDu,
    0x9292DC29u, 0x5D9E98BFu, 0x96262C6Fu, 0x3617DE4Au
};
/* curve coefficient b */
static const uint32_t BB[LIMB] = {
    0xD3EC2AEFu, 0x2A85C8EDu, 0x8A2ED19Du, 0xC656398Du,
    0x5013875Au, 0x0314088Fu, 0xFE814112u, 0x181D9C6Eu,
    0xE3F82D19u, 0x988E056Bu, 0xE23EE7E4u, 0xB3312FA7u
};

/* ------------------------- 384-bit big integers ---------------------- */

static void bzero(bw *o) {
    for (int i = 0; i < LIMB; i++) o->v[i] = 0;
}

static void bcopy(bw *o, const bw *s) {
    for (int i = 0; i < LIMB; i++) o->v[i] = s->v[i];
}

/* compare: -1 a<b, 0 equal, 1 a>b */
static int bcmp(const bw *a, const bw *b) {
    for (int i = LIMB - 1; i >= 0; i--) {
        if (a->v[i] < b->v[i]) return -1;
        if (a->v[i] > b->v[i]) return 1;
    }
    return 0;
}

/* o = a + b; returns carry out (0/1) */
static int badd(bw *o, const bw *a, const bw *b) {
    uint64_t carry = 0;
    for (int i = 0; i < LIMB; i++) {
        uint64_t s = (uint64_t)a->v[i] + b->v[i] + carry;
        o->v[i] = (uint32_t)s;
        carry = s >> 32;
    }
    return (int)carry;
}

/* o = a - b; returns borrow out (0/1) */
static int bsub(bw *o, const bw *a, const bw *b) {
    uint64_t borrow = 0;
    for (int i = 0; i < LIMB; i++) {
        uint64_t s = (uint64_t)a->v[i] - b->v[i] - borrow;
        o->v[i] = (uint32_t)s;
        borrow = s >> 63;
    }
    return (int)borrow;
}

/* schoolbook product o[24] = a * b (unsigned, unreduced) */
static void bmul24(uint32_t o[24], const bw *a, const bw *b) {
    for (int i = 0; i < 24; i++) o[i] = 0;
    for (int i = 0; i < LIMB; i++) {
        uint64_t carry = 0;
        for (int j = 0; j < LIMB; j++) {
            uint64_t t = (uint64_t)a->v[i] * b->v[j] + o[i + j] + carry;
            o[i + j] = (uint32_t)t;
            carry = t >> 32;
        }
        o[i + LIMB] = (uint32_t)carry;
    }
}

static int b_is_zero(const bw *a) {
    for (int i = 0; i < LIMB; i++) if (a->v[i]) return 0;
    return 1;
}

/* big-endian 48 bytes -> little-endian limbs (v[0] least significant) */
static void be_to_bw(bw *o, const uint8_t src[48]) {
    for (int i = 0; i < LIMB; i++) {
        const uint8_t *p = src + 44 - 4 * i;
        o->v[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                  ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    }
}

/* remainder of 768-bit T divided by 384-bit mod (bitwise long division).
 * The running remainder can reach 2*mod before the subtraction, i.e. one
 * bit above the 384-bit register; that overflow bit is kept in `hi` and
 * participates in the comparison. */
static void rem_mod(bw *out, const uint32_t T[24], const uint32_t mod[LIMB]) {
    bw r;
    bzero(&r);
    uint32_t hi = 0;
    for (int bit = 767; bit >= 0; bit--) {
        uint32_t carry = (T[bit >> 5] >> (bit & 31)) & 1u;
        for (int i = 0; i < LIMB; i++) {
            uint32_t nc = r.v[i] >> 31;
            r.v[i] = (r.v[i] << 1) | carry;
            carry = nc;
        }
        hi = carry;
        if (hi || bcmp(&r, (const bw *)mod) >= 0) {
            bsub(&r, &r, (const bw *)mod);
            hi = 0;
        }
    }
    *out = r;
}

static void rem_mod_bw(bw *out, const bw *a, const uint32_t mod[LIMB]) {
    uint32_t T[24];
    for (int i = 0; i < LIMB; i++) T[i] = a->v[i];
    for (int i = LIMB; i < 24; i++) T[i] = 0;
    rem_mod(out, T, mod);
}

/* plain modular multiplication mod p (outside Montgomery form) */
static void p_mul_plain(bw *o, const bw *a, const bw *b) {
    uint32_t T[24];
    bmul24(T, a, b);
    rem_mod(o, T, P);
}

static void p_add(bw *o, const bw *a, const bw *b) {
    int c = badd(o, a, b);
    if (c || bcmp(o, (const bw *)P) >= 0) bsub(o, o, (const bw *)P);
}

static void p_sub(bw *o, const bw *a, const bw *b) {
    int br = bsub(o, a, b);
    if (br) {
        /* raw limbs hold a-b+2^384; add P and let the 384-bit wrap yield
         * a-b+P in [0, P).  Do not run the P-conditional reduction here. */
        bw pv;
        bcopy(&pv, (const bw *)P);
        badd(o, o, &pv);
    }
}

/* ------------------------- modular arithmetic ------------------------ */

/* generic modular multiplication: o = a*b mod mod */
static void mul_mod(bw *o, const bw *a, const bw *b, const uint32_t mod[LIMB]) {
    uint32_t T[24];
    bmul24(T, a, b);
    rem_mod(o, T, mod);
}

/* out = a^exp mod m (double-and-add, MSB first) */
static void pow_mod(bw *out, const bw *a, const uint32_t exp[LIMB],
                     const uint32_t mod[LIMB]) {
    bw res, base;
    res.v[0] = 1;
    for (int i = 1; i < LIMB; i++) res.v[i] = 0;
    bcopy(&base, a);
    for (int bit = 383; bit >= 0; bit--) {
        mul_mod(&res, &res, &res, mod);
        if ((exp[bit >> 5] >> (bit & 31)) & 1u)
            mul_mod(&res, &res, &base, mod);
    }
    *out = res;
}

/* x = a^{-1} mod mod.  Both p and n are primes, so a^{-1} = a^{mod-2} mod m.
 * Returns 0 if a == 0 (no inverse). */
static int mod_inv(bw *x, const bw *a, const uint32_t mod[LIMB]) {
    if (b_is_zero(a)) return 0;
    bw m2, two;
    bcopy(&m2, (const bw *)mod);
    two.v[0] = 2;
    for (int i = 1; i < LIMB; i++) two.v[i] = 0;
    bsub(&m2, &m2, &two);
    pow_mod(x, a, m2.v, mod);
    return 1;
}

/* scalar multiplication mod n */
static void n_mul(bw *o, const bw *a, const bw *b) {
    mul_mod(o, a, b, N);
}

/* ------------------------- affine point arithmetic ------------------- */
/*
 * Affine coordinates over the short Weierstrass curve y^2 = x^3 - 3x + b
 * (a = -3).  Affine (rather than Jacobian) coordinates are used for the
 * scalar multiplication: each addition/doubling performs one field
 * inversion, which is slower but keeps the point-group formulas short and
 * auditable.  The field remains mod p.
 */
typedef struct { bw x, y; int inf; } apt;

static void af_inf(apt *p) { p->inf = 1; }

/* affine addition: o = Pa + Pb (mod p) */
static void af_add(apt *o, const apt *Pa, const apt *Pb) {
    if (Pa->inf) { *o = *Pb; return; }
    if (Pb->inf) { *o = *Pa; return; }

    bw lam, x3, y3, num, den, inv, x2, diff, three;

    if (bcmp(&Pa->x, &Pb->x) == 0) {
        if (bcmp(&Pa->y, &Pb->y) != 0) { af_inf(o); return; } /* Pa + (-Pa) */
        /* doubling: lambda = (3 x^2 - 3) / (2 y) */
        p_mul_plain(&x2, &Pa->x, &Pa->x);
        p_add(&num, &x2, &x2);
        p_add(&num, &num, &x2);                /* 3 x^2 */
        three.v[0] = 3;
        for (int i = 1; i < LIMB; i++) three.v[i] = 0;
        p_sub(&num, &num, &three);             /* 3 x^2 - 3 */
        p_add(&den, &Pa->y, &Pa->y);          /* 2 y */
    } else {
        /* general: lambda = (y2 - y1) / (x2 - x1) */
        p_sub(&num, &Pb->y, &Pa->y);
        p_sub(&den, &Pb->x, &Pa->x);
    }

    if (!mod_inv(&inv, &den, P)) { af_inf(o); return; }
    p_mul_plain(&lam, &num, &inv);

    p_mul_plain(&x3, &lam, &lam);
    p_sub(&x3, &x3, &Pa->x);
    p_sub(&x3, &x3, &Pb->x);                    /* x3 = lam^2 - x1 - x2 */

    p_sub(&diff, &Pa->x, &x3);
    p_mul_plain(&y3, &lam, &diff);
    p_sub(&y3, &y3, &Pa->y);                    /* y3 = lam (x1 - x3) - y1 */

    o->x = x3; o->y = y3; o->inf = 0;
}

/* o = k * g, double-and-add, MSB first (affine) */
static void af_mul(apt *o, const apt *g, const bw *k) {
    apt acc;
    af_inf(&acc);
    for (int bit = 383; bit >= 0; bit--) {
        apt dbl;
        af_add(&dbl, &acc, &acc);   /* acc = 2 acc */
        acc = dbl;
        if ((k->v[bit >> 5] >> (bit & 31)) & 1u) {
            apt sum;
            af_add(&sum, &acc, g);
            acc = sum;
        }
    }
    *o = acc;
}

/* check plain affine point on curve: y^2 == x^3 - 3x + b mod p */
static int on_curve(const bw *x, const bw *y) {
    bw y2, x2, x3, rhs;
    p_mul_plain(&y2, y, y);
    p_mul_plain(&x2, x, x);
    p_mul_plain(&x3, &x2, x);
    p_sub(&rhs, &x3, x);
    p_sub(&rhs, &rhs, x);
    p_sub(&rhs, &rhs, x);
    p_add(&rhs, &rhs, (const bw *)BB);
    return bcmp(&y2, &rhs) == 0;
}

/* ------------------------- public verify entry ---------------------- */

int tls_p384_ecdsa_verify(const uint8_t pub[96],
                           const uint8_t *digest, int digest_len,
                           const uint8_t r[48], const uint8_t s[48]) {
    bw Px, Py, R, S, z, w, u1, u2, axn;
    apt G, P, T1, T2, Q;
    uint8_t zbuf[48];

    be_to_bw(&Px, pub);
    be_to_bw(&Py, pub + 48);
    be_to_bw(&R, r);
    be_to_bw(&S, s);

    /* ECDSA requires 1 <= r, s < n */
    if (b_is_zero(&R) || b_is_zero(&S)) return 0;
    if (bcmp(&R, (const bw *)N) >= 0) return 0;
    if (bcmp(&S, (const bw *)N) >= 0) return 0;

    /* z = leftmost min(384, hlen) bits of digest; shorter hash left-zero
     * extended (ANSI X9.62). */
    for (int i = 0; i < 48; i++) zbuf[i] = 0;
    if (digest_len > 48) digest_len = 48;
    if (digest_len > 0) {
        for (int i = 0; i < digest_len; i++)
            zbuf[48 - digest_len + i] = digest[i];
    }
    be_to_bw(&z, zbuf);

    /* public key must be a valid point on the curve */
    if (!on_curve(&Px, &Py)) return -1;

    /* w = s^{-1} mod n */
    if (!mod_inv(&w, &S, N)) return -1;

    /* u1 = z w mod n, u2 = r w mod n */
    n_mul(&u1, &z, &w);
    n_mul(&u2, &R, &w);

    bcopy(&G.x, (const bw *)GX); bcopy(&G.y, (const bw *)GY); G.inf = 0;
    P.x = Px; P.y = Py; P.inf = 0;
    af_mul(&T1, &G, &u1);
    af_mul(&T2, &P, &u2);
    af_add(&Q, &T1, &T2);

    if (Q.inf) return 0;

    rem_mod_bw(&axn, &Q.x, N);
    return bcmp(&axn, &R) == 0 ? 1 : 0;
}
