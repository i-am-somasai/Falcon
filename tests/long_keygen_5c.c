#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "falcon_internal.h"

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

#define CANARY_BYTES 1024u
#define CANARY_BYTE  0xA5u
#define FILL_BYTE    0xCDu

static void init_fixed_prng(falcon_prng *rng, const char *label)
{
    falcon_shake256_ctx sc;
    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)label, strlen(label));
    falcon_shake256_flip(&sc);
    falcon_prng_seed(rng, &sc);
}

static size_t scan_hwm(const uint8_t *buf, size_t len)
{
    size_t i = len;
    while (i > 0u && buf[i - 1u] == FILL_BYTE) {
        i--;
    }
    return i;
}

static int check_canaries(const uint8_t *arena, size_t usable_len)
{
    size_t i;
    for (i = 0u; i < CANARY_BYTES; i++) {
        if (arena[i] != CANARY_BYTE) return 0;
        if (arena[CANARY_BYTES + usable_len + i] != CANARY_BYTE) return 0;
    }
    return 1;
}

static size_t bipoly_max_bits_arr(const falcon_bi *p, size_t n)
{
    size_t m = 0u, i;
    for (i = 0u; i < n; i++) {
        size_t b = falcon_bi_bitlen(&p[i]);
        if (b > m) m = b;
    }
    return m;
}

static void test_filter_pass_rates(unsigned logn, unsigned long attempts, falcon_prng *rng)
{
    size_t n = (size_t)1u << logn;
    unsigned long p_fglim = 0ul, p_res = 0ul, p_inv = 0ul, p_sqn = 0ul, p_gs = 0ul;
    unsigned long i;

    for (i = 0ul; i < attempts; i++) {
        int8_t f[1024], g[1024];
        uint16_t ztmp[3u * 1024u];
        double ftmp[3u * 1024u];

        falcon_keygen_sample_fg(rng, f, g, logn);
        if (!falcon_keygen_check_fg_limit(f, g, logn)) continue;
        p_fglim++;
        if (!falcon_keygen_check_res_odd(f, g, logn)) continue;
        p_res++;
        if (!falcon_zq_is_invertible(f, logn, ztmp)) continue;
        p_inv++;
        if (!falcon_keygen_check_fg_sqnorm(f, g, logn)) continue;
        p_sqn++;
        if (!falcon_keygen_check_gs_norm(f, g, logn, ftmp)) continue;
        p_gs++;
    }
    printf("\n=== Filter-only pass rates: Falcon-%u (%lu attempts, no NTRUSolve) ===\n",
           (unsigned)n, attempts);
    printf("  fg_limit     : %5lu / %lu (%.2f%%)\n", p_fglim, attempts, 100.0 * (double)p_fglim / (double)attempts);
    printf("  res_odd      : %5lu / %lu (%.2f%% of prior)\n", p_res, p_fglim, p_fglim ? 100.0 * (double)p_res / (double)p_fglim : 0.0);
    printf("  invertible   : %5lu / %lu (%.2f%% of prior)\n", p_inv, p_res, p_res ? 100.0 * (double)p_inv / (double)p_res : 0.0);
    printf("  fg_sqnorm    : %5lu / %lu (%.2f%% of prior)\n", p_sqn, p_inv, p_inv ? 100.0 * (double)p_sqn / (double)p_inv : 0.0);
    printf("  gs_norm      : %5lu / %lu (%.2f%% of prior)\n", p_gs, p_sqn, p_sqn ? 100.0 * (double)p_gs / (double)p_sqn : 0.0);
    printf("  combined pass: %5lu / %lu (%.2f%%)\n", p_gs, attempts, 100.0 * (double)p_gs / (double)attempts);
    CHECK(p_gs > 0ul, "filter-only run yields passing candidates");
}

static void test_sample_fg_stats_high(falcon_prng *rng)
{
    unsigned logn;
    printf("\n=== sample_fg std/mean check at n=512, 1024 (4 SE thresholds) ===\n");
    for (logn = 9u; logn <= 10u; logn++) {
        size_t n = (size_t)1u << logn;
        double sigma_fg = 1.17 * sqrt((double)FALCON_Q / (2.0 * (double)n));
#ifdef FALCON_LONG_FAST
        int trials = 20;
#else
        int trials = 200;
#endif
        size_t total = (size_t)trials * n;
        double sum_f = 0.0, sum_g = 0.0, sq_f = 0.0, sq_g = 0.0;
        double mean_f, mean_g, std_f, std_g, se_std_tol, se_mean_tol;
        int t;

        for (t = 0; t < trials; t++) {
            int8_t f[1024], g[1024];
            size_t i;
            falcon_keygen_sample_fg(rng, f, g, logn);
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
        se_std_tol = 4.0 * sigma_fg / sqrt(2.0 * (double)total);
        se_mean_tol = 4.0 * sigma_fg / sqrt((double)total);
        printf("  n=%4u (N=%6u): sigma=%.4f std=(%.4f, %.4f) +/- %.4f | mean=(%.4f, %.4f) +/- %.4f\n",
               (unsigned)n, (unsigned)total, sigma_fg, std_f, std_g, se_std_tol,
               mean_f, mean_g, se_mean_tol);
        CHECK(fabs(std_f - sigma_fg) <= se_std_tol &&
              fabs(std_g - sigma_fg) <= se_std_tol &&
              fabs(mean_f) <= se_mean_tol &&
              fabs(mean_g) <= se_mean_tol,
              "sample_fg n=512/1024 within 4 SE of sigma_fg");
    }
}

static size_t count_equal_bitlen_steps(falcon_bi *F, falcon_bi *G,
                                       const falcon_bi *f, const falcon_bi *g,
                                       unsigned logn, double *ftmp,
                                       uint32_t *bs, size_t bs_cap)
{
    /* Mirrors falcon_keygen_reduce for observation only, counting new_max == max_FG steps. */
    size_t n = (size_t)1u << logn;
    double *ff = ftmp, *gg = ff + n, *FF = gg + n, *GG = FF + n, *invn = GG + n, *kr = invn + n;
    size_t lcap = F[0].cap, eq_steps = 0u;
    falcon_bi kf, prod;
    int iter;

    falcon_bi_init(&kf, bs, lcap);
    falcon_bi_init(&prod, bs + lcap, lcap);
    for (iter = 0; iter < 512; iter++) {
        size_t b_fg = bipoly_max_bits_arr(f, n);
        size_t b_g = bipoly_max_bits_arr(g, n);
        size_t b_F = bipoly_max_bits_arr(F, n);
        size_t b_G = bipoly_max_bits_arr(G, n);
        size_t max_fg = (b_fg > b_g) ? b_fg : b_g;
        size_t max_FG = (b_F > b_G) ? b_F : b_G;
        int e_fg = (int)max_fg, e_FG = (int)max_FG, shift = 0, nonzero = 0;
        size_t i;
        if (max_FG + 2u < max_fg) break;
        if (e_FG > e_fg + 30) shift = e_FG - e_fg - 30;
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
        falcon_fft(ff, logn); falcon_fft(gg, logn);
        falcon_fft(FF, logn); falcon_fft(GG, logn);
        falcon_fft_invnorm2(invn, ff, gg, logn);
        falcon_fft_mul_adj(FF, ff, logn);
        falcon_fft_mul_adj(GG, gg, logn);
        memcpy(kr, FF, n * sizeof(double));
        falcon_fft_add(kr, GG, logn);
        falcon_fft_mul_selfadj(kr, invn, logn);
        falcon_ifft(kr, logn);
        for (i = 0u; i < n; i++) {
            double kv = rint(kr[i]);
            size_t j;
            if (kv == 0.0 || !isfinite(kv) || kv > 1e15 || kv < -1e15) continue;
            nonzero = 1;
            falcon_bi_from_i64(&kf, (int64_t)kv);
            if (shift > 0 && falcon_bi_lshift(&kf, &kf, (size_t)shift) != FALCON_OK) return eq_steps;
            for (j = 0u; j < n; j++) {
                size_t idx = i + j;
                int sub_sign = (idx >= n);
                if (sub_sign) idx -= n;
                if (f[j].sign != 0) {
                    (void)falcon_bi_mul(&prod, &kf, &f[j]);
                    if (sub_sign) (void)falcon_bi_add(&F[idx], &F[idx], &prod);
                    else (void)falcon_bi_sub(&F[idx], &F[idx], &prod);
                }
                if (g[j].sign != 0) {
                    (void)falcon_bi_mul(&prod, &kf, &g[j]);
                    if (sub_sign) (void)falcon_bi_add(&G[idx], &G[idx], &prod);
                    else (void)falcon_bi_sub(&G[idx], &G[idx], &prod);
                }
            }
        }
        if (!nonzero) break;
        {
            size_t new_F = bipoly_max_bits_arr(F, n);
            size_t new_G = bipoly_max_bits_arr(G, n);
            size_t new_max = (new_F > new_G) ? new_F : new_G;
            if (new_max == max_FG) eq_steps++;
            if (new_max > max_FG) break;
        }
    }
    (void)bs_cap;
    return eq_steps;
}

typedef struct {
    double sum_fg[11];
    double sq_fg[11];
    double max_fg[11];
    double sum_FG[11];
    double sq_FG[11];
    double max_FG[11];
    int count[11];
    unsigned long eq_bitlen_steps;
    double t_fn;
    double t_gcd;
    double t_lift;
    double t_reduce;
} depth_stats;

static int profile_ntrusolve(const int8_t *f_i8, const int8_t *g_i8,
                             unsigned logn, unsigned root_logn,
                             depth_stats *st)
{
    static uint32_t limb_pool[11][4 * 1024 * 9];
    static uint32_t gcd_pool[16 * 1024];
    static uint32_t rns_pool[200u * 1024u];
    static double ftmp[6u * 1024u];
    static falcon_bi bf[11][1024], bg[11][1024], bF[11][1024], bG[11][1024];
    static uint32_t l_limbs[1024][340], a_limbs[1024][340];
    static falcon_bi lift[1024], alt[1024];
    static const size_t CAPS[11] = {
        228u, 332u, 172u, 92u, 52u, 32u, 22u, 16u, 12u, 10u, 9u
    };
    unsigned l;
    size_t i;

    /* Populate top level */
    {
        size_t n = (size_t)1u << logn;
        size_t cap = CAPS[logn];
        for (i = 0u; i < n; i++) {
            falcon_bi_init(&bf[logn][i], limb_pool[logn] + (4u * i + 0u) * cap, cap);
            falcon_bi_init(&bg[logn][i], limb_pool[logn] + (4u * i + 1u) * cap, cap);
            falcon_bi_init(&bF[logn][i], limb_pool[logn] + (4u * i + 2u) * cap, cap);
            falcon_bi_init(&bG[logn][i], limb_pool[logn] + (4u * i + 3u) * cap, cap);
            falcon_bi_from_i64(&bf[logn][i], f_i8[i]);
            falcon_bi_from_i64(&bg[logn][i], g_i8[i]);
        }
    }

    /* Downward field_norm pass */
    for (l = logn; l > 0u; l--) {
        size_t n = (size_t)1u << l;
        size_t hn = n >> 1u;
        size_t cap = CAPS[l - 1u];
        size_t bfg;
        unsigned d = root_logn - l;
        clock_t t0;

        bfg = bipoly_max_bits_arr(bf[l], n);
        {
            size_t bg_b = bipoly_max_bits_arr(bg[l], n);
            if (bg_b > bfg) bfg = bg_b;
        }
        st->sum_fg[d] += (double)bfg;
        st->sq_fg[d] += (double)bfg * (double)bfg;
        if ((double)bfg > st->max_fg[d]) st->max_fg[d] = (double)bfg;

        for (i = 0u; i < hn; i++) {
            falcon_bi_init(&bf[l - 1u][i], limb_pool[l - 1u] + (4u * i + 0u) * cap, cap);
            falcon_bi_init(&bg[l - 1u][i], limb_pool[l - 1u] + (4u * i + 1u) * cap, cap);
            falcon_bi_init(&bF[l - 1u][i], limb_pool[l - 1u] + (4u * i + 2u) * cap, cap);
            falcon_bi_init(&bG[l - 1u][i], limb_pool[l - 1u] + (4u * i + 3u) * cap, cap);
        }
        t0 = clock();
        if (falcon_rns_bipoly_field_norm(bf[l - 1u], bf[l], l, rns_pool, sizeof(rns_pool) / 4u) != FALCON_OK ||
            falcon_rns_bipoly_field_norm(bg[l - 1u], bg[l], l, rns_pool, sizeof(rns_pool) / 4u) != FALCON_OK) {
            return 0;
        }
        st->t_fn += 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
    }

    /* Base case depth = root_logn (logn = 0) */
    {
        unsigned d = root_logn;
        size_t bfg = falcon_bi_bitlen(&bf[0][0]);
        size_t bg_b = falcon_bi_bitlen(&bg[0][0]);
        falcon_bi gv, u, v;
        uint32_t gvl[256], ul[256], vl[256];
        clock_t t0;
        size_t bFG;

        if (bg_b > bfg) bfg = bg_b;
        st->sum_fg[d] += (double)bfg;
        st->sq_fg[d] += (double)bfg * (double)bfg;
        if ((double)bfg > st->max_fg[d]) st->max_fg[d] = (double)bfg;

        falcon_bi_init(&gv, gvl, 256u);
        falcon_bi_init(&u, ul, 256u);
        falcon_bi_init(&v, vl, 256u);
        t0 = clock();
        if (falcon_bi_binary_gcd(&gv, &u, &v, &bf[0][0], &bg[0][0],
                                 gcd_pool, sizeof(gcd_pool) / 4u) != FALCON_OK ||
            gv.len != 1u || gv.limbs[0] != 1u) {
            return 0;
        }
        (void)falcon_bi_mul_small(&bF[0][0], &v, FALCON_Q);
        (void)falcon_bi_mul_small(&bG[0][0], &u, FALCON_Q);
        st->t_gcd += 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;

        bFG = falcon_bi_bitlen(&bF[0][0]);
        bg_b = falcon_bi_bitlen(&bG[0][0]);
        if (bg_b > bFG) bFG = bg_b;
        st->sum_FG[d] += (double)bFG;
        st->sq_FG[d] += (double)bFG * (double)bFG;
        if ((double)bFG > st->max_FG[d]) st->max_FG[d] = (double)bFG;
        st->count[d]++;
    }

    /* Upward lift + reduce pass */
    for (l = 1u; l <= logn; l++) {
        size_t n = (size_t)1u << l;
        size_t hn = n >> 1u;
        size_t cap = CAPS[l];
        unsigned d = root_logn - l;
        size_t bFG;
        clock_t t0;

        for (i = 0u; i < n; i++) {
            falcon_bi_init(&lift[i], l_limbs[i], cap);
            falcon_bi_init(&alt[i], a_limbs[i], cap);
        }
        t0 = clock();
        for (i = 0u; i < hn; i++) {
            (void)falcon_bi_copy(&lift[2u * i], &bF[l - 1u][i]);
            falcon_bi_zero(&lift[2u * i + 1u]);
        }
        for (i = 0u; i < n; i++) {
            (void)falcon_bi_copy(&alt[i], &bg[l][i]);
            if (i & 1u) falcon_bi_neg(&alt[i]);
        }
        if (falcon_rns_bipoly_mul_mod_phi(bF[l], lift, alt, l, rns_pool, sizeof(rns_pool) / 4u) != FALCON_OK) {
            return 0;
        }
        for (i = 0u; i < hn; i++) {
            (void)falcon_bi_copy(&lift[2u * i], &bG[l - 1u][i]);
            falcon_bi_zero(&lift[2u * i + 1u]);
        }
        for (i = 0u; i < n; i++) {
            (void)falcon_bi_copy(&alt[i], &bf[l][i]);
            if (i & 1u) falcon_bi_neg(&alt[i]);
        }
        if (falcon_rns_bipoly_mul_mod_phi(bG[l], lift, alt, l, rns_pool, sizeof(rns_pool) / 4u) != FALCON_OK) {
            return 0;
        }
        st->t_lift += 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;

        /* Measure pre-reduce F, G (matches spec §4.4.3 table definition!) */
        bFG = bipoly_max_bits_arr(bF[l], n);
        {
            size_t bG_b = bipoly_max_bits_arr(bG[l], n);
            if (bG_b > bFG) bFG = bG_b;
        }
        st->sum_FG[d] += (double)bFG;
        st->sq_FG[d] += (double)bFG * (double)bFG;
        if ((double)bFG > st->max_FG[d]) st->max_FG[d] = (double)bFG;
        st->count[d]++;

        t0 = clock();
        st->eq_bitlen_steps += (unsigned long)count_equal_bitlen_steps(
            bF[l], bG[l], bf[l], bg[l], l, ftmp, rns_pool, sizeof(rns_pool) / 4u);
        st->t_reduce += 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
    }
    return 1;
}

static void run_degree(unsigned logn, int target_keys, falcon_prng *rng)
{
    static uint64_t arena_u64[(CANARY_BYTES + FALCON_KEYGEN_SCRATCH_SIZE(10u) + CANARY_BYTES + 7u) / 8u];
    uint8_t *arena = (uint8_t *)arena_u64;
    size_t usable = FALCON_KEYGEN_SCRATCH_SIZE(logn);
    uint8_t *scratch = arena + CANARY_BYTES;
    size_t n = (size_t)1u << logn;
    size_t max_hwm = 0u;
    int k, ok_keys = 0, bad_canary = 0;
    double t_min = 1e30, t_max = 0.0, t_sum = 0.0;
    double t_sample = 0.0, t_filter = 0.0, t_solve = 0.0, t_h = 0.0;
    unsigned long attempts = 0ul;
    depth_stats st;

    memset(&st, 0, sizeof(st));
    printf("\n=== Phase 5c: Falcon-%u (%d keys, scratch=%u bytes) ===\n",
           (unsigned)n, target_keys, (unsigned)usable);

    for (k = 0; k < target_keys; k++) {
        int8_t f[1024], g[1024], F[1024], G[1024], G_rec[1024];
        uint16_t h[1024], h_rec[1024], ztmp[5u * 1024u];
        double ftmp[3u * 1024u];
        int64_t eqtmp[1024];
        clock_t tk0 = clock();

        for (;;) {
            clock_t t0, t1;
            int rc;
            attempts++;

            t0 = clock();
            falcon_keygen_sample_fg(rng, f, g, logn);
            t1 = clock();
            t_sample += 1000.0 * (double)(t1 - t0) / (double)CLOCKS_PER_SEC;

            t0 = t1;
            if (!falcon_keygen_check_fg_limit(f, g, logn) ||
                !falcon_keygen_check_res_odd(f, g, logn) ||
                !falcon_zq_is_invertible(f, logn, ztmp) ||
                !falcon_keygen_check_fg_sqnorm(f, g, logn) ||
                !falcon_keygen_check_gs_norm(f, g, logn, ftmp)) {
                t_filter += 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
                continue;
            }
            t_filter += 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;

            /* Arm canaries + fill pattern for high-water mark scan */
            memset(arena, CANARY_BYTE, CANARY_BYTES);
            memset(scratch, FILL_BYTE, usable);
            memset(scratch + usable, CANARY_BYTE, CANARY_BYTES);

            t0 = clock();
            rc = falcon_keygen_ntrusolve(F, G, f, g, logn, scratch, usable);
            t_solve += 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;

            if (!check_canaries(arena, usable)) {
                bad_canary++;
            }
            {
                size_t hwm = scan_hwm(scratch, usable);
                if (hwm > max_hwm) max_hwm = hwm;
            }

            if (rc == FALCON_ERR_SIZE) {
                fprintf(stderr, "FATAL: scratch too small at n=%u\n", (unsigned)n);
                return;
            }
            if (rc != FALCON_OK) continue;
            if (!falcon_keygen_check_fg_range(f, g, F, G, logn)) continue;
            if (!falcon_keygen_check_ntru_eq(f, g, F, G, logn, eqtmp)) continue;

            t0 = clock();
            rc = falcon_keygen_compute_h(h, f, g, logn, ztmp);
            t_h += 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
            if (rc != FALCON_OK) continue;
            break;
        }

        /* Also verify complete_G and pk_from_sk */
        if (falcon_keygen_complete_G(G_rec, f, g, F, logn, ztmp) != FALCON_OK ||
            memcmp(G, G_rec, n) != 0) {
            fprintf(stderr, "complete_G mismatch n=%u k=%d\n", (unsigned)n, k);
            break;
        }
        if (falcon_keygen_pk_from_sk(h_rec, f, g, logn, ztmp) != FALCON_OK ||
            memcmp(h, h_rec, n * sizeof(uint16_t)) != 0) {
            fprintf(stderr, "pk_from_sk mismatch n=%u k=%d\n", (unsigned)n, k);
            break;
        }
        /* Record exact §4.4.3 intermediate bit-length stats and inner profile */
        if (!profile_ntrusolve(f, g, logn, logn, &st)) {
            fprintf(stderr, "profile_ntrusolve failed n=%u k=%d\n", (unsigned)n, k);
            break;
        }
        {
            double ms = 1000.0 * (double)(clock() - tk0) / (double)CLOCKS_PER_SEC;
            if (ms < t_min) t_min = ms;
            if (ms > t_max) t_max = ms;
            t_sum += ms;
        }
        ok_keys++;
    }

    CHECK(ok_keys == target_keys, "all Falcon keys generated and verified exact");
    CHECK(bad_canary == 0, "zero scratch canary corruptions");

    printf("  keys: %d/%d, attempts: %lu (%.2f%% accept), canary_err: %d\n",
           ok_keys, target_keys, attempts, 100.0 * (double)ok_keys / (double)attempts, bad_canary);
    printf("  scratch high-water mark: %u / %u bytes (%.1f%%)\n",
           (unsigned)max_hwm, (unsigned)usable, 100.0 * (double)max_hwm / (double)usable);
    printf("  time/key: mean=%.2f ms, min=%.2f ms, max=%.2f ms\n",
           t_sum / (double)ok_keys, t_min, t_max);
    printf("  profile (total ms over %d keys): sample_fg=%.1f filters=%.1f ntrusolve=%.1f compute_h=%.1f\n",
           ok_keys, t_sample, t_filter, t_solve, t_h);
    printf("  ntrusolve replay breakdown (ms): field_norm=%.1f binary_gcd=%.1f lift=%.1f reduce=%.1f (eq_bitlen_steps=%lu)\n",
           st.t_fn, st.t_gcd, st.t_lift, st.t_reduce, st.eq_bitlen_steps);
    printf("  depth  max_fg (mean +/- std, max)    max_FG (mean +/- std, max)\n");
    {
        unsigned d;
        for (d = 0u; d <= logn; d++) {
            double c = (double)st.count[d];
            double m_fg = st.sum_fg[d] / c;
            double v_fg = st.sq_fg[d] / c - m_fg * m_fg;
            double s_fg = (v_fg > 0.0) ? sqrt(v_fg) : 0.0;
            double m_FG = st.sum_FG[d] / c;
            double v_FG = st.sq_FG[d] / c - m_FG * m_FG;
            double s_FG = (v_FG > 0.0) ? sqrt(v_FG) : 0.0;
            printf("   %2u    %7.2f +/- %5.2f (%5.0f)    %7.2f +/- %5.2f (%5.0f)\n",
                   d, m_fg, s_fg, st.max_fg[d], m_FG, s_FG, st.max_FG[d]);
        }
    }
}

int main(void)
{
    falcon_prng rng;
    init_fixed_prng(&rng, "falcon-phase5c-512-1024-v1");

    test_sample_fg_stats_high(&rng);
#ifdef FALCON_LONG_FAST
    test_filter_pass_rates(9u, 200ul, &rng);
    test_filter_pass_rates(10u, 200ul, &rng);

    run_degree(9u, 2, &rng);
    run_degree(10u, 1, &rng);
#else
    test_filter_pass_rates(9u, 20000ul, &rng);
    test_filter_pass_rates(10u, 20000ul, &rng);

    run_degree(9u, 60, &rng);
    run_degree(10u, 30, &rng);
#endif

    /* Direct falcon_keygen_ntrugen smoke test at n=512 and n=1024 */
    {
        static uint64_t sc[FALCON_KEYGEN_SCRATCH_SIZE(10u) / 8u];
        int8_t f[1024], g[1024], F[1024], G[1024];
        uint16_t h[1024];
        int64_t eqtmp[1024];
        CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 9u, sc, FALCON_KEYGEN_SCRATCH_SIZE(9u)) == FALCON_OK &&
              falcon_keygen_check_ntru_eq(f, g, F, G, 9u, eqtmp) &&
              falcon_keygen_check_fg_range(f, g, F, G, 9u),
              "direct falcon_keygen_ntrugen n=512 exact");
        CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 10u, sc, FALCON_KEYGEN_SCRATCH_SIZE(10u)) == FALCON_OK &&
              falcon_keygen_check_ntru_eq(f, g, F, G, 10u, eqtmp) &&
              falcon_keygen_check_fg_range(f, g, F, G, 10u),
              "direct falcon_keygen_ntrugen n=1024 exact");
    }

    falcon_prng_wipe(&rng);
    printf("\nlong_keygen_5c: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
