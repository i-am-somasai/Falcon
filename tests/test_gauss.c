#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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

typedef struct {
    const uint8_t *buf;
    size_t len;
    size_t pos;
    int overrun;
} byte_stream_ctx;

static uint8_t stream_get_u8(void *ctx)
{
    byte_stream_ctx *s = (byte_stream_ctx *)ctx;
    if (s->pos >= s->len) {
        s->overrun = 1;
        return 0u;
    }
    return s->buf[s->pos++];
}

static size_t hex_to_bytes(uint8_t *out, size_t max_out, const char *hex)
{
    size_t n = 0u;
    while (*hex != '\0') {
        unsigned hi, lo;
        char c0, c1;
        while (*hex != '\0' && isspace((unsigned char)*hex)) {
            hex++;
        }
        if (*hex == '\0') break;
        c0 = *hex++;
        c1 = *hex++;
        if (c1 == '\0' || n >= max_out) break;
        hi = (c0 >= '0' && c0 <= '9') ? (unsigned)(c0 - '0')
            : (c0 >= 'a' && c0 <= 'f') ? (unsigned)(c0 - 'a' + 10)
            : (unsigned)(c0 - 'A' + 10);
        lo = (c1 >= '0' && c1 <= '9') ? (unsigned)(c1 - '0')
            : (c1 >= 'a' && c1 <= 'f') ? (unsigned)(c1 - 'a' + 10)
            : (unsigned)(c1 - 'A' + 10);
        out[n++] = (uint8_t)((hi << 4u) | lo);
    }
    return n;
}

/*
 * Exact 72-bit Table 3.1 values (spec p. 41) split into (hi8, lo64)
 * for verifying base sampler boundaries and distribution chi-square.
 */
static const struct {
    uint8_t hi;
    uint64_t lo;
} TABLE31_RCDT[18] = {
    { 0xA3u, 0xF7F42ED3AC391802ULL },
    { 0x54u, 0xD32B181F3F7DDB82ULL },
    { 0x22u, 0x7DCDD0934829C1FFULL },
    { 0x0Au, 0xD1754377C7994AE4ULL },
    { 0x02u, 0x95846CAEF33F1F6FULL },
    { 0x00u, 0x774AC754ED74BD5FULL },
    { 0x00u, 0x1024DD542B776AE4ULL },
    { 0x00u, 0x01A1FFDC65AD63DAULL },
    { 0x00u, 0x001F80D88A7B6428ULL },
    { 0x00u, 0x0001C3FDB2040C69ULL },
    { 0x00u, 0x000012CF24D031FBULL },
    { 0x00u, 0x000000949F8B091FULL },
    { 0x00u, 0x00000003665DA998ULL },
    { 0x00u, 0x000000000EBF6EBBULL },
    { 0x00u, 0x00000000002F5D7EULL },
    { 0x00u, 0x0000000000007098ULL },
    { 0x00u, 0x00000000000000C6ULL },
    { 0x00u, 0x0000000000000001ULL }
};

/* Exact pdt[i] = RCDT[i-1] - RCDT[i] (with RCDT[-1] = 2^72, RCDT[18] = 0) as doubles */
static double table31_prob(int i)
{
    double scale = ldexp(1.0, -72);
    double p_hi = (i == 0)
        ? 256.0
        : (double)TABLE31_RCDT[i - 1].hi + (double)TABLE31_RCDT[i - 1].lo * ldexp(1.0, -64);
    double p_lo = (i == 18)
        ? 0.0
        : (double)TABLE31_RCDT[i].hi + (double)TABLE31_RCDT[i].lo * ldexp(1.0, -64);
    return (p_hi - p_lo) * scale * 0x1.0p64;
}

static void test_table31_and_boundaries(void)
{
    double sum_p = 0.0;
    int i, bad = 0;

    for (i = 0; i <= 18; i++) {
        sum_p += table31_prob(i);
    }
    CHECK(fabs(sum_p - 1.0) < 1e-14, "Table 3.1 pdt probabilities sum to 1.0");

    /* Exact boundary checks on falcon_base_sampler_core */
    CHECK(falcon_base_sampler_core(0ULL, 0u) == 18, "BaseSampler(0) == 18");
    CHECK(falcon_base_sampler_core(0xFFFFFFFFFFFFFFFFULL, 0xFFu) == 0, "BaseSampler(2^72-1) == 0");

    for (i = 0; i < 18; i++) {
        uint8_t hi = TABLE31_RCDT[i].hi;
        uint64_t lo = TABLE31_RCDT[i].lo;
        /* u == RCDT[i] -> NOT strictly less -> returns i */
        if (falcon_base_sampler_core(lo, hi) != i) bad++;
        /* u == RCDT[i] - 1 -> strictly less -> returns i + 1 */
        {
            uint64_t mlo = lo - 1ULL;
            uint8_t mhi = (lo == 0ULL) ? (uint8_t)(hi - 1u) : hi;
            if (falcon_base_sampler_core(mlo, mhi) != i + 1) bad++;
        }
    }
    CHECK(bad == 0, "BaseSampler exact RCDT[i] and RCDT[i]-1 boundaries");

    /* Verify BE 9-byte wrapper on Table 3.2 vector 1: 0x0FC5442FF043D66E91 -> 3 */
    {
        uint8_t u_be[9] = { 0x0Fu, 0xC5u, 0x44u, 0x2Fu, 0xF0u, 0x43u, 0xD6u, 0x6Eu, 0x91u };
        CHECK(falcon_base_sampler_from_bytes(u_be) == 3, "BaseSampler BE vec1 == 3");
    }
}

static void test_samplerz_table32(void)
{
    static const struct {
        double mu;
        double sigma;
        const char *hex;
        int z_exp;
    } VEC[16] = {
        { -91.90471153063714, 1.7037990414754918, "0fc5442ff043d66e91d1eacac64ea5450a22941edc6c", -92 },
        {  -8.322564895434937, 1.7037990414754918, "f4da0f8d8444d1a77265c2ef6f98bbbb4bee7db8d9b3", -8 },
        { -19.096516109216804, 1.7035823083824078, "db47f6d7fb9b19f25c36d6b9334d477a8bc0be68145d", -20 },
        { -11.335543982423326, 1.7035823083824078, "ae41b4f5209665c74d00dcc1a8168a7bb516b3190cb42c1ded26cd52aed770eca7dd334e0547bcc3c163ce0b", -12 },
        {   7.9386734193997555, 1.6984647769450156, "31054166c1012780c603ae9b833cec73f2f41ca5807cc89c92158834632f9b1555", 8 },
        { -28.990850086867255, 1.6984647769450156, "737e9d68a50a06dbbc6477", -30 },
        {  -9.071257914091655, 1.6980782114808988, "a98ddd14bf0bf22061d632", -10 },
        { -43.88754568839566,  1.6980782114808988, "3cbf6818a68f7ab9991514", -41 },
        { -58.17435547946095,  1.7010983419195522, "6f8633f5bfa5d26848668e3d5ddd46958e97630410587c", -61 },
        { -43.58664906684732,  1.7010983419195522, "272bc6c25f5c5ee53f83c43a361fbc7cc91dc783e20a", -46 },
        { -34.70565203313315,  1.7009387219711465, "45443c59574c2c3b07e2e1d9071e6d133dbe32754b0a", -34 },
        { -44.36009577368896,  1.7009387219711465, "6ac116ed60c258e2cbaeab728c4823e6da36e18d08da5d0cc104e21cc7fd1f5ca8d9dbb675266c928448059e", -44 },
        { -21.783037079346236, 1.6958406126012802, "68163bc1e2cbf3e18e7426", -23 },
        { -39.68827784633828,  1.6958406126012802, "d6a1b51d76222a705a0259", -40 },
        { -18.488607061056847, 1.6955259305261838, "f0523bfaa8a394bf4ea5c10f842366fde286d6a30803", -22 },
        { -48.39610939101591,  1.6955259305261838, "87bd87e63374cee62127fc6931104aab64f136a0485b", -50 }
    };
    const double sigmin = 1.277833697;
    size_t i;
    int bad = 0;

    for (i = 0u; i < 16u; i++) {
        uint8_t bytes[128];
        size_t blen = hex_to_bytes(bytes, sizeof(bytes), VEC[i].hex);
        byte_stream_ctx sc = { bytes, blen, 0u, 0 };
        int z = falcon_sampler_z_with_fn(VEC[i].mu, VEC[i].sigma, sigmin, stream_get_u8, &sc);
        if (z != VEC[i].z_exp || sc.overrun || sc.pos != blen) {
            fprintf(stderr, "Table 3.2 vec %zu mismatch: z=%d (exp %d) pos=%zu/%zu overrun=%d\n",
                    i + 1u, z, VEC[i].z_exp, sc.pos, blen, sc.overrun);
            bad++;
        }
    }
    CHECK(bad == 0, "All 16 Table 3.2 SamplerZ vectors match z and exact byte consumption");
}

static int parse_hex_u64_be(const char *s, uint8_t *out, size_t nbytes)
{
    size_t i;
    if (strncmp(s, "0x", 2u) == 0 || strncmp(s, "0X", 2u) == 0) {
        s += 2u;
    }
    for (i = 0u; i < nbytes; i++) {
        char tmp[3] = { s[2u * i], s[2u * i + 1u], '\0' };
        char *end = NULL;
        if (!isxdigit((unsigned char)tmp[0]) || !isxdigit((unsigned char)tmp[1])) {
            return -1;
        }
        out[i] = (uint8_t)strtoul(tmp, &end, 16);
    }
    return 0;
}

static void check_sampler_vector_file(const char *path, double sigmin, int expected_count)
{
    FILE *fp = fopen(path, "r");
    char line[1024];
    int in_block = 0;
    double mu = 0.0, inv_sigma = 0.0;
    uint8_t rbytes[2048];
    size_t rlen = 0u;
    int count = 0, bad = 0;

    CHECK(fp != NULL, "opened sampler test-vector file");
    if (fp == NULL) {
        return;
    }

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;

        if (strncmp(p, "SamplerZ:", 9u) == 0) {
            in_block = 1;
            rlen = 0u;
        } else if (!in_block) {
            continue;
        } else if (strncmp(p, "mu", 2u) == 0 && strchr(p, '=') != NULL) {
            mu = strtod(strchr(p, '=') + 1, NULL);
        } else if (strncmp(p, "1/sigma", 7u) == 0 && strchr(p, '=') != NULL) {
            inv_sigma = strtod(strchr(p, '=') + 1, NULL);
        } else if (strncmp(p, "BaseSampler: u = ", 17u) == 0) {
            if (rlen + 9u <= sizeof(rbytes) && parse_hex_u64_be(p + 17u, rbytes + rlen, 9u) == 0) {
                rlen += 9u;
            }
        } else if (strstr(p, "from random byte: 0x") != NULL) {
            const char *hx = strstr(p, "from random byte: 0x") + 20u;
            uint8_t b = 0u;
            if (rlen + 1u <= sizeof(rbytes) && parse_hex_u64_be(hx, &b, 1u) == 0) {
                rbytes[rlen++] = b;
            }
        } else if (strncmp(p, "Accepted, ret = ", 16u) == 0) {
            int z_exp = (int)strtol(p + 16u, NULL, 10);
            byte_stream_ctx sc = { rbytes, rlen, 0u, 0 };
            double sigma = 1.0 / inv_sigma;
            int z_got = falcon_sampler_z_with_fn(mu, sigma, sigmin, stream_get_u8, &sc);
            count++;
            if (z_got != z_exp || sc.overrun || sc.pos != rlen) {
                if (bad < 5) {
                    fprintf(stderr, "Vector %d in %s mismatch: z=%d (exp %d) pos=%zu/%zu\n",
                            count, path, z_got, z_exp, sc.pos, rlen);
                }
                bad++;
            }
            in_block = 0;
        }
    }
    fclose(fp);
    printf("  sampler vectors %s: %d checked, %d mismatched\n", path, count, bad);
    CHECK(count == expected_count, "expected count of SamplerZ vector traces parsed");
    CHECK(bad == 0, "all SamplerZ vector traces match z and exact byte consumption");
}

static void test_approx_exp_and_ber_exp_edges(void)
{
    static const double LN2 = 0x1.62e42fefa39efp-1;
    static const double CCS_VALS[5] = { 1.0, 0.9, 0.75, 0.7019, 0.5 };
    double max_abs = 0.0, max_rel = 0.0;
    int k, c;

    for (k = 0; k <= 2000; k++) {
        double x = LN2 * (double)k / 2000.0;
        for (c = 0; c < 5; c++) {
            double ccs = CCS_VALS[c];
            uint64_t y = falcon_approx_exp(x, ccs);
            double got = (double)y * 0x1.0p-63;
            double exact = ccs * exp(-x);
            double ae = fabs(got - exact);
            double re = ae / exact;
            if (ae > max_abs) max_abs = ae;
            if (re > max_rel) max_rel = re;
        }
    }
    printf("  ApproxExp grid (10005 pts): max_abs_err=%.3e max_rel_err=%.3e\n", max_abs, max_rel);
    CHECK(max_abs < 2.0e-15, "ApproxExp max_abs_err < 2e-15");
    CHECK(max_rel < 2.0e-15, "ApproxExp max_rel_err < 2e-15");

    /* Exact endpoint checks */
    CHECK(falcon_approx_exp(0.0, 1.0) == 0x8000000000000000ULL, "ApproxExp(0, 1) == 2^63");
    CHECK(falcon_approx_exp(LN2, 1.0) == 0x40000000000006C8ULL, "ApproxExp(ln2, 1) matches oracle");

    /* BerExp edge cases: x = 0, ccs = 1 (z = UINT64_MAX), negative -0.0 clamp, s >= 64 saturation */
    {
        uint8_t b0[8] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFEu };
        byte_stream_ctx sc = { b0, 8u, 0u, 0 };
        CHECK(falcon_ber_exp_with_fn(0.0, 1.0, stream_get_u8, &sc) == 1,
              "BerExp(0, 1) accepts when u = 2^64-2");
        sc.pos = 0u;
        CHECK(falcon_ber_exp_with_fn(-1e-18, 1.0, stream_get_u8, &sc) == 1,
              "BerExp clamps tiny negative x to 0");
    }
    {
        /* For x = 100.0 (s > 63), z is saturated to s=63 -> z = 1 (or 0); draw 0x00*7, 0x01 -> reject */
        uint8_t b1[8] = { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u };
        byte_stream_ctx sc = { b1, 8u, 0u, 0 };
        CHECK(falcon_ber_exp_with_fn(100.0, 1.0, stream_get_u8, &sc) == 0,
              "BerExp saturates s >= 64 cleanly");
    }
}

static void init_fixed_prng(falcon_prng *p, const char *label)
{
    falcon_shake256_ctx sc;
    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)label, strlen(label));
    falcon_shake256_flip(&sc);
    falcon_prng_seed(p, &sc);
}

static void test_distributions_deterministic(void)
{
    falcon_prng p;
    size_t i;

    /* 1. BaseSampler chi-square goodness-of-fit (N = 200,000, 10 bins merging tail >= 9, df = 9) */
    {
        const size_t N = 200000u;
        double obs[10] = { 0.0 };
        double exp_p[10] = { 0.0 };
        double chi2 = 0.0;
        int k;

        init_fixed_prng(&p, "falcon-test-gauss-base-v1");
        for (i = 0u; i < N; i++) {
            int z = falcon_base_sampler(&p);
            int bin = (z >= 9) ? 9 : z;
            obs[bin] += 1.0;
        }
        for (k = 0; k < 9; k++) {
            exp_p[k] = table31_prob(k);
        }
        for (k = 9; k <= 18; k++) {
            exp_p[9] += table31_prob(k);
        }
        for (k = 0; k < 10; k++) {
            double e = exp_p[k] * (double)N;
            double d = obs[k] - e;
            chi2 += (d * d) / e;
        }
        printf("  BaseSampler chi2 (df=9, N=%zu): %.3f (threshold < 27.88)\n", N, chi2);
        CHECK(chi2 < 27.88, "BaseSampler chi-square p > 0.001");
        falcon_prng_wipe(&p);
    }

    /* 2. BerExp acceptance rates (N = 50,000 each, threshold 4*sigma) */
    {
        static const struct {
            double x;
            double ccs;
        } CASES[3] = {
            { 0.0, 1.0 },
            { 0.5, 0.8 },
            { 2.0, 0.75 }
        };
        const size_t N = 50000u;
        size_t c;
        init_fixed_prng(&p, "falcon-test-gauss-berexp-v1");
        for (c = 0u; c < 3u; c++) {
            size_t acc = 0u;
            double p_exp = CASES[c].ccs * exp(-CASES[c].x);
            double p_got, tol;
            for (i = 0u; i < N; i++) {
                acc += (size_t)falcon_ber_exp(&p, CASES[c].x, CASES[c].ccs);
            }
            p_got = (double)acc / (double)N;
            tol = (p_exp == 1.0) ? 1e-12 : 4.0 * sqrt(p_exp * (1.0 - p_exp) / (double)N);
            printf("  BerExp(x=%.1f, ccs=%.2f): rate=%.5f exp=%.5f (tol=%.5f)\n",
                   CASES[c].x, CASES[c].ccs, p_got, p_exp, tol);
            CHECK(fabs(p_got - p_exp) <= tol, "BerExp empirical rate within 4 sigma");
        }
        falcon_prng_wipe(&p);
    }

    /* 3. SamplerZ mean, variance, and chi-square (N = 100,000 each) */
    {
        static const struct {
            double mu;
            double sigma;
            double sigmin;
            const char *seed;
            const char *label;
        } SCASES[8] = {
            {     0.3,   1.5,                1.2778336969128337, "falcon-test-samplerz-a-v1",   "mid" },
            {    -5.75,  1.7,                1.298280334344292,  "falcon-test-samplerz-b-v1",   "neg" },
            {     0.25,  1.2778336969128337, 1.2778336969128337, "falcon-test-samplerz-min-v1", "sigma=sigma_min" },
            {    -0.4,   1.8205,             1.2778336969128337, "falcon-test-samplerz-max-v1", "sigma=sigma_max" },
            {     0.0,   1.5,                1.2778336969128337, "falcon-test-samplerz-z0-v1",  "mu=0 exact int" },
            {   -12.0,   1.6,                1.2778336969128337, "falcon-test-samplerz-im-v1",  "mu=-12 exact int" },
            {  4999.25,  1.5,                1.2778336969128337, "falcon-test-samplerz-hi-v1",  "mu=+4999.25" },
            { -4999.75,  1.7,                1.298280334344292,  "falcon-test-samplerz-lo-v1",  "mu=-4999.75" }
        };
        const size_t N = 100000u;
        size_t c;
        for (c = 0u; c < 8u; c++) {
            double mu = SCASES[c].mu;
            double sig = SCASES[c].sigma;
            int center = (int)floor(mu + 0.5);
            double obs[11] = { 0.0 }; /* bins for z - center in [-4..+4], plus low/high tails */
            double sum = 0.0, sum2 = 0.0;
            double exp_w[11] = { 0.0 };
            double z_norm = 0.0, chi2 = 0.0;
            int z, k;

            for (z = center - 30; z <= center + 30; z++) {
                double d = (double)z - mu;
                double w = exp(-(d * d) / (2.0 * sig * sig));
                z_norm += w;
                k = z - center + 5;
                if (k < 0) k = 0;
                if (k > 10) k = 10;
                exp_w[k] += w;
            }
            init_fixed_prng(&p, SCASES[c].seed);
            for (i = 0u; i < N; i++) {
                int s = falcon_sampler_z(&p, mu, sig, SCASES[c].sigmin);
                sum += (double)s;
                sum2 += ((double)s - mu) * ((double)s - mu);
                k = s - center + 5;
                if (k < 0) k = 0;
                if (k > 10) k = 10;
                obs[k] += 1.0;
            }
            falcon_prng_wipe(&p);
            for (k = 0; k < 11; k++) {
                double e = (exp_w[k] / z_norm) * (double)N;
                double d = obs[k] - e;
                chi2 += (d * d) / e;
            }
            {
                double mean = sum / (double)N;
                double var = sum2 / (double)N;
                double exp_var = sig * sig;
                printf("  SamplerZ(%-16s mu=%8.2f sig=%.4f): mean=%8.4f var=%.4f (exp %.4f) chi2=%.3f (df=10, <29.59)\n",
                       SCASES[c].label, mu, sig, mean, var, exp_var, chi2);
                CHECK(fabs(mean - mu) < 4.0 * sig / sqrt((double)N), "SamplerZ mean within 4 sigma");
                CHECK(fabs(var - exp_var) < 0.06, "SamplerZ variance close to sigma^2");
                CHECK(chi2 < 29.59, "SamplerZ chi-square p > 0.001");
            }
        }
    }
}

static void test_alg12_base_sampler_only(void)
{
    CHECK(falcon_base_sampler_core(0ULL, 0u) == 18, "alg12: 0 < all 18 RCDT entries");
    CHECK(falcon_base_sampler_core(0xF7F42ED3AC391801ULL, 0xA3u) == 1, "alg12: RCDT[0]-1 -> 1");
    CHECK(falcon_base_sampler_core(0xF7F42ED3AC391802ULL, 0xA3u) == 0, "alg12: RCDT[0] -> 0");
    CHECK(falcon_base_sampler_core(0x0000000000000000ULL, 0x00u) == 18, "alg12: min 72-bit -> 18");
    CHECK(falcon_base_sampler_core(0xFFFFFFFFFFFFFFFFULL, 0xFFu) == 0, "alg12: max 72-bit -> 0");
}

int main(void)
{
    test_alg12_base_sampler_only();
    test_table31_and_boundaries();
    test_samplerz_table32();
    check_sampler_vector_file(
        "refs/falcon-round3/falcon-round3/Supporting_Documentation/additional/test-vector-sampler-falcon512.txt",
        1.2778336969128337, 1024);
    check_sampler_vector_file(
        "refs/falcon-round3/falcon-round3/Supporting_Documentation/additional/test-vector-sampler-falcon1024.txt",
        1.298280334344292, 2048);
    test_approx_exp_and_ber_exp_edges();
    test_distributions_deterministic();

    printf("test_gauss: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
