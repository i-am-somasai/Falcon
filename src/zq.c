#include "falcon_internal.h"
#include "zq_tables.h"

uint32_t falcon_mq_add(uint32_t a, uint32_t b)
{
    uint32_t d = a + b - FALCON_ZQ_Q;
    return d + (FALCON_ZQ_Q & -(d >> 31u));
}

uint32_t falcon_mq_sub(uint32_t a, uint32_t b)
{
    uint32_t d = a - b;
    return d + (FALCON_ZQ_Q & -(d >> 31u));
}

uint32_t falcon_mq_montymul(uint32_t a, uint32_t b)
{
    uint32_t z = a * b;
    uint32_t w = ((z * FALCON_ZQ_Q0I) & 0xFFFFu) * FALCON_ZQ_Q;
    uint32_t r = ((z + w) >> 16u) - FALCON_ZQ_Q;
    return r + (FALCON_ZQ_Q & -(r >> 31u));
}

uint32_t falcon_mq_mul(uint32_t a, uint32_t b)
{
    return falcon_mq_montymul(falcon_mq_montymul(a, b), FALCON_ZQ_R2);
}

uint32_t falcon_mq_pow(uint32_t a, uint32_t e)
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

uint32_t falcon_mq_inv(uint32_t a)
{
    /*
     * Compute a^(q - 2) mod q in Montgomery form using a fixed-length
     * addition chain for q - 2 = 12287 = 0x2FFF (18 Montgomery multiplies,
     * matching Section 4.2.2 p. 56). Returns 0 for a == 0.
     */
    uint32_t x = falcon_mq_montymul(a, FALCON_ZQ_R2);
    uint32_t x2 = falcon_mq_montymul(x, x);
    uint32_t x3 = falcon_mq_montymul(x2, x);
    uint32_t x6 = falcon_mq_montymul(x3, x3);
    uint32_t x12 = falcon_mq_montymul(x6, x6);
    uint32_t x15 = falcon_mq_montymul(x12, x3);
    uint32_t x30 = falcon_mq_montymul(x15, x15);
    uint32_t x60 = falcon_mq_montymul(x30, x30);
    uint32_t x63 = falcon_mq_montymul(x60, x3);
    uint32_t x126 = falcon_mq_montymul(x63, x63);
    uint32_t x252 = falcon_mq_montymul(x126, x126);
    uint32_t x255 = falcon_mq_montymul(x252, x3);
    uint32_t x510 = falcon_mq_montymul(x255, x255);
    uint32_t x1020 = falcon_mq_montymul(x510, x510);
    uint32_t x2040 = falcon_mq_montymul(x1020, x1020);
    uint32_t x4080 = falcon_mq_montymul(x2040, x2040);
    uint32_t x4095 = falcon_mq_montymul(x4080, x15);
    uint32_t x8190 = falcon_mq_montymul(x4095, x4095);
    uint32_t x8192 = falcon_mq_montymul(x8190, x2);
    uint32_t x12287 = falcon_mq_montymul(x8192, x4095);
    return falcon_mq_montymul(x12287, 1u);
}

int16_t falcon_mq_center(uint32_t a)
{
    /* Map [0, q-1] -> [-6144, +6144] branchlessly. */
    int32_t d = (int32_t)a;
    uint32_t gt = ((FALCON_ZQ_Q / 2u) - a) >> 31u;
    d -= (int32_t)(FALCON_ZQ_Q & -gt);
    return (int16_t)d;
}

void falcon_zq_ntt(uint16_t *a, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t t = n;
    size_t m = 1u;

    while (m < n) {
        size_t ht = t >> 1u;
        size_t i;
        for (i = 0u; i < m; i++) {
            size_t j1 = 2u * i * ht;
            size_t j2 = j1 + ht;
            uint32_t s = FALCON_ZQ_GMB[m + i];
            size_t j;
            for (j = j1; j < j2; j++) {
                uint32_t u = a[j];
                uint32_t v = falcon_mq_montymul(a[j + ht], s);
                a[j] = (uint16_t)falcon_mq_add(u, v);
                a[j + ht] = (uint16_t)falcon_mq_sub(u, v);
            }
        }
        t = ht;
        m <<= 1u;
    }
}

void falcon_zq_intt(uint16_t *a, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t t = 1u;
    size_t m = n;
    uint32_t ni = FALCON_ZQ_INV_N_MONT[logn];
    size_t i;

    while (m > 1u) {
        size_t hm = m >> 1u;
        size_t dt = t << 1u;
        size_t j1 = 0u;
        for (i = 0u; i < hm; i++) {
            uint32_t s = FALCON_ZQ_IGMB[hm + i];
            size_t j;
            for (j = j1; j < j1 + t; j++) {
                uint32_t u = a[j];
                uint32_t v = a[j + t];
                a[j] = (uint16_t)falcon_mq_add(u, v);
                a[j + t] = (uint16_t)falcon_mq_montymul(falcon_mq_sub(u, v), s);
            }
            j1 += dt;
        }
        t = dt;
        m = hm;
    }

    for (i = 0u; i < n; i++) {
        a[i] = (uint16_t)falcon_mq_montymul(a[i], ni);
    }
}

void falcon_zq_ntt_mul(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        d[i] = (uint16_t)falcon_mq_mul(a[i], b[i]);
    }
}

void falcon_zq_poly_add(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        d[i] = (uint16_t)falcon_mq_add(a[i], b[i]);
    }
}

void falcon_zq_poly_sub(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        d[i] = (uint16_t)falcon_mq_sub(a[i], b[i]);
    }
}

void falcon_zq_poly_mul(uint16_t *d, const uint16_t *a, const uint16_t *b,
                        unsigned logn, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    uint16_t *tb = tmp;

    memcpy(d, a, n * sizeof(uint16_t));
    memcpy(tb, b, n * sizeof(uint16_t));
    falcon_zq_ntt(d, logn);
    falcon_zq_ntt(tb, logn);
    falcon_zq_ntt_mul(d, d, tb, logn);
    falcon_zq_intt(d, logn);
}

int falcon_zq_poly_div(uint16_t *d, const uint16_t *a, const uint16_t *b,
                       unsigned logn, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    uint16_t *tb = tmp;
    size_t i;

    memcpy(tb, b, n * sizeof(uint16_t));
    falcon_zq_ntt(tb, logn);
    for (i = 0u; i < n; i++) {
        if (tb[i] == 0u) {
            return FALCON_ERR_BADARG;
        }
    }
    memcpy(d, a, n * sizeof(uint16_t));
    falcon_zq_ntt(d, logn);
    for (i = 0u; i < n; i++) {
        d[i] = (uint16_t)falcon_mq_mul(d[i], falcon_mq_inv(tb[i]));
    }
    falcon_zq_intt(d, logn);
    return FALCON_OK;
}

int falcon_zq_poly_inv(uint16_t *d, const uint16_t *a, unsigned logn, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    size_t i;

    memcpy(tmp, a, n * sizeof(uint16_t));
    falcon_zq_ntt(tmp, logn);
    for (i = 0u; i < n; i++) {
        if (tmp[i] == 0u) {
            return FALCON_ERR_BADARG;
        }
    }
    for (i = 0u; i < n; i++) {
        d[i] = (uint16_t)falcon_mq_inv(tmp[i]);
    }
    falcon_zq_intt(d, logn);
    return FALCON_OK;
}

int falcon_zq_is_invertible(const int8_t *f, unsigned logn, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    size_t i;

    for (i = 0u; i < n; i++) {
        int32_t v = (int32_t)f[i];
        tmp[i] = (uint16_t)((v < 0) ? (v + (int32_t)FALCON_ZQ_Q) : v);
    }
    falcon_zq_ntt(tmp, logn);
    for (i = 0u; i < n; i++) {
        if (tmp[i] == 0u) {
            return 0;
        }
    }
    return 1;
}
