#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "falcon_internal.h"
#include "fft_tables.h"
#include "fft_oracle_vectors.h"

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

/*
 * Floating-Point Error Analysis (IEEE 754 binary64, -ffp-contract=off)
 * -------------------------------------------------------------------
 * Machine unit roundoff: u = 2^(-53) ~= 1.11e-16.
 * Twiddle tables (src/fft_tables.h) are generated at 80-digit Decimal
 * precision (not libm), rounded ties-to-even to binary64, and independently
 * verified at 120 digits, so every twiddle satisfies |err| <= 0.5 ulp.
 *
 * Our split-complex FFT performs k = log2(n) - 1 <= 9 radix-2 butterfly stages.
 * Forward/inverse roundtrips accumulate ~O(k * u * ||x||_inf), while
 * algebraic ops and divisions scale with ||a||_inf * ||b||_inf or
 * cond ~ max|G11| / min|G00|.
 *
 * Tolerances below are set to ~15-45x the measured worst-case errors on this
 * test suite (each test prints its exact observed maximum error):
 *  - TOL_RT         = 2.0e-12 (measured 8.527e-14, ~23x)
 *  - TOL_SPLIT      = 5.0e-12 (measured 2.274e-13, ~22x)
 *  - TOL_MERGE      = 5.0e-12 (measured 2.274e-13, ~22x)
 *  - TOL_ALG_LIN    = 1.0e-12 (add/sub 1.421e-14, neg 0.0, adj 7.105e-15, const 2.842e-14; ~35x)
 *  - TOL_ALG_MUL    = 2.0e-11 (mul 1.023e-12, mul_adj 9.095e-13; ~20x)
 *  - TOL_ALG_MUL_SA = 2.0e-9  (cubic product a*(b*b*), ||c||_inf ~ 1.5e5; measured 1.164e-10, ~17x)
 *  - TOL_DIV        = 5.0e-14 (div 1.776e-15, invnorm2 1.925e-17; ~28x)
 *  - TOL_LDL_ID     = 5.0e-15 (G10 1.110e-16, G11 1.214e-16; ~41x)
 *  - TOL_ORACLE_16  = 1.0e-12 (measured max 6.395e-14, ~16x)
 *  - TOL_ORACLE_64  = 5.0e-12 (measured max 1.847e-13, ~27x)
 *  - TOL_ORACLE_512 = 5.0e-11 (measured max 1.819e-12, ~27x)
 */
static const double TOL_RT = 2.0e-12;
static const double TOL_SPLIT = 5.0e-12;
static const double TOL_MERGE = 5.0e-12;
static const double TOL_ALG_LIN = 1.0e-12;
static const double TOL_ALG_MUL = 2.0e-11;
static const double TOL_ALG_MUL_SA = 2.0e-9;
static const double TOL_DIV = 5.0e-14;
static const double TOL_LDL_ID = 5.0e-15;
static const double TOL_ORACLE_16 = 1.0e-12;
static const double TOL_ORACLE_64 = 5.0e-12;
static const double TOL_ORACLE_512 = 5.0e-11;

static uint32_t xorshift32(uint32_t *st)
{
    uint32_t x = *st;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    *st = x;
    return x;
}

static double max_abs_diff(const double *a, const double *b, size_t n)
{
    double m = 0.0;
    size_t i;
    for (i = 0u; i < n; i++) {
        double d = fabs(a[i] - b[i]);
        if (d > m) {
            m = d;
        }
    }
    return m;
}

/*
 * General layout converter from refs/falcon.py/fft.py complex-list ordering
 * to our split-complex half-spectrum layout for ANY degree n = 2^logn (1 <= logn <= 10).
 *
 * Verified across logn = 1..10: our split-complex slot u in [0, n/2) evaluates
 * the exact same root of x^n + 1 as falcon.py slot Gray(u) = u ^ (u >> 1),
 * with no complex conjugation required.
 */
static void convert_falcon_py_to_sc(double *out, const double *py_re,
                                    const double *py_im, unsigned logn)
{
    size_t hn = (size_t)1u << (logn - 1u);
    size_t u;
    for (u = 0u; u < hn; u++) {
        size_t py_idx = u ^ (u >> 1u);
        out[u] = py_re[py_idx];
        out[u + hn] = py_im[py_idx];
    }
}

static void schoolbook_mul_f64(double *d, const double *a, const double *b, size_t n)
{
    size_t i, j;
    for (i = 0u; i < n; i++) {
        d[i] = 0.0;
    }
    for (i = 0u; i < n; i++) {
        for (j = 0u; j < n; j++) {
            size_t k = i + j;
            if (k < n) {
                d[k] += a[i] * b[j];
            } else {
                d[k - n] -= a[i] * b[j];
            }
        }
    }
}

static void poly_adj_coef(double *d, const double *a, size_t n)
{
    size_t i;
    d[0] = a[0];
    for (i = 1u; i < n; i++) {
        d[i] = -a[n - i];
    }
}

static void check_oracle_case(
    unsigned logn, double tol,
    const double *a,
    const double *fa_re, const double *fa_im,
    const double *f0_re, const double *f0_im,
    const double *f1_re, const double *f1_im,
    const double *fm_re, const double *fm_im,
    const double *g00_c, const double *g01_c, const double *g11_c,
    const double *l10_re, const double *l10_im,
    const double *d11_re, const double *d11_im)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    double fa[512], exp_fa[512];
    double f0[256], f1[256], exp_f0[256], exp_f1[256];
    double fm[512], exp_fm[512];
    double g00[512], g01[512], g11[512], l10[512], d11[512];
    double exp_l10[512], exp_d11[512];
    double e_fft, e_split, e_merge, e_l10, e_d11;
    char label[128];

    memcpy(fa, a, n * sizeof(double));
    falcon_fft(fa, logn);
    convert_falcon_py_to_sc(exp_fa, fa_re, fa_im, logn);
    e_fft = max_abs_diff(fa, exp_fa, n);

    falcon_fft_split(f0, f1, fa, logn);
    convert_falcon_py_to_sc(exp_f0, f0_re, f0_im, logn - 1u);
    convert_falcon_py_to_sc(exp_f1, f1_re, f1_im, logn - 1u);
    e_split = max_abs_diff(f0, exp_f0, hn);
    {
        double e1 = max_abs_diff(f1, exp_f1, hn);
        if (e1 > e_split) e_split = e1;
    }

    falcon_fft_merge(fm, f0, f1, logn);
    convert_falcon_py_to_sc(exp_fm, fm_re, fm_im, logn);
    e_merge = max_abs_diff(fm, exp_fm, n);

    memcpy(g00, g00_c, n * sizeof(double));
    memcpy(g01, g01_c, n * sizeof(double));
    memcpy(g11, g11_c, n * sizeof(double));
    falcon_fft(g00, logn);
    falcon_fft(g01, logn);
    falcon_fft(g11, logn);
    falcon_fft_ldl_mv(d11, l10, g00, g01, g11, logn);
    convert_falcon_py_to_sc(exp_l10, l10_re, l10_im, logn);
    convert_falcon_py_to_sc(exp_d11, d11_re, d11_im, logn);
    e_l10 = max_abs_diff(l10, exp_l10, n);
    e_d11 = max_abs_diff(d11, exp_d11, n);

    printf("  oracle n=%3u: fft=%.3e split=%.3e merge=%.3e ldl_L10=%.3e ldl_D11=%.3e (tol=%.1e)\n",
           (unsigned)n, e_fft, e_split, e_merge, e_l10, e_d11, tol);

    snprintf(label, sizeof(label), "oracle n=%u fft matches falcon.py", (unsigned)n);
    CHECK(e_fft < tol, label);
    snprintf(label, sizeof(label), "oracle n=%u splitfft matches falcon.py", (unsigned)n);
    CHECK(e_split < tol, label);
    snprintf(label, sizeof(label), "oracle n=%u mergefft matches falcon.py", (unsigned)n);
    CHECK(e_merge < tol, label);
    snprintf(label, sizeof(label), "oracle n=%u ldl_mv L10 matches falcon.py", (unsigned)n);
    CHECK(e_l10 < tol, label);
    snprintf(label, sizeof(label), "oracle n=%u ldl_mv D11 matches falcon.py", (unsigned)n);
    CHECK(e_d11 < tol, label);
}

static void test_fft_roundtrip(void)
{
    unsigned logn;
    uint32_t rng = 0x2468ACE1u;
    double worst = 0.0;

    for (logn = 1u; logn <= 10u; logn++) {
        size_t n = (size_t)1u << logn;
        double orig[1024], work[1024];
        size_t i;

        for (i = 0u; i < n; i++) {
            orig[i] = (double)((int)(xorshift32(&rng) % 255u) - 127);
            work[i] = orig[i];
        }
        falcon_fft(work, logn);
        falcon_ifft(work, logn);
        {
            double e = max_abs_diff(orig, work, n);
            if (e > worst) worst = e;
        }
    }
    printf("  roundtrip logn=1..10: max_err=%.3e (tol=%.1e)\n", worst, TOL_RT);
    CHECK(worst < TOL_RT, "FFT/iFFT roundtrip within tolerance for logn=1..10");

    /* Verify twiddle table unit-modulus invariant */
    CHECK(fabs(FALCON_FFT_GM_RE[1] * FALCON_FFT_GM_RE[1] + FALCON_FFT_GM_IM[1] * FALCON_FFT_GM_IM[1] - 1.0) < 1e-15,
          "FFT twiddle table unit norm");
}

static void test_fft_oracle_multi_n(void)
{
    check_oracle_case(4u, TOL_ORACLE_16,
        ORACLE_N16_A, ORACLE_N16_FA_RE, ORACLE_N16_FA_IM,
        ORACLE_N16_F0_RE, ORACLE_N16_F0_IM, ORACLE_N16_F1_RE, ORACLE_N16_F1_IM,
        ORACLE_N16_FM_RE, ORACLE_N16_FM_IM,
        ORACLE_N16_G00, ORACLE_N16_G01, ORACLE_N16_G11,
        ORACLE_N16_L10_RE, ORACLE_N16_L10_IM, ORACLE_N16_D11_RE, ORACLE_N16_D11_IM);

    check_oracle_case(6u, TOL_ORACLE_64,
        ORACLE_N64_A, ORACLE_N64_FA_RE, ORACLE_N64_FA_IM,
        ORACLE_N64_F0_RE, ORACLE_N64_F0_IM, ORACLE_N64_F1_RE, ORACLE_N64_F1_IM,
        ORACLE_N64_FM_RE, ORACLE_N64_FM_IM,
        ORACLE_N64_G00, ORACLE_N64_G01, ORACLE_N64_G11,
        ORACLE_N64_L10_RE, ORACLE_N64_L10_IM, ORACLE_N64_D11_RE, ORACLE_N64_D11_IM);

    check_oracle_case(9u, TOL_ORACLE_512,
        ORACLE_N512_A, ORACLE_N512_FA_RE, ORACLE_N512_FA_IM,
        ORACLE_N512_F0_RE, ORACLE_N512_F0_IM, ORACLE_N512_F1_RE, ORACLE_N512_F1_IM,
        ORACLE_N512_FM_RE, ORACLE_N512_FM_IM,
        ORACLE_N512_G00, ORACLE_N512_G01, ORACLE_N512_G11,
        ORACLE_N512_L10_RE, ORACLE_N512_L10_IM, ORACLE_N512_D11_RE, ORACLE_N512_D11_IM);
}

static void test_fft_split_merge(void)
{
    unsigned logn;
    uint32_t rng = 0x13579BDFu;
    double worst_split = 0.0, worst_merge = 0.0;

    for (logn = 1u; logn <= 10u; logn++) {
        size_t n = (size_t)1u << logn;
        size_t hn = n >> 1u;
        double f[1024], f0_c[512], f1_c[512], ff[1024], f0_s[512], f1_s[512], fm[1024];
        size_t i;

        for (i = 0u; i < n; i++) {
            f[i] = (double)((int)(xorshift32(&rng) % 61u) - 30);
            ff[i] = f[i];
        }
        for (i = 0u; i < hn; i++) {
            f0_c[i] = f[2u * i];
            f1_c[i] = f[2u * i + 1u];
        }

        falcon_fft(ff, logn);
        falcon_fft_split(f0_s, f1_s, ff, logn);
        if (logn > 1u) {
            falcon_fft(f0_c, logn - 1u);
            falcon_fft(f1_c, logn - 1u);
        }

        {
            double e0 = max_abs_diff(f0_s, f0_c, hn);
            double e1 = max_abs_diff(f1_s, f1_c, hn);
            if (e0 > worst_split) worst_split = e0;
            if (e1 > worst_split) worst_split = e1;
        }

        falcon_fft_merge(fm, f0_s, f1_s, logn);
        {
            double em = max_abs_diff(fm, ff, n);
            if (em > worst_merge) worst_merge = em;
        }
    }
    printf("  split/merge logn=1..10: split_err=%.3e (tol=%.1e) merge_err=%.3e (tol=%.1e)\n",
           worst_split, TOL_SPLIT, worst_merge, TOL_MERGE);
    CHECK(worst_split < TOL_SPLIT, "splitfft commutes with coef split (Fig. 3.2) for logn=1..10");
    CHECK(worst_merge < TOL_MERGE, "mergefft inverts splitfft for logn=1..10");
}

static void test_fft_alg_ops(void)
{
    unsigned logn = 6u;
    size_t n = (size_t)1u << logn;
    double a[64], b[64], fa[64], fb[64], fc[64], sb[64], b_adj[64];
    double s_self[64], fs_self[64];
    uint32_t rng = 0x55AA55AAu;
    size_t i;
    double e_addsub, e_neg, e_adj, e_mul, e_mul_adj, e_mul_sa, e_const;

    for (i = 0u; i < n; i++) {
        a[i] = (double)((int)(xorshift32(&rng) % 41u) - 20);
        b[i] = (double)((int)(xorshift32(&rng) % 41u) - 20);
    }
    poly_adj_coef(b_adj, b, n);

    schoolbook_mul_f64(s_self, b, b_adj, n);
    memcpy(fs_self, s_self, sizeof(fs_self));
    falcon_fft(fs_self, logn);

    memcpy(fa, a, sizeof(fa));
    memcpy(fb, b, sizeof(fb));
    falcon_fft(fa, logn);
    falcon_fft(fb, logn);

    /* add / sub */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_add(fc, fb, logn);
    falcon_fft_sub(fc, fb, logn);
    e_addsub = max_abs_diff(fc, fa, n);

    /* neg */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_neg(fc, logn);
    falcon_fft_add(fc, fa, logn);
    {
        double zero[64] = { 0.0 };
        e_neg = max_abs_diff(fc, zero, n);
    }

    /* adj */
    memcpy(fc, fb, sizeof(fc));
    falcon_fft_adj(fc, logn);
    falcon_ifft(fc, logn);
    e_adj = max_abs_diff(fc, b_adj, n);

    /* mul (also verify exact integer rounding) */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_mul(fc, fb, logn);
    falcon_ifft(fc, logn);
    schoolbook_mul_f64(sb, a, b, n);
    e_mul = max_abs_diff(fc, sb, n);
    {
        int64_t r64[64];
        int bad_exact = 0;
        falcon_fft_round_to_i64(r64, fc, logn);
        for (i = 0u; i < n; i++) {
            if (r64[i] != (int64_t)sb[i]) bad_exact++;
        }
        CHECK(bad_exact == 0, "fft_mul rounded exact integer match vs schoolbook");
    }

    /* mul_adj */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_mul_adj(fc, fb, logn);
    falcon_ifft(fc, logn);
    schoolbook_mul_f64(sb, a, b_adj, n);
    e_mul_adj = max_abs_diff(fc, sb, n);

    /* mul_selfadj (also verify exact integer rounding) */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_mul_selfadj(fc, fs_self, logn);
    falcon_ifft(fc, logn);
    schoolbook_mul_f64(sb, a, s_self, n);
    e_mul_sa = max_abs_diff(fc, sb, n);
    {
        int64_t r64[64];
        int bad_exact = 0;
        falcon_fft_round_to_i64(r64, fc, logn);
        for (i = 0u; i < n; i++) {
            if (r64[i] != (int64_t)sb[i]) bad_exact++;
        }
        CHECK(bad_exact == 0, "fft_mul_selfadj rounded exact integer match vs schoolbook");
    }

    /* mul_const */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_mul_const(fc, 3.25, logn);
    falcon_ifft(fc, logn);
    for (i = 0u; i < n; i++) {
        sb[i] = 3.25 * a[i];
    }
    e_const = max_abs_diff(fc, sb, n);

    printf("  alg ops n=64: addsub=%.3e neg=%.3e adj=%.3e const=%.3e (tol=%.1e) | mul=%.3e mul_adj=%.3e (tol=%.1e) | mul_sa=%.3e (tol=%.1e)\n",
           e_addsub, e_neg, e_adj, e_const, TOL_ALG_LIN, e_mul, e_mul_adj, TOL_ALG_MUL, e_mul_sa, TOL_ALG_MUL_SA);
    CHECK(e_addsub < TOL_ALG_LIN, "fft_add/sub roundtrip");
    CHECK(e_neg < TOL_ALG_LIN, "fft_neg cancels fft_add");
    CHECK(e_adj < TOL_ALG_LIN, "fft_adj matches Hermitian adjoint eq. (3.6)");
    CHECK(e_mul < TOL_ALG_MUL, "fft_mul matches schoolbook");
    CHECK(e_mul_adj < TOL_ALG_MUL, "fft_mul_adj matches a * b*");
    CHECK(e_mul_sa < TOL_ALG_MUL_SA, "fft_mul_selfadj matches a * (b*b*)");
    CHECK(e_const < TOL_ALG_LIN, "fft_mul_const scales accurately");
}

static void falcon_fft_div(double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;
    for (i = 0u; i < hn; i++) {
        double a_re = a[i];
        double a_im = a[i + hn];
        double b_re = b[i];
        double b_im = b[i + hn];
        double inv = 1.0 / (b_re * b_re + b_im * b_im);
        a[i] = (a_re * b_re + a_im * b_im) * inv;
        a[i + hn] = (a_im * b_re - a_re * b_im) * inv;
    }
}

static void falcon_fft_round_to_i16(int16_t *dst, const double *src, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        dst[i] = (int16_t)rint(src[i]);
    }
}

static void test_fft_div_invnorm2(void)
{
    unsigned logn = 4u;
    size_t n = 16u;
    double a[16], b[16], fa[16], fb[16], fq[16], invn[16], check[16];
    double e_div, e_invn;
    size_t i;

    for (i = 0u; i < n; i++) {
        a[i] = (double)((int)(i * 7u % 19u) - 9);
        b[i] = (double)((int)(i * 3u % 7u) - 3);
    }
    b[0] = 20.0;

    memcpy(fa, a, sizeof(fa));
    memcpy(fb, b, sizeof(fb));
    falcon_fft(fa, logn);
    falcon_fft(fb, logn);

    memcpy(fq, fa, sizeof(fq));
    falcon_fft_div(fq, fb, logn);
    falcon_fft_mul(fq, fb, logn);
    falcon_ifft(fq, logn);
    e_div = max_abs_diff(fq, a, n);

    falcon_fft_invnorm2(invn, fa, fb, logn);
    falcon_fft_add_mul_adj_self(check, fa, fb, logn);
    falcon_fft_mul_selfadj(check, invn, logn);
    falcon_ifft(check, logn);
    {
        double one[16] = { 1.0 };
        e_invn = max_abs_diff(check, one, n);
    }

    printf("  div/invnorm2 n=16: div_err=%.3e invnorm2_err=%.3e (tol=%.1e)\n",
           e_div, e_invn, TOL_DIV);
    CHECK(e_div < TOL_DIV, "fft_div * b == a");
    CHECK(e_invn < TOL_DIV, "invnorm2 * (aa* + bb*) == 1");
}

static void test_fft_ldl_helpers(void)
{
    double g00[16], g01[16], g11[16], l10[16], d11[16];
    double recon01[16], recon11[16], tmp[16];
    double e01, e11;

    memcpy(g00, ORACLE_N16_G00, sizeof(g00));
    memcpy(g01, ORACLE_N16_G01, sizeof(g01));
    memcpy(g11, ORACLE_N16_G11, sizeof(g11));
    falcon_fft(g00, 4u);
    falcon_fft(g01, 4u);
    falcon_fft(g11, 4u);

    falcon_fft_ldl_mv(d11, l10, g00, g01, g11, 4u);

    memcpy(recon01, l10, sizeof(recon01));
    falcon_fft_mul_selfadj(recon01, g00, 4u);
    memcpy(tmp, g01, sizeof(tmp));
    falcon_fft_adj(tmp, 4u);
    e01 = max_abs_diff(recon01, tmp, 16u);

    memcpy(recon11, l10, sizeof(recon11));
    falcon_fft_mul_adj(recon11, l10, 4u);
    falcon_fft_mul_selfadj(recon11, g00, 4u);
    falcon_fft_add(recon11, d11, 4u);
    e11 = max_abs_diff(recon11, g11, 16u);

    printf("  LDL* identity n=16: G10_err=%.3e G11_err=%.3e (tol=%.1e)\n",
           e01, e11, TOL_LDL_ID);
    CHECK(e01 < TOL_LDL_ID, "LDL* identity: L10*D00 == G10");
    CHECK(e11 < TOL_LDL_ID, "LDL* identity: L10*D00*L10* + D11 == G11");
}

static void test_fft_convert(void)
{
    int8_t s8[8] = { -127, -1, 0, 1, 42, -42, 126, 127 };
    uint16_t u16[8] = { 0u, 1u, 6144u, 6145u, 10000u, 12287u, 12288u, 123u };
    double d[8], dr[8];
    int64_t r64[8];
    int16_t r16[8];
    size_t i;

    falcon_fft_from_i8(d, s8, 3u);
    for (i = 0u; i < 8u; i++) {
        CHECK(d[i] == (double)s8[i], "from_i8 exact");
    }

    falcon_fft_from_u16(d, u16, 3u);
    for (i = 0u; i < 8u; i++) {
        CHECK(d[i] == (double)u16[i], "from_u16 exact");
    }

    dr[0] = -2.6; dr[1] = -2.4; dr[2] = -0.5; dr[3] = 0.0;
    dr[4] = 0.5; dr[5] = 1.6; dr[6] = 1234.4; dr[7] = -1234.7;
    falcon_fft_round_to_i64(r64, dr, 3u);
    falcon_fft_round_to_i16(r16, dr, 3u);
    CHECK(r64[0] == -3 && r64[1] == -2 && r64[3] == 0 && r64[5] == 2 && r64[6] == 1234 && r64[7] == -1235,
          "round_to_i64 rounds to nearest");
    CHECK(r16[0] == -3 && r16[1] == -2 && r16[3] == 0 && r16[5] == 2 && r16[6] == 1234 && r16[7] == -1235,
          "round_to_i16 rounds to nearest");
}

int main(void)
{
    test_fft_roundtrip();
    test_fft_oracle_multi_n();
    test_fft_split_merge();
    test_fft_alg_ops();
    test_fft_div_invnorm2();
    test_fft_ldl_helpers();
    test_fft_convert();

    printf("test_fft: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
