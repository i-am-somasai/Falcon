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

typedef struct {
    double sum_fg[11];
    double sq_fg[11];
    double max_fg[11];
    double sum_FG[11];
    double sq_FG[11];
    double max_FG[11];
    int count[11];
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
        if (falcon_keygen_reduce(bF[l], bG[l], bf[l], bg[l], l, ftmp,
                                 rns_pool, sizeof(rns_pool) / 4u) != FALCON_OK) {
            return 0;
        }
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
    printf("  ntrusolve replay breakdown (ms): field_norm=%.1f binary_gcd=%.1f lift=%.1f reduce=%.1f\n",
           st.t_fn, st.t_gcd, st.t_lift, st.t_reduce);
    printf("  depth  max_fg(mean/max)   max_FG(mean/max)\n");
    {
        unsigned d;
        for (d = 0u; d <= logn; d++) {
            double c = (double)st.count[d];
            printf("   %2u     %7.2f / %6.0f    %7.2f / %6.0f\n",
                   d, st.sum_fg[d] / c, st.max_fg[d], st.sum_FG[d] / c, st.max_FG[d]);
        }
    }
}

int main(void)
{
    falcon_prng rng;
    init_fixed_prng(&rng, "falcon-phase5c-512-1024-v1");

    run_degree(9u, 20, &rng);
    run_degree(10u, 5, &rng);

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
