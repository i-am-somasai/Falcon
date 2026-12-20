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

static void init_fixed_prng(falcon_prng *rng, const char *label)
{
    falcon_shake256_ctx sc;
    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)label, strlen(label));
    falcon_shake256_flip(&sc);
    falcon_prng_seed(rng, &sc);
}

static void test_ntrugen_degrees_with_breakdown(void)
{
    static const struct {
        unsigned logn;
        int count;
    } PLAN[4] = {
#ifdef FALCON_LONG_FAST
        { 3u, 5 }, /* n = 8 */
        { 4u, 5 }, /* n = 16 */
        { 5u, 2 }, /* n = 32 */
        { 6u, 2 }  /* n = 64 */
#else
        { 3u, 200 }, /* n = 8 */
        { 4u, 100 }, /* n = 16 */
        { 5u, 30  }, /* n = 32 */
        { 6u, 10  }  /* n = 64 */
#endif
    };
    static uint64_t scratch[FALCON_KEYGEN_SCRATCH_SIZE(6u) / 8u];
    falcon_prng rng;
    size_t p_idx;

    init_fixed_prng(&rng, "falcon-test-ntrugen-long-v1");

    for (p_idx = 0u; p_idx < 4u; p_idx++) {
        unsigned logn = PLAN[p_idx].logn;
        size_t n = (size_t)1u << logn;
        int k, ok_keys = 0;
        unsigned long attempts = 0ul;
        unsigned long r_fglim = 0ul, r_res = 0ul, r_inv = 0ul;
        unsigned long r_sqn = 0ul, r_gs = 0ul, r_ns_bad = 0ul;
        unsigned long r_ns_int = 0ul, r_fgrng = 0ul, r_eq = 0ul, r_h = 0ul;
        clock_t t0 = clock();

        for (k = 0; k < PLAN[p_idx].count; k++) {
            int8_t f[64], g[64], F[64], G[64], G_rec[64];
            uint16_t h[64], h_rec[64], ztmp[320];
            double ftmp[3u * 64u];
            int64_t eqtmp[256];

            for (;;) {
                int rc;
                attempts++;
                falcon_keygen_sample_fg(&rng, f, g, logn);
                if (!falcon_keygen_check_fg_limit(f, g, logn)) { r_fglim++; continue; }
                if (!falcon_keygen_check_res_odd(f, g, logn)) { r_res++; continue; }
                if (!falcon_zq_is_invertible(f, logn, ztmp)) { r_inv++; continue; }
                if (!falcon_keygen_check_fg_sqnorm(f, g, logn)) { r_sqn++; continue; }
                if (!falcon_keygen_check_gs_norm(f, g, logn, ftmp)) { r_gs++; continue; }
                rc = falcon_keygen_ntrusolve(F, G, f, g, logn, scratch, sizeof(scratch));
                if (rc == FALCON_ERR_BADARG) { r_ns_bad++; continue; }
                if (rc == FALCON_ERR_INTERNAL) { r_ns_int++; continue; }
                if (rc != FALCON_OK) {
                    fprintf(stderr, "Unexpected ntrusolve rc=%d at n=%u\n", rc, (unsigned)n);
                    break;
                }
                if (!falcon_keygen_check_fg_range(f, g, F, G, logn)) { r_fgrng++; continue; }
                if (!falcon_keygen_check_ntru_eq(f, g, F, G, logn, eqtmp)) { r_eq++; continue; }
                if (falcon_keygen_compute_h(h, f, g, logn, ztmp) != FALCON_OK) { r_h++; continue; }
                break;
            }
            if (falcon_keygen_complete_G(G_rec, f, g, F, logn, ztmp) != FALCON_OK ||
                memcmp(G, G_rec, n) != 0) {
                fprintf(stderr, "complete_G mismatch for n=%u k=%d\n", (unsigned)n, k);
                break;
            }
            if (falcon_keygen_pk_from_sk(h_rec, f, g, logn, ztmp) != FALCON_OK ||
                memcmp(h, h_rec, n * sizeof(uint16_t)) != 0) {
                fprintf(stderr, "pk_from_sk mismatch for n=%u k=%d\n", (unsigned)n, k);
                break;
            }
            ok_keys++;
        }
        {
            double ms = 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
            double acc = 100.0 * (double)ok_keys / (double)attempts;
            printf("  NTRUGen n=%2u: %d/%d keys, %lu att (%.2f%%), %.1f ms (%.2f ms/key)\n",
                   (unsigned)n, ok_keys, PLAN[p_idx].count, attempts, acc, ms, ms / (double)ok_keys);
            printf("    restarts: fglim=%lu res=%lu inv=%lu sqn=%lu gs=%lu ns_bad=%lu ns_int=%lu fgrng=%lu eq=%lu h=%lu\n",
                   r_fglim, r_res, r_inv, r_sqn, r_gs, r_ns_bad, r_ns_int, r_fgrng, r_eq, r_h);
        }
        CHECK(ok_keys == PLAN[p_idx].count, "all NTRUGen keys verified exact");
        CHECK(attempts == (unsigned long)ok_keys + r_fglim + r_res + r_inv + r_sqn +
                          r_gs + r_ns_bad + r_ns_int + r_fgrng + r_eq + r_h,
              "restart counts sum exactly to total attempts");
    }
    falcon_prng_wipe(&rng);
}

int main(void)
{
    test_ntrugen_degrees_with_breakdown();
    printf("long_keygen: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
