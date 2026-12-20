#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "falcon_internal.h"
#include "zq_tables.h"

static void falcon_zq_poly_add(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn);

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

static uint32_t mq_pow_test(uint32_t a, uint32_t e)
{
    uint32_t r = FALCON_ZQ_R;
    uint32_t base = falcon_mq_montymul(a, FALCON_ZQ_R2);
    while (e > 0u) {
        if ((e & 1u) != 0u) {
            r = falcon_mq_montymul(r, base);
        }
        base = falcon_mq_montymul(base, base);
        e >>= 1u;
    }
    return falcon_mq_montymul(r, 1u);
}

static uint32_t xorshift32(uint32_t *st)
{
    uint32_t x = *st;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    *st = x;
    return x;
}

static void schoolbook_mul_zq(uint16_t *d, const uint16_t *a, const uint16_t *b, size_t n)
{
    size_t i, j;
    for (i = 0; i < n; i++) {
        d[i] = 0u;
    }
    for (i = 0; i < n; i++) {
        for (j = 0; j < n; j++) {
            uint32_t p = ((uint32_t)a[i] * (uint32_t)b[j]) % FALCON_Q;
            size_t k = i + j;
            if (k < n) {
                d[k] = (uint16_t)(((uint32_t)d[k] + p) % FALCON_Q);
            } else {
                k -= n;
                d[k] = (uint16_t)(((uint32_t)d[k] + FALCON_Q - p) % FALCON_Q);
            }
        }
    }
}

static void test_mq_arith(void)
{
    uint32_t a, b;
    int bad_add = 0, bad_sub = 0, bad_mul = 0, bad_mont = 0;
    const uint32_t step = 97u; /* coprime to 12289 -> hits dense residues across [0, q-1] */

    /*
     * Full exhaustive sweep over all a in [0, q-1] against dense b grid
     * including all boundary values {0, 1, 2, 6144, 6145, q-2, q-1}.
     */
    for (a = 0u; a < FALCON_Q; a++) {
        uint32_t edges[7] = { 0u, 1u, 2u, 6144u, 6145u, FALCON_Q - 2u, FALCON_Q - 1u };
        size_t e;
        for (e = 0; e < 7; e++) {
            b = edges[e];
            if (falcon_mq_add(a, b) != (a + b) % FALCON_Q) bad_add++;
            if (falcon_mq_sub(a, b) != (a + FALCON_Q - b) % FALCON_Q) bad_sub++;
            if (falcon_mq_mul(a, b) != (uint32_t)(((uint64_t)a * b) % FALCON_Q)) bad_mul++;
            if (falcon_mq_montymul(a, b) != (uint32_t)(((uint64_t)a * b * 2304u) % FALCON_Q)) bad_mont++;
        }
        for (b = a % step; b < FALCON_Q; b += step) {
            uint32_t expected_mont = (uint32_t)(((uint64_t)a * b * 2304u) % FALCON_Q);
            if (falcon_mq_add(a, b) != (a + b) % FALCON_Q) bad_add++;
            if (falcon_mq_sub(a, b) != (a + FALCON_Q - b) % FALCON_Q) bad_sub++;
            if (falcon_mq_mul(a, b) != (uint32_t)(((uint64_t)a * b) % FALCON_Q)) bad_mul++;
            if (falcon_mq_montymul(a, b) != expected_mont) bad_mont++;
        }
    }
    CHECK(bad_add == 0, "mq_add exact across sweep");
    CHECK(bad_sub == 0, "mq_sub exact across sweep");
    CHECK(bad_mul == 0, "mq_mul exact across sweep");
    CHECK(bad_mont == 0, "mq_montymul exact across sweep");
}

static void test_mq_montymul(void)
{
    uint32_t a, b;
    int bad = 0;
    /* Verify R^(-1) mod q: 2^16 * 2304 = 1 mod 12289 */
    CHECK(((uint64_t)65536u * 2304u) % FALCON_Q == 1u, "R^(-1) mod q identity");
    CHECK(((uint64_t)FALCON_Q * FALCON_ZQ_Q0I) % 65536u == 65535u, "q * q0i = -1 mod 2^16");
    CHECK(falcon_mq_montymul(FALCON_ZQ_R, 1u) == 1u, "montymul(R, 1) == 1");
    CHECK(falcon_mq_montymul(FALCON_ZQ_R2, 1u) == FALCON_ZQ_R, "montymul(R2, 1) == R");
    CHECK(falcon_mq_montymul(FALCON_Q - 1u, FALCON_Q - 1u) == 2304u, "montymul(-1, -1) == R^(-1)");

    for (a = 0u; a < FALCON_Q; a += 113u) {
        for (b = 0u; b < FALCON_Q; b += 127u) {
            uint32_t got = falcon_mq_montymul(a, b);
            uint32_t exp = (uint32_t)(((uint64_t)a * b * 2304u) % FALCON_Q);
            if (got != exp) {
                bad++;
            }
        }
    }
    CHECK(bad == 0, "mq_montymul grid exact");
}

static void test_mq_pow_inv(void)
{
    uint32_t a, e;
    int bad_inv = 0, bad_pow = 0;

    /* Exhaustive inverse over ALL 12,289 elements of Z_q */
    CHECK(falcon_mq_inv(0u) == 0u, "mq_inv(0) == 0");
    for (a = 1u; a < FALCON_Q; a++) {
        uint32_t inv = falcon_mq_inv(a);
        if (inv >= FALCON_Q || falcon_mq_mul(a, inv) != 1u) {
            bad_inv++;
        }
    }
    CHECK(bad_inv == 0, "mq_inv exhaustive over all [1, q-1]");

    /* Exhaustive exponent check for primitive root g = 7 */
    {
        uint32_t cur = 1u;
        for (e = 0u; e < FALCON_Q; e++) {
            if (mq_pow_test(7u, e) != cur) {
                bad_pow++;
            }
            cur = (uint32_t)(((uint64_t)cur * 7u) % FALCON_Q);
        }
    }
    CHECK(bad_pow == 0, "mq_pow_test(7, e) exhaustive over e in [0, q-1]");
    CHECK(mq_pow_test(7u, 1024u) == FALCON_Q - 1u, "7^1024 == -1 mod q");
    CHECK(mq_pow_test(7u, 2048u) == 1u, "7^2048 == 1 mod q");
    CHECK(mq_pow_test(0u, 0u) == 1u, "0^0 == 1");
    CHECK(mq_pow_test(0u, 5u) == 0u, "0^5 == 0");
}

static void test_mq_center(void)
{
    uint32_t a;
    int bad = 0;
    for (a = 0u; a < FALCON_Q; a++) {
        int16_t c = falcon_mq_center(a);
        int32_t exp = (a <= 6144u) ? (int32_t)a : (int32_t)a - (int32_t)FALCON_Q;
        if ((int32_t)c != exp || c < -6144 || c > 6144) {
            bad++;
        }
    }
    CHECK(bad == 0, "mq_center exhaustive over all [0, q-1]");
}

static void test_zq_twiddles(void)
{
    /* Verify generated twiddle table invariants mathematically */
    CHECK(FALCON_ZQ_GMB[0] == FALCON_ZQ_R, "GMB[0] == 1*R mod q");
    CHECK(FALCON_ZQ_IGMB[0] == FALCON_ZQ_R, "IGMB[0] == 1*R mod q");
    CHECK(falcon_mq_montymul(FALCON_ZQ_GMB[1], FALCON_ZQ_IGMB[1]) == FALCON_ZQ_R, "GMB[1]*IGMB[1] == 1");
    CHECK(falcon_mq_montymul(FALCON_ZQ_GMB[513], FALCON_ZQ_IGMB[513]) == FALCON_ZQ_R, "GMB[513]*IGMB[513] == 1");
    CHECK(falcon_mq_montymul(FALCON_ZQ_INV_N_MONT[10], 1024u) == 1u, "INV_N_MONT[10] * 1024 == 1");
}

static void test_zq_ntt_roundtrip(void)
{
    unsigned logn;
    uint32_t rng = 0x12345678u;
    int bad = 0;

    for (logn = 1u; logn <= 10u; logn++) {
        size_t n = (size_t)1u << logn;
        uint16_t orig[1024];
        uint16_t work[1024];
        size_t i;

        for (i = 0; i < n; i++) {
            orig[i] = (uint16_t)(xorshift32(&rng) % FALCON_Q);
            work[i] = orig[i];
        }
        falcon_zq_ntt(work, logn);
        falcon_zq_intt(work, logn);
        if (memcmp(orig, work, n * sizeof(uint16_t)) != 0) {
            bad++;
        }
    }
    CHECK(bad == 0, "NTT/iNTT roundtrip exact for logn=1..10");
}

static void test_zq_poly_ops(void)
{
    /* Cross-check polynomial product and quotient against refs/falcon.py/ntt.py */
    static const uint16_t ORACLE_A[16] = {
        17, 538, 1059, 1580, 2101, 2622, 3143, 3664,
        4185, 4706, 5227, 5748, 6269, 6790, 7311, 7832
    };
    static const uint16_t ORACLE_B[16] = {
        97, 390, 683, 976, 1269, 1562, 1855, 2148,
        2441, 2734, 3027, 3320, 3613, 3906, 4199, 4492
    };
    static const uint16_t ORACLE_MUL[16] = {
        1113, 6322, 6984, 1180, 11569, 11654, 11805, 10103,
        4629, 5753, 11556, 7830, 4945, 982, 6311, 6724
    };
    static const uint16_t ORACLE_DIV[16] = {
        8089, 2354, 11516, 11055, 5041, 3278, 3977, 4139,
        4493, 6632, 1748, 4730, 4419, 5560, 7143, 10147
    };

    uint16_t out[1024], out2[1024], tmp[2048];
    unsigned logn;
    uint32_t rng = 0xCAFEBABEu;
    int bad_mul = 0, bad_addsub = 0;

    /* Exact match against falcon.py products (not raw NTT arrays) */
    falcon_zq_poly_mul(out, ORACLE_A, ORACLE_B, 4u, tmp);
    CHECK(memcmp(out, ORACLE_MUL, 16 * sizeof(uint16_t)) == 0, "poly_mul matches falcon.py oracle");

    CHECK(falcon_zq_poly_div(out, ORACLE_A, ORACLE_B, 4u, tmp) == FALCON_OK, "poly_div succeeds on oracle");
    CHECK(memcmp(out, ORACLE_DIV, 16 * sizeof(uint16_t)) == 0, "poly_div matches falcon.py oracle");

    /* Verify poly_add, poly_sub, and NTT mul vs schoolbook for logn=1..10 */
    for (logn = 1u; logn <= 10u; logn++) {
        size_t n = (size_t)1u << logn;
        uint16_t a[1024], b[1024], sb[1024], na[1024], nb[1024], nc[1024];
        size_t i;

        for (i = 0; i < n; i++) {
            a[i] = (uint16_t)(xorshift32(&rng) % FALCON_Q);
            b[i] = (uint16_t)(xorshift32(&rng) % FALCON_Q);
            na[i] = a[i];
            nb[i] = b[i];
        }
        falcon_zq_poly_add(out, a, b, logn);
        falcon_zq_poly_sub(out2, out, b, logn);
        if (memcmp(out2, a, n * sizeof(uint16_t)) != 0) {
            bad_addsub++;
        }

        falcon_zq_poly_mul(out, a, b, logn, tmp);
        schoolbook_mul_zq(sb, a, b, n);
        if (memcmp(out, sb, n * sizeof(uint16_t)) != 0) {
            bad_mul++;
        }

        /* Also directly exercise falcon_zq_ntt_mul */
        falcon_zq_ntt(na, logn);
        falcon_zq_ntt(nb, logn);
        falcon_zq_ntt_mul(nc, na, nb, logn);
        falcon_zq_intt(nc, logn);
        if (memcmp(nc, sb, n * sizeof(uint16_t)) != 0) {
            bad_mul++;
        }
    }
    CHECK(bad_addsub == 0, "poly_add/poly_sub inverse for logn=1..10");
    CHECK(bad_mul == 0, "NTT mul == schoolbook negacyclic mul for logn=1..10");
}

static void falcon_zq_poly_add(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        d[i] = (uint16_t)falcon_mq_add(a[i], b[i]);
    }
}

static int falcon_zq_poly_inv(uint16_t *d, const uint16_t *a, unsigned logn, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    memcpy(tmp, a, n * sizeof(uint16_t));
    falcon_zq_ntt(tmp, logn);
    for (i = 0u; i < n; i++) {
        if (tmp[i] == 0u) return FALCON_ERR_BADARG;
    }
    for (i = 0u; i < n; i++) {
        d[i] = (uint16_t)falcon_mq_inv(tmp[i]);
    }
    falcon_zq_intt(d, logn);
    return FALCON_OK;
}

static void test_zq_poly_div_inv(void)
{
    uint16_t a[16], b[16], inv[16], prod[16], tmp[32];
    size_t i;

    for (i = 0; i < 16; i++) {
        a[i] = (uint16_t)((i * 131u + 7u) % FALCON_Q);
    }
    /* Invertible case */
    CHECK(falcon_zq_poly_inv(inv, a, 4u, tmp) == FALCON_OK, "poly_inv succeeds on invertible poly");
    falcon_zq_poly_mul(prod, a, inv, 4u, tmp);
    CHECK(prod[0] == 1u, "a * a^(-1) constant term == 1");
    for (i = 1; i < 16; i++) {
        if (prod[i] != 0u) {
            break;
        }
    }
    CHECK(i == 16, "a * a^(-1) higher terms == 0");

    /* Non-invertible: zero polynomial */
    memset(b, 0, sizeof(b));
    CHECK(falcon_zq_poly_inv(inv, b, 4u, tmp) != FALCON_OK, "poly_inv rejects zero poly");
    CHECK(falcon_zq_poly_div(inv, a, b, 4u, tmp) != FALCON_OK, "poly_div rejects zero divisor");

    /* Non-invertible: linear factor (x - w) where w is a 32nd root of -1 mod q:
     * g = 7 has order 2048, so w = 7^(2048/32) = 7^64 satisfies w^16 = -1 mod q! */
    {
        uint16_t w = (uint16_t)mq_pow_test(7u, 64u);
        memset(b, 0, sizeof(b));
        b[0] = (uint16_t)(FALCON_Q - w);
        b[1] = 1u;
        CHECK(falcon_zq_poly_inv(inv, b, 4u, tmp) != FALCON_OK, "poly_inv rejects (x - w) with zero in NTT");
        CHECK(falcon_zq_poly_div(inv, a, b, 4u, tmp) != FALCON_OK, "poly_div rejects (x - w) with zero in NTT");
    }
}

static void test_zq_is_invertible(void)
{
    int8_t f[16];
    uint16_t tmp[16];
    size_t i;

    /* f = 1 is invertible */
    memset(f, 0, sizeof(f));
    f[0] = 1;
    CHECK(falcon_zq_is_invertible(f, 4u, tmp) == 1, "f=1 is invertible mod q");

    /* f = 0 is not invertible */
    f[0] = 0;
    CHECK(falcon_zq_is_invertible(f, 4u, tmp) == 0, "f=0 is not invertible mod q");

    /* f with negative coefficients: f = -3 + x^2 - 2x^5 */
    f[0] = -3;
    f[2] = 1;
    f[5] = -2;
    CHECK(falcon_zq_is_invertible(f, 4u, tmp) == 1, "small signed poly is invertible");

    /* Non-invertible small int8 poly: -79 + 117*x vanishes at w = 7^256 mod (x^4 + 1, q) */
    {
        int8_t bad4[4] = { -79, 117, 0, 0 };
        uint16_t tmp4[4];
        CHECK(falcon_zq_is_invertible(bad4, 2u, tmp4) == 0, "f = -79 + 117x not invertible mod (x^4+1, q)");
    }
    (void)i;
}

int main(void)
{
    test_mq_arith();
    test_mq_montymul();
    test_mq_pow_inv();
    test_mq_center();
    test_zq_twiddles();
    test_zq_ntt_roundtrip();
    test_zq_poly_ops();
    test_zq_poly_div_inv();
    test_zq_is_invertible();

    printf("test_zq: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
