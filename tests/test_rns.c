#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "falcon_internal.h"
#include "rns_tables.h"
#include "bigint_vectors.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { \
        g_pass++; \
    } else { \
        g_fail++; \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
    } \
} while (0)

static int falcon_bi_cmp(const falcon_bi *a, const falcon_bi *b)
{
    if (a->sign != b->sign) {
        return (a->sign < b->sign) ? -1 : 1;
    }
    if (a->sign == 0) {
        return 0;
    }
    return a->sign * falcon_bi_cmp_abs(a, b);
}

/* Pure uint64_t modular multiply mod p < 2^31 (no __int128). */
static uint32_t mulmod31(uint32_t a, uint32_t b, uint32_t p)
{
    return (uint32_t)(((uint64_t)a * (uint64_t)b) % (uint64_t)p);
}

static uint32_t powmod31(uint32_t base, uint32_t exp, uint32_t p)
{
    uint32_t res = 1u;
    uint32_t b = base % p;
    while (exp > 0u) {
        if (exp & 1u) {
            res = mulmod31(res, b, p);
        }
        b = mulmod31(b, b, p);
        exp >>= 1u;
    }
    return res;
}

/* Deterministic Miller-Rabin for all 32-bit integers using pure uint64_t math. */
static int is_prime_u32(uint32_t n)
{
    static const uint32_t BASES[12] = {
        2u, 3u, 5u, 7u, 11u, 13u, 17u, 19u, 23u, 29u, 31u, 37u
    };
    uint32_t d, s = 0u;
    size_t i;

    if (n < 2u) return 0;
    for (i = 0u; i < 12u; i++) {
        if (n == BASES[i]) return 1;
        if ((n % BASES[i]) == 0u) return 0;
    }
    d = n - 1u;
    while ((d & 1u) == 0u) {
        d >>= 1u;
        s++;
    }
    for (i = 0u; i < 12u; i++) {
        uint32_t x = powmod31(BASES[i], d, n);
        uint32_t r;
        if (x == 1u || x == n - 1u) continue;
        for (r = 1u; r < s; r++) {
            x = mulmod31(x, x, n);
            if (x == n - 1u) break;
        }
        if (r == s) return 0;
    }
    return 1;
}

static uint64_t xorshift64(uint64_t *state)
{
    uint64_t x = *state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *state = x;
    return x;
}

/* Stage-1 schoolbook oracle kept strictly inside tests/ for cross-checking. */
static int oracle_mul_mod_phi(falcon_bi *dst, const falcon_bi *a,
                              const falcon_bi *b, unsigned logn,
                              uint32_t *sc, size_t sc_cap)
{
    size_t n = (size_t)1u << logn;
    size_t i, j;
    falcon_bi prod;

    if (sc_cap < dst[0].cap) return FALCON_ERR_SIZE;
    falcon_bi_init(&prod, sc, sc_cap);
    for (i = 0u; i < n; i++) falcon_bi_zero(&dst[i]);
    for (i = 0u; i < n; i++) {
        if (a[i].sign == 0) continue;
        for (j = 0u; j < n; j++) {
            size_t k;
            if (b[j].sign == 0) continue;
            if (falcon_bi_mul(&prod, &a[i], &b[j]) != FALCON_OK) return FALCON_ERR_SIZE;
            k = i + j;
            if (k < n) {
                if (falcon_bi_add(&dst[k], &dst[k], &prod) != FALCON_OK) return FALCON_ERR_SIZE;
            } else {
                k -= n;
                if (falcon_bi_sub(&dst[k], &dst[k], &prod) != FALCON_OK) return FALCON_ERR_SIZE;
            }
        }
    }
    return FALCON_OK;
}

static int oracle_field_norm(falcon_bi *dst, const falcon_bi *a,
                             unsigned logn, uint32_t *sc, size_t sc_cap)
{
    static falcon_bi ae[512], ao[512], sq0[512], sq1[512];
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t lcap = dst[0].cap;
    size_t i, off = 0u;

    if (hn > 512u || sc_cap < 4u * hn * lcap) return FALCON_ERR_SIZE;
    for (i = 0u; i < hn; i++) {
        falcon_bi_init(&ae[i],  sc + off, lcap); off += lcap;
        falcon_bi_init(&ao[i],  sc + off, lcap); off += lcap;
        falcon_bi_init(&sq0[i], sc + off, lcap); off += lcap;
        falcon_bi_init(&sq1[i], sc + off, lcap); off += lcap;
        if (falcon_bi_copy(&ae[i], &a[2u * i]) != FALCON_OK) return FALCON_ERR_SIZE;
        if (falcon_bi_copy(&ao[i], &a[2u * i + 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
    }
    if (oracle_mul_mod_phi(sq0, ae, ae, logn - 1u, sc + off, sc_cap - off) != FALCON_OK) return FALCON_ERR_SIZE;
    if (oracle_mul_mod_phi(sq1, ao, ao, logn - 1u, sc + off, sc_cap - off) != FALCON_OK) return FALCON_ERR_SIZE;
    if (falcon_bi_add(&dst[0], &sq0[0], &sq1[hn - 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
    for (i = 1u; i < hn; i++) {
        if (falcon_bi_sub(&dst[i], &sq0[i], &sq1[i - 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
    }
    return FALCON_OK;
}

static void fill_rand_bi(falcon_bi *a, uint64_t *rng, size_t max_limbs, int allow_neg)
{
    size_t len = 1u + (size_t)(xorshift64(rng) % max_limbs);
    size_t i;
    for (i = 0u; i < len; i++) {
        a->limbs[i] = (uint32_t)(xorshift64(rng) & FALCON_BI_MASK);
    }
    while (len > 0u && a->limbs[len - 1u] == 0u) len--;
    a->len = len;
    if (len == 0u) {
        a->sign = 0;
    } else if (allow_neg && (xorshift64(rng) & 1ULL)) {
        a->sign = -1;
    } else {
        a->sign = 1;
    }
}

static void test_verify_all_primes(void)
{
    size_t i;
    int bad = 0;

    for (i = 0u; i < FALCON_RNS_MAX_PRIMES; i++) {
        const falcon_rns_prime *rp = &FALCON_RNS_PRIMES[i];
        uint32_t p = rp->p;
        uint32_t r1 = (uint32_t)((1ULL << 32) % (uint64_t)p);
        uint32_t r2 = mulmod31(r1, r1, p);
        uint32_t g = falcon_rns_montymul(rp->g_mont, 1u, p, rp->p0i);
        uint32_t ig = falcon_rns_montymul(rp->ig_mont, 1u, p, rp->p0i);

        if (p >= (1u << 31) || p <= (1u << 30)) { bad++; break; }
        if ((p & 2047u) != 1u) { bad++; break; }
        if (i > 0u && p >= FALCON_RNS_PRIMES[i - 1u].p) { bad++; break; }
        if (!is_prime_u32(p)) {
            fprintf(stderr, "Composite prime at index %u: %u\n", (unsigned)i, p);
            bad++;
            break;
        }
        if ((uint32_t)(p * rp->p0i + 1u) != 0u) { bad++; break; }
        if (r2 != rp->r2) { bad++; break; }
        if (powmod31(g, 1024u, p) != p - 1u || powmod31(g, 2048u, p) != 1u) { bad++; break; }
        if (mulmod31(g, ig, p) != 1u) { bad++; break; }
    }
    CHECK(bad == 0, "all 384 RNS primes verified prime, =1 mod 2048, <2^31, valid Mont/roots");
    printf("  RNS primes verified: %u primes, min=%u, max=%u (all Miller-Rabin + root checked)\n",
           (unsigned)FALCON_RNS_MAX_PRIMES,
           FALCON_RNS_PRIMES[FALCON_RNS_MAX_PRIMES - 1u].p,
           FALCON_RNS_PRIMES[0].p);
}

static void test_rns_scalar_and_ntt(void)
{
    static const size_t PIDXS[3] = { 0u, 191u, FALCON_RNS_MAX_PRIMES - 1u };
    uint64_t rng = 0x51A7BEEFCAFE1234ULL;
    size_t pi;

    for (pi = 0u; pi < 3u; pi++) {
        size_t idx = PIDXS[pi];
        const falcon_rns_prime *rp = &FALCON_RNS_PRIMES[idx];
        uint32_t p = rp->p;
        unsigned k, logn;
        int bad_mul = 0, bad_rt = 0, bad_prod = 0;

        CHECK(falcon_rns_invmod(0u, p, rp->p0i, rp->r2) == 0u, "invmod(0) == 0");
        for (k = 0u; k < 100u; k++) {
            uint32_t a = (uint32_t)(xorshift64(&rng) % (uint64_t)(p - 1u)) + 1u;
            uint32_t b = (uint32_t)(xorshift64(&rng) % (uint64_t)p);
            uint32_t am = falcon_rns_montymul(a, rp->r2, p, rp->p0i);
            uint32_t bm = falcon_rns_montymul(b, rp->r2, p, rp->p0i);
            uint32_t ab = falcon_rns_montymul(am, b, p, rp->p0i);
            uint32_t inv = falcon_rns_invmod(a, p, rp->p0i, rp->r2);
            if (ab != mulmod31(a, b, p)) bad_mul++;
            if (mulmod31(a, inv, p) != 1u) bad_mul++;
            if (falcon_rns_montymul(am, bm, p, rp->p0i) !=
                falcon_rns_montymul(mulmod31(a, b, p), rp->r2, p, rp->p0i)) bad_mul++;
        }
        CHECK(bad_mul == 0, "montymul and invmod exact for prime");

        for (logn = 1u; logn <= 10u; logn++) {
            size_t n = (size_t)1u << logn;
            uint32_t orig[1024], buf[1024], a[1024], b[1024], c_ntt[1024], c_sb[1024];
            size_t i, j;

            for (i = 0u; i < n; i++) {
                orig[i] = (uint32_t)(xorshift64(&rng) % (uint64_t)p);
                buf[i] = orig[i];
            }
            falcon_rns_ntt(buf, logn, idx);
            falcon_rns_intt(buf, logn, idx);
            for (i = 0u; i < n; i++) {
                if (buf[i] != orig[i]) bad_rt++;
            }

            if (logn <= 7u) {
                for (i = 0u; i < n; i++) {
                    a[i] = (uint32_t)(xorshift64(&rng) % (uint64_t)p);
                    b[i] = (uint32_t)(xorshift64(&rng) % (uint64_t)p);
                    c_sb[i] = 0u;
                }
                for (i = 0u; i < n; i++) {
                    for (j = 0u; j < n; j++) {
                        uint32_t prod = mulmod31(a[i], b[j], p);
                        size_t t = i + j;
                        if (t < n) {
                            uint32_t s = c_sb[t] + prod;
                            c_sb[t] = (s >= p) ? (s - p) : s;
                        } else {
                            t -= n;
                            c_sb[t] = (c_sb[t] >= prod) ? (c_sb[t] - prod) : (c_sb[t] + p - prod);
                        }
                    }
                }
                memcpy(c_ntt, a, n * sizeof(uint32_t));
                falcon_rns_ntt(c_ntt, logn, idx);
                falcon_rns_ntt(b, logn, idx);
                for (i = 0u; i < n; i++) {
                    c_ntt[i] = mulmod31(c_ntt[i], b[i], p);
                }
                falcon_rns_intt(c_ntt, logn, idx);
                for (i = 0u; i < n; i++) {
                    if (c_ntt[i] != c_sb[i]) bad_prod++;
                }
            }
        }
        CHECK(bad_rt == 0, "RNS NTT/iNTT roundtrip exact for logn=1..10");
        CHECK(bad_prod == 0, "RNS NTT product matches schoolbook mod p for logn=1..7");
    }
}

static void test_needed_primes_and_crt(void)
{
    uint32_t inv_p[FALCON_RNS_MAX_PRIMES];
    uint32_t res[FALCON_RNS_MAX_PRIMES];
    uint32_t crt_sc[4u * FALCON_RNS_MAX_PRIMES + 16u];
    uint32_t ba[400], bd[400];
    falcon_bi a, d;
    size_t k, i;

    CHECK(falcon_rns_needed_primes(0u, 0u, 10u) == 2u, "needed_primes(0,0) has margin");
    CHECK(falcon_rns_needed_primes(6000u, 6000u, 10u) == 0u, "needed_primes overflows -> 0");
    k = falcon_rns_needed_primes(3200u, 3200u, 10u);
    CHECK(k > 200u && k <= FALCON_RNS_MAX_PRIMES, "needed_primes(3200,3200,10) in range");

    falcon_rns_precompute_invp(inv_p, FALCON_RNS_MAX_PRIMES);

    /* Zero */
    falcon_bi_init(&a, ba, 400u);
    falcon_bi_init(&d, bd, 400u);
    falcon_bi_from_i64(&a, 0);
    for (i = 0u; i < 4u; i++) res[i] = falcon_rns_bi_to_modp(&a, FALCON_RNS_PRIMES[i].p);
    CHECK(falcon_rns_crt_to_bi(&d, res, 4u, inv_p, crt_sc, sizeof(crt_sc) / sizeof(crt_sc[0])) == FALCON_OK &&
          falcon_bi_cmp(&d, &a) == 0, "CRT(0) == 0");

    /* Small negatives and positives */
    {
        static const int64_t VALS[6] = { 1, -1, 12289, -12289, 2147483647LL, -2147483647LL };
        for (i = 0u; i < 6u; i++) {
            size_t j;
            falcon_bi_from_i64(&a, VALS[i]);
            for (j = 0u; j < 4u; j++) res[j] = falcon_rns_bi_to_modp(&a, FALCON_RNS_PRIMES[j].p);
            CHECK(falcon_rns_crt_to_bi(&d, res, 4u, inv_p, crt_sc, sizeof(crt_sc) / sizeof(crt_sc[0])) == FALCON_OK &&
                  falcon_bi_cmp(&d, &a) == 0, "CRT small signed exact");
        }
    }

    /* 10,000-bit positive and negative vectors from Python */
    memcpy(ba, BV_A10K_LIMBS, BV_A10K_LEN * sizeof(uint32_t));
    a.len = BV_A10K_LEN;
    a.sign = BV_A10K_SIGN;
    k = falcon_rns_needed_primes(10000u, 0u, 0u);
    CHECK(k > 0u && k <= FALCON_RNS_MAX_PRIMES, "10k-bit fits in 384 RNS primes");
    for (i = 0u; i < k; i++) res[i] = falcon_rns_bi_to_modp(&a, FALCON_RNS_PRIMES[i].p);
    CHECK(falcon_rns_crt_to_bi(&d, res, k, inv_p, crt_sc, sizeof(crt_sc) / sizeof(crt_sc[0])) == FALCON_OK &&
          falcon_bi_cmp(&d, &a) == 0, "CRT 10,000-bit positive exact");

    falcon_bi_neg(&a);
    for (i = 0u; i < k; i++) res[i] = falcon_rns_bi_to_modp(&a, FALCON_RNS_PRIMES[i].p);
    CHECK(falcon_rns_crt_to_bi(&d, res, k, inv_p, crt_sc, sizeof(crt_sc) / sizeof(crt_sc[0])) == FALCON_OK &&
          falcon_bi_cmp(&d, &a) == 0, "CRT 10,000-bit negative exact");

    /* Undersized scratch / dst errors */
    CHECK(falcon_rns_crt_to_bi(&d, res, k, inv_p, crt_sc, 4u) == FALCON_ERR_SIZE,
          "CRT rejects tiny scratch");
    {
        uint32_t tiny[2];
        falcon_bi dt;
        falcon_bi_init(&dt, tiny, 2u);
        CHECK(falcon_rns_crt_to_bi(&dt, res, k, inv_p, crt_sc, sizeof(crt_sc) / sizeof(crt_sc[0])) == FALCON_ERR_SIZE,
              "CRT rejects tiny dst");
    }
}

static void test_rns_vs_schoolbook_oracle(void)
{
    static uint32_t rns_sc[64u * 384u + 16384u];
    static uint32_t sb_sc[64u * 64u * 16u];
    uint64_t rng = 0xCAFEBABE98765432ULL;
    unsigned logn;

    for (logn = 0u; logn <= 6u; logn++) {
        size_t n = (size_t)1u << logn;
        int trial, bad_mul = 0, bad_fn = 0;

        for (trial = 0; trial < 20; trial++) {
            uint32_t la[64][64], lb[64][64], lr[64][128], ls[64][128];
            falcon_bi a[64], b[64], c_rns[64], c_sb[64];
            size_t i, lbits_in = (trial < 10) ? 4u : 32u;

            for (i = 0u; i < n; i++) {
                falcon_bi_init(&a[i], la[i], 64u);
                falcon_bi_init(&b[i], lb[i], 64u);
                falcon_bi_init(&c_rns[i], lr[i], 128u);
                falcon_bi_init(&c_sb[i], ls[i], 128u);
            }
            if (trial == 0) {
                /* Extreme: all max positive */
                for (i = 0u; i < n; i++) {
                    size_t j;
                    for (j = 0u; j < 20u; j++) { la[i][j] = FALCON_BI_MASK; lb[i][j] = FALCON_BI_MASK; }
                    a[i].len = 20u; a[i].sign = 1;
                    b[i].len = 20u; b[i].sign = 1;
                }
            } else if (trial == 1) {
                /* Extreme: all max negative vs alternating */
                for (i = 0u; i < n; i++) {
                    size_t j;
                    for (j = 0u; j < 20u; j++) { la[i][j] = FALCON_BI_MASK; lb[i][j] = FALCON_BI_MASK; }
                    a[i].len = 20u; a[i].sign = -1;
                    b[i].len = 20u; b[i].sign = (i & 1u) ? -1 : 1;
                }
            } else if (trial == 2) {
                /* All zeros */
                for (i = 0u; i < n; i++) {
                    falcon_bi_zero(&a[i]);
                    falcon_bi_zero(&b[i]);
                }
            } else if (trial == 3) {
                /* Single nonzero high-degree term */
                for (i = 0u; i < n; i++) {
                    falcon_bi_zero(&a[i]);
                    falcon_bi_zero(&b[i]);
                }
                falcon_bi_from_i64(&a[n - 1u], -123456789LL);
                falcon_bi_from_i64(&b[n - 1u], 987654321LL);
            } else {
                for (i = 0u; i < n; i++) {
                    fill_rand_bi(&a[i], &rng, lbits_in, 1);
                    fill_rand_bi(&b[i], &rng, lbits_in, 1);
                }
            }

            if (falcon_rns_bipoly_mul_mod_phi(c_rns, a, b, logn, rns_sc,
                                              sizeof(rns_sc) / sizeof(rns_sc[0])) != FALCON_OK ||
                oracle_mul_mod_phi(c_sb, a, b, logn, sb_sc,
                                   sizeof(sb_sc) / sizeof(sb_sc[0])) != FALCON_OK) {
                bad_mul++;
                break;
            }
            for (i = 0u; i < n; i++) {
                if (falcon_bi_cmp(&c_rns[i], &c_sb[i]) != 0) {
                    fprintf(stderr, "RNS mul mismatch logn=%u trial=%d coeff=%u\n",
                            logn, trial, (unsigned)i);
                    bad_mul++;
                    break;
                }
            }

            if (logn >= 1u) {
                size_t hn = n >> 1u;
                if (falcon_rns_bipoly_field_norm(c_rns, a, logn, rns_sc,
                                                 sizeof(rns_sc) / sizeof(rns_sc[0])) != FALCON_OK ||
                    oracle_field_norm(c_sb, a, logn, sb_sc,
                                      sizeof(sb_sc) / sizeof(sb_sc[0])) != FALCON_OK) {
                    bad_fn++;
                    break;
                }
                for (i = 0u; i < hn; i++) {
                    if (falcon_bi_cmp(&c_rns[i], &c_sb[i]) != 0) {
                        fprintf(stderr, "RNS field_norm mismatch logn=%u trial=%d coeff=%u\n",
                                logn, trial, (unsigned)i);
                        bad_fn++;
                        break;
                    }
                }
            }
        }
        CHECK(bad_mul == 0, "RNS mul matches schoolbook oracle (random + extreme)");
        if (logn >= 1u) {
            CHECK(bad_fn == 0, "RNS field_norm matches schoolbook oracle (random + extreme)");
        }
    }

    /* Error paths: tiny scratch, logn=0 field_norm, overflow > max primes */
    {
        uint32_t la[2][200], lb[2][200], lc[2][400], sc_tiny[4];
        falcon_bi a[2], b[2], c[2];
        size_t i;
        for (i = 0u; i < 2u; i++) {
            falcon_bi_init(&a[i], la[i], 200u); falcon_bi_from_i64(&a[i], 5);
            falcon_bi_init(&b[i], lb[i], 200u); falcon_bi_from_i64(&b[i], 7);
            falcon_bi_init(&c[i], lc[i], 400u);
        }
        CHECK(falcon_rns_bipoly_mul_mod_phi(c, a, b, 1u, sc_tiny, 4u) == FALCON_ERR_SIZE,
              "RNS mul rejects tiny scratch");
        CHECK(falcon_rns_bipoly_field_norm(c, a, 1u, sc_tiny, 4u) == FALCON_ERR_SIZE,
              "RNS field_norm rejects tiny scratch");
        CHECK(falcon_rns_bipoly_field_norm(c, a, 0u, rns_sc, sizeof(rns_sc) / sizeof(rns_sc[0])) == FALCON_ERR_BADARG,
              "RNS field_norm rejects logn=0");
        /* Exceed 384 primes (~11,520 bits): 200 limbs * 31 = 6200 bits each -> 12400 bits sum */
        for (i = 0u; i < 200u; i++) { la[0][i] = FALCON_BI_MASK; lb[0][i] = FALCON_BI_MASK; }
        a[0].len = 200u; a[0].sign = 1;
        b[0].len = 200u; b[0].sign = 1;
        CHECK(falcon_rns_bipoly_mul_mod_phi(c, a, b, 1u, rns_sc, sizeof(rns_sc) / sizeof(rns_sc[0])) == FALCON_ERR_SIZE,
              "RNS mul rejects operand overflow > max primes");
        CHECK(falcon_rns_bipoly_field_norm(c, a, 1u, rns_sc, sizeof(rns_sc) / sizeof(rns_sc[0])) == FALCON_ERR_SIZE,
              "RNS field_norm rejects operand overflow > max primes");

        /* Undersized dst (cap=1 when true product/field_norm needs >=2 limbs) -> ERR_SIZE */
        {
            uint32_t tiny_c[2][1];
            falcon_bi ct[2];
            la[0][0] = FALCON_BI_MASK; a[0].len = 1u; a[0].sign = 1;
            lb[0][0] = FALCON_BI_MASK; b[0].len = 1u; b[0].sign = 1;
            falcon_bi_init(&ct[0], tiny_c[0], 1u);
            falcon_bi_init(&ct[1], tiny_c[1], 1u);
            CHECK(falcon_rns_bipoly_mul_mod_phi(ct, a, b, 1u, rns_sc, sizeof(rns_sc) / sizeof(rns_sc[0])) == FALCON_ERR_SIZE,
                  "RNS mul rejects undersized dst");
            CHECK(falcon_rns_bipoly_field_norm(ct, a, 1u, rns_sc, sizeof(rns_sc) / sizeof(rns_sc[0])) == FALCON_ERR_SIZE,
                  "RNS field_norm rejects undersized dst");
        }
    }
}

static void test_rns_vs_oracle_high_degrees(void)
{
    static uint32_t la[1024][8], lb[1024][8], lr[1024][20], ls[1024][20];
    static falcon_bi a[1024], b[1024], c_rns[1024], c_sb[1024];
    static uint32_t rns_sc[1024u * 32u + 8192u];
    static uint32_t sb_sc[2048u * 24u];
    uint64_t rng = 0xD15EA5E01234ABCDULL;
    unsigned logn;

    for (logn = 7u; logn <= 10u; logn++) {
        size_t n = (size_t)1u << logn;
        size_t hn = n >> 1u;
        int trial, trials = (logn == 10u) ? 3 : 4;
        int bad_mul = 0, bad_fn = 0;

        for (trial = 0; trial < trials; trial++) {
            size_t i, j;
            for (i = 0u; i < n; i++) {
                falcon_bi_init(&a[i], la[i], 8u);
                falcon_bi_init(&b[i], lb[i], 8u);
                falcon_bi_init(&c_rns[i], lr[i], 20u);
                falcon_bi_init(&c_sb[i], ls[i], 20u);
            }
            if (trial == 0) {
                /* Extreme: all max positive 4-limb (124-bit) coefficients */
                for (i = 0u; i < n; i++) {
                    for (j = 0u; j < 4u; j++) { la[i][j] = FALCON_BI_MASK; lb[i][j] = FALCON_BI_MASK; }
                    a[i].len = 4u; a[i].sign = 1;
                    b[i].len = 4u; b[i].sign = 1;
                }
            } else if (trial == 1) {
                /* Extreme: max negative vs alternating signs */
                for (i = 0u; i < n; i++) {
                    for (j = 0u; j < 4u; j++) { la[i][j] = FALCON_BI_MASK; lb[i][j] = FALCON_BI_MASK; }
                    a[i].len = 4u; a[i].sign = -1;
                    b[i].len = 4u; b[i].sign = (i & 1u) ? -1 : 1;
                }
            } else {
                /* Random 4..6 limb signed coefficients */
                for (i = 0u; i < n; i++) {
                    fill_rand_bi(&a[i], &rng, 6u, 1);
                    fill_rand_bi(&b[i], &rng, 6u, 1);
                }
            }

            if (falcon_rns_bipoly_mul_mod_phi(c_rns, a, b, logn, rns_sc,
                                              sizeof(rns_sc) / sizeof(rns_sc[0])) != FALCON_OK ||
                oracle_mul_mod_phi(c_sb, a, b, logn, sb_sc,
                                   sizeof(sb_sc) / sizeof(sb_sc[0])) != FALCON_OK) {
                bad_mul++;
                break;
            }
            for (i = 0u; i < n; i++) {
                if (falcon_bi_cmp(&c_rns[i], &c_sb[i]) != 0) {
                    fprintf(stderr, "High-deg RNS mul mismatch logn=%u trial=%d i=%u\n",
                            logn, trial, (unsigned)i);
                    bad_mul++;
                    break;
                }
            }
            if (falcon_rns_bipoly_field_norm(c_rns, a, logn, rns_sc,
                                             sizeof(rns_sc) / sizeof(rns_sc[0])) != FALCON_OK ||
                oracle_field_norm(c_sb, a, logn, sb_sc,
                                  sizeof(sb_sc) / sizeof(sb_sc[0])) != FALCON_OK) {
                bad_fn++;
                break;
            }
            for (i = 0u; i < hn; i++) {
                if (falcon_bi_cmp(&c_rns[i], &c_sb[i]) != 0) {
                    fprintf(stderr, "High-deg RNS field_norm mismatch logn=%u trial=%d i=%u\n",
                            logn, trial, (unsigned)i);
                    bad_fn++;
                    break;
                }
            }
        }
        CHECK(bad_mul == 0, "RNS mul matches oracle at high logn (7..10)");
        CHECK(bad_fn == 0, "RNS field_norm matches oracle at high logn (7..10)");
    }
}

int main(void)
{
    test_verify_all_primes();
    test_rns_scalar_and_ntt();
    test_needed_primes_and_crt();
    test_rns_vs_schoolbook_oracle();
    test_rns_vs_oracle_high_degrees();

    printf("test_rns: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
