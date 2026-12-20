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
 * Algorithm 13 (spec p. 42): integral approximation of 2^63 * ccs * exp(-x)
 * for x in [0, ln(2)] and ccs in [0, 1].
 */
uint64_t falcon_approx_exp(double x, double ccs)
{
    uint64_t y = FALCON_EXP_C[0];
    uint64_t z = (uint64_t)(x * 0x1.0p63);
    size_t i;

    for (i = 1u; i < 13u; i++) {
        y = FALCON_EXP_C[i] - mul64_shr63(z, y);
    }
    z = (uint64_t)(ccs * 0x1.0p63);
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
    r = x - (double)sw * FALCON_LN2;
    if (r < 0.0) {
        r = 0.0;
    }
    /* Branchless min(sw, 63) */
    sw ^= (sw ^ 63u) & -((63u - sw) >> 31u);

    /*
     * When r == 0 and ccs == 1, ApproxExp returns 2^63; unsigned wraparound
     * in (2^63 << 1) - 1 produces exact 2^64 - 1.
     */
    return ((falcon_approx_exp(r, ccs) << 1u) - 1ULL) >> sw;
}

static uint8_t prng_u8_adapter(void *ctx)
{
    return falcon_prng_get_u8((falcon_prng *)ctx);
}

static int prng_base_adapter(void *ctx)
{
    return falcon_base_sampler((falcon_prng *)ctx);
}

typedef struct {
    uint8_t (*get_u8)(void *);
    void *inner;
} stream_wrap;

static int stream_base_be_adapter(void *ctx)
{
    stream_wrap *wrap = (stream_wrap *)ctx;
    uint8_t u_be[9];
    size_t i;
    for (i = 0u; i < 9u; i++) {
        u_be[i] = wrap->get_u8(wrap->inner);
    }
    return falcon_base_sampler_from_bytes(u_be);
}

static uint8_t stream_u8_adapter(void *ctx)
{
    stream_wrap *wrap = (stream_wrap *)ctx;
    return wrap->get_u8(wrap->inner);
}

/*
 * Algorithm 14 (spec p. 43): lazy byte comparison loop is explicitly permitted
 * to be variable-time by the specification.
 */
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

int falcon_ber_exp(falcon_prng *p, double x, double ccs)
{
    return falcon_ber_exp_with_fn(x, ccs, prng_u8_adapter, p);
}

/*
 * Algorithm 15 (spec p. 43): discrete Gaussian sampler over Z.
 * Converts sigma -> (1/sigma, dss = 1/(2*sigma^2), ccs = sigma_min/sigma) in
 * this single location (matching ffLDL's storage of sigma / sqrt(d)).
 */
static int sampler_z_core(double mu, double sigma, double sigma_min,
                          int (*base_fn)(void *), uint8_t (*get_u8)(void *), void *ctx)
{
    double s_d = floor(mu);
    double r = mu - s_d;
    double isigma = 1.0 / sigma;
    double dss = 0.5 * isigma * isigma;
    double ccs = sigma_min * isigma;
    int s = (int)s_d;

    for (;;) {
        int z0 = base_fn(ctx);
        int b = (int)(get_u8(ctx) & 1u);
        int z = b + ((b << 1) - 1) * z0;
        double dr = (double)z - r;
        double x = (dr * dr) * dss - (double)(z0 * z0) * FALCON_INV_2SIGMAX2;
        if (falcon_ber_exp_with_fn(x, ccs, get_u8, ctx) != 0) {
            return s + z;
        }
    }
}

int falcon_sampler_z(falcon_prng *p, double mu, double sigma, double sigma_min)
{
    return sampler_z_core(mu, sigma, sigma_min, prng_base_adapter, prng_u8_adapter, p);
}

int falcon_sampler_z_with_fn(double mu, double sigma, double sigma_min,
                             uint8_t (*get_u8)(void *), void *ctx)
{
    stream_wrap wrap;
    wrap.get_u8 = get_u8;
    wrap.inner = ctx;
    return sampler_z_core(mu, sigma, sigma_min, stream_base_be_adapter, stream_u8_adapter, &wrap);
}
