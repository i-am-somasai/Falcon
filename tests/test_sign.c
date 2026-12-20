#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "falcon_internal.h"
#include "sign_oracle_vectors.h"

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

typedef struct {
    unsigned logn;
    double sigma;
    double sigmin;
    uint64_t bound;
    size_t sbytelen;
} test_param;

/* Exact Table 3.3 / falcon.py parameters */
static const test_param PARAMS[7] = {
    {  3u, 148.83587593064718, 1.147528535373367,   428865ULL,   52u },
    {  4u, 151.78340713845503, 1.170254078853483,   892039ULL,   63u },
    {  5u, 154.6747794602761,  1.1925466358390344, 1852696ULL,   82u },
    {  6u, 157.51308555044122, 1.2144300507766141, 3842630ULL,  122u },
    {  9u, 165.7366171829776,  1.2778336969128337, 34034726ULL, 666u },
    { 10u, 168.38857144654395, 1.298280334344292,  70265242ULL, 1280u },
    {  0u, 0.0, 0.0, 0ULL, 0u }
};

static void init_fixed_prng(falcon_prng *rng, const char *label)
{
    falcon_shake256_ctx sc;
    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)label, strlen(label));
    falcon_shake256_flip(&sc);
    falcon_prng_seed(rng, &sc);
}

static void test_hash_to_point_oracle(void)
{
    uint16_t c[1024];
    size_t msg_len = strlen(SO_MSG);

    falcon_hash_to_point(c, SO_NONCE, sizeof(SO_NONCE), (const uint8_t *)SO_MSG, msg_len, 3u);
    CHECK(memcmp(c, SO_HTP_N8, 8u * sizeof(uint16_t)) == 0, "HashToPoint matches falcon.py n=8");

    falcon_hash_to_point(c, SO_NONCE, sizeof(SO_NONCE), (const uint8_t *)SO_MSG, msg_len, 4u);
    CHECK(memcmp(c, SO_HTP_N16, 16u * sizeof(uint16_t)) == 0, "HashToPoint matches falcon.py n=16");

    falcon_hash_to_point(c, SO_NONCE, sizeof(SO_NONCE), (const uint8_t *)SO_MSG, msg_len, 6u);
    CHECK(memcmp(c, SO_HTP_N64, 64u * sizeof(uint16_t)) == 0, "HashToPoint matches falcon.py n=64");

    falcon_hash_to_point(c, SO_NONCE, sizeof(SO_NONCE), (const uint8_t *)SO_MSG, msg_len, 9u);
    CHECK(memcmp(c, SO_HTP_N512, 512u * sizeof(uint16_t)) == 0, "HashToPoint matches falcon.py n=512");

    falcon_hash_to_point(c, SO_NONCE, sizeof(SO_NONCE), (const uint8_t *)SO_MSG, msg_len, 10u);
    CHECK(memcmp(c, SO_HTP_N1024, 1024u * sizeof(uint16_t)) == 0, "HashToPoint matches falcon.py n=1024");
}

static void check_ffsampling_oracle(unsigned logn, const char *seed_label,
                                    double sigma, double sigmin,
                                    const int8_t *f, const int8_t *g,
                                    const int8_t *F, const int8_t *G,
                                    const double *t0, const double *t1,
                                    const int16_t *exp_z0, const int16_t *exp_z1)
{
    size_t n = (size_t)1u << logn;
    double g00[64], g01[64], g11[64], tree[448], tmp[16u * 64u];
    double z0[64], z1[64];
    int64_t z0_i[64], z1_i[64];
    falcon_prng rng;
    size_t i;
    int bad = 0;

    falcon_ffldl_gram(g00, g01, g11, f, g, F, G, logn, tmp);
    falcon_ffldl_build(tree, g00, g01, g11, logn, tmp);
    CHECK(falcon_ffldl_normalize(tree, sigma, logn) == FALCON_OK, "ffldl_normalize ok");

    init_fixed_prng(&rng, seed_label);
    falcon_ffsampling(z0, z1, t0, t1, tree, sigmin, &rng, logn, tmp);
    falcon_prng_wipe(&rng);

    falcon_ifft(z0, logn);
    falcon_ifft(z1, logn);
    falcon_fft_round_to_i64(z0_i, z0, logn);
    falcon_fft_round_to_i64(z1_i, z1, logn);

    for (i = 0u; i < n; i++) {
        if (z0_i[i] != (int64_t)exp_z0[i] || z1_i[i] != (int64_t)exp_z1[i]) {
            fprintf(stderr, "ffSampling mismatch n=%u i=%u: got (%ld,%ld) exp (%d,%d)\n",
                    (unsigned)n, (unsigned)i, (long)z0_i[i], (long)z1_i[i],
                    (int)exp_z0[i], (int)exp_z1[i]);
            bad++;
            break;
        }
    }
    CHECK(bad == 0, "ffSampling exact integer z0, z1 match falcon.py byte-for-byte");
}

static void test_ffsampling_oracles(void)
{
    check_ffsampling_oracle(3u, SO_FFS_N8_SEED, SO_FFS_N8_SIGMA, SO_FFS_N8_SIGMIN,
                            SO_FFS_N8_f, SO_FFS_N8_g, SO_FFS_N8_F, SO_FFS_N8_G,
                            SO_FFS_N8_T0, SO_FFS_N8_T1, SO_FFS_N8_Z0, SO_FFS_N8_Z1);
    check_ffsampling_oracle(4u, SO_FFS_N16_SEED, SO_FFS_N16_SIGMA, SO_FFS_N16_SIGMIN,
                            SO_FFS_N16_f, SO_FFS_N16_g, SO_FFS_N16_F, SO_FFS_N16_G,
                            SO_FFS_N16_T0, SO_FFS_N16_T1, SO_FFS_N16_Z0, SO_FFS_N16_Z1);
    check_ffsampling_oracle(6u, SO_FFS_N64_SEED, SO_FFS_N64_SIGMA, SO_FFS_N64_SIGMIN,
                            SO_FFS_N64_f, SO_FFS_N64_g, SO_FFS_N64_F, SO_FFS_N64_G,
                            SO_FFS_N64_T0, SO_FFS_N64_T1, SO_FFS_N64_Z0, SO_FFS_N64_Z1);
}

static void test_sign_verify_all_degrees(void)
{
    static uint64_t kg_sc[FALCON_KEYGEN_TMP_SIZE(10u) / 8u];
    static double tree[11264], ftmp[16u * 1024u];
    static int64_t itmp[2u * 1024u];
    static uint16_t ztmp[5u * 1024u];
    static int8_t f[1024], g[1024], F[1024], G[1024];
    static uint16_t h[1024], c[1024], c2[1024];
    static int16_t s2[1024], s2_b[1024];
    falcon_prng rng;
    size_t pi;

    init_fixed_prng(&rng, "falcon-phase7-sign-verify-v1");

    for (pi = 0u; PARAMS[pi].logn != 0u; pi++) {
        const test_param *p = &PARAMS[pi];
        size_t n = (size_t)1u << p->logn;
        int nkeys = (p->logn <= 6u) ? 5 : 2;
        int nsigs = (p->logn <= 6u) ? 10 : 5;
        int k, s, ok = 0;
        uint16_t h_prev[1024];
        int has_prev = 0;

        for (k = 0; k < nkeys; k++) {
            uint8_t nonce1[FALCON_NONCE_LEN], nonce2[FALCON_NONCE_LEN];
            const char *msg = "Falcon Phase 7 signature verification test";
            size_t msg_len = strlen(msg);

            CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, p->logn,
                                        kg_sc, FALCON_KEYGEN_TMP_SIZE(p->logn)) == FALCON_OK,
                  "keygen ok for sign test");

            for (s = 0; s < nsigs; s++) {
                int nr = 0, cr = 0;
                int rc = falcon_sign_dyn(s2, nonce1, (const uint8_t *)msg, msg_len,
                                         f, g, F, p->sigma, p->sigmin,
                                         p->bound, p->sbytelen, p->logn, &rng,
                                         tree, ftmp, itmp, ztmp, &nr, &cr);
                if (rc != FALCON_OK) continue;
                falcon_hash_to_point(c, nonce1, sizeof(nonce1),
                                     (const uint8_t *)msg, msg_len, p->logn);
                if (falcon_verify_raw(c, s2, h, p->logn, p->bound, ztmp) != FALCON_OK) continue;
                /* Confirm cross-key rejection when another key exists */
                if (has_prev && memcmp(h, h_prev, n * sizeof(uint16_t)) != 0) {
                    if (falcon_verify_raw(c, s2, h_prev, p->logn, p->bound, ztmp) == FALCON_OK) continue;
                }
                /* Confirm modified message fails verification */
                falcon_hash_to_point(c2, nonce1, sizeof(nonce1),
                                     (const uint8_t *)"Tampered message", 16u, p->logn);
                if (falcon_verify_raw(c2, s2, h, p->logn, p->bound, ztmp) == FALCON_OK) continue;
                /* Confirm modified s2 fails verification */
                s2[0] = (int16_t)(s2[0] + 1);
                if (falcon_verify_raw(c, s2, h, p->logn, p->bound, ztmp) == FALCON_OK) continue;
                s2[0] = (int16_t)(s2[0] - 1);
                ok++;
            }
            memcpy(h_prev, h, n * sizeof(uint16_t));
            has_prev = 1;

            /* Same message signed twice produces different signatures (fresh nonce) */
            {
                int nr = 0, cr = 0;
                CHECK(falcon_sign_dyn(s2, nonce1, (const uint8_t *)msg, msg_len,
                                      f, g, F, p->sigma, p->sigmin,
                                      p->bound, p->sbytelen, p->logn, &rng,
                                      tree, ftmp, itmp, ztmp, &nr, &cr) == FALCON_OK &&
                      falcon_sign_dyn(s2_b, nonce2, (const uint8_t *)msg, msg_len,
                                      f, g, F, p->sigma, p->sigmin,
                                      p->bound, p->sbytelen, p->logn, &rng,
                                      tree, ftmp, itmp, ztmp, &nr, &cr) == FALCON_OK &&
                      memcmp(nonce1, nonce2, sizeof(nonce1)) != 0 &&
                      memcmp(s2, s2_b, n * sizeof(int16_t)) != 0,
                      "signing same message twice gives distinct nonce and signature");
            }
        }
        printf("  sign/verify n=%4u: %d/%d valid (tampered msg & s2 rejected)\n",
               (unsigned)n, ok, nkeys * nsigs);
        CHECK(ok == nkeys * nsigs, "all signatures valid and tampering rejected");
    }

    /* verify_raw rejects out-of-range s2 (|s2| > 2047), |s1| > 2047, and sqnorm > bound */
    {
        uint16_t c_hi[8] = { 3000u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
        uint16_t h_zero[8] = { 0u };
        int16_t s2_zero[8] = { 0 };
        s2[0] = 2048;
        CHECK(falcon_verify_raw(c, s2, h, 3u, PARAMS[0].bound, ztmp) == FALCON_ERR_BADSIG,
              "verify_raw rejects s2=2048");
        s2[0] = -2048;
        CHECK(falcon_verify_raw(c, s2, h, 3u, PARAMS[0].bound, ztmp) == FALCON_ERR_BADSIG,
              "verify_raw rejects s2=-2048");
        /* s1 = c_hi - 0 = 3000 > 2047 */
        CHECK(falcon_verify_raw(c_hi, s2_zero, h_zero, 3u, PARAMS[0].bound, ztmp) == FALCON_ERR_BADSIG,
              "verify_raw rejects |s1| > 2047");
        /* valid s1, s2 but bound too tight */
        s2_zero[0] = 10;
        CHECK(falcon_verify_raw(c_hi, s2_zero, h_zero, 3u, 10ULL, ztmp) == FALCON_ERR_BADSIG,
              "verify_raw rejects sqnorm > bound");
        c_hi[0] = 10u;
        CHECK(falcon_verify_raw(c_hi, s2_zero, h_zero, 3u, 100ULL, ztmp) == FALCON_ERR_BADSIG,
              "verify_raw rejects 200 > 100");
        CHECK(falcon_verify_raw(c_hi, s2_zero, h_zero, 3u, 200ULL, ztmp) == FALCON_OK,
              "verify_raw accepts exact boundary 200 <= 200");
    }

    /* Exercise norm_resamples and comp_resamples loops deterministically at n=8 */
    {
        uint8_t nonce[FALCON_NONCE_LEN];
        int nr = 0, cr = 0;
        CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 3u, kg_sc,
                                    FALCON_KEYGEN_TMP_SIZE(3u)) == FALCON_OK,
              "keygen n=8 ok for resample test");
        CHECK(falcon_ffldl_expand_sk(tree, G, f, g, F, PARAMS[0].sigma, 3u, ftmp, ztmp) == FALCON_OK,
              "expand_sk n=8 ok for resample test");
        /* Tight bound forces norm resamples (while still reachable) */
        CHECK(falcon_sign_expanded(s2, nonce, (const uint8_t *)"resample", 8u,
                                   f, g, F, G, tree, PARAMS[0].sigmin,
                                   250000ULL, PARAMS[0].sbytelen, 3u, &rng,
                                   ftmp, itmp, ztmp, &nr, &cr) == FALCON_OK,
              "sign_expanded succeeds with tight norm bound");
        printf("  resample trigger test (n=8): norm_resamples=%d\n", nr);
        CHECK(nr > 0, "norm_resamples path exercised");
        /* Tight sbytelen=50 forces Golomb-Rice compression resamples at n=8 */
        {
            nr = 0; cr = 0;
            CHECK(falcon_sign_expanded(s2, nonce, (const uint8_t *)"compress", 8u,
                                       f, g, F, G, tree, PARAMS[0].sigmin,
                                       PARAMS[0].bound, 50u, 3u, &rng,
                                       ftmp, itmp, ztmp, &nr, &cr) == FALCON_OK,
                  "sign_expanded succeeds with tight sbytelen=50");
            printf("  resample trigger test (n=8, sbytelen=50): comp_resamples=%d\n", cr);
            CHECK(cr > 0, "comp_resamples path exercised");
        }
    }

    /* sign_dyn propagates non-invertible f error */
    {
        int8_t bad4[4] = { -79, 117, 0, 0 }, g4[4] = { 1, 0, 0, 0 };
        uint8_t nonce[FALCON_NONCE_LEN];
        int nr = 0, cr = 0;
        CHECK(falcon_sign_dyn(s2, nonce, (const uint8_t *)"x", 1u,
                              bad4, g4, g4, 148.8, 1.14, 428865ULL, 52u, 2u, &rng,
                              tree, ftmp, itmp, ztmp, &nr, &cr) != FALCON_OK,
              "sign_dyn rejects non-invertible f");
    }
    falcon_prng_wipe(&rng);
}

static void test_sign_512_statistics_and_export(void)
{
    static uint64_t kg_sc[FALCON_KEYGEN_TMP_SIZE(9u) / 8u];
    static double tree[5120], ftmp[16u * 512u];
    static int64_t itmp[2u * 512u];
    static uint16_t ztmp[5u * 512u];
    static int8_t f[512], g[512], F[512], G[512], G_rec[512];
    static uint16_t h[512], c[512];
    static int16_t s1[512], s2[512];
    const test_param *p = &PARAMS[4]; /* Falcon-512 */
    const int NSIGS = 1000;
    double sum_sqnorm = 0.0, sum_s2 = 0.0, sq_s2 = 0.0;
    unsigned long tot_nr = 0ul, tot_cr = 0ul;
    falcon_prng rng;
    int i;

    init_fixed_prng(&rng, "falcon-phase7-stats-512-v1");
    CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 9u, kg_sc, sizeof(kg_sc)) == FALCON_OK,
          "Falcon-512 keygen ok for 1000-sig statistics");
    CHECK(falcon_ffldl_expand_sk(tree, G_rec, f, g, F, p->sigma, 9u, ftmp, ztmp) == FALCON_OK &&
          memcmp(G, G_rec, 512u) == 0, "Falcon-512 expand_sk ok");

    for (i = 0; i < NSIGS; i++) {
        uint8_t msg[32], nonce[FALCON_NONCE_LEN];
        uint16_t s2_q[512], prod[512], s1_q[512], mtmp[512];
        int nr = 0, cr = 0;
        uint64_t sqn = 0ULL;
        size_t j;

        memset(msg, 0, sizeof(msg));
        msg[0] = (uint8_t)(i & 0xFF);
        msg[1] = (uint8_t)((i >> 8) & 0xFF);
        CHECK(falcon_sign_expanded(s2, nonce, msg, sizeof(msg), f, g, F, G,
                                   tree, p->sigmin, p->bound, p->sbytelen, 9u, &rng,
                                   ftmp, itmp, ztmp, &nr, &cr) == FALCON_OK,
              "Falcon-512 sign_expanded ok");
        tot_nr += (unsigned long)nr;
        tot_cr += (unsigned long)cr;

        falcon_hash_to_point(c, nonce, sizeof(nonce), msg, sizeof(msg), 9u);
        for (j = 0u; j < 512u; j++) {
            s2_q[j] = (uint16_t)((s2[j] < 0) ? ((int32_t)s2[j] + (int32_t)FALCON_Q) : s2[j]);
        }
        falcon_zq_poly_mul(prod, s2_q, h, 9u, mtmp);
        falcon_zq_poly_sub(s1_q, c, prod, 9u);
        for (j = 0u; j < 512u; j++) {
            s1[j] = falcon_mq_center(s1_q[j]);
            sqn += (uint64_t)((int64_t)s1[j] * (int64_t)s1[j] +
                              (int64_t)s2[j] * (int64_t)s2[j]);
            sum_s2 += (double)s2[j];
            sq_s2 += (double)s2[j] * (double)s2[j];
        }
        sum_sqnorm += (double)sqn;
        CHECK(sqn <= p->bound, "sig sqnorm <= 34,034,726");
    }

    {
        double mean_sqn = sum_sqnorm / (double)NSIGS;
        double exp_sqn = 2.0 * 512.0 * p->sigma * p->sigma; /* ~28.13M */
        double N = (double)NSIGS * 512.0;
        double mean_s2 = sum_s2 / N;
        double std_s2 = sqrt(sq_s2 / N - mean_s2 * mean_s2);

        printf("  Falcon-512 1000-sig stats:\n");
        printf("    mean ||s||^2 = %.0f (expected %.0f, bound %llu)\n",
               mean_sqn, exp_sqn, (unsigned long long)p->bound);
        printf("    s2 per-coeff std = %.4f (sigma = %.4f), mean = %.4f\n",
               std_s2, p->sigma, mean_s2);
        printf("    norm_resamples = %lu (%.4f/sig), comp_resamples = %lu (%.4f/sig)\n",
               tot_nr, (double)tot_nr / (double)NSIGS,
               tot_cr, (double)tot_cr / (double)NSIGS);
        CHECK(fabs(mean_sqn - exp_sqn) <= 0.03 * exp_sqn, "mean ||s||^2 within 3% of 2*n*sigma^2");
        CHECK(fabs(std_s2 - p->sigma) <= 0.02 * p->sigma, "s2 std within 2% of sigma");
    }
    falcon_prng_wipe(&rng);
}

static void test_sign_narrowing_guard(void)
{
    int64_t s0[8] = { 0 }, s1[8] = { 0 };
    int16_t out[8] = { 0 };

    /* Valid boundary ±2047 with large enough bound */
    s0[0] = 2047; s1[0] = -2047;
    CHECK(falcon_sign_check_and_norm(out, s0, s1, 8u, 2ULL * 2047ULL * 2047ULL) == 1 &&
          out[0] == -2047, "narrowing guard accepts +-2047");
    /* Bound exceeded */
    CHECK(falcon_sign_check_and_norm(out, s0, s1, 8u, 2ULL * 2047ULL * 2047ULL - 1ULL) == 0,
          "narrowing guard rejects norm > bound");
    /* Reject |s_i| > 2047 on every branch */
    s0[0] = 2048; s1[0] = 0;
    CHECK(falcon_sign_check_and_norm(out, s0, s1, 8u, ~0ULL) == 0, "rejects s0 = +2048");
    s0[0] = -2048; s1[0] = 0;
    CHECK(falcon_sign_check_and_norm(out, s0, s1, 8u, ~0ULL) == 0, "rejects s0 = -2048");
    s0[0] = 0; s1[0] = 2048;
    CHECK(falcon_sign_check_and_norm(out, s0, s1, 8u, ~0ULL) == 0, "rejects s1 = +2048");
    s0[0] = 0; s1[0] = -2048;
    CHECK(falcon_sign_check_and_norm(out, s0, s1, 8u, ~0ULL) == 0, "rejects s1 = -2048");
}

int main(void)
{
    test_sign_narrowing_guard();
    test_hash_to_point_oracle();
    test_ffsampling_oracles();
    test_sign_verify_all_degrees();
    test_sign_512_statistics_and_export();

    printf("test_sign: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
