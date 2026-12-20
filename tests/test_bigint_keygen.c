#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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
    CHECK(falcon_keygen_ntrusolve(F, G, f, g, 3u, scratch, sizeof(scratch)) != FALCON_OK,
          "NTRUSolve rejects gcd != 1");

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

static void test_ntrugen_stage1_degrees(void)
{
    static const struct {
        unsigned logn;
        int count;
    } PLAN[4] = {
        { 3u, 15 }, /* n = 8 */
        { 4u, 8  }, /* n = 16 */
        { 5u, 4  }, /* n = 32 */
        { 6u, 2  }  /* n = 64 */
    };
    static uint8_t scratch[512u * 1024u];
    falcon_prng rng;
    size_t p_idx;

    init_fixed_prng(&rng, "falcon-test-ntrugen-stage1-v1");

    for (p_idx = 0u; p_idx < 4u; p_idx++) {
        unsigned logn = PLAN[p_idx].logn;
        size_t n = (size_t)1u << logn;
        int k, ok_keys = 0;

        for (k = 0; k < PLAN[p_idx].count; k++) {
            int8_t f[64], g[64], F[64], G[64], G_rec[64];
            uint16_t h[64], h_rec[64], ztmp[320];
            int64_t eqtmp[256];
            int rc;

            rc = falcon_keygen_ntrugen(&rng, f, g, F, G, h, logn, scratch, sizeof(scratch));
            if (rc != FALCON_OK) {
                fprintf(stderr, "ntrugen failed for n=%u k=%d rc=%d\n", (unsigned)n, k, rc);
                break;
            }
            if (!falcon_keygen_check_ntru_eq(f, g, F, G, logn, eqtmp)) {
                fprintf(stderr, "NTRU eq failed for n=%u k=%d\n", (unsigned)n, k);
                break;
            }
            if (!falcon_keygen_check_fg_range(f, g, F, G, logn)) {
                fprintf(stderr, "range failed for n=%u k=%d\n", (unsigned)n, k);
                break;
            }
            /* Verify G completion eq. (3.35) */
            if (falcon_keygen_complete_G(G_rec, f, g, F, logn, ztmp) != FALCON_OK ||
                memcmp(G, G_rec, n) != 0) {
                fprintf(stderr, "complete_G mismatch for n=%u k=%d\n", (unsigned)n, k);
                break;
            }
            /* Verify pk_from_sk eq. (3.17) */
            if (falcon_keygen_pk_from_sk(h_rec, f, g, logn, ztmp) != FALCON_OK ||
                memcmp(h, h_rec, n * sizeof(uint16_t)) != 0) {
                fprintf(stderr, "pk_from_sk mismatch for n=%u k=%d\n", (unsigned)n, k);
                break;
            }
            ok_keys++;
        }
        printf("  Stage-1 NTRUGen n=%2u: %d/%d keys exact (fG-gF=q, complete_G, pk_from_sk)\n",
               (unsigned)n, ok_keys, PLAN[p_idx].count);
        CHECK(ok_keys == PLAN[p_idx].count, "all Stage-1 NTRUGen keys verified exact");
    }
    falcon_prng_wipe(&rng);
}

int main(void)
{
    test_bi_basic_and_add_sub();
    test_bi_mul_and_shifts();
    test_bi_binary_gcd_and_to_double();
    test_bipoly_field_norm_oracle();
    test_keygen_filters_and_failures();
    test_ntrugen_stage1_degrees();

    printf("test_bigint_keygen: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
