#include "falcon_internal.h"

/*
 * Raw NTT-based verifier (Algorithm 16 core, p. 46):
 *   1. Check |s2[i]| <= 2047.
 *   2. Compute s1 = c - s2 * h mod (x^n + 1, q) and center-lift.
 *   3. Check |s1[i]| <= 2047 and sum(s1[i]^2 + s2[i]^2) <= sqnorm_bound.
 * tmp must hold at least 4 * n uint16_t elements.
 */
int falcon_verify_raw(const uint16_t *c, const int16_t *s2, const uint16_t *h,
                      unsigned logn, uint64_t sqnorm_bound, uint16_t *tmp)
{
    size_t n = (size_t)1u << logn;
    uint16_t *s2_q = tmp;
    uint16_t *prod = s2_q + n;
    uint16_t *s1_q = prod + n;
    uint16_t *mtmp = s1_q + n;
    uint64_t sqnorm = 0ULL;
    size_t i;

    for (i = 0u; i < n; i++) {
        int32_t v2 = (int32_t)s2[i];
        if (v2 < -2047 || v2 > 2047) {
            return FALCON_ERR_BADSIG;
        }
        s2_q[i] = (uint16_t)((v2 < 0) ? (v2 + (int32_t)FALCON_Q) : v2);
    }

    falcon_zq_poly_mul(prod, s2_q, h, logn, mtmp);
    falcon_zq_poly_sub(s1_q, c, prod, logn);

    for (i = 0u; i < n; i++) {
        int32_t v1 = (int32_t)falcon_mq_center(s1_q[i]);
        int32_t v2 = (int32_t)s2[i];
        if (v1 < -2047 || v1 > 2047) {
            return FALCON_ERR_BADSIG;
        }
        sqnorm += (uint64_t)((int64_t)v1 * (int64_t)v1 + (int64_t)v2 * (int64_t)v2);
    }
    return (sqnorm <= sqnorm_bound) ? FALCON_OK : FALCON_ERR_BADSIG;
}
