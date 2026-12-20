#include "falcon_internal.h"
#include "rns_tables.h"

/*
 * Montgomery multiplication mod p < 2^31 using pure uint64_t arithmetic.
 * p0i = -p^(-1) mod 2^32.
 * Range: t <= (p-1)^2 < 2^62, m*p < 2^63, t + m*p < 1.5 * 2^63 < 2^64.
 * Result is in [0, p - 1].
 */
uint32_t falcon_rns_montymul(uint32_t a, uint32_t b, uint32_t p, uint32_t p0i)
{
    uint64_t t = (uint64_t)a * (uint64_t)b;
    uint32_t m = (uint32_t)t * p0i;
    uint32_t u = (uint32_t)((t + (uint64_t)m * (uint64_t)p) >> 32u);
    return (u >= p) ? (u - p) : u;
}

static uint32_t rns_add(uint32_t a, uint32_t b, uint32_t p)
{
    uint32_t s = a + b;
    return (s >= p) ? (s - p) : s;
}

static uint32_t rns_sub(uint32_t a, uint32_t b, uint32_t p)
{
    return (a >= b) ? (a - b) : (a + p - b);
}

static uint32_t rns_powmod_mont(uint32_t base_m, uint32_t exp,
                                uint32_t p, uint32_t p0i, uint32_t r2)
{
    uint32_t acc = falcon_rns_montymul(1u, r2, p, p0i);
    uint32_t b = base_m;
    while (exp > 0u) {
        if ((exp & 1u) != 0u) {
            acc = falcon_rns_montymul(acc, b, p, p0i);
        }
        b = falcon_rns_montymul(b, b, p, p0i);
        exp >>= 1u;
    }
    return acc;
}

uint32_t falcon_rns_invmod(uint32_t a, uint32_t p, uint32_t p0i, uint32_t r2)
{
    uint32_t am, im;
    if (a == 0u) {
        return 0u;
    }
    am = falcon_rns_montymul(a, r2, p, p0i);
    im = rns_powmod_mont(am, p - 2u, p, p0i, r2);
    return falcon_rns_montymul(im, 1u, p, p0i);
}

static unsigned bitrev_n(unsigned x, unsigned bits)
{
    unsigned r = 0u, i;
    for (i = 0u; i < bits; i++) {
        r = (r << 1u) | (x & 1u);
        x >>= 1u;
    }
    return r;
}

/*
 * Forward Cooley-Tukey negacyclic NTT mod (x^n + 1, p), 0 <= logn <= 10.
 * Twiddles are computed from the primitive 2048th root in Montgomery domain.
 * Stack usage: 4096 bytes for pows[1024] (plus scalar locals; non-recursive).
 */
void falcon_rns_ntt(uint32_t *a, unsigned logn, size_t prime_idx)
{
    const falcon_rns_prime *rp = &FALCON_RNS_PRIMES[prime_idx];
    uint32_t p = rp->p, p0i = rp->p0i, r2 = rp->r2;
    size_t n = (size_t)1u << logn;
    uint32_t pows[1024];
    uint32_t psi, cur;
    size_t t, m, i, j;

    if (logn == 0u) {
        return;
    }
    psi = rns_powmod_mont(rp->g_mont, 1024u >> logn, p, p0i, r2);
    cur = falcon_rns_montymul(1u, r2, p, p0i);
    for (i = 0u; i < n; i++) {
        pows[i] = cur;
        cur = falcon_rns_montymul(cur, psi, p, p0i);
    }

    t = n;
    for (m = 1u; m < n; m <<= 1u) {
        size_t ht = t >> 1u;
        size_t j1 = 0u;
        for (i = 0u; i < m; i++) {
            uint32_t s = pows[bitrev_n((unsigned)(m + i), logn)];
            size_t j2 = j1 + ht;
            for (j = j1; j < j2; j++) {
                uint32_t u = a[j];
                uint32_t v = falcon_rns_montymul(a[j + ht], s, p, p0i);
                a[j] = rns_add(u, v, p);
                a[j + ht] = rns_sub(u, v, p);
            }
            j1 += t;
        }
        t = ht;
    }
}

/*
 * Inverse Gentleman-Sande negacyclic NTT mod (x^n + 1, p), 0 <= logn <= 10.
 * Stack usage: 4096 bytes for ipows[1024] (plus scalar locals; non-recursive).
 */
void falcon_rns_intt(uint32_t *a, unsigned logn, size_t prime_idx)
{
    const falcon_rns_prime *rp = &FALCON_RNS_PRIMES[prime_idx];
    uint32_t p = rp->p, p0i = rp->p0i, r2 = rp->r2;
    size_t n = (size_t)1u << logn;
    uint32_t ipows[1024];
    uint32_t ipsi, cur, ni_mont;
    size_t t, m, i, j;

    if (logn == 0u) {
        return;
    }
    ipsi = rns_powmod_mont(rp->ig_mont, 1024u >> logn, p, p0i, r2);
    cur = falcon_rns_montymul(1u, r2, p, p0i);
    for (i = 0u; i < n; i++) {
        ipows[i] = cur;
        cur = falcon_rns_montymul(cur, ipsi, p, p0i);
    }

    t = 1u;
    for (m = n; m > 1u; m >>= 1u) {
        size_t hm = m >> 1u;
        size_t dt = t << 1u;
        size_t j1 = 0u;
        for (i = 0u; i < hm; i++) {
            uint32_t s = ipows[bitrev_n((unsigned)(hm + i), logn)];
            size_t j2 = j1 + t;
            for (j = j1; j < j2; j++) {
                uint32_t u = a[j];
                uint32_t v = a[j + t];
                a[j] = rns_add(u, v, p);
                a[j + t] = falcon_rns_montymul(rns_sub(u, v, p), s, p, p0i);
            }
            j1 += dt;
        }
        t = dt;
    }

    ni_mont = falcon_rns_montymul(falcon_rns_invmod((uint32_t)n, p, p0i, r2), r2, p, p0i);
    for (i = 0u; i < n; i++) {
        a[i] = falcon_rns_montymul(a[i], ni_mont, p, p0i);
    }
}

/*
 * Number of RNS primes required for exact signed representation of a sum of
 * at most n products of bit-lengths (bits_a, bits_b), with +32-bit safety margin.
 * Returns 0 if required prime count exceeds FALCON_RNS_MAX_PRIMES.
 */
size_t falcon_rns_needed_primes(size_t bits_a, size_t bits_b, unsigned logn)
{
    size_t need_bits = bits_a + bits_b + (size_t)logn + 2u + 32u;
    size_t k = (need_bits + FALCON_RNS_PRIME_BITS_FLOOR - 1u) / FALCON_RNS_PRIME_BITS_FLOOR;
    if (k > FALCON_RNS_MAX_PRIMES) {
        return 0u;
    }
    return k;
}

/*
 * Horner reduction of signed base-2^31 bigint a modulo prime p < 2^31.
 * Pure uint64_t: (rem << 31) | limb < 2^62 < 2^64.
 */
uint32_t falcon_rns_bi_to_modp(const falcon_bi *a, uint32_t p)
{
    uint32_t rem = 0u;
    size_t i;

    if (a->sign == 0) {
        return 0u;
    }
    for (i = a->len; i > 0u; i--) {
        uint64_t v = ((uint64_t)rem << FALCON_BI_BASE_BITS) | (uint64_t)a->limbs[i - 1u];
        rem = (uint32_t)(v % (uint64_t)p);
    }
    if (a->sign < 0 && rem != 0u) {
        rem = p - rem;
    }
    return rem;
}

/*
 * Precompute inv_p[i] = (prod_{j<i} p_j)^(-1) mod p_i for Garner CRT.
 */
void falcon_rns_precompute_invp(uint32_t *inv_p, size_t k)
{
    size_t i, j;
    for (i = 0u; i < k; i++) {
        const falcon_rns_prime *rp = &FALCON_RNS_PRIMES[i];
        uint32_t p = rp->p, p0i = rp->p0i, r2 = rp->r2;
        uint32_t prod = 1u;
        for (j = 0u; j < i; j++) {
            uint32_t pj_mod = FALCON_RNS_PRIMES[j].p % p;
            prod = (uint32_t)(((uint64_t)prod * (uint64_t)pj_mod) % (uint64_t)p);
        }
        inv_p[i] = falcon_rns_invmod(prod, p, p0i, r2);
    }
}

/*
 * Garner mixed-radix CRT reconstructing signed integer in (-M/2, M/2]
 * where M = prod_{i<k} p_i. scratch must hold at least 4*k + 6 uint32_t words.
 */
int falcon_rns_crt_to_bi(falcon_bi *dst, const uint32_t *residues, size_t k,
                         const uint32_t *inv_p, uint32_t *scratch, size_t sc_cap)
{
    uint32_t *d = scratch;
    falcon_bi x, M, twice, dj;
    uint32_t dj_limb;
    size_t i, j, mcap = k + 2u;

    if (sc_cap < k + 3u * mcap) {
        return FALCON_ERR_SIZE;
    }

    falcon_bi_init(&x, scratch + k, mcap);
    falcon_bi_init(&M, scratch + k + mcap, mcap);
    falcon_bi_init(&twice, scratch + k + 2u * mcap, mcap);
    falcon_bi_init(&dj, &dj_limb, 1u);

    /* Mixed-radix digits d[0..k-1] in pure uint64_t modular arithmetic. */
    d[0] = residues[0];
    for (i = 1u; i < k; i++) {
        uint32_t pi = FALCON_RNS_PRIMES[i].p;
        uint32_t v = d[i - 1u] % pi;
        uint32_t diff;
        for (j = i - 1u; j > 0u; j--) {
            uint32_t pj = FALCON_RNS_PRIMES[j - 1u].p % pi;
            uint32_t dj_m = d[j - 1u] % pi;
            v = (uint32_t)(((uint64_t)v * (uint64_t)pj + (uint64_t)dj_m) % (uint64_t)pi);
        }
        diff = rns_sub(residues[i], v, pi);
        d[i] = (uint32_t)(((uint64_t)diff * (uint64_t)inv_p[i]) % (uint64_t)pi);
    }

    /* Horner accumulation: x = d[0] + p_0*(d[1] + p_1*(...)) */
    falcon_bi_zero(&x);
    for (i = k; i > 0u; i--) {
        uint32_t pi = FALCON_RNS_PRIMES[i - 1u].p;
        if (falcon_bi_mul_small(&x, &x, pi) != FALCON_OK) {
            return FALCON_ERR_SIZE;
        }
        if (d[i - 1u] != 0u) {
            dj_limb = d[i - 1u];
            dj.len = 1u;
            dj.sign = 1;
            if (falcon_bi_add(&x, &x, &dj) != FALCON_OK) {
                return FALCON_ERR_SIZE;
            }
        }
    }

    if (x.sign == 0) {
        falcon_bi_zero(dst);
        return FALCON_OK;
    }

    /* Center into (-M/2, M/2]: if 2*x > M, replace x with x - M. */
    falcon_bi_from_i64(&M, 1);
    for (i = 0u; i < k; i++) {
        if (falcon_bi_mul_small(&M, &M, FALCON_RNS_PRIMES[i].p) != FALCON_OK) {
            return FALCON_ERR_SIZE;
        }
    }
    if (falcon_bi_lshift(&twice, &x, 1u) != FALCON_OK) {
        return FALCON_ERR_SIZE;
    }
    if (falcon_bi_cmp_abs(&twice, &M) > 0) {
        if (falcon_bi_sub(&x, &x, &M) != FALCON_OK) {
            return FALCON_ERR_SIZE;
        }
    }
    return falcon_bi_copy(dst, &x);
}

static size_t bipoly_max_bits(const falcon_bi *a, size_t n)
{
    size_t m = 0u, i;
    for (i = 0u; i < n; i++) {
        size_t b = falcon_bi_bitlen(&a[i]);
        if (b > m) m = b;
    }
    return m;
}

/*
 * RNS/NTT polynomial multiplication mod (x^n + 1) over Z.
 * Safe if dst aliases a or b.
 */
int falcon_rns_bipoly_mul_mod_phi(falcon_bi *dst, const falcon_bi *a,
                                  const falcon_bi *b, unsigned logn,
                                  uint32_t *scratch, size_t sc_cap)
{
    size_t n = (size_t)1u << logn;
    size_t ba = bipoly_max_bits(a, n);
    size_t bb = bipoly_max_bits(b, n);
    size_t k, j, i, need, crt_sc_cap;
    uint32_t *inv_p, *pa, *pb, *res, *crt_sc;

    if (ba == 0u || bb == 0u) {
        for (i = 0u; i < n; i++) falcon_bi_zero(&dst[i]);
        return FALCON_OK;
    }
    k = falcon_rns_needed_primes(ba, bb, logn);
    if (k == 0u) {
        return FALCON_ERR_SIZE;
    }
    crt_sc_cap = 4u * k + 6u;
    need = k + 2u * n + n * k + crt_sc_cap;
    if (sc_cap < need) {
        return FALCON_ERR_SIZE;
    }
    inv_p = scratch;
    pa = inv_p + k;
    pb = pa + n;
    res = pb + n;
    crt_sc = res + n * k;

    for (j = 0u; j < k; j++) {
        const falcon_rns_prime *rp = &FALCON_RNS_PRIMES[j];
        uint32_t p = rp->p, p0i = rp->p0i, r2 = rp->r2;
        for (i = 0u; i < n; i++) {
            pa[i] = falcon_rns_bi_to_modp(&a[i], p);
            pb[i] = falcon_rns_bi_to_modp(&b[i], p);
        }
        falcon_rns_ntt(pa, logn, j);
        falcon_rns_ntt(pb, logn, j);
        for (i = 0u; i < n; i++) {
            uint32_t pm = falcon_rns_montymul(pa[i], pb[i], p, p0i);
            pa[i] = falcon_rns_montymul(pm, r2, p, p0i);
        }
        falcon_rns_intt(pa, logn, j);
        for (i = 0u; i < n; i++) {
            res[i * k + j] = pa[i];
        }
    }

    falcon_rns_precompute_invp(inv_p, k);
    for (i = 0u; i < n; i++) {
        int rc = falcon_rns_crt_to_bi(&dst[i], res + i * k, k, inv_p, crt_sc, crt_sc_cap);
        if (rc != FALCON_OK) {
            return rc;
        }
    }
    return FALCON_OK;
}

/*
 * RNS/NTT field norm N(a) = a0^2 - x * a1^2 mod (x^(n/2) + 1) over Z.
 */
int falcon_rns_bipoly_field_norm(falcon_bi *dst, const falcon_bi *a,
                                 unsigned logn, uint32_t *scratch, size_t sc_cap)
{
    size_t n, hn, ba, k, j, i, need, crt_sc_cap;
    uint32_t *inv_p, *pa, *pb, *res, *crt_sc;

    if (logn == 0u) {
        return FALCON_ERR_BADARG;
    }
    n = (size_t)1u << logn;
    hn = n >> 1u;
    ba = bipoly_max_bits(a, n);
    if (ba == 0u) {
        for (i = 0u; i < hn; i++) falcon_bi_zero(&dst[i]);
        return FALCON_OK;
    }
    k = falcon_rns_needed_primes(ba, ba, logn);
    if (k == 0u) {
        return FALCON_ERR_SIZE;
    }
    crt_sc_cap = 4u * k + 6u;
    need = k + 2u * hn + hn * k + crt_sc_cap;
    if (sc_cap < need) {
        return FALCON_ERR_SIZE;
    }
    inv_p = scratch;
    pa = inv_p + k;
    pb = pa + hn;
    res = pb + hn;
    crt_sc = res + hn * k;

    for (j = 0u; j < k; j++) {
        const falcon_rns_prime *rp = &FALCON_RNS_PRIMES[j];
        uint32_t p = rp->p, p0i = rp->p0i, r2 = rp->r2;
        for (i = 0u; i < hn; i++) {
            pa[i] = falcon_rns_bi_to_modp(&a[2u * i], p);
            pb[i] = falcon_rns_bi_to_modp(&a[2u * i + 1u], p);
        }
        falcon_rns_ntt(pa, logn - 1u, j);
        falcon_rns_ntt(pb, logn - 1u, j);
        for (i = 0u; i < hn; i++) {
            uint32_t sa = falcon_rns_montymul(pa[i], pa[i], p, p0i);
            uint32_t sb = falcon_rns_montymul(pb[i], pb[i], p, p0i);
            pa[i] = falcon_rns_montymul(sa, r2, p, p0i);
            pb[i] = falcon_rns_montymul(sb, r2, p, p0i);
        }
        falcon_rns_intt(pa, logn - 1u, j);
        falcon_rns_intt(pb, logn - 1u, j);

        res[0u * k + j] = rns_add(pa[0], pb[hn - 1u], p);
        for (i = 1u; i < hn; i++) {
            res[i * k + j] = rns_sub(pa[i], pb[i - 1u], p);
        }
    }

    falcon_rns_precompute_invp(inv_p, k);
    for (i = 0u; i < hn; i++) {
        int rc = falcon_rns_crt_to_bi(&dst[i], res + i * k, k, inv_p, crt_sc, crt_sc_cap);
        if (rc != FALCON_OK) {
            return rc;
        }
    }
    return FALCON_OK;
}
