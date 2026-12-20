#include "falcon_internal.h"
#include <math.h>

/*
 * Exact IEEE 754 binary64 constants for Algorithm 14 and Algorithm 15.
 */
static const double FALCON_LN2 = 0x1.62e42fefa39efp-1;
static const double FALCON_INV_LN2 = 0x1.71547652b82fep+0;
static const double FALCON_INV_2SIGMAX2 = 0x1.34f8bc183bbc2p-3; /* 1 / (2 * 1.8205^2) */

/*
 * Table 3.1 (spec p. 41): RCDT[0..17] scaled by 2^72, split into (hi8, lo64).
 * RCDT[18] == 0 so Algorithm 12 scans indices 0..17 only.
 */
static const struct {
    uint8_t hi;
    uint64_t lo;
} FALCON_RCDT[18] = {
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

/*
 * Algorithm 13 (spec p. 42): degree-12 minimax polynomial coefficients for
 * exp(-x) over [0, ln(2)], scaled by 2^63.
 */
static const uint64_t FALCON_EXP_C[13] = {
    0x00000004741183A3ULL,
    0x00000036548CFC06ULL,
    0x0000024FDCBF140AULL,
    0x0000171D939DE045ULL,
    0x0000D00CF58F6F84ULL,
    0x000680681CF796E3ULL,
    0x002D82D8305B0FEAULL,
    0x011111110E066FD0ULL,
    0x0555555555070F00ULL,
    0x155555555581FF00ULL,
    0x400000000002B400ULL,
    0x7FFFFFFFFFFF4800ULL,
    0x8000000000000000ULL
};

/*
 * Portable C99 computation of floor((a * b) / 2^63) for 64-bit operands
 * (no compiler-specific 128-bit integer extension).
 */
static uint64_t mul64_shr63(uint64_t a, uint64_t b)
{
    uint64_t al = a & 0xFFFFFFFFULL;
    uint64_t ah = a >> 32u;
    uint64_t bl = b & 0xFFFFFFFFULL;
    uint64_t bh = b >> 32u;
    uint64_t p0 = al * bl;
    uint64_t p1 = al * bh;
    uint64_t p2 = ah * bl;
    uint64_t p3 = ah * bh;
    uint64_t mid = (p0 >> 32u) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL);
    uint64_t hi = p3 + (p1 >> 32u) + (p2 >> 32u) + (mid >> 32u);
    uint64_t lo = (p0 & 0xFFFFFFFFULL) | (mid << 32u);
    return (hi << 1u) | (lo >> 63u);
}

/*
 * Algorithm 12 core: constant-time branchless 72-bit RCDT scan.
 * Counts how many RCDT[i] (i = 0..17) satisfy (hi:lo) < RCDT[i].
 */
int falcon_base_sampler_core(uint64_t lo, uint8_t hi)
{
    int z0 = 0;
    size_t i;

    for (i = 0u; i < 18u; i++) {
        uint64_t rlo = FALCON_RCDT[i].lo;
        uint32_t rhi = (uint32_t)FALCON_RCDT[i].hi;
        uint64_t diff_lo = lo - rlo;
        uint64_t borrow_lo = ((~lo & rlo) | ((~lo | rlo) & diff_lo)) >> 63u;
        uint32_t lt = ((uint32_t)hi - rhi - (uint32_t)borrow_lo) >> 31u;
        z0 += (int)lt;
    }
    return z0;
}

/*
 * Production PRNG wrapper for BaseSampler (little-endian draw: u64 + u8,
 * matching refs/falcon-impl/sign.c).
 */
int falcon_base_sampler(falcon_prng *p)
{
    uint64_t lo = falcon_prng_get_u64(p);
    uint8_t hi = falcon_prng_get_u8(p);
    return falcon_base_sampler_core(lo, hi);
}

/*
 * Big-endian 9-byte test hook for Table 3.2 and test-vector-sampler-*.txt.
 */
int falcon_base_sampler_from_bytes(const uint8_t u_be[9])
{
    uint8_t hi = u_be[0];
    uint64_t lo = ((uint64_t)u_be[1] << 56u)
        | ((uint64_t)u_be[2] << 48u)
        | ((uint64_t)u_be[3] << 40u)
        | ((uint64_t)u_be[4] << 32u)
        | ((uint64_t)u_be[5] << 24u)
        | ((uint64_t)u_be[6] << 16u)
        | ((uint64_t)u_be[7] << 8u)
        | ((uint64_t)u_be[8]);
    return falcon_base_sampler_core(lo, hi);
}

/*
 * Branchless conversion of IEEE 754 binary64 d in [0, 1] to floor(d * 2^63).
 * Avoids the x86-64 double->uint64_t (comisd/jae) branch emitted around 2^63.
 */
static uint64_t double_unit_to_u64_p63(double d)
{
    uint64_t bits;
    uint32_t exp;
    uint64_t mant;
    uint32_t shift;
    uint64_t in_range;
    uint64_t nonzero;

    memcpy(&bits, &d, sizeof(bits));
    exp = (uint32_t)((bits >> 52u) & 0x7FFu);
    mant = ((bits & 0x000FFFFFFFFFFFFFULL) | (1ULL << 52u)) << 11u;
    /* d in [0, 1] has exp <= 1023; shift = 1023 - exp */
    shift = 1023u - exp;
    /* Branchless mask: 0 if exp == 0 (zero/subnormal) or shift >= 64 */
    nonzero = -(uint64_t)(((uint32_t)(0u - exp)) >> 31u);
    in_range = -(uint64_t)(((shift - 64u) >> 31u) & 1u);
    /* Mask shift to [0, 63] to prevent UB on shift >= 64 */
    return (mant >> (shift & 63u)) & nonzero & in_range;
}

/*
 * Algorithm 13 (spec p. 42): integral approximation of 2^63 * ccs * exp(-x)
 * for x in [0, ln(2)] and ccs in [0, 1].
 */
uint64_t falcon_approx_exp(double x, double ccs)
{
    uint64_t y = FALCON_EXP_C[0];
    uint64_t z = double_unit_to_u64_p63(x);

    /* Explicitly unrolled Horner evaluation: zero loop branches at -O0/-O2/-O3. */
    y = FALCON_EXP_C[1]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[2]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[3]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[4]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[5]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[6]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[7]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[8]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[9]  - mul64_shr63(z, y);
    y = FALCON_EXP_C[10] - mul64_shr63(z, y);
    y = FALCON_EXP_C[11] - mul64_shr63(z, y);
    y = FALCON_EXP_C[12] - mul64_shr63(z, y);
    z = double_unit_to_u64_p63(ccs);
    y = mul64_shr63(z, y);
    return y;
}

static uint64_t ber_exp_threshold(double x, double ccs)
{
    uint32_t sw;
    double r;

    /* Clamp -0.0 and sub-ULP negative rounding artifacts to 0.0 */
    if (x <= 0.0) {
        x = 0.0;
    }
    sw = (uint32_t)floor(x * FALCON_INV_LN2);
    /*
     * No r < 0.0 guard is needed: exact LN2 * INV_LN2 = 1 - 4.7566e-17 < 1.
     * For any integer s >= 1 with m_s = s / 2^e in [1, 2), any float
     * x < fl(s * LN2) satisfies x <= s * LN2 - 0.5 * ulp(s * LN2), giving
     * x * INV_LN2 <= s - 0.5748 * ulp(s) (m_s < 1/LN2) or
     * x * INV_LN2 <= s - 0.7213 * ulp(s) (m_s >= 1/LN2). Both exceed the
     * 0.5 * ulp(s) rounding margin, so floor(fl(x * INV_LN2)) < s always.
     */
    r = x - (double)sw * FALCON_LN2;
    /* Branchless min(sw, 63) */
    sw ^= (sw ^ 63u) & -((63u - sw) >> 31u);

    /*
     * When r == 0 and ccs == 1, ApproxExp returns 2^63; unsigned wraparound
     * in (2^63 << 1) - 1 produces exact 2^64 - 1.
     */
    return ((falcon_approx_exp(r, ccs) << 1u) - 1ULL) >> sw;
}

/*
 * Algorithm 14 (spec p. 43): lazy byte comparison loop is explicitly permitted
 * to be variable-time by the specification. Production path uses direct PRNG
 * calls with no function-pointer indirection.
 */
int falcon_ber_exp(falcon_prng *p, double x, double ccs)
{
    uint64_t z = ber_exp_threshold(x, ccs);
    int i = 64;
    uint32_t w;

    do {
        i -= 8;
        w = (uint32_t)falcon_prng_get_u8(p) - (uint32_t)((z >> (unsigned)i) & 0xFFu);
    } while (w == 0u && i > 0);
    return (int)(w >> 31u);
}

int falcon_ber_exp_with_fn(double x, double ccs, uint8_t (*get_u8)(void *), void *ctx)
{
    uint64_t z = ber_exp_threshold(x, ccs);
    int i = 64;
    uint32_t w;

    do {
        i -= 8;
        w = (uint32_t)get_u8(ctx) - (uint32_t)((z >> (unsigned)i) & 0xFFu);
    } while (w == 0u && i > 0);
    return (int)(w >> 31u);
}

typedef struct {
    int s;
    double r;
    double dss;
    double ccs;
} sampler_z_params;

/*
 * Isolated conversion from sigma (as stored in ffLDL leaves per Algorithm 4)
 * to (1/sigma, dss = 1/(2*sigma^2), ccs = sigma_min/sigma).
 */
static sampler_z_params sampler_z_prepare(double mu, double sigma, double sigma_min)
{
    sampler_z_params sp;
    double s_d = floor(mu);
    double isigma = 1.0 / sigma;
    sp.s = (int)s_d;
    sp.r = mu - s_d;
    sp.dss = 0.5 * isigma * isigma;
    sp.ccs = sigma_min * isigma;
    return sp;
}

static inline double sampler_z_x(int z0, int z, const sampler_z_params *sp)
{
    double dr = (double)z - sp->r;
    return (dr * dr) * sp->dss - (double)(z0 * z0) * FALCON_INV_2SIGMAX2;
}

/*
 * Algorithm 15 (spec p. 43): production discrete Gaussian sampler over Z.
 * Calls PRNG directly with zero function-pointer indirection.
 */
int falcon_sampler_z(falcon_prng *p, double mu, double sigma, double sigma_min)
{
    sampler_z_params sp = sampler_z_prepare(mu, sigma, sigma_min);

    for (;;) {
        int z0 = falcon_base_sampler(p);
        int b = (int)(falcon_prng_get_u8(p) & 1u);
        int z = b + ((b << 1) - 1) * z0;
        double x = sampler_z_x(z0, z, &sp);
        if (falcon_ber_exp(p, x, sp.ccs) != 0) {
            return sp.s + z;
        }
    }
}

/*
 * Test hook matching Table 3.2 and test-vector-sampler-*.txt byte stream (BE 9B BaseSampler).
 */
int falcon_sampler_z_with_fn(double mu, double sigma, double sigma_min,
                             uint8_t (*get_u8)(void *), void *ctx)
{
    sampler_z_params sp = sampler_z_prepare(mu, sigma, sigma_min);

    for (;;) {
        uint8_t u_be[9];
        size_t i;
        int z0, b, z;
        double x;
        for (i = 0u; i < 9u; i++) {
            u_be[i] = get_u8(ctx);
        }
        z0 = falcon_base_sampler_from_bytes(u_be);
        b = (int)(get_u8(ctx) & 1u);
        z = b + ((b << 1) - 1) * z0;
        x = sampler_z_x(z0, z, &sp);
        if (falcon_ber_exp_with_fn(x, sp.ccs, get_u8, ctx) != 0) {
            return sp.s + z;
        }
    }
}
