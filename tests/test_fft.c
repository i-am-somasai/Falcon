#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "falcon_internal.h"
#include "fft_tables.h"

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
 * Our split-complex FFT performs k = log2(n) - 1 <= 9 radix-2 butterfly stages
 * with unit-modulus twiddles (|GM[idx]| = 1 to within ~u).
 * By standard Higham/Gentleman-Sande forward error analysis for radix-2 FFT:
 *   ||fl(FFT(x)) - FFT(x)||_2 <= c * k * u * ||FFT(x)||_2,
 * with c <= 6 accounting for non-FMA complex multiplication and addition.
 *
 * Derived test tolerances (conservative upper bounds on worst-case component error):
 *  - TOL_RT (FFT/iFFT roundtrip, n <= 1024, ||a||_inf <= 127):
 *      2 * c * k * u * sqrt(n) * ||a||_inf ~= 2*6*9*1.11e-16*32*127 ~= 4.9e-11
 *      -> TOL_RT = 1e-10 (exact integer rounding margin > 10^9).
 *  - TOL_ALG (add/sub/neg/adj/mul/mul_adj/mul_selfadj/const, n <= 64, |a_i|,|b_i| <= 20):
 *      ||c||_inf <= n * 400 = 25600; relative error <= 30 * u * log2(n) ~= 2e-14
 *      -> absolute tolerance TOL_ALG = 1e-9 (relative < 4e-14).
 *  - TOL_DIV (division & invnorm2 against well-conditioned divisor, |b(z)| >= 5):
 *      Forward error amplifies by cond ~ max|a(z)| / min|b(z)|^2 <= ~500
 *      -> TOL_DIV = 1e-9.
 *  - TOL_ORACLE (cross-check against refs/falcon.py/fft.py for n = 8):
 *      Different twiddle computation order introduces ~10 * u * ||x||_inf ~= 6e-14
 *      -> TOL_ORACLE = 1e-11.
 */
static const double TOL_RT = 1e-10;
static const double TOL_ALG = 1e-9;
static const double TOL_DIV = 1e-9;
static const double TOL_ORACLE = 1e-11;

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
 * Layout converter between refs/falcon.py/fft.py complex-list ordering and
 * our split-complex half-spectrum bit-reversed layout (for n = 8, logn = 3).
 *
 * falcon.py evaluates roots exp(i*pi*(2*k+1)/8) in index order k = [0,4,6,2,7,3,1,5].
 * Notice roots k and 7-k are complex conjugates (Im > 0 for k = 0,1,2,3).
 * Our split-complex layout stores evaluations at roots exp(i*pi*bitrev10(4+u)/1024),
 * i.e. k = [0, 2, 1, 3] for u = 0, 1, 2, 3.
 */
static void convert_falcon_py_n8_to_sc(double out[8], const double py_re[8], const double py_im[8])
{
    /* falcon.py evaluates roots exp(i*pi*(2*k+1)/8) at k = [0, 4, 6, 2, 7, 3, 1, 5].
     * Our split-complex half-spectrum stores k = [0, 4, 2, 6] directly, so
     * u = {0, 1, 2, 3} maps directly to py[{0, 1, 3, 2}]. */
    static const unsigned py_idx[4] = { 0u, 1u, 3u, 2u };
    unsigned u;
    for (u = 0u; u < 4u; u++) {
        out[u] = py_re[py_idx[u]];
        out[u + 4u] = py_im[py_idx[u]];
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
            if (e > worst) {
                worst = e;
            }
        }
    }
    CHECK(worst < TOL_RT, "FFT/iFFT roundtrip error < 1e-10 for logn=1..10");

    /* Cross-check direct FFT output against refs/falcon.py/fft.py (n = 8) via layout converter */
    {
        static const double a[8] = { 2.0, -3.0, 5.0, -7.0, 11.0, -13.0, 17.0, -19.0 };
        static const double fa_py_re[8] = {
            10.592891740132567, -23.563454488609686, 11.064939097012285, 9.905623651464833,
            10.592891740132567, -23.563454488609686, 11.064939097012285, 9.905623651464833
        };
        static const double fa_py_im[8] = {
            -0.340276976153678, 53.452975348361775, 8.115331881842456, -17.22803025405056,
            0.340276976153678, -53.452975348361775, -8.115331881842456, 17.22803025405056
        };
        double got[8], exp[8];
        memcpy(got, a, sizeof(got));
        falcon_fft(got, 3u);
        convert_falcon_py_n8_to_sc(exp, fa_py_re, fa_py_im);
        CHECK(max_abs_diff(got, exp, 8u) < TOL_ORACLE, "FFT(n=8) matches falcon.py via layout converter");
    }
    /* Verify twiddle table unit-modulus invariant */
    CHECK(fabs(FALCON_FFT_GM_RE[1] * FALCON_FFT_GM_RE[1] + FALCON_FFT_GM_IM[1] * FALCON_FFT_GM_IM[1] - 1.0) < 1e-15,
          "FFT twiddle table unit norm");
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
    CHECK(worst_split < TOL_RT, "splitfft commutes with coef split (Fig. 3.2) for logn=1..10");
    CHECK(worst_merge < TOL_RT, "mergefft inverts splitfft for logn=1..10");
}

static void test_fft_alg_ops(void)
{
    unsigned logn = 6u;
    size_t n = (size_t)1u << logn;
    double a[64], b[64], fa[64], fb[64], fc[64], sb[64], b_adj[64];
    double s_self[64], fs_self[64];
    uint32_t rng = 0x55AA55AAu;
    size_t i;

    for (i = 0u; i < n; i++) {
        a[i] = (double)((int)(xorshift32(&rng) % 41u) - 20);
        b[i] = (double)((int)(xorshift32(&rng) % 41u) - 20);
    }
    poly_adj_coef(b_adj, b, n);

    /* Self-adjoint polynomial s = b * b* (purely real in FFT) */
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
    CHECK(max_abs_diff(fc, fa, n) < TOL_ALG, "fft_add/sub roundtrip");

    /* neg */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_neg(fc, logn);
    falcon_fft_add(fc, fa, logn);
    {
        double zero[64] = { 0.0 };
        CHECK(max_abs_diff(fc, zero, n) < TOL_ALG, "fft_neg cancels fft_add");
    }

    /* adj */
    memcpy(fc, fb, sizeof(fc));
    falcon_fft_adj(fc, logn);
    falcon_ifft(fc, logn);
    CHECK(max_abs_diff(fc, b_adj, n) < TOL_ALG, "fft_adj matches Hermitian adjoint eq. (3.6)");

    /* mul */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_mul(fc, fb, logn);
    falcon_ifft(fc, logn);
    schoolbook_mul_f64(sb, a, b, n);
    CHECK(max_abs_diff(fc, sb, n) < TOL_ALG, "fft_mul matches schoolbook");

    /* mul_adj */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_mul_adj(fc, fb, logn);
    falcon_ifft(fc, logn);
    schoolbook_mul_f64(sb, a, b_adj, n);
    CHECK(max_abs_diff(fc, sb, n) < TOL_ALG, "fft_mul_adj matches a * b*");

    /* mul_selfadj */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_mul_selfadj(fc, fs_self, logn);
    falcon_ifft(fc, logn);
    schoolbook_mul_f64(sb, a, s_self, n);
    CHECK(max_abs_diff(fc, sb, n) < TOL_ALG, "fft_mul_selfadj matches a * (b*b*)");

    /* mul_const */
    memcpy(fc, fa, sizeof(fc));
    falcon_fft_mul_const(fc, 3.25, logn);
    falcon_ifft(fc, logn);
    for (i = 0u; i < n; i++) {
        sb[i] = 3.25 * a[i];
    }
    CHECK(max_abs_diff(fc, sb, n) < TOL_ALG, "fft_mul_const scales accurately");
}

static void test_fft_div_invnorm2(void)
{
    unsigned logn = 4u;
    size_t n = 16u;
    double a[16], b[16], fa[16], fb[16], fq[16], invn[16], check[16];
    size_t i;

    for (i = 0u; i < n; i++) {
        a[i] = (double)((int)(i * 7u % 19u) - 9);
        b[i] = (double)((int)(i * 3u % 7u) - 3);
    }
    b[0] = 20.0; /* strictly diagonally dominant -> well-conditioned divisor */

    memcpy(fa, a, sizeof(fa));
    memcpy(fb, b, sizeof(fb));
    falcon_fft(fa, logn);
    falcon_fft(fb, logn);

    /* div: (a / b) * b == a */
    memcpy(fq, fa, sizeof(fq));
    falcon_fft_div(fq, fb, logn);
    falcon_fft_mul(fq, fb, logn);
    falcon_ifft(fq, logn);
    CHECK(max_abs_diff(fq, a, n) < TOL_DIV, "fft_div * b == a");

    /* invnorm2: (a*a* + b*b*) * invnorm2(a, b) == 1 */
    falcon_fft_invnorm2(invn, fa, fb, logn);
    falcon_fft_add_mul_adj_self(check, fa, fb, logn);
    falcon_fft_mul_selfadj(check, invn, logn);
    falcon_ifft(check, logn);
    {
        double one[16] = { 1.0 };
        CHECK(max_abs_diff(check, one, n) < TOL_DIV, "invnorm2 * (aa* + bb*) == 1");
    }
}

static void test_fft_ldl_helpers(void)
{
    /* Cross-check Algorithm 8 (LDL*) against refs/falcon.py/ffsampling.py (n = 8) */
    static const double g00_c[8] = { 20.0, 1.0, -2.0, 0.0, 0.0, 0.0, 2.0, -1.0 };
    static const double g01_c[8] = { 3.0, -1.0, 2.0, 0.5, -1.0, 0.0, 1.5, -0.5 };
    static const double g11_c[8] = { 25.0, -2.0, 1.0, 0.0, 0.0, 0.0, -1.0, 2.0 };
    static const double EXP_L10[8] = {
        0.158159431562018, 0.013950591244051333, -0.056580144218727174, 0.0010710942958461027,
        0.03354996902065728, -0.014754735884625003, -0.11476198636908934, 0.06077553818368775
    };
    static const double EXP_D11[8] = {
        24.102449345478995, -1.7748708095495487, 1.0623113226201935, -0.266456951896331,
        0.0, 0.26645695189633084, -1.0623113226201932, 1.7748708095495487
    };

    double g00[8], g01[8], g11[8], l10[8], d11[8];
    double recon01[8], recon11[8], tmp[8];

    memcpy(g00, g00_c, sizeof(g00));
    memcpy(g01, g01_c, sizeof(g01));
    memcpy(g11, g11_c, sizeof(g11));
    falcon_fft(g00, 3u);
    falcon_fft(g01, 3u);
    falcon_fft(g11, 3u);

    falcon_fft_ldl_mv(d11, l10, g00, g01, g11, 3u);

    /* Verify LDL* == G directly in FFT domain:
     *   G10 = L10 * D00 (= g01*)
     *   G11 = L10 * D00 * L10* + D11 */
    memcpy(recon01, l10, sizeof(recon01));
    falcon_fft_mul_selfadj(recon01, g00, 3u);
    memcpy(tmp, g01, sizeof(tmp));
    falcon_fft_adj(tmp, 3u);
    CHECK(max_abs_diff(recon01, tmp, 8u) < TOL_ORACLE, "LDL* identity: L10*D00 == G10");

    memcpy(recon11, l10, sizeof(recon11));
    falcon_fft_mul_adj(recon11, l10, 3u);
    falcon_fft_mul_selfadj(recon11, g00, 3u);
    falcon_fft_add(recon11, d11, 3u);
    CHECK(max_abs_diff(recon11, g11, 8u) < TOL_ORACLE, "LDL* identity: L10*D00*L10* + D11 == G11");

    /* Compare coefficient-domain L10 and D11 against falcon.py oracle */
    falcon_ifft(l10, 3u);
    falcon_ifft(d11, 3u);
    CHECK(max_abs_diff(l10, EXP_L10, 8u) < TOL_ORACLE, "LDL* L10 matches falcon.py oracle");
    CHECK(max_abs_diff(d11, EXP_D11, 8u) < TOL_ORACLE, "LDL* D11 matches falcon.py oracle");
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
    test_fft_split_merge();
    test_fft_alg_ops();
    test_fft_div_invnorm2();
    test_fft_ldl_helpers();
    test_fft_convert();

    printf("test_fft: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
