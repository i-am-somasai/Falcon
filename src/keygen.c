#include "falcon_internal.h"
#include <math.h>

/*
 * Key generation constants (Section 2.6, Section 3.8.2, Section 3.11.5):
 *  - sigma* = 1.17 * sqrt(12289 / 8192) = 1.4330098052877311 (eq. 3.29)
 *  - 1.17^2 * q = 16822.4121 (eq. 2.11)
 *  - integer bound floor(1.17^2 * q) = 16822
 */
static const double FALCON_SIGMA_STAR = 1.4330098052877311;
static const double FALCON_SIGMIN_FG = 1.2778336969128337; /* <= sigma* <= 1.8205 */
static const double FALCON_BNORM_MAX = 16822.4121;
static const uint32_t FALCON_FG_SQNORM_MAX = 16822u;

unsigned falcon_max_fg_bits(unsigned logn)
{
    /* Section 3.11.5 (p. 49) */
    if (logn >= 10u) return 5u;
    if (logn >= 8u) return 6u;
    if (logn >= 6u) return 7u;
    return 8u;
}

/*
 * eq. (3.29), p. 34: sample each coefficient of f, g as the sum of 4096/n
 * independent samples from SamplerZ(0, sigma*).
 */
void falcon_keygen_sample_fg(falcon_prng *rng, int8_t *f, int8_t *g, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    unsigned draws = 1u << (12u - logn); /* 4096 / n */
    size_t i;
    unsigned k;

    for (i = 0u; i < n; i++) {
        int sf, sg;
        do {
            sf = 0;
            for (k = 0u; k < draws; k++) {
                sf += falcon_sampler_z(rng, 0.0, FALCON_SIGMA_STAR, FALCON_SIGMIN_FG);
            }
        } while (sf <= -128 || sf >= 128);
        f[i] = (int8_t)sf;

        do {
            sg = 0;
            for (k = 0u; k < draws; k++) {
                sg += falcon_sampler_z(rng, 0.0, FALCON_SIGMA_STAR, FALCON_SIGMIN_FG);
            }
        } while (sg <= -128 || sg >= 128);
        g[i] = (int8_t)sg;
    }
}

int falcon_keygen_check_res_odd(const int8_t *f, const int8_t *g, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    unsigned pf = 0u, pg = 0u;
    size_t i;
    for (i = 0u; i < n; i++) {
        pf ^= (unsigned)(f[i] & 1);
        pg ^= (unsigned)(g[i] & 1);
    }
    return (pf == 1u && pg == 1u) ? 1 : 0;
}

int falcon_keygen_check_fg_sqnorm(const int8_t *f, const int8_t *g, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    uint32_t norm = 0u;
    size_t i;
    for (i = 0u; i < n; i++) {
        int32_t fi = (int32_t)f[i];
        int32_t gi = (int32_t)g[i];
        norm += (uint32_t)(fi * fi + gi * gi);
    }
    return (norm <= FALCON_FG_SQNORM_MAX) ? 1 : 0;
}

int falcon_keygen_check_gs_norm(const int8_t *f, const int8_t *g, unsigned logn, double *tmp)
{
    size_t n = (size_t)1u << logn;
    double *rt1 = tmp;
    double *rt2 = rt1 + n;
    double *rt3 = rt2 + n;
    double bnorm = 0.0;
    size_t i;

    falcon_fft_from_i8(rt1, f, logn);
    falcon_fft_from_i8(rt2, g, logn);
    falcon_fft(rt1, logn);
    falcon_fft(rt2, logn);
    falcon_fft_invnorm2(rt3, rt1, rt2, logn);
    falcon_fft_adj(rt1, logn);
    falcon_fft_adj(rt2, logn);
    falcon_fft_mul_const(rt1, (double)FALCON_Q, logn);
    falcon_fft_mul_const(rt2, (double)FALCON_Q, logn);
    falcon_fft_mul_selfadj(rt1, rt3, logn);
    falcon_fft_mul_selfadj(rt2, rt3, logn);
    falcon_ifft(rt1, logn);
    falcon_ifft(rt2, logn);

    for (i = 0u; i < n; i++) {
        bnorm += rt1[i] * rt1[i] + rt2[i] * rt2[i];
    }
    return (bnorm < FALCON_BNORM_MAX) ? 1 : 0;
}

int falcon_keygen_check_ntru_eq(const int8_t *f, const int8_t *g,
                                const int8_t *F, const int8_t *G,
                                unsigned logn, int64_t *tmp)
{
    size_t n = (size_t)1u << logn;
    size_t i, j;

    memset(tmp, 0, n * sizeof(int64_t));
    for (i = 0u; i < n; i++) {
        int64_t fi = (int64_t)f[i];
        int64_t gi = (int64_t)g[i];
        for (j = 0u; j < n; j++) {
            int64_t t = fi * (int64_t)G[j] - gi * (int64_t)F[j];
            size_t k = i + j;
            if (k < n) {
                tmp[k] += t;
            } else {
                tmp[k - n] -= t;
            }
        }
    }
    if (tmp[0] != (int64_t)FALCON_Q) {
        return 0;
    }
    for (i = 1u; i < n; i++) {
        if (tmp[i] != 0) {
            return 0;
        }
    }
    return 1;
}

int falcon_keygen_check_fg_range(const int8_t *f, const int8_t *g,
                                 const int8_t *F, const int8_t *G, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    int lim_fg = 1 << (falcon_max_fg_bits(logn) - 1u);
    size_t i;

    for (i = 0u; i < n; i++) {
        if (f[i] <= -lim_fg || f[i] >= lim_fg ||
            g[i] <= -lim_fg || g[i] >= lim_fg ||
            F[i] == -128 || G[i] == -128) {
            return 0;
        }
    }
    return 1;
}

/*
 * Stage-1 schoolbook bigint polynomial multiplication mod (x^n + 1).
 * Replaced in Stage 2 (Phase 5b) by RNS/NTT.
 */
static int sb_bipoly_mul_mod_phi(falcon_bi *dst, const falcon_bi *a,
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

static size_t poly_max_bitlen(const falcon_bi *p, size_t n)
{
    size_t m = 0u, i;
    for (i = 0u; i < n; i++) {
        size_t b = falcon_bi_bitlen(&p[i]);
        if (b > m) m = b;
    }
    return m;
}

/*
 * Algorithm 7 (Reduce, p. 35) / Babai's floating-point scaled reduction
 * (Section 4.4.3, pp. 60-61).
 * ftmp must hold at least 6 * n doubles.
 */
int falcon_keygen_reduce(falcon_bi *F, falcon_bi *G,
                         const falcon_bi *f, const falcon_bi *g,
                         unsigned logn, double *ftmp,
                         uint32_t *bs, size_t bs_cap)
{
    size_t n = (size_t)1u << logn;
    double *ff = ftmp;
    double *gg = ff + n;
    double *FF = gg + n;
    double *GG = FF + n;
    double *invn = GG + n;
    double *kr = invn + n;
    size_t lcap = F[0].cap;
    falcon_bi kf, prod;
    int iter;

    if (bs_cap < 2u * lcap) {
        return FALCON_ERR_SIZE;
    }
    falcon_bi_init(&kf, bs, lcap);
    falcon_bi_init(&prod, bs + lcap, lcap);

    for (iter = 0; iter < 512; iter++) {
        size_t b_fg = poly_max_bitlen(f, n);
        size_t b_g = poly_max_bitlen(g, n);
        size_t b_F = poly_max_bitlen(F, n);
        size_t b_G = poly_max_bitlen(G, n);
        size_t max_fg = (b_fg > b_g) ? b_fg : b_g;
        size_t max_FG = (b_F > b_G) ? b_F : b_G;
        int e_fg = (int)max_fg;
        int e_FG = (int)max_FG;
        int shift = 0;
        int nonzero = 0;
        size_t i;

        if (max_FG + 2u < max_fg) {
            break;
        }
        if (e_FG > e_fg + 30) {
            shift = e_FG - e_fg - 30;
        }

        /* Scale f, g relative to 2^e_fg and F, G relative to 2^(e_fg + shift). */
        for (i = 0u; i < n; i++) {
            int ef = 0, eg = 0, eF = 0, eG = 0;
            double df = falcon_bi_to_double(&f[i], &ef);
            double dg = falcon_bi_to_double(&g[i], &eg);
            double dF = falcon_bi_to_double(&F[i], &eF);
            double dG = falcon_bi_to_double(&G[i], &eG);
            ff[i] = ldexp(df, ef - e_fg);
            gg[i] = ldexp(dg, eg - e_fg);
            FF[i] = ldexp(dF, eF - (e_fg + shift));
            GG[i] = ldexp(dG, eG - (e_fg + shift));
        }

        falcon_fft(ff, logn);
        falcon_fft(gg, logn);
        falcon_fft(FF, logn);
        falcon_fft(GG, logn);
        falcon_fft_invnorm2(invn, ff, gg, logn);
        falcon_fft_mul_adj(FF, ff, logn);
        falcon_fft_mul_adj(GG, gg, logn);
        memcpy(kr, FF, n * sizeof(double));
        falcon_fft_add(kr, GG, logn);
        falcon_fft_mul_selfadj(kr, invn, logn);
        falcon_ifft(kr, logn);

        for (i = 0u; i < n; i++) {
            double kv = rint(kr[i]);
            int64_t ki;
            size_t j;
            if (kv == 0.0 || !isfinite(kv)) {
                continue;
            }
            if (kv > 1e15 || kv < -1e15) {
                return FALCON_ERR_INTERNAL;
            }
            ki = (int64_t)kv;
            nonzero = 1;
            falcon_bi_from_i64(&kf, ki);
            if (shift > 0) {
                if (falcon_bi_lshift(&kf, &kf, (size_t)shift) != FALCON_OK) {
                    return FALCON_ERR_SIZE;
                }
            }
            for (j = 0u; j < n; j++) {
                size_t idx = i + j;
                int sub_sign = 0;
                if (idx >= n) {
                    idx -= n;
                    sub_sign = 1;
                }
                if (f[j].sign != 0) {
                    if (falcon_bi_mul(&prod, &kf, &f[j]) != FALCON_OK) return FALCON_ERR_SIZE;
                    if (sub_sign) {
                        if (falcon_bi_add(&F[idx], &F[idx], &prod) != FALCON_OK) return FALCON_ERR_SIZE;
                    } else {
                        if (falcon_bi_sub(&F[idx], &F[idx], &prod) != FALCON_OK) return FALCON_ERR_SIZE;
                    }
                }
                if (g[j].sign != 0) {
                    if (falcon_bi_mul(&prod, &kf, &g[j]) != FALCON_OK) return FALCON_ERR_SIZE;
                    if (sub_sign) {
                        if (falcon_bi_add(&G[idx], &G[idx], &prod) != FALCON_OK) return FALCON_ERR_SIZE;
                    } else {
                        if (falcon_bi_sub(&G[idx], &G[idx], &prod) != FALCON_OK) return FALCON_ERR_SIZE;
                    }
                }
            }
        }
        if (!nonzero) {
            break;
        }
        {
            size_t new_F = poly_max_bitlen(F, n);
            size_t new_G = poly_max_bitlen(G, n);
            size_t new_max = (new_F > new_G) ? new_F : new_G;
            if (shift == 0 && new_max >= max_FG) {
                break;
            }
            if (shift > 0 && new_max >= max_FG) {
                break;
            }
        }
    }
    return FALCON_OK;
}

static size_t depth_limb_cap(unsigned logn)
{
    /* Conservative per-depth cap for Stage 1 (n <= 64): doubles per level. */
    if (logn == 0u) return 40u;
    if (logn == 1u) return 40u;
    if (logn == 2u) return 24u;
    if (logn == 3u) return 14u;
    if (logn == 4u) return 9u;
    if (logn == 5u) return 6u;
    return 4u;
}

/*
 * Recursive Stage-1 NTRUSolve (Algorithm 6, p. 35) using caller-provided
 * uint32_t scratch arena (zero heap allocation).
 */
static int ntrusolve_rec(falcon_bi *F, falcon_bi *G,
                         const falcon_bi *f, const falcon_bi *g,
                         unsigned logn, uint32_t *bs, size_t bs_cap,
                         double *ftmp)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t lcap = depth_limb_cap(logn);
    size_t i, off = 0u;

    if (logn == 0u) {
        falcon_bi gcd_v, u, v;
        if (bs_cap < 3u * lcap + 8u * lcap) {
            return FALCON_ERR_SIZE;
        }
        falcon_bi_init(&gcd_v, bs + off, lcap); off += lcap;
        falcon_bi_init(&u,     bs + off, lcap); off += lcap;
        falcon_bi_init(&v,     bs + off, lcap); off += lcap;
        if (falcon_bi_binary_gcd(&gcd_v, &u, &v, &f[0], &g[0], bs + off, bs_cap - off) != FALCON_OK) {
            return FALCON_ERR_BADARG;
        }
        if (gcd_v.len != 1u || gcd_v.limbs[0] != 1u) {
            return FALCON_ERR_BADARG;
        }
        /* f*G - g*F = q with F = v*q, G = u*q */
        if (falcon_bi_mul_small(&F[0], &v, FALCON_Q) != FALCON_OK) return FALCON_ERR_SIZE;
        if (falcon_bi_mul_small(&G[0], &u, FALCON_Q) != FALCON_OK) return FALCON_ERR_SIZE;
        return FALCON_OK;
    }

    {
        size_t sub_lcap = depth_limb_cap(logn - 1u);
        size_t need = 4u * hn * sub_lcap + 4u * hn * lcap + 2u * n * lcap;
        falcon_bi f0[32], f1[32], sq0[32], sq1[32];
        falcon_bi fn[32], gn[32], Fn[32], Gn[32];
        falcon_bi lift[64], alt[64];

        if (hn > 32u || bs_cap < need) {
            return FALCON_ERR_SIZE;
        }

        for (i = 0u; i < hn; i++) {
            falcon_bi_init(&fn[i], bs + off, sub_lcap); off += sub_lcap;
            falcon_bi_init(&gn[i], bs + off, sub_lcap); off += sub_lcap;
            falcon_bi_init(&Fn[i], bs + off, sub_lcap); off += sub_lcap;
            falcon_bi_init(&Gn[i], bs + off, sub_lcap); off += sub_lcap;
        }
        for (i = 0u; i < hn; i++) {
            falcon_bi_init(&f0[i],  bs + off, lcap); off += lcap;
            falcon_bi_init(&f1[i],  bs + off, lcap); off += lcap;
            falcon_bi_init(&sq0[i], bs + off, lcap); off += lcap;
            falcon_bi_init(&sq1[i], bs + off, lcap); off += lcap;
        }

        /* Compute f' = N(f) = f0^2 - x * f1^2 */
        for (i = 0u; i < hn; i++) {
            if (falcon_bi_copy(&f0[i], &f[2u * i]) != FALCON_OK) return FALCON_ERR_SIZE;
            if (falcon_bi_copy(&f1[i], &f[2u * i + 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
        }
        if (sb_bipoly_mul_mod_phi(sq0, f0, f0, logn - 1u, bs + off, bs_cap - off) != FALCON_OK) return FALCON_ERR_SIZE;
        if (sb_bipoly_mul_mod_phi(sq1, f1, f1, logn - 1u, bs + off, bs_cap - off) != FALCON_OK) return FALCON_ERR_SIZE;
        if (falcon_bi_add(&fn[0], &sq0[0], &sq1[hn - 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
        for (i = 1u; i < hn; i++) {
            if (falcon_bi_sub(&fn[i], &sq0[i], &sq1[i - 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
        }

        /* Compute g' = N(g) = g0^2 - x * g1^2 */
        for (i = 0u; i < hn; i++) {
            if (falcon_bi_copy(&f0[i], &g[2u * i]) != FALCON_OK) return FALCON_ERR_SIZE;
            if (falcon_bi_copy(&f1[i], &g[2u * i + 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
        }
        if (sb_bipoly_mul_mod_phi(sq0, f0, f0, logn - 1u, bs + off, bs_cap - off) != FALCON_OK) return FALCON_ERR_SIZE;
        if (sb_bipoly_mul_mod_phi(sq1, f1, f1, logn - 1u, bs + off, bs_cap - off) != FALCON_OK) return FALCON_ERR_SIZE;
        if (falcon_bi_add(&gn[0], &sq0[0], &sq1[hn - 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
        for (i = 1u; i < hn; i++) {
            if (falcon_bi_sub(&gn[i], &sq0[i], &sq1[i - 1u]) != FALCON_OK) return FALCON_ERR_SIZE;
        }

        /* Recursive call; propagate failure immediately (Alg. 6 line 10). */
        if (ntrusolve_rec(Fn, Gn, fn, gn, logn - 1u, bs + off, bs_cap - off, ftmp) != FALCON_OK) {
            return FALCON_ERR_BADARG;
        }

        /* Reuse f0..sq1 region for lifting F(x) = F'(x^2)*g(-x), G(x) = G'(x^2)*f(-x) */
        off -= 4u * hn * lcap;
        for (i = 0u; i < n; i++) {
            falcon_bi_init(&lift[i], bs + off, F[0].cap); off += F[0].cap;
            falcon_bi_init(&alt[i],  bs + off, F[0].cap); off += F[0].cap;
        }

        for (i = 0u; i < hn; i++) {
            if (falcon_bi_copy(&lift[2u * i], &Fn[i]) != FALCON_OK) return FALCON_ERR_SIZE;
            falcon_bi_zero(&lift[2u * i + 1u]);
        }
        for (i = 0u; i < n; i++) {
            if (falcon_bi_copy(&alt[i], &g[i]) != FALCON_OK) return FALCON_ERR_SIZE;
            if ((i & 1u) != 0u) falcon_bi_neg(&alt[i]);
        }
        if (sb_bipoly_mul_mod_phi(F, lift, alt, logn, bs + off, bs_cap - off) != FALCON_OK) return FALCON_ERR_SIZE;

        for (i = 0u; i < hn; i++) {
            if (falcon_bi_copy(&lift[2u * i], &Gn[i]) != FALCON_OK) return FALCON_ERR_SIZE;
            falcon_bi_zero(&lift[2u * i + 1u]);
        }
        for (i = 0u; i < n; i++) {
            if (falcon_bi_copy(&alt[i], &f[i]) != FALCON_OK) return FALCON_ERR_SIZE;
            if ((i & 1u) != 0u) falcon_bi_neg(&alt[i]);
        }
        if (sb_bipoly_mul_mod_phi(G, lift, alt, logn, bs + off, bs_cap - off) != FALCON_OK) return FALCON_ERR_SIZE;

        return falcon_keygen_reduce(F, G, f, g, logn, ftmp, bs + off, bs_cap - off);
    }
}

int falcon_keygen_ntrusolve(int8_t *F, int8_t *G,
                            const int8_t *f, const int8_t *g,
                            unsigned logn, void *scratch, size_t sc_len)
{
    size_t n = (size_t)1u << logn;
    size_t lcap = depth_limb_cap(logn) + 4u;
    size_t ftmp_bytes = 6u * n * sizeof(double);
    double *ftmp;
    uint32_t *bs;
    size_t bs_cap, off = 0u, i;
    falcon_bi bf[64], bg[64], bF[64], bG[64];

    if (logn > 6u || sc_len < ftmp_bytes + 4u * n * lcap * sizeof(uint32_t)) {
        return FALCON_ERR_SIZE;
    }
    ftmp = (double *)scratch;
    bs = (uint32_t *)((uint8_t *)scratch + ftmp_bytes);
    bs_cap = (sc_len - ftmp_bytes) / sizeof(uint32_t);

    for (i = 0u; i < n; i++) {
        falcon_bi_init(&bf[i], bs + off, lcap); off += lcap;
        falcon_bi_init(&bg[i], bs + off, lcap); off += lcap;
        falcon_bi_init(&bF[i], bs + off, lcap); off += lcap;
        falcon_bi_init(&bG[i], bs + off, lcap); off += lcap;
        falcon_bi_from_i64(&bf[i], f[i]);
        falcon_bi_from_i64(&bg[i], g[i]);
    }
    if (ntrusolve_rec(bF, bG, bf, bg, logn, bs + off, bs_cap - off, ftmp) != FALCON_OK) {
        return FALCON_ERR_BADARG;
    }
    for (i = 0u; i < n; i++) {
        int32_t vf, vg;
        if (bF[i].len > 1u || bG[i].len > 1u) {
            return FALCON_ERR_INTERNAL;
        }
        vf = (bF[i].len == 0u) ? 0 : (int32_t)bF[i].limbs[0] * (int32_t)bF[i].sign;
        vg = (bG[i].len == 0u) ? 0 : (int32_t)bG[i].limbs[0] * (int32_t)bG[i].sign;
        if (vf <= -128 || vf >= 128 || vg <= -128 || vg >= 128) {
            return FALCON_ERR_INTERNAL;
        }
        F[i] = (int8_t)vf;
        G[i] = (int8_t)vg;
    }
    return FALCON_OK;
}

int falcon_keygen_compute_h(uint16_t *h, const int8_t *f, const int8_t *g,
                            unsigned logn, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    uint16_t *uf = tmp;
    uint16_t *ug = uf + n;
    uint16_t *dtmp = ug + n;
    size_t i;

    for (i = 0u; i < n; i++) {
        int32_t vf = (int32_t)f[i];
        int32_t vg = (int32_t)g[i];
        uf[i] = (uint16_t)((vf < 0) ? (vf + (int32_t)FALCON_Q) : vf);
        ug[i] = (uint16_t)((vg < 0) ? (vg + (int32_t)FALCON_Q) : vg);
    }
    return falcon_zq_poly_div(h, ug, uf, logn, dtmp);
}

int falcon_keygen_pk_from_sk(uint16_t *h, const int8_t *f, const int8_t *g,
                             unsigned logn, uint16_t *tmp)
{
    return falcon_keygen_compute_h(h, f, g, logn, tmp);
}

/* tmp must hold at least 5 * n uint16_t elements. */
int falcon_keygen_complete_G(int8_t *G, const int8_t *f, const int8_t *g,
                             const int8_t *F, unsigned logn, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    uint16_t *uf = tmp;
    uint16_t *ug = uf + n;
    uint16_t *uF = ug + n;
    uint16_t *num = uF + n;
    uint16_t *t = num + n;
    size_t i;

    for (i = 0u; i < n; i++) {
        int32_t vf = (int32_t)f[i];
        int32_t vg = (int32_t)g[i];
        int32_t vF = (int32_t)F[i];
        uf[i] = (uint16_t)((vf < 0) ? (vf + (int32_t)FALCON_Q) : vf);
        ug[i] = (uint16_t)((vg < 0) ? (vg + (int32_t)FALCON_Q) : vg);
        uF[i] = (uint16_t)((vF < 0) ? (vF + (int32_t)FALCON_Q) : vF);
    }
    /* eq. (3.35): G = (q + g * F) / f mod (x^n + 1, q) == g * F / f mod q */
    falcon_zq_poly_mul(num, ug, uF, logn, t);
    if (falcon_zq_poly_div(num, num, uf, logn, t) != FALCON_OK) {
        return FALCON_ERR_BADARG;
    }
    for (i = 0u; i < n; i++) {
        int16_t c = falcon_mq_center(num[i]);
        if (c <= -128 || c >= 128) {
            return FALCON_ERR_BADARG;
        }
        G[i] = (int8_t)c;
    }
    return FALCON_OK;
}

int falcon_keygen_ntrugen(falcon_prng *rng, int8_t *f, int8_t *g,
                          int8_t *F, int8_t *G, uint16_t *h,
                          unsigned logn, void *scratch, size_t sc_len)
{
    size_t n = (size_t)1u << logn;
    double ftmp[3u * 64u];
    uint16_t ztmp[3u * 64u];
    int64_t eqtmp[64u];
    int lim_fg = 1 << (falcon_max_fg_bits(logn) - 1u);
    size_t i;

    for (;;) {
        int ok = 1;
        falcon_keygen_sample_fg(rng, f, g, logn);
        for (i = 0u; i < n; i++) {
            if (f[i] <= -lim_fg || f[i] >= lim_fg ||
                g[i] <= -lim_fg || g[i] >= lim_fg) {
                ok = 0;
                break;
            }
        }
        if (!ok) continue;
        if (!falcon_keygen_check_res_odd(f, g, logn)) continue;
        if (!falcon_zq_is_invertible(f, logn, ztmp)) continue;
        if (!falcon_keygen_check_fg_sqnorm(f, g, logn)) continue;
        if (!falcon_keygen_check_gs_norm(f, g, logn, ftmp)) continue;
        if (falcon_keygen_ntrusolve(F, G, f, g, logn, scratch, sc_len) != FALCON_OK) continue;
        if (!falcon_keygen_check_fg_range(f, g, F, G, logn)) continue;
        if (!falcon_keygen_check_ntru_eq(f, g, F, G, logn, eqtmp)) continue;
        if (falcon_keygen_compute_h(h, f, g, logn, ztmp) != FALCON_OK) continue;
        return FALCON_OK;
    }
}
