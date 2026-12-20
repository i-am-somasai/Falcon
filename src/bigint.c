#include "falcon_internal.h"
#include <math.h>

static void bi_trim(falcon_bi *a)
{
    while (a->len > 0u && a->limbs[a->len - 1u] == 0u) {
        a->len--;
    }
    if (a->len == 0u) {
        a->sign = 0;
    }
}

void falcon_bi_init(falcon_bi *a, uint32_t *limbs, size_t cap)
{
    a->limbs = limbs;
    a->len = 0u;
    a->cap = cap;
    a->sign = 0;
}

void falcon_bi_zero(falcon_bi *a)
{
    a->len = 0u;
    a->sign = 0;
}

void falcon_bi_from_i64(falcon_bi *a, int64_t v)
{
    uint64_t mag;
    size_t i = 0u;

    if (v == 0) {
        falcon_bi_zero(a);
        return;
    }
    if (v < 0) {
        a->sign = -1;
        mag = (uint64_t)(-(v + 1)) + 1ULL;
    } else {
        a->sign = 1;
        mag = (uint64_t)v;
    }
    while (mag > 0ULL && i < a->cap) {
        a->limbs[i++] = (uint32_t)(mag & FALCON_BI_MASK);
        mag >>= FALCON_BI_BASE_BITS;
    }
    a->len = i;
}

int falcon_bi_copy(falcon_bi *dst, const falcon_bi *src)
{
    if (dst == src) {
        return FALCON_OK;
    }
    if (dst->cap < src->len) {
        return FALCON_ERR_SIZE;
    }
    if (src->len > 0u) {
        memcpy(dst->limbs, src->limbs, src->len * sizeof(uint32_t));
    }
    dst->len = src->len;
    dst->sign = src->sign;
    return FALCON_OK;
}

void falcon_bi_neg(falcon_bi *a)
{
    if (a->sign != 0) {
        a->sign = (int8_t)(-a->sign);
    }
}

int falcon_bi_cmp_abs(const falcon_bi *a, const falcon_bi *b)
{
    size_t i;
    if (a->len != b->len) {
        return (a->len < b->len) ? -1 : 1;
    }
    for (i = a->len; i > 0u; i--) {
        uint32_t al = a->limbs[i - 1u];
        uint32_t bl = b->limbs[i - 1u];
        if (al != bl) {
            return (al < bl) ? -1 : 1;
        }
    }
    return 0;
}

int falcon_bi_cmp(const falcon_bi *a, const falcon_bi *b)
{
    if (a->sign != b->sign) {
        return (a->sign < b->sign) ? -1 : 1;
    }
    if (a->sign == 0) {
        return 0;
    }
    return a->sign * falcon_bi_cmp_abs(a, b);
}

size_t falcon_bi_bitlen(const falcon_bi *a)
{
    uint32_t top;
    size_t bits;
    if (a->len == 0u) {
        return 0u;
    }
    top = a->limbs[a->len - 1u];
    bits = (a->len - 1u) * FALCON_BI_BASE_BITS;
    while (top > 0u) {
        bits++;
        top >>= 1u;
    }
    return bits;
}

static int bi_add_abs(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b)
{
    size_t n = (a->len > b->len) ? a->len : b->len;
    uint32_t carry = 0u;
    size_t i;

    if (dst->cap < n) {
        return FALCON_ERR_SIZE;
    }
    for (i = 0u; i < n; i++) {
        uint32_t al = (i < a->len) ? a->limbs[i] : 0u;
        uint32_t bl = (i < b->len) ? b->limbs[i] : 0u;
        uint32_t s = al + bl + carry;
        dst->limbs[i] = s & FALCON_BI_MASK;
        carry = s >> FALCON_BI_BASE_BITS;
    }
    if (carry != 0u) {
        if (dst->cap <= n) {
            return FALCON_ERR_SIZE;
        }
        dst->limbs[n++] = carry;
    }
    dst->len = n;
    return FALCON_OK;
}

/* Precondition: |a| >= |b|. */
static int bi_sub_abs(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b)
{
    uint32_t borrow = 0u;
    size_t i;

    if (dst->cap < a->len) {
        return FALCON_ERR_SIZE;
    }
    for (i = 0u; i < a->len; i++) {
        uint32_t al = a->limbs[i];
        uint32_t bl = (i < b->len) ? b->limbs[i] : 0u;
        uint32_t diff = al - bl - borrow;
        borrow = diff >> 31u;
        dst->limbs[i] = diff & FALCON_BI_MASK;
    }
    dst->len = a->len;
    bi_trim(dst);
    return FALCON_OK;
}

int falcon_bi_add(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b)
{
    int cmp, rc;
    int8_t sa = a->sign;
    int8_t sb = b->sign;

    if (sa == 0) {
        return falcon_bi_copy(dst, b);
    }
    if (sb == 0) {
        return falcon_bi_copy(dst, a);
    }
    if (sa == sb) {
        rc = bi_add_abs(dst, a, b);
        if (rc == FALCON_OK) {
            dst->sign = sa;
        }
        return rc;
    }
    cmp = falcon_bi_cmp_abs(a, b);
    if (cmp == 0) {
        falcon_bi_zero(dst);
        return FALCON_OK;
    }
    if (cmp > 0) {
        rc = bi_sub_abs(dst, a, b);
        if (rc == FALCON_OK && dst->len > 0u) {
            dst->sign = sa;
        }
    } else {
        rc = bi_sub_abs(dst, b, a);
        if (rc == FALCON_OK && dst->len > 0u) {
            dst->sign = sb;
        }
    }
    return rc;
}

int falcon_bi_sub(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b)
{
    falcon_bi nb = *b;
    nb.sign = (int8_t)(-nb.sign);
    return falcon_bi_add(dst, a, &nb);
}

int falcon_bi_mul_small(falcon_bi *dst, const falcon_bi *a, uint32_t m)
{
    uint64_t carry = 0ULL;
    size_t i;

    if (a->sign == 0 || m == 0u) {
        falcon_bi_zero(dst);
        return FALCON_OK;
    }
    if (dst->cap < a->len) {
        return FALCON_ERR_SIZE;
    }
    for (i = 0u; i < a->len; i++) {
        uint64_t p = (uint64_t)a->limbs[i] * (uint64_t)m + carry;
        dst->limbs[i] = (uint32_t)(p & FALCON_BI_MASK);
        carry = p >> FALCON_BI_BASE_BITS;
    }
    dst->len = a->len;
    if (carry != 0ULL) {
        if (dst->cap <= dst->len) {
            return FALCON_ERR_SIZE;
        }
        dst->limbs[dst->len++] = (uint32_t)carry;
    }
    dst->sign = a->sign;
    return FALCON_OK;
}

int falcon_bi_mul(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b)
{
    size_t n, i, j;

    if (a->sign == 0 || b->sign == 0) {
        falcon_bi_zero(dst);
        return FALCON_OK;
    }
    n = a->len + b->len;
    if (dst->cap < n) {
        return FALCON_ERR_SIZE;
    }
    memset(dst->limbs, 0, n * sizeof(uint32_t));
    for (i = 0u; i < a->len; i++) {
        uint64_t ai = (uint64_t)a->limbs[i];
        uint64_t carry = 0ULL;
        for (j = 0u; j < b->len; j++) {
            uint64_t p = (uint64_t)dst->limbs[i + j] + ai * (uint64_t)b->limbs[j] + carry;
            dst->limbs[i + j] = (uint32_t)(p & FALCON_BI_MASK);
            carry = p >> FALCON_BI_BASE_BITS;
        }
        dst->limbs[i + b->len] = (uint32_t)carry;
    }
    dst->len = n;
    dst->sign = (int8_t)(a->sign * b->sign);
    bi_trim(dst);
    return FALCON_OK;
}

int falcon_bi_lshift(falcon_bi *dst, const falcon_bi *a, size_t bits)
{
    size_t wshift = bits / FALCON_BI_BASE_BITS;
    size_t bshift = bits % FALCON_BI_BASE_BITS;
    size_t new_len;
    size_t i;

    if (a->sign == 0) {
        falcon_bi_zero(dst);
        return FALCON_OK;
    }
    if (bits == 0u) {
        return falcon_bi_copy(dst, a);
    }
    new_len = a->len + wshift + (bshift ? 1u : 0u);
    if (dst->cap < new_len) {
        return FALCON_ERR_SIZE;
    }
    if (bshift == 0u) {
        for (i = a->len; i > 0u; i--) {
            dst->limbs[i - 1u + wshift] = a->limbs[i - 1u];
        }
    } else {
        uint32_t prev = 0u;
        dst->limbs[a->len + wshift] = 0u;
        for (i = a->len; i > 0u; i--) {
            uint32_t cur = a->limbs[i - 1u];
            dst->limbs[i + wshift] = ((cur >> (FALCON_BI_BASE_BITS - bshift)) | prev) & FALCON_BI_MASK;
            prev = (cur << bshift) & FALCON_BI_MASK;
        }
        dst->limbs[wshift] = prev;
    }
    if (wshift > 0u) {
        memset(dst->limbs, 0, wshift * sizeof(uint32_t));
    }
    dst->len = new_len;
    dst->sign = a->sign;
    bi_trim(dst);
    return FALCON_OK;
}

void falcon_bi_rshift(falcon_bi *dst, const falcon_bi *a, size_t bits)
{
    size_t wshift = bits / FALCON_BI_BASE_BITS;
    size_t bshift = bits % FALCON_BI_BASE_BITS;
    size_t new_len, i;

    if (a->sign == 0 || wshift >= a->len) {
        falcon_bi_zero(dst);
        return;
    }
    if (bits == 0u) {
        (void)falcon_bi_copy(dst, a);
        return;
    }
    new_len = a->len - wshift;
    if (bshift == 0u) {
        for (i = 0u; i < new_len; i++) {
            dst->limbs[i] = a->limbs[i + wshift];
        }
    } else {
        for (i = 0u; i < new_len; i++) {
            uint32_t lo = a->limbs[i + wshift] >> bshift;
            uint32_t hi = (i + wshift + 1u < a->len)
                ? ((a->limbs[i + wshift + 1u] << (FALCON_BI_BASE_BITS - bshift)) & FALCON_BI_MASK)
                : 0u;
            dst->limbs[i] = lo | hi;
        }
    }
    dst->len = new_len;
    dst->sign = a->sign;
    bi_trim(dst);
}

static int bi_is_even(const falcon_bi *a)
{
    return (a->len == 0u) || ((a->limbs[0] & 1u) == 0u);
}

/*
 * Halve (x, u, v) while preserving x = fp*u - hp*v (both fp and hp odd).
 * Adds (hp, fp) to (u, v) when u or v is odd.
 */
static int bgcd_halve(falcon_bi *x, falcon_bi *ux, falcon_bi *vx,
                      const falcon_bi *fp, const falcon_bi *hp)
{
    if (!bi_is_even(ux) || !bi_is_even(vx)) {
        if (falcon_bi_add(ux, ux, hp) != FALCON_OK) return FALCON_ERR_SIZE;
        if (falcon_bi_add(vx, vx, fp) != FALCON_OK) return FALCON_ERR_SIZE;
    }
    falcon_bi_rshift(x, x, 1u);
    falcon_bi_rshift(ux, ux, 1u);
    falcon_bi_rshift(vx, vx, 1u);
    return FALCON_OK;
}

/*
 * Binary GCD (Section 4.4.3, pp. 59-60).
 * Requires both inputs f, h to be nonzero and odd (matching NTRUGen parity
 * filter, Section 4.4.2 p. 57). Computes g = gcd(f, h) and u, v such that
 * u * f - v * h = g. Returns FALCON_ERR_BADARG if either input is zero or even,
 * or if gcd != 1 when caller checks g.
 */
int falcon_bi_binary_gcd(falcon_bi *g, falcon_bi *u, falcon_bi *v,
                         const falcon_bi *f, const falcon_bi *h,
                         uint32_t *scratch, size_t sc_cap)
{
    size_t lcap = f->len;
    falcon_bi fp, hp, a, b, u0, v0, u1, v1;
    size_t off = 0u;
    int cmp;

    if (h->len > lcap) {
        lcap = h->len;
    }
    lcap += 2u;
    if (f->sign == 0 || h->sign == 0 || bi_is_even(f) || bi_is_even(h)) {
        return FALCON_ERR_BADARG;
    }
    if (sc_cap < 8u * lcap) {
        return FALCON_ERR_SIZE;
    }

    falcon_bi_init(&fp, scratch + off, lcap); off += lcap;
    falcon_bi_init(&hp, scratch + off, lcap); off += lcap;
    falcon_bi_init(&a,  scratch + off, lcap); off += lcap;
    falcon_bi_init(&b,  scratch + off, lcap); off += lcap;
    falcon_bi_init(&u0, scratch + off, lcap); off += lcap;
    falcon_bi_init(&v0, scratch + off, lcap); off += lcap;
    falcon_bi_init(&u1, scratch + off, lcap); off += lcap;
    falcon_bi_init(&v1, scratch + off, lcap);

    /* Work with positive magnitudes fp = |f|, hp = |h|. */
    (void)falcon_bi_copy(&fp, f); fp.sign = 1;
    (void)falcon_bi_copy(&hp, h); hp.sign = 1;

    /* Initial invariants (eq. 4.5, p. 60): a = fp*1 - hp*0, b = fp*hp - hp*(fp-1).
     * Actually smaller: start b = hp with u1 = 0, v1 = -1 -> use (hp, fp-1) so non-negative! */
    (void)falcon_bi_copy(&a, &fp);
    falcon_bi_from_i64(&u0, 1);
    falcon_bi_zero(&v0);

    (void)falcon_bi_copy(&b, &hp);
    (void)falcon_bi_copy(&u1, &hp);
    (void)falcon_bi_copy(&v1, &fp);
    {
        uint32_t one_l = 1u;
        falcon_bi one;
        falcon_bi_init(&one, &one_l, 1u);
        one.len = 1u;
        one.sign = 1;
        (void)falcon_bi_sub(&v1, &v1, &one);
    }

    while ((cmp = falcon_bi_cmp_abs(&a, &b)) != 0) {
        if (bi_is_even(&a)) {
            if (bgcd_halve(&a, &u0, &v0, &fp, &hp) != FALCON_OK) return FALCON_ERR_SIZE;
        } else if (bi_is_even(&b)) {
            if (bgcd_halve(&b, &u1, &v1, &fp, &hp) != FALCON_OK) return FALCON_ERR_SIZE;
        } else if (cmp > 0) {
            if (falcon_bi_sub(&a, &a, &b) != FALCON_OK) return FALCON_ERR_SIZE;
            if (falcon_bi_sub(&u0, &u0, &u1) != FALCON_OK) return FALCON_ERR_SIZE;
            if (falcon_bi_sub(&v0, &v0, &v1) != FALCON_OK) return FALCON_ERR_SIZE;
            while (u0.sign < 0 || v0.sign < 0) {
                if (falcon_bi_add(&u0, &u0, &hp) != FALCON_OK) return FALCON_ERR_SIZE;
                if (falcon_bi_add(&v0, &v0, &fp) != FALCON_OK) return FALCON_ERR_SIZE;
            }
            if (bgcd_halve(&a, &u0, &v0, &fp, &hp) != FALCON_OK) return FALCON_ERR_SIZE;
        } else {
            if (falcon_bi_sub(&b, &b, &a) != FALCON_OK) return FALCON_ERR_SIZE;
            if (falcon_bi_sub(&u1, &u1, &u0) != FALCON_OK) return FALCON_ERR_SIZE;
            if (falcon_bi_sub(&v1, &v1, &v0) != FALCON_OK) return FALCON_ERR_SIZE;
            while (u1.sign < 0 || v1.sign < 0) {
                if (falcon_bi_add(&u1, &u1, &hp) != FALCON_OK) return FALCON_ERR_SIZE;
                if (falcon_bi_add(&v1, &v1, &fp) != FALCON_OK) return FALCON_ERR_SIZE;
            }
            if (bgcd_halve(&b, &u1, &v1, &fp, &hp) != FALCON_OK) return FALCON_ERR_SIZE;
        }
    }

    if (falcon_bi_copy(g, &a) != FALCON_OK) return FALCON_ERR_SIZE;
    if (f->sign < 0) {
        falcon_bi_neg(&u0);
    }
    if (h->sign < 0) {
        falcon_bi_neg(&v0);
    }
    if (falcon_bi_copy(u, &u0) != FALCON_OK) return FALCON_ERR_SIZE;
    if (falcon_bi_copy(v, &v0) != FALCON_OK) return FALCON_ERR_SIZE;
    return FALCON_OK;
}

/*
 * Convert bigint a to normalized IEEE 754 double m in [0.5, 1.0) (or (-1.0, -0.5])
 * and binary exponent *exp_out such that a ~= m * 2^(*exp_out).
 */
double falcon_bi_to_double(const falcon_bi *a, int *exp_out)
{
    size_t bits, i;
    uint64_t mant = 0ULL;
    uint64_t sticky = 0ULL;
    int got = 0;
    double res;

    if (a->sign == 0) {
        *exp_out = 0;
        return 0.0;
    }
    bits = falcon_bi_bitlen(a);
    for (i = a->len; i > 0u && got < 63; i--) {
        uint32_t limb = a->limbs[i - 1u];
        if (i == a->len) {
            unsigned lbits = (unsigned)(bits - (a->len - 1u) * FALCON_BI_BASE_BITS);
            mant = (uint64_t)limb;
            got = (int)lbits;
        } else {
            int take = 63 - got;
            if (take >= (int)FALCON_BI_BASE_BITS) {
                mant = (mant << FALCON_BI_BASE_BITS) | (uint64_t)limb;
                got += (int)FALCON_BI_BASE_BITS;
            } else {
                int rem = (int)FALCON_BI_BASE_BITS - take;
                uint32_t low = limb & ((1u << rem) - 1u);
                mant = (mant << take) | (uint64_t)(limb >> rem);
                if (low != 0u) {
                    sticky = 1ULL;
                }
                got += take;
            }
        }
    }
    while (i > 0u) {
        if (a->limbs[i - 1u] != 0u) {
            sticky = 1ULL;
            break;
        }
        i--;
    }
    mant |= sticky;
    res = ldexp((double)mant, -got);
    if (res >= 1.0) {
        res *= 0.5;
        bits += 1u;
    }
    if (a->sign < 0) {
        res = -res;
    }
    *exp_out = (int)bits;
    return res;
}
