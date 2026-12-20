#include "falcon_internal.h"
#include <math.h>

/*
 * Size in doubles of the flattened ffLDL tree at degree n = 2^logn:
 * T(0) = 1, T(k) = 2^k + 2 * T(k - 1) => T(logn) = (logn + 1) * 2^logn.
 */
size_t falcon_ffldl_treesize(unsigned logn)
{
    return (size_t)(logn + 1u) * ((size_t)1u << logn);
}

/*
 * Compute Gram matrix G = B * B^* in split-complex FFT domain for
 * B = [[g, -f], [G, -F]]:
 *   G00 = g*g* + f*f*  (purely real)
 *   G01 = g*G* + f*F*
 *   G11 = G*G* + F*F*  (purely real)
 * tmp must hold at least 4 * n doubles.
 */
void falcon_ffldl_gram(double *g00, double *g01, double *g11,
                       const int8_t *f, const int8_t *g,
                       const int8_t *F, const int8_t *G,
                       unsigned logn, double *tmp)
{
    size_t n = (size_t)1u << logn;
    double *ff = tmp;
    double *gg = ff + n;
    double *FF = gg + n;
    double *GG = FF + n;

    falcon_fft_from_i8(ff, f, logn);
    falcon_fft_from_i8(gg, g, logn);
    falcon_fft_from_i8(FF, F, logn);
    falcon_fft_from_i8(GG, G, logn);

    falcon_fft(ff, logn);
    falcon_fft(gg, logn);
    falcon_fft(FF, logn);
    falcon_fft(GG, logn);

    falcon_fft_add_mul_adj_self(g00, gg, ff, logn);
    falcon_fft_add_mul_adj_self(g11, GG, FF, logn);

    /* G01 = g * conj(G) + f * conj(F) */
    memcpy(g01, gg, n * sizeof(double));
    falcon_fft_mul_adj(g01, GG, logn);
    falcon_fft_mul_adj(ff, FF, logn);
    falcon_fft_add(g01, ff, logn);
}

/*
 * Algorithm 9 (ffLDL*, p. 37): build flat preorder LDL* tree [L10 (n), T0, T1].
 * Leaves (logn == 0) store the raw scalar variance d = D00[0].
 * tmp must hold at least 4 * n doubles.
 * Recursion depth: logn + 1 (max 11 for Falcon-1024).
 */
void falcon_ffldl_build(double *tree, const double *g00, const double *g01,
                        const double *g11, unsigned logn, double *tmp)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    double *d11, *d00, *d01, *d10, *d11s;
    size_t sub_sz;

    if (logn == 0u) {
        tree[0] = g00[0];
        return;
    }

    d11 = tmp;
    falcon_fft_ldl_mv(d11, tree, g00, g01, g11, logn);

    if (logn == 1u) {
        tree[2] = g00[0];
        tree[3] = d11[0];
        return;
    }

    d00 = tmp + n;
    d01 = d00 + hn;
    sub_sz = falcon_ffldl_treesize(logn - 1u);

    falcon_fft_split(d00, d01, g00, logn);
    falcon_ffldl_build(tree + n, d00, d01, d00, logn - 1u, tmp + 2u * n);

    d10 = tmp + n;
    d11s = d10 + hn;
    falcon_fft_split(d10, d11s, d11, logn);
    falcon_ffldl_build(tree + n + sub_sz, d10, d11s, d10, logn - 1u, tmp + 2u * n);
}

/*
 * Normalize every ffLDL leaf from variance d to sigma / sqrt(d) (Q2).
 * Conversion to SamplerZ parameters (1/sigma, dss, ccs) is isolated in gauss.c.
 */
int falcon_ffldl_normalize(double *tree, double sigma, unsigned logn)
{
    if (logn == 0u) {
        double d = tree[0];
        if (!isfinite(d) || d <= 0.0) {
            return FALCON_ERR_INTERNAL;
        }
        tree[0] = sigma / sqrt(d);
        return FALCON_OK;
    }
    {
        size_t n = (size_t)1u << logn;
        size_t sub_sz = falcon_ffldl_treesize(logn - 1u);
        int rc = falcon_ffldl_normalize(tree + n, sigma, logn - 1u);
        if (rc != FALCON_OK) {
            return rc;
        }
        return falcon_ffldl_normalize(tree + n + sub_sz, sigma, logn - 1u);
    }
}

/*
 * Expand secret key (f, g, F) into normalized ffLDL tree and recomputed G.
 * ftmp must hold at least 7 * n doubles; ztmp must hold at least 5 * n uint16_t.
 */
int falcon_ffldl_expand_sk(double *tree, int8_t *G_out,
                           const int8_t *f, const int8_t *g, const int8_t *F,
                           double sigma, unsigned logn,
                           double *ftmp, uint16_t *ztmp)
{
    size_t n = (size_t)1u << logn;
    double *g00 = ftmp;
    double *g01 = g00 + n;
    double *g11 = g01 + n;
    double *wt = g11 + n;
    int rc;

    rc = falcon_keygen_complete_G(G_out, f, g, F, logn, ztmp);
    if (rc != FALCON_OK) {
        return rc;
    }
    falcon_ffldl_gram(g00, g01, g11, f, g, F, G_out, logn, wt);
    falcon_ffldl_build(tree, g00, g01, g11, logn, wt);
    return falcon_ffldl_normalize(tree, sigma, logn);
}
