#include "falcon_internal.h"
#include <math.h>

/*
 * Algorithm 3 (HashToPoint, p. 30):
 * Absorb nonce || msg into SHAKE256, draw 16-bit big-endian integers t,
 * accept if t < 61445 (= 5 * 12289), and reduce mod 12289.
 * Variable-time loop: nonce and msg are public signature inputs.
 */
void falcon_hash_to_point(uint16_t *c,
                          const uint8_t *nonce, size_t nonce_len,
                          const uint8_t *msg, size_t msg_len,
                          unsigned logn)
{
    size_t n = (size_t)1u << logn;
    falcon_shake256_ctx sc;
    size_t k = 0u;

    falcon_shake256_init(&sc);
    if (nonce_len > 0u) {
        falcon_shake256_inject(&sc, nonce, nonce_len);
    }
    if (msg_len > 0u) {
        falcon_shake256_inject(&sc, msg, msg_len);
    }
    falcon_shake256_flip(&sc);

    while (k < n) {
        uint8_t buf[2];
        uint32_t t;
        falcon_shake256_extract(&sc, buf, 2u);
        t = ((uint32_t)buf[0] << 8u) | (uint32_t)buf[1];
        if (t < 61445u) {
            while (t >= (uint32_t)FALCON_Q) {
                t -= (uint32_t)FALCON_Q;
            }
            c[k++] = (uint16_t)t;
        }
    }
}

/*
 * Algorithm 11 (ffSampling_fft, p. 40):
 * Recursively sample z = (z0, z1) in split-complex FFT domain from target
 * t = (t0, t1) using normalized ffLDL tree T (leaves store sigma / sqrt(d)).
 * Order matches spec and refs/falcon.py: sample T1 first, update t0b, sample T0.
 * tmp must hold at least 6 * n doubles (zero heap).
 */
void falcon_ffsampling(double *z0, double *z1,
                       const double *t0, const double *t1,
                       const double *tree, double sigma_min,
                       falcon_prng *rng, unsigned logn, double *tmp)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t sub_sz;
    double *s0, *s1, *w0, *w1, *dt, *rec_tmp;

    if (logn == 0u) {
        double leaf_sigma = tree[0];
        z0[0] = (double)falcon_sampler_z(rng, t0[0], leaf_sigma, sigma_min);
        z1[0] = (double)falcon_sampler_z(rng, t1[0], leaf_sigma, sigma_min);
        return;
    }

    sub_sz = falcon_ffldl_treesize(logn - 1u);
    s0 = tmp;
    s1 = s0 + hn;
    w0 = s1 + hn;
    w1 = w0 + hn;
    dt = w1 + hn;
    rec_tmp = dt + n;

    /* First sample z1 from subtree T1. */
    falcon_fft_split(s0, s1, t1, logn);
    falcon_ffsampling(w0, w1, s0, s1, tree + n + sub_sz, sigma_min, rng, logn - 1u, rec_tmp);
    falcon_fft_merge(z1, w0, w1, logn);

    /* Update t0b = t0 + (t1 - z1) * L10 in FFT domain. */
    memcpy(dt, t1, n * sizeof(double));
    falcon_fft_sub(dt, z1, logn);
    falcon_fft_mul(dt, tree, logn);
    falcon_fft_add(dt, t0, logn);

    /* Then sample z0 from subtree T0. */
    falcon_fft_split(s0, s1, dt, logn);
    falcon_ffsampling(w0, w1, s0, s1, tree + n, sigma_min, rng, logn - 1u, rec_tmp);
    falcon_fft_merge(z0, w0, w1, logn);
}

/*
 * Exact compressed signature byte length per Algorithm 17 (Golomb-Rice):
 * 1 header byte + 40-byte nonce + ceil(sum_i (9 + (|s2[i]| >> 7)) / 8).
 * Precondition: |s2[i]| <= 2047 for all i.
 */
size_t falcon_sig_compress_bytes(const int16_t *s2, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t bits = 0u;
    size_t i;

    for (i = 0u; i < n; i++) {
        int32_t v = (int32_t)s2[i];
        uint32_t a = (uint32_t)((v < 0) ? -v : v);
        bits += 9u + ((size_t)a >> 7u);
    }
    return 1u + FALCON_NONCE_LEN + (bits + 7u) / 8u;
}

/*
 * Algorithm 10 (Sign, p. 39) with pre-expanded secret key (f, g, F, G, tree).
 * Rejects candidates with any |s0_i| > 2047 or |s1_i| > 2047 before narrowing
 * to int16_t, performs overflow-safe uint64_t norm check, and resamples if
 * fixed-length compression exceeds sbytelen.
 * Scratch requirements:
 *   ftmp: >= 16 * n doubles
 *   itmp: >= 2 * n int64_t
 *   ztmp: >= n uint16_t
 */
int falcon_sign_expanded(int16_t *s2_out, uint8_t *nonce_out,
                         const uint8_t *msg, size_t msg_len,
                         const int8_t *f, const int8_t *g,
                         const int8_t *F, const int8_t *G,
                         const double *tree, double sigma_min,
                         uint64_t sqnorm_bound, size_t sbytelen,
                         unsigned logn, falcon_prng *rng,
                         double *ftmp, int64_t *itmp, uint16_t *ztmp,
                         int *norm_resamples, int *comp_resamples)
{
    size_t n = (size_t)1u << logn;
    double *ff = ftmp;
    double *gg = ff + n;
    double *FF = gg + n;
    double *GG = FF + n;
    double *t0 = GG + n;
    double *t1 = t0 + n;
    double *z0 = t1 + n;
    double *z1 = z0 + n;
    double *s0 = z1 + n;
    double *s1 = s0 + n;
    double *rec_tmp = s1 + n;
    int64_t *s0_i = itmp;
    int64_t *s1_i = s0_i + n;
    double inv_q = 1.0 / (double)FALCON_Q;
    size_t i;

    if (norm_resamples != NULL) *norm_resamples = 0;
    if (comp_resamples != NULL) *comp_resamples = 0;

    /* Fresh 40-byte nonce from PRNG and HashToPoint. */
    falcon_prng_get_bytes(rng, nonce_out, FALCON_NONCE_LEN);
    falcon_hash_to_point(ztmp, nonce_out, FALCON_NONCE_LEN, msg, msg_len, logn);

    /* Basis polynomials in FFT domain. */
    falcon_fft_from_i8(ff, f, logn); falcon_fft(ff, logn);
    falcon_fft_from_i8(gg, g, logn); falcon_fft(gg, logn);
    falcon_fft_from_i8(FF, F, logn); falcon_fft(FF, logn);
    falcon_fft_from_i8(GG, G, logn); falcon_fft(GG, logn);

    /* Target t = (c, 0) * B^(-1) = (-c * F / q, c * f / q). */
    falcon_fft_from_u16(t0, ztmp, logn);
    falcon_fft(t0, logn);
    memcpy(t1, t0, n * sizeof(double));
    falcon_fft_mul(t0, FF, logn);
    falcon_fft_neg(t0, logn);
    falcon_fft_mul_const(t0, inv_q, logn);
    falcon_fft_mul(t1, ff, logn);
    falcon_fft_mul_const(t1, inv_q, logn);

    for (;;) {
        uint64_t sqnorm = 0ULL;
        int ok = 1;

        falcon_ffsampling(z0, z1, t0, t1, tree, sigma_min, rng, logn, rec_tmp);

        /* d0 = t0 - z0, d1 = t1 - z1 */
        falcon_fft_neg(z0, logn); falcon_fft_add(z0, t0, logn);
        falcon_fft_neg(z1, logn); falcon_fft_add(z1, t1, logn);

        /* s0 = d0 * g + d1 * G */
        memcpy(s0, z0, n * sizeof(double));
        falcon_fft_mul(s0, gg, logn);
        memcpy(rec_tmp, z1, n * sizeof(double));
        falcon_fft_mul(rec_tmp, GG, logn);
        falcon_fft_add(s0, rec_tmp, logn);

        /* s1 = -(d0 * f + d1 * F) */
        memcpy(s1, z0, n * sizeof(double));
        falcon_fft_mul(s1, ff, logn);
        memcpy(rec_tmp, z1, n * sizeof(double));
        falcon_fft_mul(rec_tmp, FF, logn);
        falcon_fft_add(s1, rec_tmp, logn);
        falcon_fft_neg(s1, logn);

        falcon_ifft(s0, logn);
        falcon_ifft(s1, logn);
        falcon_fft_round_to_i64(s0_i, s0, logn);
        falcon_fft_round_to_i64(s1_i, s1, logn);

        /* Guard int16_t narrowing and compute overflow-safe squared norm. */
        for (i = 0u; i < n; i++) {
            int64_t v0 = s0_i[i];
            int64_t v1 = s1_i[i];
            if (v0 < -2047 || v0 > 2047 || v1 < -2047 || v1 > 2047) {
                ok = 0;
                break;
            }
            sqnorm += (uint64_t)(v0 * v0 + v1 * v1);
        }
        if (!ok || sqnorm > sqnorm_bound) {
            if (norm_resamples != NULL) (*norm_resamples)++;
            continue;
        }

        for (i = 0u; i < n; i++) {
            s2_out[i] = (int16_t)s1_i[i];
        }
        if (falcon_sig_compress_bytes(s2_out, logn) > sbytelen) {
            if (comp_resamples != NULL) (*comp_resamples)++;
            continue;
        }
        return FALCON_OK;
    }
}

/*
 * Dynamic signing = secret-key expansion (recompute G + ffLDL + normalize)
 * + falcon_sign_expanded. Wipes G_buf and tree_buf before returning.
 */
int falcon_sign_dyn(int16_t *s2_out, uint8_t *nonce_out,
                    const uint8_t *msg, size_t msg_len,
                    const int8_t *f, const int8_t *g, const int8_t *F,
                    double sigma, double sigma_min,
                    uint64_t sqnorm_bound, size_t sbytelen,
                    unsigned logn, falcon_prng *rng,
                    double *tree_buf, double *ftmp, int64_t *itmp, uint16_t *ztmp,
                    int *norm_resamples, int *comp_resamples)
{
    size_t n = (size_t)1u << logn;
    int8_t G_buf[1024];
    int rc;

    rc = falcon_ffldl_expand_sk(tree_buf, G_buf, f, g, F, sigma, logn, ftmp, ztmp);
    if (rc != FALCON_OK) {
        falcon_secure_wipe(G_buf, n);
        return rc;
    }
    rc = falcon_sign_expanded(s2_out, nonce_out, msg, msg_len,
                              f, g, F, G_buf, tree_buf, sigma_min,
                              sqnorm_bound, sbytelen, logn, rng,
                              ftmp, itmp, ztmp, norm_resamples, comp_resamples);
    falcon_secure_wipe(G_buf, n);
    falcon_secure_wipe(tree_buf, falcon_ffldl_treesize(logn) * sizeof(double));
    return rc;
}

/*
 * Raw NTT-based verifier:
 *   1. Check |s2[i]| <= 2047.
 *   2. Compute s1 = c - s2 * h mod (x^n + 1, q) and center-lift.
 *   3. Check |s1[i]| <= 2047 and sum(s1[i]^2 + s2[i]^2) <= sqnorm_bound.
 * tmp must hold at least 4 * n uint16_t elements.
 */
int falcon_verify_raw(const uint16_t *c, const int16_t *s2, const uint16_t *h,
                      unsigned logn, uint64_t sqnorm_bound, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    uint16_t *s2_q = tmp;
    uint16_t *prod = s2_q + n;
    uint16_t *s1_q = prod + n;
    uint16_t *mtmp = s1_q + n;
    uint64_t sqnorm = 0ULL;
    size_t i;

    for (i = 0u; i < n; i++) {
        int32_t v2 = (int32_t)s2[i];
        if (v2 < -2047 || v2 > 2047) {
            return FALCON_ERR_BADSIG;
        }
        s2_q[i] = (uint16_t)((v2 < 0) ? (v2 + (int32_t)FALCON_Q) : v2);
    }

    falcon_zq_poly_mul(prod, s2_q, h, logn, mtmp);
    falcon_zq_poly_sub(s1_q, c, prod, logn);

    for (i = 0u; i < n; i++) {
        int32_t v1 = (int32_t)falcon_mq_center(s1_q[i]);
        int32_t v2 = (int32_t)s2[i];
        if (v1 < -2047 || v1 > 2047) {
            return FALCON_ERR_BADSIG;
        }
        sqnorm += (uint64_t)((int64_t)v1 * (int64_t)v1 + (int64_t)v2 * (int64_t)v2);
    }
    return (sqnorm <= sqnorm_bound) ? FALCON_OK : FALCON_ERR_BADSIG;
}
