#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "falcon_internal.h"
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

static void bi_load(falcon_bi *a, uint32_t *buf, size_t cap,
                    int8_t sign, const uint32_t *limbs, size_t len)
{
    falcon_bi_init(a, buf, cap);
    if (len > 0u) {
        memcpy(buf, limbs, len * sizeof(uint32_t));
    }
    a->len = len;
    a->sign = sign;
}

static int bi_eq_vec(const falcon_bi *a, int8_t sign, const uint32_t *limbs, size_t len)
{
    if (a->sign != sign || a->len != len) {
        return 0;
    }
    if (len == 0u) {
        return 1;
    }
    return memcmp(a->limbs, limbs, len * sizeof(uint32_t)) == 0;
}

/*
 * Test-only schoolbook bigint polynomial oracle (mod x^n + 1) and field norm
 * (eq. 3.25: f0^2 - x * f1^2). Kept in tests/ per Phase 5a design.
 */
static int oracle_bipoly_mul_mod_phi(falcon_bi *dst, const falcon_bi *a,
                                     const falcon_bi *b, unsigned logn,
                                     uint32_t *sc, size_t sc_cap)
{
    size_t n = (size_t)1u << logn;
    size_t i, j;
    falcon_bi prod;
    if (sc_cap < dst[0].cap) {
        return FALCON_ERR_SIZE;
    }
    falcon_bi_init(&prod, sc, sc_cap);
    for (i = 0u; i < n; i++) {
        falcon_bi_zero(&dst[i]);
    }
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

static int oracle_bipoly_field_norm(falcon_bi *dst, const falcon_bi *f,
                                    unsigned logn, uint32_t *sc, size_t sc_cap)
{
    size_t hn = (size_t)1u << (logn - 1u);
    size_t lcap = dst[0].cap;
    size_t need = 4u * hn * lcap + lcap;
    falcon_bi f0[64], f1[64], sq0[64], sq1[64];
    size_t i;

    if (hn > 64u || sc_cap < need) {
        return FALCON_ERR_SIZE;
    }
    for (i = 0u; i < hn; i++) {
        falcon_bi_init(&f0[i], sc + i * lcap, lcap);
        falcon_bi_init(&f1[i], sc + (hn + i) * lcap, lcap);
        falcon_bi_init(&sq0[i], sc + (2u * hn + i) * lcap, lcap);
        falcon_bi_init(&sq1[i], sc + (3u * hn + i) * lcap, lcap);
        (void)falcon_bi_copy(&f0[i], &f[2u * i]);
        (void)falcon_bi_copy(&f1[i], &f[2u * i + 1u]);
    }
    if (oracle_bipoly_mul_mod_phi(sq0, f0, f0, logn - 1u, sc + 4u * hn * lcap, lcap) != FALCON_OK) {
        return FALCON_ERR_SIZE;
    }
    if (oracle_bipoly_mul_mod_phi(sq1, f1, f1, logn - 1u, sc + 4u * hn * lcap, lcap) != FALCON_OK) {
        return FALCON_ERR_SIZE;
    }
    /* N(f) = f0^2 - x * f1^2 mod (x^hn + 1): (x*sq1)[0] = -sq1[hn-1], (x*sq1)[i] = sq1[i-1] */
    if (falcon_bi_add(&dst[0], &sq0[0], &sq1[hn - 1u]) != FALCON_OK) {
        return FALCON_ERR_SIZE;
    }
    for (i = 1u; i < hn; i++) {
        if (falcon_bi_sub(&dst[i], &sq0[i], &sq1[i - 1u]) != FALCON_OK) {
            return FALCON_ERR_SIZE;
        }
    }
    return FALCON_OK;
}

static void init_fixed_prng(falcon_prng *p, const char *label)
{
    falcon_shake256_ctx sc;
    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)label, strlen(label));
    falcon_shake256_flip(&sc);
    falcon_prng_seed(p, &sc);
}

static void test_bi_basic_and_add_sub(void)
{
    uint32_t ba[400], bb[400], br[400];
    falcon_bi a, b, r;

    falcon_bi_init(&a, ba, 400u);
    falcon_bi_init(&b, bb, 400u);
    falcon_bi_init(&r, br, 400u);

    falcon_bi_from_i64(&a, 0);
    CHECK(a.sign == 0 && a.len == 0u && falcon_bi_bitlen(&a) == 0u, "bi zero");
    falcon_bi_neg(&a);
    CHECK(a.sign == 0, "neg(0) stays 0");

    falcon_bi_from_i64(&a, -42);
    CHECK(a.sign == -1 && a.limbs[0] == 42u && falcon_bi_bitlen(&a) == 6u, "bi -42");
    falcon_bi_neg(&a);
    CHECK(a.sign == 1 && falcon_bi_cmp_abs(&a, &a) == 0, "bi neg flip");

    falcon_bi_from_i64(&b, 100);
    CHECK(falcon_bi_cmp(&a, &b) < 0, "42 < 100");
    falcon_bi_neg(&b);
    CHECK(falcon_bi_cmp(&a, &b) > 0, "42 > -100");
    CHECK(falcon_bi_cmp(&b, &a) < 0, "-100 < 42");
    CHECK(falcon_bi_cmp(&b, &b) == 0, "-100 == -100");

    /* All sign combinations of add/sub */
    falcon_bi_from_i64(&a, 1234567890123LL);
    falcon_bi_from_i64(&b, -9876543210123LL);
    CHECK(falcon_bi_add(&r, &a, &b) == FALCON_OK, "add +/-");
    falcon_bi_from_i64(&b, -8641975320000LL);
    CHECK(falcon_bi_cmp(&r, &b) == 0, "add +/- exact");

    falcon_bi_from_i64(&a, 1234567890123LL);
    falcon_bi_from_i64(&b, -9876543210123LL);
    CHECK(falcon_bi_sub(&r, &a, &b) == FALCON_OK, "sub +/-");
    falcon_bi_from_i64(&b, 11111111100246LL);
    CHECK(falcon_bi_cmp(&r, &b) == 0, "sub +/- exact");

    /* Cancel to zero */
    falcon_bi_from_i64(&a, 0x7FFFFFFFLL);
    CHECK(falcon_bi_sub(&r, &a, &a) == FALCON_OK && r.sign == 0 && r.len == 0u, "a - a == 0");
    /* Copy and zero edge */
    falcon_bi_copy(&r, &a);
    CHECK(falcon_bi_cmp(&r, &a) == 0, "copy matches");
    CHECK(falcon_bi_add(&r, &a, &a) == FALCON_OK, "self-aliased add");

    /* 10,000-bit Python vectors */
    bi_load(&a, ba, 400u, BV_A10K_SIGN, BV_A10K_LIMBS, BV_A10K_LEN);
    bi_load(&b, bb, 400u, BV_B10K_SIGN, BV_B10K_LIMBS, BV_B10K_LEN);
    CHECK(falcon_bi_bitlen(&a) == 10000u, "10,000-bit bitlen");
    CHECK(falcon_bi_add(&r, &a, &b) == FALCON_OK, "10k-bit add");
    CHECK(bi_eq_vec(&r, BV_SUM10K_SIGN, BV_SUM10K_LIMBS, BV_SUM10K_LEN), "10k-bit add matches Python");
    CHECK(falcon_bi_sub(&r, &a, &b) == FALCON_OK, "10k-bit sub");
    CHECK(bi_eq_vec(&r, BV_DIFF10K_SIGN, BV_DIFF10K_LIMBS, BV_DIFF10K_LEN), "10k-bit sub matches Python");
    CHECK(falcon_bi_sub(&r, &b, &a) == FALCON_OK, "10k-bit reverse sub");
    falcon_bi_neg(&r);
    CHECK(bi_eq_vec(&r, BV_DIFF10K_SIGN, BV_DIFF10K_LIMBS, BV_DIFF10K_LEN), "-(b-a) == a-b");

    /* Limb-boundary carry propagation: (2^31)^10 - 1 + 1 == (2^31)^10 */
    bi_load(&a, ba, 400u, BV_CARRY_A_SIGN, BV_CARRY_A_LIMBS, BV_CARRY_A_LEN);
    falcon_bi_from_i64(&b, 1);
    CHECK(falcon_bi_add(&r, &a, &b) == FALCON_OK, "carry add");
    CHECK(bi_eq_vec(&r, BV_CARRY_RES_SIGN, BV_CARRY_RES_LIMBS, BV_CARRY_RES_LEN), "10-limb carry matches Python");
    CHECK(falcon_bi_sub(&r, &r, &b) == FALCON_OK, "borrow sub");
    CHECK(bi_eq_vec(&r, BV_CARRY_A_SIGN, BV_CARRY_A_LIMBS, BV_CARRY_A_LEN), "10-limb borrow matches Python");

    /* Overflow capacity error */
    {
        uint32_t small[1];
        falcon_bi s;
        falcon_bi_init(&s, small, 1u);
        CHECK(falcon_bi_copy(&s, &a) == FALCON_ERR_SIZE, "copy rejects undersized dst");
        CHECK(falcon_bi_add(&s, &a, &b) == FALCON_ERR_SIZE, "add rejects undersized dst");
    }
}

static void test_bi_mul_and_shifts(void)
{
    uint32_t ba[400], bb[400], br[400];
    falcon_bi a, b, r;

    falcon_bi_init(&r, br, 400u);

    /* 5,000 x 5,000 -> 10,000-bit signed product vs Python */
    bi_load(&a, ba, 400u, BV_M1_SIGN, BV_M1_LIMBS, BV_M1_LEN);
    bi_load(&b, bb, 400u, BV_M2_SIGN, BV_M2_LIMBS, BV_M2_LEN);
    CHECK(falcon_bi_mul(&r, &a, &b) == FALCON_OK, "10k-bit mul");
    CHECK(bi_eq_vec(&r, BV_PROD10K_SIGN, BV_PROD10K_LIMBS, BV_PROD10K_LEN), "10k-bit mul matches Python");

    /* mul_small including 0 and carry */
    falcon_bi_from_i64(&a, 0x7FFFFFFFLL);
    CHECK(falcon_bi_mul_small(&r, &a, 0u) == FALCON_OK && r.sign == 0, "mul_small by 0");
    CHECK(falcon_bi_mul_small(&r, &a, 12289u) == FALCON_OK, "mul_small by q");
    falcon_bi_from_i64(&b, (int64_t)0x7FFFFFFFLL * 12289LL);
    CHECK(falcon_bi_cmp(&r, &b) == 0, "mul_small by q exact");
    falcon_bi_from_i64(&b, 0);
    CHECK(falcon_bi_mul(&r, &a, &b) == FALCON_OK && r.sign == 0, "mul by 0");

    /* Shifts by 0, 31, 62, 47 */
    bi_load(&a, ba, 400u, BV_SH_A_SIGN, BV_SH_A_LIMBS, BV_SH_A_LEN);
    CHECK(falcon_bi_lshift(&r, &a, 0u) == FALCON_OK && falcon_bi_cmp(&r, &a) == 0, "lshift 0");
    CHECK(falcon_bi_lshift(&r, &a, 31u) == FALCON_OK &&
          bi_eq_vec(&r, BV_SH_L31_SIGN, BV_SH_L31_LIMBS, BV_SH_L31_LEN), "lshift 31");
    CHECK(falcon_bi_lshift(&r, &a, 62u) == FALCON_OK &&
          bi_eq_vec(&r, BV_SH_L62_SIGN, BV_SH_L62_LIMBS, BV_SH_L62_LEN), "lshift 62");
    CHECK(falcon_bi_lshift(&r, &a, 47u) == FALCON_OK &&
          bi_eq_vec(&r, BV_SH_L47_SIGN, BV_SH_L47_LIMBS, BV_SH_L47_LEN), "lshift 47");

    falcon_bi_rshift(&r, &a, 0u);
    CHECK(falcon_bi_cmp(&r, &a) == 0, "rshift 0");
    falcon_bi_rshift(&r, &a, 31u);
    CHECK(bi_eq_vec(&r, BV_SH_R31_SIGN, BV_SH_R31_LIMBS, BV_SH_R31_LEN), "rshift 31");
    falcon_bi_rshift(&r, &a, 47u);
    CHECK(bi_eq_vec(&r, BV_SH_R47_SIGN, BV_SH_R47_LIMBS, BV_SH_R47_LEN), "rshift 47");
    falcon_bi_rshift(&r, &a, 500u);
    CHECK(r.sign == 0 && r.len == 0u, "rshift past len gives 0");
}

static void check_bezout(const falcon_bi *f, const falcon_bi *h, int exp_coprime)
{
    uint32_t bg[200], bu[200], bv[200], bt1[200], bt2[200], bsc[2000];
    falcon_bi g, u, v, t1, t2;
    int rc;

    falcon_bi_init(&g, bg, 200u);
    falcon_bi_init(&u, bu, 200u);
    falcon_bi_init(&v, bv, 200u);
    falcon_bi_init(&t1, bt1, 200u);
    falcon_bi_init(&t2, bt2, 200u);

    rc = falcon_bi_binary_gcd(&g, &u, &v, f, h, bsc, 2000u);
    if (!exp_coprime) {
        CHECK(rc != FALCON_OK || (g.len > 0u && !(g.len == 1u && g.limbs[0] == 1u)),
              "binary_gcd detects non-coprime pair");
        return;
    }
    CHECK(rc == FALCON_OK, "binary_gcd succeeds on coprime pair");
    CHECK(g.sign == 1 && g.len == 1u && g.limbs[0] == 1u, "gcd == 1");
    CHECK(falcon_bi_mul(&t1, &u, f) == FALCON_OK, "bezout u*f");
    CHECK(falcon_bi_mul(&t2, &v, h) == FALCON_OK, "bezout v*h");
    CHECK(falcon_bi_sub(&t1, &t1, &t2) == FALCON_OK, "bezout u*f - v*h");
    CHECK(falcon_bi_cmp(&t1, &g) == 0, "bezout u*f - v*h == 1");
}

static void test_bi_binary_gcd_and_to_double(void)
{
    uint32_t bf[200], bh[200], ba[400];
    falcon_bi f, h, a;
    int e = 0;
    double d;

    falcon_bi_init(&f, bf, 200u);
    falcon_bi_init(&h, bh, 200u);

    /* Small coprime cases with signs */
    falcon_bi_from_i64(&f, 17); falcon_bi_from_i64(&h, 13); check_bezout(&f, &h, 1);
    falcon_bi_from_i64(&f, -17); falcon_bi_from_i64(&h, 13); check_bezout(&f, &h, 1);
    falcon_bi_from_i64(&f, 17); falcon_bi_from_i64(&h, -13); check_bezout(&f, &h, 1);
    falcon_bi_from_i64(&f, -35); falcon_bi_from_i64(&h, -19); check_bezout(&f, &h, 1);
    falcon_bi_from_i64(&f, 1); falcon_bi_from_i64(&h, 99); check_bezout(&f, &h, 1);

    /* Non-coprime cases including gcd = q and even */
    falcon_bi_from_i64(&f, 21); falcon_bi_from_i64(&h, 15); check_bezout(&f, &h, 0);
    falcon_bi_from_i64(&f, 12289 * 3); falcon_bi_from_i64(&h, 12289 * 5); check_bezout(&f, &h, 0);
    falcon_bi_from_i64(&f, 0); falcon_bi_from_i64(&h, 5); check_bezout(&f, &h, 0);
    falcon_bi_from_i64(&f, 14); falcon_bi_from_i64(&h, 22); check_bezout(&f, &h, 0);

    /* 1024-bit odd coprime pair from Python */
    bi_load(&f, bf, 200u, BV_GCD_F_SIGN, BV_GCD_F_LIMBS, BV_GCD_F_LEN);
    bi_load(&h, bh, 200u, BV_GCD_G_SIGN, BV_GCD_G_LIMBS, BV_GCD_G_LEN);
    check_bezout(&f, &h, 1);

    /* bi_to_double tests (zero, small, negative, 10,000-bit) */
    falcon_bi_init(&a, ba, 400u);
    falcon_bi_from_i64(&a, 0);
    d = falcon_bi_to_double(&a, &e);
    CHECK(d == 0.0 && e == 0, "to_double(0)");

    falcon_bi_from_i64(&a, -42);
    d = falcon_bi_to_double(&a, &e);
    CHECK(fabs(ldexp(d, e) - (-42.0)) == 0.0, "to_double(-42) exact");

    bi_load(&a, ba, 400u, BV_A10K_SIGN, BV_A10K_LIMBS, BV_A10K_LEN);
    d = falcon_bi_to_double(&a, &e);
    CHECK(fabs(d) >= 0.5 && fabs(d) < 1.0 && e == 10000, "to_double(10k-bit) normalized exponent");
}

static void test_bipoly_field_norm_oracle(void)
{
    /* Verify N(f)(x^2) = f(x) * f(-x) mod (x^n + 1) using schoolbook oracle */
    uint32_t pool[8 * 16 * 16];
    falcon_bi f[8], nf[4], nf_x2[8], fneg[8], prod[8];
    size_t i, lcap = 8u, off = 0u;
    int bad = 0;

    for (i = 0u; i < 8u; i++) { falcon_bi_init(&f[i], pool + off, lcap); off += lcap; }
    for (i = 0u; i < 4u; i++) { falcon_bi_init(&nf[i], pool + off, lcap); off += lcap; }
    for (i = 0u; i < 8u; i++) { falcon_bi_init(&nf_x2[i], pool + off, lcap); off += lcap; }
    for (i = 0u; i < 8u; i++) { falcon_bi_init(&fneg[i], pool + off, lcap); off += lcap; }
    for (i = 0u; i < 8u; i++) { falcon_bi_init(&prod[i], pool + off, lcap); off += lcap; }

    for (i = 0u; i < 8u; i++) {
        int64_t v = (int64_t)((i * 7u) % 11u) - 5;
        falcon_bi_from_i64(&f[i], v);
        falcon_bi_from_i64(&fneg[i], (i & 1u) ? -v : v);
    }
    CHECK(oracle_bipoly_field_norm(nf, f, 3u, pool + off, (sizeof(pool) / sizeof(pool[0])) - off) == FALCON_OK,
          "oracle field_norm ok");
    CHECK(oracle_bipoly_mul_mod_phi(prod, f, fneg, 3u, pool + off, (sizeof(pool) / sizeof(pool[0])) - off) == FALCON_OK,
          "oracle mul f(x)*f(-x) ok");
    for (i = 0u; i < 4u; i++) {
        falcon_bi_copy(&nf_x2[2u * i], &nf[i]);
        falcon_bi_zero(&nf_x2[2u * i + 1u]);
    }
    for (i = 0u; i < 8u; i++) {
        if (falcon_bi_cmp(&nf_x2[i], &prod[i]) != 0) bad++;
    }
    CHECK(bad == 0, "N(f)(x^2) == f(x) * f(-x) exact");
}

static void test_keygen_filters_and_failures(void)
{
    int8_t f[64], g[64], F[64], G[64];
    double ftmp[256];
    uint16_t ztmp[320], h[64];
    int64_t eqtmp[256];
    uint8_t scratch[131072];

    /* 1. Even resultant rejected */
    memset(f, 0, sizeof(f));
    memset(g, 0, sizeof(g));
    f[0] = 2; g[0] = 1;
    CHECK(falcon_keygen_check_res_odd(f, g, 3u) == 0, "even resultant f rejected");
    f[0] = 1; g[0] = 2;
    CHECK(falcon_keygen_check_res_odd(f, g, 3u) == 0, "even resultant g rejected");
    f[0] = 1; g[0] = 1;
    CHECK(falcon_keygen_check_res_odd(f, g, 3u) == 1, "odd resultants accepted");

    /* 2. Cheap sqnorm bound ||(g,-f)||^2 <= 16822 */
    memset(f, 0, sizeof(f));
    memset(g, 0, sizeof(g));
    f[0] = 127; g[0] = 27; /* 127^2 + 27^2 = 16129 + 729 = 16858 > 16822 */
    CHECK(falcon_keygen_check_fg_sqnorm(f, g, 3u) == 0, "sqnorm > 16822 rejected");
    f[0] = 127; g[0] = 26; /* 16129 + 676 = 16805 <= 16822 */
    CHECK(falcon_keygen_check_fg_sqnorm(f, g, 3u) == 1, "sqnorm <= 16822 accepted");

    /* 3. Gram-Schmidt norm check rejects ill-conditioned (f, g) */
    memset(f, 0, sizeof(f));
    memset(g, 0, sizeof(g));
    f[0] = 1; g[0] = 0; /* orthogonalized norm = q^2 = 12289^2 >> 16822.4121 */
    CHECK(falcon_keygen_check_gs_norm(f, g, 3u, ftmp) == 0, "high GS norm rejected");

    /* 4. Non-invertible f rejected by compute_h */
    {
        int8_t bad4[4] = { -79, 117, 0, 0 };
        int8_t g4[4] = { 1, 0, 0, 0 };
        uint16_t h4[4];
        CHECK(falcon_keygen_compute_h(h4, bad4, g4, 2u, ztmp) != FALCON_OK,
              "compute_h rejects non-invertible f");
        CHECK(falcon_keygen_complete_G(G, bad4, g4, g4, 2u, ztmp) != FALCON_OK,
              "complete_G rejects non-invertible f");
    }

    /* 5. NTRUSolve rejects gcd != 1 (f = 3, g = 9 -> Res = 3^n, gcd = 3^n) */
    memset(f, 0, sizeof(f));
    memset(g, 0, sizeof(g));
    f[0] = 3; g[0] = 9;
    {
        static uint64_t sc3[FALCON_KEYGEN_TMP_SIZE(3u) / 8u];
        CHECK(falcon_keygen_ntrusolve(F, G, f, g, 3u, sc3, sizeof(sc3)) != FALCON_OK,
              "NTRUSolve rejects gcd != 1");
    }
    (void)scratch;

    /* 6. fg_range rejects forbidden -128 and out-of-range for degree 512 */
    memset(f, 0, sizeof(f));
    memset(g, 0, sizeof(g));
    memset(F, 0, sizeof(F));
    memset(G, 0, sizeof(G));
    f[0] = -128;
    CHECK(falcon_keygen_check_fg_range(f, g, F, G, 3u) == 0, "fg_range rejects -128");
    {
        int8_t f512[512], g512[512], F512[512], G512[512];
        memset(f512, 0, sizeof(f512));
        memset(g512, 0, sizeof(g512));
        memset(F512, 0, sizeof(F512));
        memset(G512, 0, sizeof(G512));
        f512[0] = 32; /* max_fg_bits(9) = 6 -> allowed [-31, 31] */
        CHECK(falcon_keygen_check_fg_range(f512, g512, F512, G512, 9u) == 0,
              "fg_range rejects 32 at n=512");
        f512[0] = 31;
        CHECK(falcon_keygen_check_fg_range(f512, g512, F512, G512, 9u) == 1,
              "fg_range accepts 31 at n=512");
        F512[0] = -128;
        CHECK(falcon_keygen_check_fg_range(f512, g512, F512, G512, 9u) == 0,
              "fg_range rejects F=-128 at n=512");
        F512[0] = 0;
        G512[0] = -128;
        CHECK(falcon_keygen_check_fg_range(f512, g512, F512, G512, 9u) == 0,
              "fg_range rejects G=-128 at n=512");
    }
    CHECK(falcon_max_fg_bits(10u) == 5u && falcon_max_fg_bits(9u) == 6u &&
          falcon_max_fg_bits(7u) == 7u && falcon_max_fg_bits(5u) == 8u, "max_fg_bits table");

    /* 7. NTRU eq check detects bad F, G */
    f[0] = 1; g[0] = 0; F[0] = 0; G[0] = 1;
    CHECK(falcon_keygen_check_ntru_eq(f, g, F, G, 3u, eqtmp) == 0, "check_ntru_eq rejects fG-gF=1");
    (void)h;
}

static void test_to_double_vectors(void)
{
    size_t i;
    int bad = 0;

    for (i = 0u; i < BV_TD_COUNT; i++) {
        const bv_to_double_case *tc = &BV_TD_CASES[i];
        falcon_bi a;
        uint32_t buf[324];
        double d;
        int e = -999;

        bi_load(&a, buf, 324u, tc->sign, tc->limbs, tc->len);
        d = falcon_bi_to_double(&a, &e);
        if (d != tc->exp_m || e != tc->exp_e) {
            fprintf(stderr, "to_double[%s]: got (%.17g, %d) exp (%.17g, %d)\n",
                    tc->label, d, e, tc->exp_m, tc->exp_e);
            bad++;
        }
    }
    CHECK(bad == 0, "all 21 Python to_double vectors match bit-for-bit");
}

static int check_inter_case(const char *label, unsigned logn,
                            const int64_t *ff, const int64_t *gg,
                            const int64_t *exp_nf, const int64_t *exp_ng,
                            const int64_t *exp_Fp, const int64_t *exp_Gp,
                            const int64_t *exp_lF, const int64_t *exp_lG,
                            const int64_t *exp_rF, const int64_t *exp_rG)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t lcap = 4u, i, off = 0u;
    uint32_t pool[16u * 16u * 16u];
    double ftmp[6u * 16u];
    falcon_bi f[16], g[16], nf[8], ng[8], Fp[8], Gp[8], lift[16], alt[16], lF[16], lG[16];
    int ok = 1;

    for (i = 0u; i < n; i++) {
        falcon_bi_init(&f[i],    pool + off, lcap); off += lcap; falcon_bi_from_i64(&f[i], ff[i]);
        falcon_bi_init(&g[i],    pool + off, lcap); off += lcap; falcon_bi_from_i64(&g[i], gg[i]);
        falcon_bi_init(&lift[i], pool + off, lcap); off += lcap;
        falcon_bi_init(&alt[i],  pool + off, lcap); off += lcap;
        falcon_bi_init(&lF[i],   pool + off, lcap); off += lcap;
        falcon_bi_init(&lG[i],   pool + off, lcap); off += lcap;
    }
    for (i = 0u; i < hn; i++) {
        falcon_bi_init(&nf[i], pool + off, lcap); off += lcap;
        falcon_bi_init(&ng[i], pool + off, lcap); off += lcap;
        falcon_bi_init(&Fp[i], pool + off, lcap); off += lcap; falcon_bi_from_i64(&Fp[i], exp_Fp[i]);
        falcon_bi_init(&Gp[i], pool + off, lcap); off += lcap; falcon_bi_from_i64(&Gp[i], exp_Gp[i]);
    }
    if (oracle_bipoly_field_norm(nf, f, logn, pool + off, 4096u - off) != FALCON_OK ||
        oracle_bipoly_field_norm(ng, g, logn, pool + off, 4096u - off) != FALCON_OK) {
        return 0;
    }
    for (i = 0u; i < hn; i++) {
        falcon_bi e1, e2; uint32_t b1[4], b2[4];
        falcon_bi_init(&e1, b1, 4u); falcon_bi_from_i64(&e1, exp_nf[i]);
        falcon_bi_init(&e2, b2, 4u); falcon_bi_from_i64(&e2, exp_ng[i]);
        if (falcon_bi_cmp(&nf[i], &e1) != 0 || falcon_bi_cmp(&ng[i], &e2) != 0) {
            fprintf(stderr, "%s: field_norm mismatch at %u\n", label, (unsigned)i);
            ok = 0;
        }
    }
    /* Lift F'(x^2)*g(-x) and G'(x^2)*f(-x) */
    for (i = 0u; i < hn; i++) {
        (void)falcon_bi_copy(&lift[2u * i], &Fp[i]);
        falcon_bi_zero(&lift[2u * i + 1u]);
    }
    for (i = 0u; i < n; i++) {
        (void)falcon_bi_copy(&alt[i], &g[i]);
        if (i & 1u) falcon_bi_neg(&alt[i]);
    }
    if (oracle_bipoly_mul_mod_phi(lF, lift, alt, logn, pool + off, 4096u - off) != FALCON_OK) {
        return 0;
    }
    for (i = 0u; i < hn; i++) {
        (void)falcon_bi_copy(&lift[2u * i], &Gp[i]);
        falcon_bi_zero(&lift[2u * i + 1u]);
    }
    for (i = 0u; i < n; i++) {
        (void)falcon_bi_copy(&alt[i], &f[i]);
        if (i & 1u) falcon_bi_neg(&alt[i]);
    }
    if (oracle_bipoly_mul_mod_phi(lG, lift, alt, logn, pool + off, 4096u - off) != FALCON_OK) {
        return 0;
    }
    for (i = 0u; i < n; i++) {
        falcon_bi e1, e2; uint32_t b1[4], b2[4];
        falcon_bi_init(&e1, b1, 4u); falcon_bi_from_i64(&e1, exp_lF[i]);
        falcon_bi_init(&e2, b2, 4u); falcon_bi_from_i64(&e2, exp_lG[i]);
        if (falcon_bi_cmp(&lF[i], &e1) != 0 || falcon_bi_cmp(&lG[i], &e2) != 0) {
            fprintf(stderr, "%s: lift mismatch at %u\n", label, (unsigned)i);
            ok = 0;
        }
    }
    /* Reduce(lF, lG, f, g) vs Python falcon.py exact output */
    if (falcon_keygen_reduce(lF, lG, f, g, logn, ftmp, pool + off, 4096u - off) != FALCON_OK) {
        return 0;
    }
    for (i = 0u; i < n; i++) {
        falcon_bi e1, e2; uint32_t b1[4], b2[4];
        falcon_bi_init(&e1, b1, 4u); falcon_bi_from_i64(&e1, exp_rF[i]);
        falcon_bi_init(&e2, b2, 4u); falcon_bi_from_i64(&e2, exp_rG[i]);
        if (falcon_bi_cmp(&lF[i], &e1) != 0 || falcon_bi_cmp(&lG[i], &e2) != 0) {
            fprintf(stderr, "%s: reduce mismatch at %u\n", label, (unsigned)i);
            ok = 0;
        }
    }
    return ok;
}

static void test_intermediate_vectors(void)
{
    CHECK(check_inter_case("n=2", 1u, BV_INT_N2_f, BV_INT_N2_g,
                           BV_INT_N2_nf, BV_INT_N2_ng, BV_INT_N2_Fp, BV_INT_N2_Gp,
                           BV_INT_N2_lF, BV_INT_N2_lG, BV_INT_N2_rF, BV_INT_N2_rG),
          "Python intermediates N(f), lift, Reduce match exact for n=2");
    CHECK(check_inter_case("n=4", 2u, BV_INT_N4_f, BV_INT_N4_g,
                           BV_INT_N4_nf, BV_INT_N4_ng, BV_INT_N4_Fp, BV_INT_N4_Gp,
                           BV_INT_N4_lF, BV_INT_N4_lG, BV_INT_N4_rF, BV_INT_N4_rG),
          "Python intermediates N(f), lift, Reduce match exact for n=4");
    CHECK(check_inter_case("n=8", 3u, BV_INT_N8_f, BV_INT_N8_g,
                           BV_INT_N8_nf, BV_INT_N8_ng, BV_INT_N8_Fp, BV_INT_N8_Gp,
                           BV_INT_N8_lF, BV_INT_N8_lG, BV_INT_N8_rF, BV_INT_N8_rG),
          "Python intermediates N(f), lift, Reduce match exact for n=8");
    CHECK(check_inter_case("n=16", 4u, BV_INT_N16_f, BV_INT_N16_g,
                           BV_INT_N16_nf, BV_INT_N16_ng, BV_INT_N16_Fp, BV_INT_N16_Gp,
                           BV_INT_N16_lF, BV_INT_N16_lG, BV_INT_N16_rF, BV_INT_N16_rG),
          "Python intermediates N(f), lift, Reduce match exact for n=16");
}

static void test_bi_capacity_and_edges(void)
{
    uint32_t ba[4], bb[4], bd[4], bsc[64];
    falcon_bi a, b, d;

    /* bi_trim sign=0 path: right-shift a single-limb value to zero */
    falcon_bi_init(&a, ba, 4u);
    falcon_bi_from_i64(&a, 1);
    falcon_bi_rshift(&a, &a, 1u);
    CHECK(a.sign == 0 && a.len == 0u, "rshift to zero trims sign=0");

    /* lshift of zero */
    falcon_bi_init(&d, bd, 4u);
    falcon_bi_from_i64(&d, 42);
    CHECK(falcon_bi_lshift(&d, &a, 17u) == FALCON_OK && d.sign == 0, "lshift(0) == 0");

    /* add carry overflow */
    falcon_bi_init(&a, ba, 1u); ba[0] = FALCON_BI_MASK; a.len = 1u; a.sign = 1;
    falcon_bi_init(&b, bb, 1u); bb[0] = 1u; b.len = 1u; b.sign = 1;
    falcon_bi_init(&d, bd, 1u);
    CHECK(falcon_bi_add(&d, &a, &b) == FALCON_ERR_SIZE, "bi_add carry overflow returns ERR_SIZE");

    /* sub dst cap too small */
    falcon_bi_init(&a, ba, 2u); ba[0] = 0u; ba[1] = 1u; a.len = 2u; a.sign = 1;
    falcon_bi_init(&b, bb, 1u); bb[0] = 1u; b.len = 1u; b.sign = 1;
    falcon_bi_init(&d, bd, 1u);
    CHECK(falcon_bi_sub(&d, &a, &b) == FALCON_ERR_SIZE, "bi_sub cap overflow returns ERR_SIZE");

    /* mul_small cap < a->len and carry overflow */
    CHECK(falcon_bi_mul_small(&d, &a, 2u) == FALCON_ERR_SIZE, "bi_mul_small cap < len returns ERR_SIZE");
    falcon_bi_init(&a, ba, 1u); ba[0] = FALCON_BI_MASK; a.len = 1u; a.sign = 1;
    CHECK(falcon_bi_mul_small(&d, &a, 2u) == FALCON_ERR_SIZE, "bi_mul_small carry overflow returns ERR_SIZE");

    /* mul cap < a->len + b->len */
    falcon_bi_init(&a, ba, 1u); ba[0] = 3u; a.len = 1u; a.sign = 1;
    falcon_bi_init(&b, bb, 1u); bb[0] = 5u; b.len = 1u; b.sign = 1;
    CHECK(falcon_bi_mul(&d, &a, &b) == FALCON_ERR_SIZE, "bi_mul cap overflow returns ERR_SIZE");

    /* lshift cap < new_len */
    falcon_bi_init(&a, ba, 1u); ba[0] = 0x40000000u; a.len = 1u; a.sign = 1;
    CHECK(falcon_bi_lshift(&d, &a, 2u) == FALCON_ERR_SIZE, "bi_lshift cap overflow returns ERR_SIZE");

    /* binary_gcd scratch too small */
    falcon_bi_init(&d, bd, 4u);
    falcon_bi_from_i64(&a, 3);
    falcon_bi_from_i64(&b, 5);
    CHECK(falcon_bi_binary_gcd(&d, &d, &d, &a, &b, bsc, 1u) == FALCON_ERR_SIZE,
          "binary_gcd small scratch returns ERR_SIZE");

    /* keygen error/edge paths */
    {
        int8_t f8[8] = { 1, 1, 0, 0, 0, 0, 0, 0 };
        int8_t g8[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        int8_t F8[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        int8_t G8[8] = { 1, 0, 0, 0, 0, 0, 0, 0 };
        int64_t eq8[8];
        uint16_t ztmp[40];
        uint8_t tiny[16];
        double ftmp[6 * 8];
        uint32_t pool[64];
        falcon_bi bf[8], bg[8], bF[8], bG[8];
        uint32_t limbs[32 * 4];
        size_t i;

        /* check_ntru_eq fails on nonzero non-constant coeff (tmp[0]=12289, tmp[1]=109 != 0) */
        f8[0] = 113; f8[1] = 1;
        g8[0] = 7;
        F8[0] = 4;
        G8[0] = 109;
        CHECK(falcon_keygen_check_ntru_eq(f8, g8, F8, G8, 3u, eq8) == 0,
              "check_ntru_eq rejects nonzero x^1 term");

        /* complete_G rejects |G_i| >= 128 (f=1, g=10, F=20 -> G=200) */
        memset(f8, 0, 8); f8[0] = 1;
        memset(g8, 0, 8); g8[0] = 10;
        memset(F8, 0, 8); F8[0] = 20;
        CHECK(falcon_keygen_complete_G(G8, f8, g8, F8, 3u, ztmp) == FALCON_ERR_BADARG,
              "complete_G rejects |G| >= 128");

        /* ntrusolve top-level scratch too small */
        CHECK(falcon_keygen_ntrusolve(F8, G8, f8, g8, 3u, tiny, sizeof(tiny)) == FALCON_ERR_SIZE,
              "ntrusolve tiny scratch returns ERR_SIZE");

        /* ntrusolve logn=0 gcd=1 but |F|,|G| >= 128 -> ERR_INTERNAL */
        {
            int8_t f1[1] = { 127 }, g1[1] = { 125 }, F1[1], G1[1];
            uint64_t sc1[FALCON_KEYGEN_TMP_SIZE(0u) / 8u];
            CHECK(falcon_keygen_ntrusolve(F1, G1, f1, g1, 0u, sc1, sizeof(sc1)) == FALCON_ERR_INTERNAL,
                  "ntrusolve rejects out-of-range |F|,|G| >= 128");
        }

        /* ntrusolve logn=3 with exact header-sized scratch hits ntrusolve_rec ERR_SIZE */
        {
            uint8_t sc_min[6u * 8u * sizeof(double) + 4u * 8u * 18u * sizeof(uint32_t)];
            CHECK(falcon_keygen_ntrusolve(F8, G8, f8, g8, 3u, sc_min, sizeof(sc_min)) != FALCON_OK,
                  "ntrusolve_rec rejects insufficient recursive scratch");
        }

        /* reduce bs_cap too small */
        for (i = 0u; i < 8u; i++) {
            falcon_bi_init(&bf[i], limbs + i * 4u, 4u); falcon_bi_from_i64(&bf[i], 1);
            falcon_bi_init(&bg[i], limbs + (8u + i) * 4u, 4u); falcon_bi_from_i64(&bg[i], 0);
            falcon_bi_init(&bF[i], limbs + (16u + i) * 4u, 4u); falcon_bi_from_i64(&bF[i], 100);
            falcon_bi_init(&bG[i], limbs + (24u + i) * 4u, 4u); falcon_bi_from_i64(&bG[i], 0);
        }
        CHECK(falcon_keygen_reduce(bF, bG, bf, bg, 3u, ftmp, pool, 2u) == FALCON_ERR_SIZE,
              "reduce tiny bs_cap returns ERR_SIZE");

        /* reduce kv > 1e15 on nearly-singular (f, g) at root e^{i*pi/4} of x^4+1 */
        {
            int64_t fs[4] = { 100000000, -141421356, 100000000, 0 };
            for (i = 0u; i < 4u; i++) {
                falcon_bi_from_i64(&bf[i], fs[i]);
                falcon_bi_from_i64(&bg[i], 0);
                falcon_bi_from_i64(&bF[i], (i == 0u) ? (1LL << 58) : 0LL);
                falcon_bi_from_i64(&bG[i], 0);
            }
            CHECK(falcon_keygen_reduce(bF, bG, bf, bg, 2u, ftmp, pool, 64u) == FALCON_ERR_INTERNAL,
                  "reduce rejects |kv| > 1e15");
        }

        /* reduce kf lshift overflow when shift > 0 and F has small cap */
        {
            int64_t fs[8] = { 1000, -1414, 1000, 0, 0, 0, 0, 0 };
            uint32_t fl[8][3], gl[8][3], Fl[8][3], Gl[8][3], p1[6];
            falcon_bi f8b[8], g8b[8], F8b[8], G8b[8];
            for (i = 0u; i < 8u; i++) {
                falcon_bi_init(&f8b[i], fl[i], 3u); falcon_bi_from_i64(&f8b[i], fs[i]);
                falcon_bi_init(&g8b[i], gl[i], 3u); falcon_bi_from_i64(&g8b[i], 0);
                falcon_bi_init(&F8b[i], Fl[i], 3u); falcon_bi_zero(&F8b[i]);
                falcon_bi_init(&G8b[i], Gl[i], 3u); falcon_bi_zero(&G8b[i]);
            }
            /* e_FG=93, e_fg=11, shift=52; |1/f(e^{i*pi/4})| blows up kv >> 2^41, so kf<<52 > 93 bits */
            Fl[0][0] = 0u; Fl[0][1] = 0u; Fl[0][2] = 0x40000000u;
            F8b[0].len = 3u; F8b[0].sign = 1;
            CHECK(falcon_keygen_reduce(F8b, G8b, f8b, g8b, 3u, ftmp, p1, 6u) == FALCON_ERR_SIZE,
                  "reduce kf lshift overflow returns ERR_SIZE");
        }

        /* reduce non-decreasing norm break (new_max >= max_FG) */
        {
            int64_t fs2[2] = { 1, 0 }, gs2[2] = { 0, 0 };
            for (i = 0u; i < 2u; i++) {
                falcon_bi_from_i64(&bf[i], fs2[i]);
                falcon_bi_from_i64(&bg[i], gs2[i]);
                falcon_bi_from_i64(&bF[i], 0);
                falcon_bi_from_i64(&bG[i], 100);
            }
            falcon_bi_from_i64(&bG[0], 100);
            falcon_bi_from_i64(&bf[0], 3);
            falcon_bi_from_i64(&bg[0], 2);
            falcon_bi_from_i64(&bF[0], 2);
            falcon_bi_from_i64(&bG[0], 1);
            CHECK(falcon_keygen_reduce(bF, bG, bf, bg, 1u, ftmp, pool, 64u) == FALCON_OK,
                  "reduce exits cleanly on non-decreasing/zero k");
        }

        /* reduce hard iteration cap (512 iters) returns FALCON_ERR_INTERNAL cleanly */
        {
            static uint32_t Fl_big[2][580], Gl_big[2][580], p_big[1160];
            uint32_t fl1[2][1] = { { 3u }, { 0u } }, gl1[2][1] = { { 0u }, { 0u } };
            falcon_bi f2b[2], g2b[2], F2b[2], G2b[2];
            memset(Fl_big, 0, sizeof(Fl_big));
            memset(Gl_big, 0, sizeof(Gl_big));
            Fl_big[0][560] = 1u; /* 2^(560*31) = 2^17360 -> ~560 steps of 31 bits > 512 */
            for (i = 0u; i < 2u; i++) {
                falcon_bi_init(&f2b[i], fl1[i], 1u);
                falcon_bi_init(&g2b[i], gl1[i], 1u);
                falcon_bi_init(&F2b[i], Fl_big[i], 580u);
                falcon_bi_init(&G2b[i], Gl_big[i], 580u);
            }
            f2b[0].len = 1u; f2b[0].sign = 1;
            F2b[0].len = 561u; F2b[0].sign = 1;
            CHECK(falcon_keygen_reduce(F2b, G2b, f2b, g2b, 1u, ftmp, p_big, 1160u) == FALCON_ERR_INTERNAL,
                  "reduce hard iteration cap (512) returns ERR_INTERNAL");
        }

        /* reduce equal-bitlen step: F,G shrinks in norm without dropping bitlen */
        {
            int64_t fs2[2] = { 23, 22 }, gs2[2] = { 24, 3 };
            int64_t Fs2[2] = { -193, 118 }, Gs2[2] = { 170, -146 };
            for (i = 0u; i < 2u; i++) {
                falcon_bi_from_i64(&bf[i], fs2[i]);
                falcon_bi_from_i64(&bg[i], gs2[i]);
                falcon_bi_from_i64(&bF[i], Fs2[i]);
                falcon_bi_from_i64(&bG[i], Gs2[i]);
            }
            CHECK(falcon_keygen_reduce(bF, bG, bf, bg, 1u, ftmp, pool, 64u) == FALCON_OK &&
                  bF[0].len == 1u && bF[0].limbs[0] == 172u && bF[0].sign == -1,
                  "reduce handles equal-bitlen step cleanly");
        }

        /* ntrusolve logn=0 gcd != 1, even input, and tiny scratch for logn=0 */
        {
            int8_t f1[1] = { 3 }, g1[1] = { 9 }, f2[1] = { 2 }, g2[1] = { 1 }, F1[1], G1[1];
            uint64_t sc1[FALCON_KEYGEN_TMP_SIZE(0u) / 8u];
            uint64_t sc0[(6u * sizeof(double) + 20u * sizeof(falcon_bi) + 4u * 228u * sizeof(uint32_t)) / 8u];
            CHECK(falcon_keygen_ntrusolve(F1, G1, f1, g1, 0u, sc1, sizeof(sc1)) == FALCON_ERR_BADARG,
                  "ntrusolve base case rejects gcd != 1");
            CHECK(falcon_keygen_ntrusolve(F1, G1, f2, g2, 0u, sc1, sizeof(sc1)) == FALCON_ERR_BADARG,
                  "ntrusolve base case rejects even input");
            CHECK(falcon_keygen_ntrusolve(F1, G1, f1, g1, 0u, sc0, sizeof(sc0)) != FALCON_OK,
                  "ntrusolve base case rejects tiny scratch");
        }
    }
}

static void test_sample_fg_stats(void)
{
    /* Verify empirical std of f and g matches sigma_fg = 1.17*sqrt(q/(2n)) at n=8..64 */
    falcon_prng rng;
    unsigned logn;

    init_fixed_prng(&rng, "falcon-test-sample-fg-stats-v1");
    for (logn = 3u; logn <= 6u; logn++) {
        size_t n = (size_t)1u << logn;
        double sigma_fg = 1.17 * sqrt((double)FALCON_Q / (2.0 * (double)n));
        int trials = 200;
        double sum_f = 0.0, sum_g = 0.0, sq_f = 0.0, sq_g = 0.0;
        size_t total = (size_t)trials * n;
        int t;
        double mean_f, mean_g, std_f, std_g, tol;

        for (t = 0; t < trials; t++) {
            int8_t f[64], g[64];
            size_t i;
            falcon_keygen_sample_fg(&rng, f, g, logn);
            for (i = 0u; i < n; i++) {
                sum_f += (double)f[i];
                sum_g += (double)g[i];
                sq_f += (double)f[i] * (double)f[i];
                sq_g += (double)g[i] * (double)g[i];
            }
        }
        mean_f = sum_f / (double)total;
        mean_g = sum_g / (double)total;
        std_f = sqrt(sq_f / (double)total - mean_f * mean_f);
        std_g = sqrt(sq_g / (double)total - mean_g * mean_g);
        /* Relative threshold: 5% at n=8 (N=1600), 4% at n=16..64 (N>=3200), ~4+ sigma */
        tol = (n == 8u) ? 0.06 : 0.04;
        printf("  sample_fg n=%2u (N=%5u): sigma_fg=%.3f std_f=%.3f std_g=%.3f mean=(%.2f,%.2f)\n",
               (unsigned)n, (unsigned)total, sigma_fg, std_f, std_g, mean_f, mean_g);
        CHECK(fabs(std_f - sigma_fg) <= tol * sigma_fg &&
              fabs(std_g - sigma_fg) <= tol * sigma_fg &&
              fabs(mean_f) <= 0.20 * sigma_fg &&
              fabs(mean_g) <= 0.20 * sigma_fg,
              "sample_fg empirical std and mean match sigma_fg");
    }
    falcon_prng_wipe(&rng);
}

static void test_ntrugen_fast_and_restarts(void)
{
    static uint64_t scratch[FALCON_KEYGEN_TMP_SIZE(6u) / 8u];
    falcon_prng rng;
    int8_t f[64], g[64], F[64], G[64];
    uint16_t h[64];
    int64_t eqtmp[64];
    uint64_t tiny[8];

    init_fixed_prng(&rng, "falcon-test-ntrugen-fast-v1");

    /* Confirm crafted |f_i| >= 64 at n=64 is rejected by fg_limit */
    memset(f, 0, sizeof(f));
    memset(g, 0, sizeof(g));
    f[0] = 64;
    CHECK(falcon_keygen_check_fg_limit(f, g, 6u) == 0, "fg_limit rejects f[0]=64 at n=64");
    f[0] = -64;
    CHECK(falcon_keygen_check_fg_limit(f, g, 6u) == 0, "fg_limit rejects f[0]=-64 at n=64");
    f[0] = 63; g[0] = -63;
    CHECK(falcon_keygen_check_fg_limit(f, g, 6u) == 1, "fg_limit accepts [-63,63] at n=64");

    /* Confirm FALCON_ERR_SIZE from ntrusolve returns immediately instead of hanging */
    CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 3u, tiny, sizeof(tiny)) == FALCON_ERR_SIZE,
          "ntrugen returns ERR_SIZE on tiny scratch without looping");

    /* Hit ntrusolve_rec RNS ERR_SIZE paths for field_norm(fn) and field_norm(gn) */
    {
        int8_t f2[2] = { 1, 0 }, g2[2] = { 127, 0 }, F2[2], G2[2];
        size_t hdr = 6u * 2u * sizeof(double) + (12u * 2u + 8u) * sizeof(falcon_bi);
        size_t base_u32 = 4u * 2u * 332u + 4u * 1u * 224u;
        CHECK(falcon_keygen_ntrusolve(F2, G2, f2, g2, 1u, scratch, hdr + base_u32 * 4u) == FALCON_ERR_SIZE,
              "ntrusolve_rec propagates field_norm(fn) FALCON_ERR_SIZE");
        CHECK(falcon_keygen_ntrusolve(F2, G2, f2, g2, 1u, scratch, hdr + (base_u32 + 40u) * 4u) == FALCON_ERR_SIZE,
              "ntrusolve_rec propagates field_norm(gn) FALCON_ERR_SIZE");
    }

    /* Fast end-to-end keygen verification at n=8, 16, 32, 64 (2 keys each) */
    {
        unsigned logn;
        for (logn = 3u; logn <= 6u; logn++) {
            int k;
            for (k = 0; k < 2; k++) {
                CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, logn, scratch, sizeof(scratch)) == FALCON_OK &&
                      falcon_keygen_check_ntru_eq(f, g, F, G, logn, eqtmp) &&
                      falcon_keygen_check_fg_range(f, g, F, G, logn),
                      "falcon_keygen_ntrugen fast exact key");
            }
        }
    }
    falcon_prng_wipe(&rng);
}

static void test_alg5_ntrugen_only(void)
{
    static uint64_t scratch[FALCON_KEYGEN_TMP_SIZE(4u) / 8u];
    int8_t f[16], g[16], F[16], G[16];
    uint16_t h[16];
    int64_t eqtmp[16];
    falcon_prng rng;
    falcon_shake256_ctx sc;

    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)"alg5-ntrugen-only", 17u);
    falcon_shake256_flip(&sc);
    falcon_prng_seed(&rng, &sc);
    CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 4u, scratch, sizeof(scratch)) == FALCON_OK &&
          falcon_keygen_check_ntru_eq(f, g, F, G, 4u, eqtmp),
          "alg5 dedicated ntrugen test");
    falcon_prng_wipe(&rng);
}

static void test_alg6_ntrusolve_only(void)
{
    static uint64_t scratch[FALCON_KEYGEN_TMP_SIZE(3u) / 8u];
    int8_t f[8], g[8], F[8], G[8], G2[8];
    uint16_t h[8], ztmp[5u * 8u];
    int64_t eqtmp[8];
    falcon_prng rng;
    falcon_shake256_ctx sc;

    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)"alg6-ntrusolve-only", 19u);
    falcon_shake256_flip(&sc);
    falcon_prng_seed(&rng, &sc);
    CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 3u, scratch, sizeof(scratch)) == FALCON_OK,
          "alg6 source key generated");
    CHECK(falcon_keygen_ntrusolve(F, G2, f, g, 3u, scratch, sizeof(scratch)) == FALCON_OK &&
          falcon_keygen_check_ntru_eq(f, g, F, G2, 3u, eqtmp),
          "alg6 dedicated ntrusolve test");
    CHECK(falcon_keygen_complete_G(G2, f, g, F, 3u, ztmp) == FALCON_OK &&
          memcmp(G, G2, 8u) == 0,
          "aux complete_G exact match");
    falcon_prng_wipe(&rng);
}

static void test_aux_complete_G_and_pk_only(void)
{
    static uint64_t scratch[FALCON_KEYGEN_TMP_SIZE(4u) / 8u];
    int8_t f[16], g[16], F[16], G[16], G2[16];
    uint16_t h[16], h2[16], ztmp[5u * 16u];
    falcon_prng rng;
    falcon_shake256_ctx sc;

    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)"aux-complete-g-pk", 17u);
    falcon_shake256_flip(&sc);
    falcon_prng_seed(&rng, &sc);
    CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 4u, scratch, sizeof(scratch)) == FALCON_OK,
          "aux complete_G/pk source key generated");
    CHECK(falcon_keygen_complete_G(G2, f, g, F, 4u, ztmp) == FALCON_OK &&
          memcmp(G, G2, 16u) == 0,
          "aux complete_G matches NTRUGen G");
    CHECK(falcon_keygen_pk_from_sk(h2, f, g, 4u, ztmp) == FALCON_OK &&
          memcmp(h, h2, sizeof(h)) == 0,
          "aux pk_from_sk matches NTRUGen h");
    falcon_prng_wipe(&rng);
}

static void test_scratch_size_sweep(void)
{
    static uint64_t full_sc[FALCON_KEYGEN_TMP_SIZE(6u) / 8u];
    int8_t f[64], g[64], F[64], G[64], F2[64], G2[64];
    uint16_t h[64];
    unsigned logn;
    falcon_prng rng;
    falcon_shake256_ctx sc;

    /* Cover trailing zero limb bypass on operand b of falcon_bi_mul (bz++). */
    {
        uint32_t al[4] = { 0 }, bl[4] = { 0 }, dl[8] = { 0 };
        falcon_bi a, b, d;
        falcon_bi_init(&a, al, 4u);
        falcon_bi_init(&b, bl, 4u);
        falcon_bi_init(&d, dl, 8u);
        falcon_bi_from_i64(&a, 7);
        falcon_bi_from_i64(&b, 5);
        CHECK(falcon_bi_lshift(&b, &b, 31u) == FALCON_OK &&
              falcon_bi_mul(&d, &a, &b) == FALCON_OK &&
              d.len == 2u && d.limbs[0] == 0u && d.limbs[1] == 35u,
              "bi_mul handles trailing zero limb on operand b");
    }

    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)"scratch-sweep-seed", 18u);
    falcon_shake256_flip(&sc);
    falcon_prng_seed(&rng, &sc);

    for (logn = 3u; logn <= 6u; logn++) {
        size_t max_sz = FALCON_KEYGEN_TMP_SIZE(logn);
        size_t stride = (logn <= 4u) ? 64u : 512u;
        size_t sz;
        int saw_err = 0, saw_ok = 0, bad_rc = 0;

        CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, logn, full_sc, max_sz) == FALCON_OK,
              "sweep base key generated");

        /* Sweep ntrusolve scratch size from 0..max_sz; must only return ERR_SIZE or OK. */
        for (sz = 0u; sz <= max_sz; sz += stride) {
            int rc = falcon_keygen_ntrusolve(F2, G2, f, g, logn, full_sc, sz);
            if (rc == FALCON_ERR_SIZE) saw_err++;
            else if (rc == FALCON_OK) saw_ok++;
            else bad_rc++;
        }
        /* Fine 8-byte sweep around low header/arena boundaries. */
        for (sz = 0u; sz < 4096u; sz += 8u) {
            int rc = falcon_keygen_ntrusolve(F2, G2, f, g, logn, full_sc, sz);
            if (rc != FALCON_ERR_SIZE && rc != FALCON_OK) bad_rc++;
        }
        if (falcon_keygen_ntrugen(&rng, f, g, F, G, h, logn, full_sc, 1024u) != FALCON_ERR_SIZE) {
            bad_rc++;
        }
        CHECK(saw_err > 0 && saw_ok > 0 && bad_rc == 0,
              "ntrusolve scratch sweep logn 3..6 returns only FALCON_ERR_SIZE or FALCON_OK");
    }
    falcon_prng_wipe(&rng);
}

int main(void)
{
    test_bi_basic_and_add_sub();
    test_bi_mul_and_shifts();
    test_bi_binary_gcd_and_to_double();
    test_to_double_vectors();
    test_bipoly_field_norm_oracle();
    test_intermediate_vectors();
    test_bi_capacity_and_edges();
    test_keygen_filters_and_failures();
    test_sample_fg_stats();
    test_ntrugen_fast_and_restarts();
    test_alg5_ntrugen_only();
    test_alg6_ntrusolve_only();
    test_aux_complete_G_and_pk_only();
    test_scratch_size_sweep();

    printf("test_bigint_keygen: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
