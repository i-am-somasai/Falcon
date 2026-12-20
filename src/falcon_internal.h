#ifndef FALCON_INTERNAL_H
#define FALCON_INTERNAL_H

#include "falcon.h"
#include <string.h>

/*
 * Portable little-endian / big-endian integer helpers.
 */
static inline uint32_t falcon_load32_le(const uint8_t *src)
{
    return ((uint32_t)src[0])
        | ((uint32_t)src[1] << 8)
        | ((uint32_t)src[2] << 16)
        | ((uint32_t)src[3] << 24);
}

static inline void falcon_store32_le(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)v;
    dst[1] = (uint8_t)(v >> 8);
    dst[2] = (uint8_t)(v >> 16);
    dst[3] = (uint8_t)(v >> 24);
}

static inline uint32_t falcon_load32_be(const uint8_t *src)
{
    return ((uint32_t)src[0] << 24)
        | ((uint32_t)src[1] << 16)
        | ((uint32_t)src[2] << 8)
        | ((uint32_t)src[3]);
}

static inline void falcon_store32_be(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v >> 24);
    dst[1] = (uint8_t)(v >> 16);
    dst[2] = (uint8_t)(v >> 8);
    dst[3] = (uint8_t)v;
}

static inline uint64_t falcon_load64_le(const uint8_t *src)
{
    return ((uint64_t)src[0])
        | ((uint64_t)src[1] << 8)
        | ((uint64_t)src[2] << 16)
        | ((uint64_t)src[3] << 24)
        | ((uint64_t)src[4] << 32)
        | ((uint64_t)src[5] << 40)
        | ((uint64_t)src[6] << 48)
        | ((uint64_t)src[7] << 56);
}

static inline void falcon_store64_le(uint8_t *dst, uint64_t v)
{
    dst[0] = (uint8_t)v;
    dst[1] = (uint8_t)(v >> 8);
    dst[2] = (uint8_t)(v >> 16);
    dst[3] = (uint8_t)(v >> 24);
    dst[4] = (uint8_t)(v >> 32);
    dst[5] = (uint8_t)(v >> 40);
    dst[6] = (uint8_t)(v >> 48);
    dst[7] = (uint8_t)(v >> 56);
}

/*
 * SHAKE-256 internals (FIPS 202).
 */
void falcon_keccak_f1600(uint64_t state[25]);

/*
 * ChaCha20 8-way interleaved sampling PRNG (refs/falcon.py/rng.py, rng.c).
 */
typedef struct {
    uint32_t s[12];
    uint64_t ctr;
    uint8_t buf[512];
    size_t ptr;
} falcon_prng;

void falcon_prng_seed(falcon_prng *p, falcon_shake256_ctx *src);
void falcon_prng_refill(falcon_prng *p);
void falcon_prng_get_bytes(falcon_prng *p, uint8_t *dst, size_t len);
uint8_t falcon_prng_get_u8(falcon_prng *p);
uint64_t falcon_prng_get_u64(falcon_prng *p);
void falcon_prng_wipe(falcon_prng *p);

/*
 * AES-256 CTR DRBG (NIST KAT randombytes only, matching katrng.c).
 */
typedef struct {
    uint8_t key[32];
    uint8_t v[16];
    uint64_t reseed_counter;
} falcon_ctr_drbg;

void falcon_aes256_block_encrypt(const uint8_t key[32], const uint8_t in[16], uint8_t out[16]);
void falcon_drbg_update(falcon_ctr_drbg *ctx, const uint8_t *provided_data);
void falcon_drbg_init(falcon_ctr_drbg *ctx, const uint8_t entropy[48], const uint8_t *pers);
int falcon_drbg_generate(falcon_ctr_drbg *ctx, uint8_t *out, size_t outlen);

/*
 * Z_q (q = 12289) field arithmetic, NTT/iNTT, and polynomial ops (Section 3.5, 4.2.2).
 */
uint32_t falcon_mq_add(uint32_t a, uint32_t b);
uint32_t falcon_mq_sub(uint32_t a, uint32_t b);
uint32_t falcon_mq_montymul(uint32_t a, uint32_t b);
uint32_t falcon_mq_mul(uint32_t a, uint32_t b);
uint32_t falcon_mq_inv(uint32_t a);
int16_t falcon_mq_center(uint32_t a);

void falcon_zq_ntt(uint16_t *a, unsigned logn);
void falcon_zq_intt(uint16_t *a, unsigned logn);
void falcon_zq_ntt_mul(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn);

void falcon_zq_poly_add(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn);
void falcon_zq_poly_sub(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn);
void falcon_zq_poly_mul(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn, uint16_t *tmp);
int falcon_zq_poly_div(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn, uint16_t *tmp);
int falcon_zq_poly_inv(uint16_t *d, const uint16_t *a, unsigned logn, uint16_t *tmp);
int falcon_zq_is_invertible(const int8_t *f, unsigned logn, uint16_t *tmp);

/*
 * Double-precision half-spectrum split-complex FFT (Sections 3.5-3.6, 4.2.1).
 * For degree n = 2^logn, real parts live in a[0..n/2-1], imaginary in a[n/2..n-1].
 */
void falcon_fft(double *f, unsigned logn);
void falcon_ifft(double *f, unsigned logn);
void falcon_fft_split(double *f0, double *f1, const double *f, unsigned logn);
void falcon_fft_merge(double *f, const double *f0, const double *f1, unsigned logn);

void falcon_fft_add(double *a, const double *b, unsigned logn);
void falcon_fft_sub(double *a, const double *b, unsigned logn);
void falcon_fft_neg(double *a, unsigned logn);
void falcon_fft_adj(double *a, unsigned logn);
void falcon_fft_mul(double *a, const double *b, unsigned logn);
void falcon_fft_mul_adj(double *a, const double *b, unsigned logn);
void falcon_fft_mul_selfadj(double *a, const double *b, unsigned logn);
void falcon_fft_mul_const(double *a, double x, unsigned logn);
void falcon_fft_div(double *a, const double *b, unsigned logn);
void falcon_fft_invnorm2(double *d, const double *a, const double *b, unsigned logn);
void falcon_fft_add_mul_adj_self(double *d, const double *a, const double *b, unsigned logn);
/* Expects self-adjoint G = [[g00, g01], [conj(g01), g11]]; writes L10 = conj(g01)/g00, D11 = g11 - |g01|^2/g00. */
void falcon_fft_ldl_mv(double *d11, double *l10, const double *g00,
                       const double *g01, const double *g11, unsigned logn);

void falcon_fft_from_i8(double *d, const int8_t *src, unsigned logn);
void falcon_fft_from_u16(double *d, const uint16_t *src, unsigned logn);
void falcon_fft_round_to_i64(int64_t *dst, const double *src, unsigned logn);
void falcon_fft_round_to_i16(int16_t *dst, const double *src, unsigned logn);

/*
 * Discrete Gaussian samplers (Section 3.9.3, Algorithms 12-15, Tables 3.1-3.2).
 *
 * Byte-order contract for BaseSampler:
 *  - falcon_base_sampler_core(lo, hi) takes the 72-bit unsigned integer directly
 *    (lo = bits 0..63, hi = bits 64..71) and scans RCDT[0..17] in constant time.
 *  - falcon_base_sampler(p) draws from falcon_prng in little-endian order
 *    (lo = get_u64(p), hi = get_u8(p)), matching refs/falcon-impl/sign.c.
 *  - falcon_base_sampler_from_bytes(u_be) decodes a 9-byte big-endian array
 *    matching Table 3.2 and test-vector-sampler-falcon*.txt (test hook).
 */
int falcon_base_sampler_core(uint64_t lo, uint8_t hi);
int falcon_base_sampler(falcon_prng *p);
int falcon_base_sampler_from_bytes(const uint8_t u_be[9]);
uint64_t falcon_approx_exp(double x, double ccs);
int falcon_ber_exp(falcon_prng *p, double x, double ccs);
int falcon_ber_exp_with_fn(double x, double ccs, uint8_t (*get_u8)(void *), void *ctx);
int falcon_sampler_z(falcon_prng *p, double mu, double sigma, double sigma_min);
int falcon_sampler_z_with_fn(double mu, double sigma, double sigma_min,
                             uint8_t (*get_u8)(void *), void *ctx);

#endif /* FALCON_INTERNAL_H */
