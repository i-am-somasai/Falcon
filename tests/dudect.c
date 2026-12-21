/*
 * Constant-time timing measurement (dudect-style Welch's t-test).
 * Kept outside make audit; run pinned to one core via `make dudect`.
 *
 * Protocol:
 *   - >= 1,000,000 measurements per run, >= 3 independent runs per target
 *   - Inputs pre-generated outside the timed region; randomized class order
 *   - Serialized cycle counter: lfence; rdtsc ... rdtscp; lfence
 *   - Online Welch's t-test with percentile cropping (first-order, p = 0.0..99.9%)
 *   - Strict threshold: max |t| < 4.5
 *   - Mandatory controls: positive (early-exit compare, must give |t| > 10)
 *     and negative (random-vs-random on BaseSampler, must give |t| < 4.5)
 */
#if !defined(__x86_64__) && !defined(_M_X64)
#include <stdio.h>
int main(void)
{
    fprintf(stderr, "dudect requires x86-64 (rdtsc/rdtscp/lfence)\n");
    return 1;
}
#else
#define _POSIX_C_SOURCE 200809L
#include "falcon_internal.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DUDECT_N_MEAS      1000000u
#define DUDECT_N_RUNS      3u
#define DUDECT_NUM_PERCENT 10u
#define DUDECT_THRESH      4.5
#define DUDECT_POS_THRESH  10.0

static uint64_t g_sink = 0ULL;

static uint64_t xorshift64(uint64_t *s)
{
    uint64_t x = *s;
    x ^= x << 13u;
    x ^= x >> 7u;
    x ^= x << 17u;
    *s = x;
    return x;
}

static uint64_t tsc_start(void)
{
    unsigned lo, hi;
    __asm__ __volatile__("lfence; rdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32u) | (uint64_t)lo;
}

static uint64_t tsc_end(void)
{
    unsigned lo, hi, aux;
    __asm__ __volatile__("rdtscp; lfence" : "=a"(lo), "=d"(hi), "=c"(aux) : : "memory");
    return ((uint64_t)hi << 32u) | (uint64_t)lo;
}

typedef struct {
    double mean[2];
    double m2[2];
    double n[2];
} welch_ctx;

static void welch_init(welch_ctx *w)
{
    memset(w, 0, sizeof(*w));
}

static void welch_push(welch_ctx *w, int cls, double x)
{
    double d;
    w->n[cls] += 1.0;
    d = x - w->mean[cls];
    w->mean[cls] += d / w->n[cls];
    w->m2[cls] += d * (x - w->mean[cls]);
}

static double welch_t(const welch_ctx *w)
{
    double v0, v1, denom;
    if (w->n[0] < 10.0 || w->n[1] < 10.0) return 0.0;
    v0 = w->m2[0] / (w->n[0] - 1.0);
    v1 = w->m2[1] / (w->n[1] - 1.0);
    denom = sqrt(v0 / w->n[0] + v1 / w->n[1]);
    if (denom == 0.0) return 0.0;
    return (w->mean[0] - w->mean[1]) / denom;
}

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

/* Compute dudect-style max |t| across cropped percentiles (plus uncropped). */
static double analyze_max_t(const uint64_t *ticks, const uint8_t *classes, size_t count)
{
    uint64_t *sorted = (uint64_t *)malloc(count * sizeof(uint64_t));
    uint64_t pct[DUDECT_NUM_PERCENT];
    welch_ctx ctx[DUDECT_NUM_PERCENT + 1u];
    double max_t = 0.0;
    size_t i, p;

    memcpy(sorted, ticks, count * sizeof(uint64_t));
    qsort(sorted, count, sizeof(uint64_t), cmp_u64);
    for (p = 0u; p < DUDECT_NUM_PERCENT; p++) {
        double q = 1.0 - pow(0.5, (double)(p + 1u)); /* 50%, 75%, ..., 99.90% */
        size_t idx = (size_t)(q * (double)(count - 1u));
        pct[p] = sorted[idx];
        welch_init(&ctx[p]);
    }
    welch_init(&ctx[DUDECT_NUM_PERCENT]);
    free(sorted);

    for (i = 0u; i < count; i++) {
        uint64_t t = ticks[i];
        int c = (int)classes[i];
        welch_push(&ctx[DUDECT_NUM_PERCENT], c, (double)t);
        for (p = 0u; p < DUDECT_NUM_PERCENT; p++) {
            if (t <= pct[p]) {
                welch_push(&ctx[p], c, (double)t);
            }
        }
    }
    for (p = 0u; p <= DUDECT_NUM_PERCENT; p++) {
        double tv = fabs(welch_t(&ctx[p]));
        if (tv > max_t) max_t = tv;
    }
    return max_t;
}

/* Positive control: deliberately leaky early-exit byte comparison */
static int leaky_cmp(const uint8_t *a, const uint8_t *b, size_t len)
{
    size_t i;
    for (i = 0u; i < len; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

/* Target IDs */
enum {
    TGT_POS_CTRL = 0,
    TGT_NEG_CTRL_BS,
    TGT_BS_ZERO,
    TGT_BS_ONES,
    TGT_APPROX_EXP,
    TGT_SK_ENCODE,
    TGT_SK_DECODE,
    TGT_SAMPLER_Z_INFO
};

static const char *target_name(int tgt)
{
    switch (tgt) {
    case TGT_POS_CTRL:       return "pos_ctrl_leaky_cmp";
    case TGT_NEG_CTRL_BS:    return "neg_ctrl_bs_rand_vs_rand";
    case TGT_BS_ZERO:        return "base_sampler_zero_vs_rand";
    case TGT_BS_ONES:        return "base_sampler_ones_vs_rand";
    case TGT_APPROX_EXP:     return "approx_exp_fixed_vs_rand";
    case TGT_SK_ENCODE:      return "sk_encode_512_success";
    case TGT_SK_DECODE:      return "sk_decode_512_success";
    case TGT_SAMPLER_Z_INFO: return "sampler_z_info";
    default:                 return "unknown";
    }
}

static uint8_t next_u8_cb(void *ctx)
{
    return (uint8_t)(xorshift64((uint64_t *)ctx) & 0xFFu);
}

static int run_target(int tgt, uint64_t seed_init, size_t n_meas, double *out_max_t)
{
    uint64_t rng = seed_init;
    uint64_t *ticks = (uint64_t *)malloc(n_meas * sizeof(uint64_t));
    uint8_t *classes = (uint8_t *)malloc(n_meas);
    uint64_t *lo_in = NULL;
    uint8_t *hi_in = NULL;
    double *x_in = NULL, *ccs_in = NULL;
    uint8_t *a_cmp = NULL, *b_cmp = NULL;
    static int8_t f_pool[2][512], g_pool[2][512], F_pool[2][512];
    static int8_t fc[512], gc[512], Fc[512];
    static uint8_t sk_pool[2][1281], sk_cur[1281];
    static int8_t df[512], dg[512], dF[512], dG[512];
    static uint16_t ztmp[5u * 512u];
    static uint64_t kg_sc[FALCON_KEYGEN_TMP_SIZE(9u) / 8u];
    static uint16_t h_tmp[512];
    size_t i;

    if (!ticks || !classes) exit(2);

    /* Pre-generate all inputs and randomized classes outside the timed loop */
    for (i = 0u; i < n_meas; i++) {
        classes[i] = (uint8_t)(xorshift64(&rng) & 1u);
    }

    if (tgt == TGT_POS_CTRL) {
        a_cmp = (uint8_t *)calloc(4096u, 1u);
        b_cmp = (uint8_t *)calloc(4096u, 1u);
        memset(a_cmp, 0x5Au, 4096u);
        memset(b_cmp, 0x5Au, 4096u);
    } else if (tgt == TGT_NEG_CTRL_BS || tgt == TGT_BS_ZERO || tgt == TGT_BS_ONES) {
        lo_in = (uint64_t *)malloc(n_meas * sizeof(uint64_t));
        hi_in = (uint8_t *)malloc(n_meas);
        for (i = 0u; i < n_meas; i++) {
            uint64_t rlo = xorshift64(&rng);
            uint8_t rhi = (uint8_t)(xorshift64(&rng) & 0xFFu);
            if (tgt == TGT_NEG_CTRL_BS) {
                lo_in[i] = rlo;
                hi_in[i] = rhi;
            } else if (tgt == TGT_BS_ZERO) {
                lo_in[i] = (classes[i] == 0u) ? 0ULL : rlo;
                hi_in[i] = (classes[i] == 0u) ? 0u : rhi;
            } else {
                lo_in[i] = (classes[i] == 0u) ? ~0ULL : rlo;
                hi_in[i] = (classes[i] == 0u) ? 0xFFu : rhi;
            }
        }
    } else if (tgt == TGT_APPROX_EXP || tgt == TGT_SAMPLER_Z_INFO) {
        x_in = (double *)malloc(n_meas * sizeof(double));
        ccs_in = (double *)malloc(n_meas * sizeof(double));
        for (i = 0u; i < n_meas; i++) {
            double u1 = (double)(xorshift64(&rng) >> 11u) * (1.0 / 9007199254740992.0);
            double u2 = (double)(xorshift64(&rng) >> 11u) * (1.0 / 9007199254740992.0);
            if (tgt == TGT_APPROX_EXP) {
                x_in[i] = (classes[i] == 0u) ? 0.0 : (u1 * 0.6931471805599453);
                ccs_in[i] = (classes[i] == 0u) ? 1.0 : (0.7 + 0.3 * u2);
            } else {
                x_in[i] = (classes[i] == 0u) ? 0.5 : (u1 * 20.0 - 10.0);
                ccs_in[i] = (classes[i] == 0u) ? 1.5 : (1.2778336969128337 + u2 * 0.54);
            }
        }
    } else if (tgt == TGT_SK_ENCODE || tgt == TGT_SK_DECODE) {
        int p;
        for (p = 0; p < 2; p++) {
            falcon_prng pr;
            falcon_shake256_ctx sc;
            uint8_t sbuf[32];
            int8_t G_tmp[512];
            memset(sbuf, 0x31 + p * 0x17, sizeof(sbuf));
            falcon_shake256_init(&sc);
            falcon_shake256_inject(&sc, sbuf, sizeof(sbuf));
            falcon_shake256_flip(&sc);
            falcon_prng_seed(&pr, &sc);
            if (falcon_keygen_ntrugen(&pr, f_pool[p], g_pool[p], F_pool[p], G_tmp,
                                      h_tmp, 9u, kg_sc, sizeof(kg_sc)) != FALCON_OK) {
                exit(2);
            }
            if (falcon_sk_encode(sk_pool[p], sizeof(sk_pool[p]),
                                 f_pool[p], g_pool[p], F_pool[p], 9u) != FALCON_OK) {
                exit(2);
            }
        }
    }

    /* Warm-up (untimed) */
    for (i = 0u; i < 2000u; i++) {
        if (tgt == TGT_POS_CTRL) {
            g_sink ^= (uint64_t)leaky_cmp(a_cmp, b_cmp, 64u);
        } else if (tgt == TGT_BS_ZERO || tgt == TGT_BS_ONES || tgt == TGT_NEG_CTRL_BS) {
            g_sink ^= (uint64_t)falcon_base_sampler_core(lo_in[i], hi_in[i]);
        } else if (tgt == TGT_APPROX_EXP) {
            g_sink ^= falcon_approx_exp(x_in[i], ccs_in[i]);
        } else if (tgt == TGT_SK_ENCODE) {
            uint8_t out[1281];
            g_sink ^= (uint64_t)falcon_sk_encode(out, sizeof(out), f_pool[0], g_pool[0], F_pool[0], 9u);
        } else if (tgt == TGT_SK_DECODE) {
            g_sink ^= (uint64_t)falcon_sk_decode(df, dg, dF, dG, 9u, sk_pool[0], 1281u, ztmp);
        }
    }

    /* Timed loop */
    for (i = 0u; i < n_meas; i++) {
        uint64_t t0, t1, res = 0ULL;
        int c = (int)classes[i];

        if (tgt == TGT_POS_CTRL) {
            b_cmp[0] = (c == 0) ? 0x00u : 0x5Au;
            b_cmp[4095] = (c == 0) ? 0x5Au : 0x00u;
            t0 = tsc_start();
            res = (uint64_t)leaky_cmp(a_cmp, b_cmp, 4096u);
            t1 = tsc_end();
        } else if (tgt == TGT_NEG_CTRL_BS || tgt == TGT_BS_ZERO || tgt == TGT_BS_ONES) {
            uint64_t lo = lo_in[i];
            uint8_t hi = hi_in[i];
            t0 = tsc_start();
            res = (uint64_t)falcon_base_sampler_core(lo, hi);
            t1 = tsc_end();
        } else if (tgt == TGT_APPROX_EXP) {
            double x = x_in[i], ccs = ccs_in[i];
            t0 = tsc_start();
            res = falcon_approx_exp(x, ccs);
            t1 = tsc_end();
        } else if (tgt == TGT_SK_ENCODE) {
            uint8_t out[1281];
            /* Copy into a single fixed-address buffer outside the timed region
             * to avoid measuring cache-set aliasing between f_pool[0] and f_pool[1]. */
            memcpy(fc, f_pool[c], sizeof(fc));
            memcpy(gc, g_pool[c], sizeof(gc));
            memcpy(Fc, F_pool[c], sizeof(Fc));
            t0 = tsc_start();
            res = (uint64_t)falcon_sk_encode(out, sizeof(out), fc, gc, Fc, 9u);
            t1 = tsc_end();
        } else if (tgt == TGT_SK_DECODE) {
            memcpy(sk_cur, sk_pool[c], sizeof(sk_cur));
            t0 = tsc_start();
            res = (uint64_t)falcon_sk_decode(df, dg, dF, dG, 9u, sk_cur, 1281u, ztmp);
            t1 = tsc_end();
        } else {
            double mu = x_in[i], sig = ccs_in[i];
            uint64_t sr = rng ^ (uint64_t)i;
            t0 = tsc_start();
            res = (uint64_t)falcon_sampler_z_with_fn(mu, sig, 1.2778336969128337,
                                                     next_u8_cb, &sr);
            t1 = tsc_end();
        }
        g_sink ^= res;
        ticks[i] = t1 - t0;
    }

    *out_max_t = analyze_max_t(ticks, classes, n_meas);
    free(ticks); free(classes);
    free(lo_in); free(hi_in); free(x_in); free(ccs_in);
    free(a_cmp); free(b_cmp);

    if (tgt == TGT_POS_CTRL) return (*out_max_t > DUDECT_POS_THRESH) ? 0 : 1;
    if (tgt == TGT_SAMPLER_Z_INFO) return 0; /* informational only */
    return (*out_max_t < DUDECT_THRESH) ? 0 : 1;
}

int main(void)
{
    int targets[] = {
        TGT_POS_CTRL,
        TGT_NEG_CTRL_BS,
        TGT_BS_ZERO,
        TGT_BS_ONES,
        TGT_APPROX_EXP,
        TGT_SK_ENCODE,
        TGT_SK_DECODE,
        TGT_SAMPLER_Z_INFO
    };
    size_t nt = sizeof(targets) / sizeof(targets[0]);
    size_t ti, r;
    int fail = 0;

    printf("dudect: N=%u measurements/run, %u runs/target, strict |t|<%.1f, pos_ctrl |t|>%.1f\n",
           (unsigned)DUDECT_N_MEAS, (unsigned)DUDECT_N_RUNS, DUDECT_THRESH, DUDECT_POS_THRESH);
    for (ti = 0u; ti < nt; ti++) {
        int tgt = targets[ti];
        size_t n_meas = DUDECT_N_MEAS;
        for (r = 0u; r < DUDECT_N_RUNS; r++) {
            double max_t = 0.0;
            uint64_t seed = 0x9E3779B97F4A7C15ULL ^ ((uint64_t)(tgt + 1) * 0xBF58476D1CE4E5B9ULL) ^ ((uint64_t)(r + 1) * 0x94D049BB133111EBULL);
            int rc = run_target(tgt, seed, n_meas, &max_t);
            const char *tag = (tgt == TGT_SAMPLER_Z_INFO) ? "INFO" : ((rc == 0) ? "PASS" : "FAIL");
            printf("  %-26s run %zu (N=%7zu): max|t| = %7.3f [%s]\n",
                   target_name(tgt), r + 1u, n_meas, max_t, tag);
            fflush(stdout);
            if (rc != 0) fail = 1;
        }
    }
    printf("sink=%llu\n", (unsigned long long)g_sink);
    return fail;
}
#endif /* x86-64 */
