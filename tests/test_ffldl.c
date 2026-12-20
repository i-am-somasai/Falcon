#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "falcon_internal.h"
#include "ffldl_oracle_vectors.h"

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

static const double SIGMA_512     = 165.7366171829776;
static const double SIGMIN_512    = 1.2778336969128337;
static const double SIGMA_1024    = 168.38857144654395;
static const double SIGMIN_1024   = 1.298280334344292;
static const double SIGMAX_FALCON = 1.8205;

static void init_fixed_prng(falcon_prng *rng, const char *label)
{
    falcon_shake256_ctx sc;
    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)label, strlen(label));
    falcon_shake256_flip(&sc);
    falcon_prng_seed(rng, &sc);
}

static double max_abs_diff(const double *a, const double *b, size_t len)
{
    double m = 0.0;
    size_t i;
    for (i = 0u; i < len; i++) {
        double d = fabs(a[i] - b[i]);
        if (d > m) m = d;
    }
    return m;
}

/*
 * Independent integer-domain schoolbook Gram matrix computation directly from
 * B = [[g, -f], [G, -F]] mod (x^n + 1). Shares zero code with falcon_ffldl_gram
 * or falcon_ffldl_build.
 */
static void schoolbook_mul_adj_i8(double *out_coeffs, const int8_t *a,
                                  const int8_t *b, size_t n)
{
    size_t i, j;
    for (i = 0u; i < n; i++) {
        out_coeffs[i] = 0.0;
    }
    /* adj(b)(x) = b[0] - sum_{j=1}^{n-1} b[n-j] * x^j mod (x^n + 1) */
    for (i = 0u; i < n; i++) {
        int64_t ai = (int64_t)a[i];
        for (j = 0u; j < n; j++) {
            int64_t bj_adj = (j == 0u) ? (int64_t)b[0] : -(int64_t)b[n - j];
            size_t k = i + j;
            if (k < n) {
                out_coeffs[k] += (double)(ai * bj_adj);
            } else {
                out_coeffs[k - n] -= (double)(ai * bj_adj);
            }
        }
    }
}

static void schoolbook_gram_i8(double *g00_c, double *g01_c, double *g11_c,
                               const int8_t *f, const int8_t *g,
                               const int8_t *F, const int8_t *G, size_t n)
{
    static double t[1024];
    size_t i;

    schoolbook_mul_adj_i8(g00_c, g, g, n);
    schoolbook_mul_adj_i8(t, f, f, n);
    for (i = 0u; i < n; i++) g00_c[i] += t[i];

    schoolbook_mul_adj_i8(g01_c, g, G, n);
    schoolbook_mul_adj_i8(t, f, F, n);
    for (i = 0u; i < n; i++) g01_c[i] += t[i];

    schoolbook_mul_adj_i8(g11_c, G, G, n);
    schoolbook_mul_adj_i8(t, F, F, n);
    for (i = 0u; i < n; i++) g11_c[i] += t[i];
}

/*
 * Recursively reconstruct the Gram matrix G = [[g00, g01], [g01*, g11]]
 * from a raw (unnormalized) ffLDL tree via bottom-up merge + scalar LDL*.
 * Does not call ffldl_build, falcon_fft_ldl_mv, or falcon_ffldl_gram.
 */
static void reconstruct_gram_from_tree(double *g00, double *g01, double *g11,
                                       const double *tree, unsigned logn,
                                       double *tmp)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;

    if (logn == 1u) {
        double lr = tree[0], li = tree[1];
        double d0 = tree[2], d1 = tree[3];
        g00[0] = d0;
        g00[1] = 0.0;
        g01[0] = lr * d0;
        g01[1] = -li * d0; /* G01 = conj(L10) * D00 */
        g11[0] = d1 + (lr * lr + li * li) * d0;
        g11[1] = 0.0;
        return;
    }
    {
        size_t sub_sz = falcon_ffldl_treesize(logn - 1u);
        const double *l10 = tree;
        double *d00 = tmp;
        double *d01 = d00 + hn;
        double *d10 = d01 + hn;
        double *d11s = d10 + hn;
        double *d11_full = d11s + hn;
        double *rec_tmp = d11_full + n;

        reconstruct_gram_from_tree(d00, d01, d11_full, tree + n, logn - 1u, rec_tmp);
        falcon_fft_merge(g00, d00, d01, logn);

        reconstruct_gram_from_tree(d10, d11s, d11_full, tree + n + sub_sz, logn - 1u, rec_tmp);
        falcon_fft_merge(d11_full, d10, d11s, logn);

        for (i = 0u; i < hn; i++) {
            double lr = l10[i], li = l10[i + hn];
            double g0 = g00[i];
            g01[i] = lr * g0;
            g01[i + hn] = -li * g0;
            g11[i] = d11_full[i] + (lr * lr + li * li) * g0;
            g11[i + hn] = 0.0;
        }
    }
}

static void check_leaves_in_range(const double *tree, unsigned logn,
                                  double lo, double hi,
                                  double *obs_min, double *obs_max, int *bad)
{
    if (logn == 0u) {
        double v = tree[0];
        if (v < *obs_min) *obs_min = v;
        if (v > *obs_max) *obs_max = v;
        if (!isfinite(v) || v < lo || v > hi) {
            (*bad)++;
        }
        return;
    }
    {
        size_t n = (size_t)1u << logn;
        size_t sub_sz = falcon_ffldl_treesize(logn - 1u);
        check_leaves_in_range(tree + n, logn - 1u, lo, hi, obs_min, obs_max, bad);
        check_leaves_in_range(tree + n + sub_sz, logn - 1u, lo, hi, obs_min, obs_max, bad);
    }
}

static void test_treesize_and_edge_cases(void)
{
    unsigned logn;
    for (logn = 0u; logn <= 10u; logn++) {
        size_t expected = (size_t)(logn + 1u) * ((size_t)1u << logn);
        CHECK(falcon_ffldl_treesize(logn) == expected, "ffldl_treesize == (logn+1)*2^logn");
    }
    CHECK(falcon_ffldl_treesize(9u) == 5120u, "Falcon-512 treesize == 5120");
    CHECK(falcon_ffldl_treesize(10u) == 11264u, "Falcon-1024 treesize == 11264");

    /* logn = 0 leaf-only build & normalize */
    {
        double g00[1] = { 16.0 }, tree[1] = { 0.0 }, tmp[4];
        falcon_ffldl_build(tree, g00, g00, g00, 0u, tmp);
        CHECK(tree[0] == 16.0, "logn=0 build copies g00[0]");
        CHECK(falcon_ffldl_normalize(tree, 12.0, 0u) == FALCON_OK && tree[0] == 3.0,
              "logn=0 normalize computes sigma/sqrt(d)");
    }

    /* normalize rejects non-positive and NaN leaves */
    {
        double bad_zero[4] = { 0.0, 0.0, 0.0, 4.0 };
        double bad_neg[4] = { 0.0, 0.0, 4.0, -1.0 };
        double bad_nan[4] = { 0.0, 0.0, NAN, 4.0 };
        CHECK(falcon_ffldl_normalize(bad_zero, 150.0, 1u) == FALCON_ERR_INTERNAL,
              "normalize rejects zero leaf");
        CHECK(falcon_ffldl_normalize(bad_neg, 150.0, 1u) == FALCON_ERR_INTERNAL,
              "normalize rejects negative leaf");
        CHECK(falcon_ffldl_normalize(bad_nan, 150.0, 1u) == FALCON_ERR_INTERNAL,
              "normalize rejects NaN leaf");
    }

    /* expand_sk rejects non-invertible f */
    {
        int8_t bad4[4] = { -79, 117, 0, 0 };
        int8_t g4[4] = { 1, 0, 0, 0 };
        int8_t G_out[4];
        double tree[12], ftmp[7u * 4u];
        uint16_t ztmp[5u * 4u];
        CHECK(falcon_ffldl_expand_sk(tree, G_out, bad4, g4, g4, 150.0, 2u, ftmp, ztmp) != FALCON_OK,
              "expand_sk rejects non-invertible f");
    }
}

static void check_oracle_case(unsigned logn, const int8_t *f, const int8_t *g,
                              const int8_t *F, const int8_t *G, double sigma,
                              const double *exp_g00, const double *exp_g01,
                              const double *exp_g11,
                              const double *exp_raw, const double *exp_norm,
                              double tol_gram, double tol_raw, double tol_norm)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t tsz = falcon_ffldl_treesize(logn);
    double g00[64], g01[64], g11[64], tmp[8u * 64u];
    double tree_raw[448], tree_norm[448], tree_exp[448];
    int8_t G_rec[64];
    double ftmp[7u * 64u];
    uint16_t ztmp[5u * 64u];
    double e_g00, e_g01, e_g11, e_raw, e_norm, max_det_err = 0.0;
    double q2 = (double)FALCON_Q * (double)FALCON_Q;
    size_t i;

    falcon_ffldl_gram(g00, g01, g11, f, g, F, G, logn, tmp);
    e_g00 = max_abs_diff(g00, exp_g00, n);
    e_g01 = max_abs_diff(g01, exp_g01, n);
    e_g11 = max_abs_diff(g11, exp_g11, n);

    for (i = 0u; i < hn; i++) {
        double det = g00[i] * g11[i] - (g01[i] * g01[i] + g01[i + hn] * g01[i + hn]);
        double de = fabs(det - q2) / q2;
        if (de > max_det_err) max_det_err = de;
        CHECK(g00[i + hn] == 0.0 && g11[i + hn] == 0.0, "Gram diagonal purely real");
    }

    falcon_ffldl_build(tree_raw, g00, g01, g11, logn, tmp);
    e_raw = max_abs_diff(tree_raw, exp_raw, tsz);

    memcpy(tree_norm, tree_raw, tsz * sizeof(double));
    CHECK(falcon_ffldl_normalize(tree_norm, sigma, logn) == FALCON_OK, "ffldl_normalize ok");
    e_norm = max_abs_diff(tree_norm, exp_norm, tsz);

    CHECK(falcon_ffldl_expand_sk(tree_exp, G_rec, f, g, F, sigma, logn, ftmp, ztmp) == FALCON_OK &&
          memcmp(G_rec, G, n) == 0 &&
          memcmp(tree_exp, tree_norm, tsz * sizeof(double)) == 0,
          "expand_sk matches full-basis gram+build+normalize bit-for-bit");

    printf("  oracle n=%2u: gram=(%.3e,%.3e,%.3e) det_rel=%.3e raw=%.3e norm=%.3e\n",
           (unsigned)n, e_g00, e_g01, e_g11, max_det_err, e_raw, e_norm);
    CHECK(e_g00 <= tol_gram && e_g01 <= tol_gram && e_g11 <= tol_gram,
          "Gram matrix matches falcon.py oracle");
    CHECK(max_det_err <= 1e-12, "Gram determinant G00*G11-|G01|^2 == q^2");
    CHECK(e_raw <= tol_raw, "raw ffLDL tree matches falcon.py oracle");
    CHECK(e_norm <= tol_norm, "normalized ffLDL tree matches falcon.py oracle");
}

static void test_falcon_py_oracles(void)
{
    /* Tolerances set to ~17-40x observed max errors (exact integer inputs in Gram). */
    check_oracle_case(3u, FFO_N8_f, FFO_N8_g, FFO_N8_F, FFO_N8_G, FFO_N8_SIGMA,
                      FFO_N8_G00, FFO_N8_G01, FFO_N8_G11,
                      FFO_N8_TREE_RAW, FFO_N8_TREE_NORM,
                      5.0e-10, 2.0e-10, 5.0e-14);
    check_oracle_case(4u, FFO_N16_f, FFO_N16_g, FFO_N16_F, FFO_N16_G, FFO_N16_SIGMA,
                      FFO_N16_G00, FFO_N16_G01, FFO_N16_G11,
                      FFO_N16_TREE_RAW, FFO_N16_TREE_NORM,
                      2.0e-9, 5.0e-10, 5.0e-14);
    check_oracle_case(6u, FFO_N64_f, FFO_N64_g, FFO_N64_F, FFO_N64_G, FFO_N64_SIGMA,
                      FFO_N64_G00, FFO_N64_G01, FFO_N64_G11,
                      FFO_N64_TREE_RAW, FFO_N64_TREE_NORM,
                      5.0e-9, 1.0e-9, 5.0e-13);
}

static void test_real_keys_512_1024(void)
{
    static uint64_t kg_sc[FALCON_KEYGEN_SCRATCH_SIZE(10u) / 8u];
    static double g00[1024], g01[1024], g11[1024];
    static double r00[1024], r01[1024], r11[1024];
    static double tree_raw[11264], tree_norm[11264], tree_exp[11264];
    static double tmp[8u * 1024u];
    static uint16_t ztmp[5u * 1024u];
    static int8_t f[1024], g[1024], F[1024], G[1024], G_rec[1024];
    static uint16_t h[1024];
    falcon_prng rng;
    size_t idx;

    init_fixed_prng(&rng, "falcon-phase6-ffldl-keys-v1");

    for (idx = 0u; idx < 2u; idx++) {
        unsigned logn = (idx == 0u) ? 9u : 10u;
        size_t n = (size_t)1u << logn;
        double sigma = (idx == 0u) ? SIGMA_512 : SIGMA_1024;
        double sigmin = (idx == 0u) ? SIGMIN_512 : SIGMIN_1024;
        size_t tsz = falcon_ffldl_treesize(logn);
        double obs_min = 1e30, obs_max = 0.0;
        double e00, e01, e11, max_g = 0.0;
        int bad_leaf = 0;
        size_t i;

        CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, logn,
                                    kg_sc, FALCON_KEYGEN_SCRATCH_SIZE(logn)) == FALCON_OK,
              "real keygen ok for ffLDL test");

        falcon_ffldl_gram(g00, g01, g11, f, g, F, G, logn, tmp);
        falcon_ffldl_build(tree_raw, g00, g01, g11, logn, tmp);

        /* Reconstruct G = B*B^* from raw ffLDL tree, convert to integer coeff domain,
         * and compare against independent schoolbook Gram matrix of (f,g,F,G). */
        reconstruct_gram_from_tree(r00, r01, r11, tree_raw, logn, tmp);
        falcon_ifft(r00, logn);
        falcon_ifft(r01, logn);
        falcon_ifft(r11, logn);
        schoolbook_gram_i8(g00, g01, g11, f, g, F, G, n);
        for (i = 0u; i < n; i++) {
            if (fabs(g00[i]) > max_g) max_g = fabs(g00[i]);
            if (fabs(g01[i]) > max_g) max_g = fabs(g01[i]);
            if (fabs(g11[i]) > max_g) max_g = fabs(g11[i]);
        }
        e00 = max_abs_diff(g00, r00, n) / max_g;
        e01 = max_abs_diff(g01, r01, n) / max_g;
        e11 = max_abs_diff(g11, r11, n) / max_g;

        memcpy(tree_norm, tree_raw, tsz * sizeof(double));
        CHECK(falcon_ffldl_normalize(tree_norm, sigma, logn) == FALCON_OK,
              "real key ffldl_normalize ok");

        check_leaves_in_range(tree_norm, logn, sigmin, SIGMAX_FALCON,
                              &obs_min, &obs_max, &bad_leaf);

        CHECK(falcon_ffldl_expand_sk(tree_exp, G_rec, f, g, F, sigma, logn, tmp, ztmp) == FALCON_OK &&
              memcmp(G_rec, G, n) == 0 &&
              memcmp(tree_exp, tree_norm, tsz * sizeof(double)) == 0,
              "real key expand_sk matches full-basis tree bit-for-bit");

        printf("  real n=%4u: treesize=%u recon_rel=(%.3e,%.3e,%.3e) leaf_sigma=[%.6f, %.6f] vs [%.6f, %.4f]\n",
               (unsigned)n, (unsigned)tsz, e00, e01, e11, obs_min, obs_max, sigmin, SIGMAX_FALCON);
        CHECK(e00 < 2.0e-14 && e01 < 2.0e-14 && e11 < 2.0e-14,
              "G = B*B^* reconstructed from tree matches Gram matrix");
        CHECK(bad_leaf == 0, "all normalized leaf sigmas lie in [sigma_min, sigma_max]");
    }
    falcon_prng_wipe(&rng);
}

int main(void)
{
    test_treesize_and_edge_cases();
    test_falcon_py_oracles();
    test_real_keys_512_1024();

    printf("test_ffldl: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
