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

int falcon_keygen_check_fg_limit(const int8_t *f, const int8_t *g, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    int lim_fg = 1 << (falcon_max_fg_bits(logn) - 1u);
    size_t i;

    for (i = 0u; i < n; i++) {
        if (f[i] <= -lim_fg || f[i] >= lim_fg ||
            g[i] <= -lim_fg || g[i] >= lim_fg) {
            return 0;
        }
    }
    return 1;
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
#define FALCON_REDUCE_MAX_ITERS 512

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

    for (iter = 0; iter < FALCON_REDUCE_MAX_ITERS; iter++) {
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
            if (new_max > max_FG) {
                break;
            }
        }
    }
    if (iter == FALCON_REDUCE_MAX_ITERS) {
        return FALCON_ERR_INTERNAL;
    }
    return FALCON_OK;
}

static size_t depth_limb_cap(unsigned logn)
{
    /*
     * Per-depth bigint limb capacities (base-2^31) derived from Falcon spec
     * Section 4.4.3 (p. 59) measured maxima (mean + 6*sigma + headroom).
     * Index is logn (depth = 10 - logn for Falcon-1024).
     */
    static const size_t CAPS[11] = {
        224u, /* logn= 0 (n=   1): max F,G ~6320+147 bits -> 209 limbs */
        328u, /* logn= 1 (n=   2): max F,G ~9403+165 bits -> 309 limbs */
        168u, /* logn= 2 (n=   4): max F,G ~4703+ 89 bits -> 155 limbs */
         88u, /* logn= 3 (n=   8): max F,G ~2362+ 56 bits ->  78 limbs */
         48u, /* logn= 4 (n=  16): max F,G ~1189+ 36 bits ->  40 limbs */
         28u, /* logn= 5 (n=  32): max F,G ~ 600+ 23 bits ->  21 limbs */
         18u, /* logn= 6 (n=  64): max F,G ~ 303+ 14 bits ->  11 limbs */
         12u, /* logn= 7 (n= 128): max F,G ~ 154+  8 bits ->   6 limbs */
          8u, /* logn= 8 (n= 256): max F,G ~  78+  4 bits ->   3 limbs */
          6u, /* logn= 9 (n= 512): max F,G ~  40+  2 bits ->   2 limbs */
          5u  /* logn=10 (n=1024): max F,G ~  20+  3 bits ->   1 limb  */
    };
    return (logn <= 10u) ? CAPS[logn] : 0u;
}

/*
 * Recursive NTRUSolve (Algorithm 6, p. 35) using caller-provided uint32_t
 * limb arena and falcon_bi descriptor arena (zero heap allocation).
 * Recursion depth: logn + 1 frames (max 11 for Falcon-1024).
 * Stack per frame: scalar locals + pointers only (< 256 bytes/frame).
 * Calls falcon_rns_ntt/intt (non-recursive, 4096 bytes stack each).
 */
static int ntrusolve_rec(falcon_bi *F, falcon_bi *G,
                         const falcon_bi *f, const falcon_bi *g,
                         unsigned logn,
                         falcon_bi *dp, size_t dp_cap,
                         uint32_t *bs, size_t bs_cap,
                         double *ftmp)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t lcap = depth_limb_cap(logn);
    size_t off = 0u, doff = 0u;

    if (logn == 0u) {
        falcon_bi *gcd_v, *u, *v;
        if (dp_cap < 3u || bs_cap < 3u * lcap + 8u * lcap) {
            return FALCON_ERR_SIZE;
        }
        gcd_v = &dp[doff++];
        u     = &dp[doff++];
        v     = &dp[doff++];
        falcon_bi_init(gcd_v, bs + off, lcap); off += lcap;
        falcon_bi_init(u,     bs + off, lcap); off += lcap;
        falcon_bi_init(v,     bs + off, lcap); off += lcap;
        if (falcon_bi_binary_gcd(gcd_v, u, v, &f[0], &g[0], bs + off, bs_cap - off) != FALCON_OK) {
            return FALCON_ERR_BADARG;
        }
        if (gcd_v->len != 1u || gcd_v->limbs[0] != 1u) {
            return FALCON_ERR_BADARG;
        }
        /* f*G - g*F = q with F = v*q, G = u*q */
        if (falcon_bi_mul_small(&F[0], v, FALCON_Q) != FALCON_OK) return FALCON_ERR_SIZE;
        if (falcon_bi_mul_small(&G[0], u, FALCON_Q) != FALCON_OK) return FALCON_ERR_SIZE;
        return FALCON_OK;
    }

    {
        size_t sub_lcap = depth_limb_cap(logn - 1u);
        size_t dneed = 4u * hn + 2u * n;
        size_t need = 4u * hn * sub_lcap + 2u * n * F[0].cap;
        falcon_bi *fn, *gn, *Fn, *Gn, *lift, *alt;
        size_t i;

        if (dp_cap < dneed || bs_cap < need) {
            return FALCON_ERR_SIZE;
        }
        fn   = dp + doff; doff += hn;
        gn   = dp + doff; doff += hn;
        Fn   = dp + doff; doff += hn;
        Gn   = dp + doff; doff += hn;
        lift = dp + doff; doff += n;
        alt  = dp + doff; doff += n;

        for (i = 0u; i < hn; i++) {
            falcon_bi_init(&fn[i], bs + off, sub_lcap); off += sub_lcap;
            falcon_bi_init(&gn[i], bs + off, sub_lcap); off += sub_lcap;
            falcon_bi_init(&Fn[i], bs + off, sub_lcap); off += sub_lcap;
            falcon_bi_init(&Gn[i], bs + off, sub_lcap); off += sub_lcap;
        }

        /* Compute f' = N(f) and g' = N(g) using RNS/NTT. */
        if (falcon_rns_bipoly_field_norm(fn, f, logn, bs + off, bs_cap - off) != FALCON_OK) {
            return FALCON_ERR_SIZE;
        }
        if (falcon_rns_bipoly_field_norm(gn, g, logn, bs + off, bs_cap - off) != FALCON_OK) {
            return FALCON_ERR_SIZE;
        }

        /* Recursive call; propagate failure immediately (Alg. 6 line 10). */
        {
            int rrc = ntrusolve_rec(Fn, Gn, fn, gn, logn - 1u,
                                    dp + doff, dp_cap - doff,
                                    bs + off, bs_cap - off, ftmp);
            if (rrc != FALCON_OK) {
                return rrc;
            }
        }

        /* Lifting F(x) = F'(x^2)*g(-x), G(x) = G'(x^2)*f(-x) via RNS/NTT. */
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
        if (falcon_rns_bipoly_mul_mod_phi(F, lift, alt, logn, bs + off, bs_cap - off) != FALCON_OK) {
            return FALCON_ERR_SIZE;
        }

        for (i = 0u; i < hn; i++) {
            if (falcon_bi_copy(&lift[2u * i], &Gn[i]) != FALCON_OK) return FALCON_ERR_SIZE;
            falcon_bi_zero(&lift[2u * i + 1u]);
        }
        for (i = 0u; i < n; i++) {
            if (falcon_bi_copy(&alt[i], &f[i]) != FALCON_OK) return FALCON_ERR_SIZE;
            if ((i & 1u) != 0u) falcon_bi_neg(&alt[i]);
        }
        if (falcon_rns_bipoly_mul_mod_phi(G, lift, alt, logn, bs + off, bs_cap - off) != FALCON_OK) {
            return FALCON_ERR_SIZE;
        }

        return falcon_keygen_reduce(F, G, f, g, logn, ftmp, bs + off, bs_cap - off);
    }
}

static size_t total_desc_count(unsigned logn)
{
    /* Top-level bf,bg,bF,bG (4*n) + sum_{d=0..logn} max(3, 4*n_d) */
    size_t n = (size_t)1u << logn;
    return 12u * n + 8u;
}

int falcon_keygen_ntrusolve(int8_t *F, int8_t *G,
                            const int8_t *f, const int8_t *g,
                            unsigned logn, void *scratch, size_t sc_len)
{
    size_t n = (size_t)1u << logn;
    size_t lcap = depth_limb_cap(logn) + 4u;
    size_t ftmp_bytes = 6u * n * sizeof(double);
    size_t dtotal = total_desc_count(logn);
    size_t desc_bytes = dtotal * sizeof(falcon_bi);
    double *ftmp;
    falcon_bi *dp, *bf, *bg, *bF, *bG;
    uint32_t *bs;
    size_t bs_cap, off = 0u, doff = 0u, i;

    if (logn > 10u || sc_len < ftmp_bytes + desc_bytes + 4u * n * lcap * sizeof(uint32_t)) {
        return FALCON_ERR_SIZE;
    }
    ftmp = (double *)scratch;
    dp = (falcon_bi *)((uint8_t *)scratch + ftmp_bytes);
    bs = (uint32_t *)((uint8_t *)scratch + ftmp_bytes + desc_bytes);
    bs_cap = (sc_len - ftmp_bytes - desc_bytes) / sizeof(uint32_t);

    bf = dp + doff; doff += n;
    bg = dp + doff; doff += n;
    bF = dp + doff; doff += n;
    bG = dp + doff; doff += n;

    for (i = 0u; i < n; i++) {
        falcon_bi_init(&bf[i], bs + off, lcap); off += lcap;
        falcon_bi_init(&bg[i], bs + off, lcap); off += lcap;
        falcon_bi_init(&bF[i], bs + off, lcap); off += lcap;
        falcon_bi_init(&bG[i], bs + off, lcap); off += lcap;
        falcon_bi_from_i64(&bf[i], f[i]);
        falcon_bi_from_i64(&bg[i], g[i]);
    }
    {
        int rrc = ntrusolve_rec(bF, bG, bf, bg, logn,
                                dp + doff, dtotal - doff,
                                bs + off, bs_cap - off, ftmp);
        if (rrc != FALCON_OK) {
            return rrc;
        }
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
    size_t ftmp_bytes = 3u * n * sizeof(double);
    size_t eq_bytes = n * sizeof(int64_t);
    size_t ztmp_bytes = ((3u * n * sizeof(uint16_t)) + 7u) & ~(size_t)7u;
    size_t hdr = ftmp_bytes + eq_bytes + ztmp_bytes;
    double *ftmp;
    int64_t *eqtmp;
    uint16_t *ztmp;
    void *ns_sc;
    size_t ns_len;

    if (logn > 10u || sc_len <= hdr) {
        return FALCON_ERR_SIZE;
    }
    ftmp = (double *)scratch;
    eqtmp = (int64_t *)((uint8_t *)scratch + ftmp_bytes);
    ztmp = (uint16_t *)((uint8_t *)scratch + ftmp_bytes + eq_bytes);
    ns_sc = (uint8_t *)scratch + hdr;
    ns_len = sc_len - hdr;

    for (;;) {
        int rc;
        falcon_keygen_sample_fg(rng, f, g, logn);
        if (!falcon_keygen_check_fg_limit(f, g, logn)) continue;
        if (!falcon_keygen_check_res_odd(f, g, logn)) continue;
        if (!falcon_zq_is_invertible(f, logn, ztmp)) continue;
        if (!falcon_keygen_check_fg_sqnorm(f, g, logn)) continue;
        if (!falcon_keygen_check_gs_norm(f, g, logn, ftmp)) continue;
        rc = falcon_keygen_ntrusolve(F, G, f, g, logn, ns_sc, ns_len);
        if (rc == FALCON_ERR_SIZE) {
            return FALCON_ERR_SIZE;
        }
        if (rc != FALCON_OK) {
            continue; /* Restart on BADARG (gcd!=1) or INTERNAL (Reduce/range). */
        }
        if (!falcon_keygen_check_fg_range(f, g, F, G, logn)) continue;
        if (!falcon_keygen_check_ntru_eq(f, g, F, G, logn, eqtmp)) continue;
        if (falcon_keygen_compute_h(h, f, g, logn, ztmp) != FALCON_OK) continue;
        return FALCON_OK;
    }
}
