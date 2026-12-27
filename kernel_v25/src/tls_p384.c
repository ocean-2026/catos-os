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
 * Copyright 2026 ocean-2026
 * SPDX-License-Identifier: Apache-2.0
 *
 * Self-developed in this repository from textbook public-domain ECC
 * arithmetic (ANSI X9.62 / SEC1, FIPS 186-4); no third-party BSD ECC source
 * was copied. The earlier mislabeled BSD-2-Clause SPDX identifier was
 * corrected on 2026-12-27 after segment-by-segment review.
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
/* small field constants */
static const uint32_t ONE[LIMB] = {
    1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};
static const uint32_t THREE[LIMB] = {
    3u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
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

/* ------------------------- point arithmetic -------------------------
 *
 * Short Weierstrass curve y^2 = x^3 - 3x + b (a = -3) over F_p.
 *
 * The scalar multiplication runs in Jacobian projective coordinates
 * (X : Y : Z), affine x = X/Z^2, y = Y/Z^3.  Doubling and mixed addition
 * stay in the projective plane and perform no field inversion; the only
 * inversion is the single affine lift at the end of each scalar multiply.
 * The final two scalar products are lifted back to affine and combined with
 * one affine addition (one more inversion).
 */
typedef struct { bw x, y; int inf; } apt;

/* Jacobian projective point. */
typedef struct { bw X, Y, Z; int inf; } jpt;

static void af_inf(apt *p) { p->inf = 1; }

/* affine addition: o = Pa + Pb (mod p).  Used only for the final T1 + T2. */
static void af_add(apt *o, const apt *Pa, const apt *Pb) {
    if (Pa->inf) { *o = *Pb; return; }
    if (Pb->inf) { *o = *Pa; return; }

    bw lam, x3, y3, num, den, inv, x2, diff;

    if (bcmp(&Pa->x, &Pb->x) == 0) {
        if (bcmp(&Pa->y, &Pb->y) != 0) { af_inf(o); return; } /* Pa + (-Pa) */
        /* doubling: lambda = (3 x^2 - 3) / (2 y) */
        p_mul_plain(&x2, &Pa->x, &Pa->x);
        p_add(&num, &x2, &x2);
        p_add(&num, &num, &x2);                /* 3 x^2 */
        p_sub(&num, &num, (const bw *)THREE);  /* 3 x^2 - 3 */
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

/* ---- Jacobian projective group formulas (a = -3) ---- */

static void j_inf(jpt *p) {
    p->inf = 1;
    bzero(&p->X); bzero(&p->Y); bzero(&p->Z);
}

/* projective doubling: o = 2 * p */
static void jdbl(jpt *o, const jpt *p) {
    if (p->inf) { *o = *p; return; }

    bw XX, YY, YYYY, Z1Z1, Z1Z4, S, M, t, t2, X3, Y3, Z3;

    p_mul_plain(&XX, &p->X, &p->X);
    p_mul_plain(&YY, &p->Y, &p->Y);
    p_mul_plain(&YYYY, &YY, &YY);
    p_mul_plain(&Z1Z1, &p->Z, &p->Z);
    p_mul_plain(&Z1Z4, &Z1Z1, &Z1Z1);

    /* S = 2((X1 + YY)^2 - XX - YYYY) */
    p_add(&t, &p->X, &YY);
    p_mul_plain(&t2, &t, &t);
    p_sub(&t2, &t2, &XX);
    p_sub(&t2, &t2, &YYYY);
    p_add(&S, &t2, &t2);

    /* M = 3 XX + a Z1^4 = 3 XX - 3 Z1^4 (a = -3) */
    p_add(&M, &XX, &XX);
    p_add(&M, &M, &XX);
    p_mul_plain(&t, (const bw *)THREE, &Z1Z4);
    p_sub(&M, &M, &t);

    /* X3 = M^2 - 2S */
    p_mul_plain(&X3, &M, &M);
    p_add(&t, &S, &S);
    p_sub(&X3, &X3, &t);

    /* Y3 = M(S - X3) - 8 YYYY */
    p_sub(&t, &S, &X3);
    p_mul_plain(&Y3, &M, &t);
    p_add(&t2, &YYYY, &YYYY);
    p_add(&t2, &t2, &t2);
    p_add(&t2, &t2, &t2);
    p_sub(&Y3, &Y3, &t2);

    /* Z3 = 2 Y1 Z1 */
    p_mul_plain(&Z3, &p->Y, &p->Z);
    p_add(&Z3, &Z3, &Z3);

    o->X = X3; o->Y = Y3; o->Z = Z3; o->inf = 0;
}

/* mixed addition: o = p1 + (gx, gy) where the second point is affine. */
static void jadd_mixed(jpt *o, const jpt *p1, const bw *gx, const bw *gy) {
    if (p1->inf) {
        bcopy(&o->X, gx); bcopy(&o->Y, gy);
        bcopy(&o->Z, (const bw *)ONE); o->inf = 0;
        return;
    }

    bw Z1Z1, U2, S2, H, R, HH, R2, HHH, X3, Y3, Z3, t, t2;

    p_mul_plain(&Z1Z1, &p1->Z, &p1->Z);         /* Z1^2 */
    p_mul_plain(&U2, gx, &Z1Z1);               /* U2 = x2 Z1^2 */
    p_mul_plain(&t, &p1->Z, &Z1Z1);            /* Z1^3 */
    p_mul_plain(&S2, gy, &t);

    p_sub(&H, &U2, &p1->X);
    p_sub(&R, &S2, &p1->Y);

    if (b_is_zero(&H)) {
        if (b_is_zero(&R)) { jdbl(o, p1); return; }  /* same point: double */
        j_inf(o); return;                              /* P + (-P) */
    }

    p_mul_plain(&HH, &H, &H);
    p_mul_plain(&R2, &R, &R);
    p_mul_plain(&HHH, &H, &HH);               /* H^3 */

    /* X3 = R^2 - HH X1 - HH U2 */
    p_mul_plain(&t, &HH, &p1->X);
    p_mul_plain(&t2, &HH, &U2);
    p_sub(&X3, &R2, &t);
    p_sub(&X3, &X3, &t2);

    /* Y3 = R (X1 HH - X3) - Y1 H^3 */
    p_mul_plain(&t, &p1->X, &HH);
    p_sub(&t, &t, &X3);
    p_mul_plain(&Y3, &R, &t);
    p_mul_plain(&t2, &p1->Y, &HHH);
    p_sub(&Y3, &Y3, &t2);

    /* Z3 = Z1 H */
    p_mul_plain(&Z3, &p1->Z, &H);

    o->X = X3; o->Y = Y3; o->Z = Z3; o->inf = 0;
}

/* lift projective point to affine; returns 0 on success, -1 if Z has no inverse. */
static int j_to_affine(const jpt *p, apt *o) {
    if (p->inf) { o->inf = 1; return 0; }
    bw zi, zi2, zi3;
    if (!mod_inv(&zi, &p->Z, P)) { o->inf = 1; return -1; }
    p_mul_plain(&zi2, &zi, &zi);
    p_mul_plain(&zi3, &zi2, &zi);
    p_mul_plain(&o->x, &p->X, &zi2);
    p_mul_plain(&o->y, &p->Y, &zi3);
    o->inf = 0;
    return 0;
}

/* o = k * (gx, gy), double-and-add in Jacobian, one affine lift at the end. */
static void j_mul(apt *o, const bw *gx, const bw *gy, const bw *k) {
    jpt acc;
    j_inf(&acc);
    for (int bit = 383; bit >= 0; bit--) {
        jpt dbl;
        jdbl(&dbl, &acc);
        acc = dbl;
        if ((k->v[bit >> 5] >> (bit & 31)) & 1u) {
            jpt sum;
            jadd_mixed(&sum, &acc, gx, gy);
            acc = sum;
        }
    }
    j_to_affine(&acc, o);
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
    apt T1, T2, Q;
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

    j_mul(&T1, (const bw *)GX, (const bw *)GY, &u1);
    j_mul(&T2, &Px, &Py, &u2);
    af_add(&Q, &T1, &T2);

    if (Q.inf) return 0;

    rem_mod_bw(&axn, &Q.x, N);
    return bcmp(&axn, &R) == 0 ? 1 : 0;
}
