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

void falcon_zq_poly_sub(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn);
void falcon_zq_poly_mul(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn, uint16_t *tmp);
int falcon_zq_poly_div(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn, uint16_t *tmp);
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
void falcon_fft_invnorm2(double *d, const double *a, const double *b, unsigned logn);
void falcon_fft_add_mul_adj_self(double *d, const double *a, const double *b, unsigned logn);
/* Expects self-adjoint G = [[g00, g01], [conj(g01), g11]]; writes L10 = conj(g01)/g00, D11 = g11 - |g01|^2/g00. */
void falcon_fft_ldl_mv(double *d11, double *l10, const double *g00,
                       const double *g01, const double *g11, unsigned logn);

void falcon_fft_from_i8(double *d, const int8_t *src, unsigned logn);
void falcon_fft_from_u16(double *d, const uint16_t *src, unsigned logn);
void falcon_fft_round_to_i64(int64_t *dst, const double *src, unsigned logn);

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

/*
 * Fixed-capacity sign-magnitude base-2^31 bigint (Section 4.4.3, no heap).
 * Limbs hold 31 magnitude bits each (top bit 0); sign is -1, 0, or +1.
 */
#define FALCON_BI_BASE_BITS 31u
#define FALCON_BI_BASE      (1u << FALCON_BI_BASE_BITS)
#define FALCON_BI_MASK      (FALCON_BI_BASE - 1u)

typedef struct {
    uint32_t *limbs;
    size_t len;
    size_t cap;
    int8_t sign;
} falcon_bi;

void falcon_bi_init(falcon_bi *a, uint32_t *limbs, size_t cap);
void falcon_bi_zero(falcon_bi *a);
void falcon_bi_from_i64(falcon_bi *a, int64_t v);
int falcon_bi_copy(falcon_bi *dst, const falcon_bi *src);
void falcon_bi_neg(falcon_bi *a);
int falcon_bi_cmp_abs(const falcon_bi *a, const falcon_bi *b);
size_t falcon_bi_bitlen(const falcon_bi *a);
int falcon_bi_add(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b);
int falcon_bi_sub(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b);
int falcon_bi_mul_small(falcon_bi *dst, const falcon_bi *a, uint32_t m);
int falcon_bi_mul(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b);
int falcon_bi_lshift(falcon_bi *dst, const falcon_bi *a, size_t bits);
void falcon_bi_rshift(falcon_bi *dst, const falcon_bi *a, size_t bits);
/* Binary GCD (Section 4.4.3, pp. 59-60): finds g = gcd(f, h) and u, v with u*f - v*h = g. */
int falcon_bi_binary_gcd(falcon_bi *g, falcon_bi *u, falcon_bi *v,
                         const falcon_bi *f, const falcon_bi *h,
                         uint32_t *scratch, size_t sc_cap);
double falcon_bi_to_double(const falcon_bi *a, int *exp_out);

/*
 * RNS / NTT arithmetic over 31-bit primes p == 1 (mod 2048) (Section 4.4.3).
 * Pure uint64_t modular arithmetic (no __int128).
 */
size_t falcon_rns_needed_primes(size_t bits_a, size_t bits_b, unsigned logn);
uint32_t falcon_rns_montymul(uint32_t a, uint32_t b, uint32_t p, uint32_t p0i);
uint32_t falcon_rns_invmod(uint32_t a, uint32_t p, uint32_t p0i, uint32_t r2);
void falcon_rns_ntt(uint32_t *a, unsigned logn, size_t prime_idx);
void falcon_rns_intt(uint32_t *a, unsigned logn, size_t prime_idx);
uint32_t falcon_rns_bi_to_modp(const falcon_bi *a, uint32_t p);
void falcon_rns_precompute_invp(uint32_t *inv_p, size_t k);
int falcon_rns_crt_to_bi(falcon_bi *dst, const uint32_t *residues, size_t k,
                         const uint32_t *inv_p, uint32_t *scratch, size_t sc_cap);
int falcon_rns_bipoly_mul_mod_phi(falcon_bi *dst, const falcon_bi *a,
                                  const falcon_bi *b, unsigned logn,
                                  uint32_t *scratch, size_t sc_cap);
int falcon_rns_bipoly_field_norm(falcon_bi *dst, const falcon_bi *a,
                                 unsigned logn, uint32_t *scratch, size_t sc_cap);

/*
 * Key generation (Algorithms 4-7, Sections 3.8, 3.11.5, 4.4).
 * Zero heap allocation; caller supplies scratch of FALCON_KEYGEN_TMP_SIZE(logn) bytes.
 */

unsigned falcon_max_fg_bits(unsigned logn);
int falcon_keygen_check_fg_limit(const int8_t *f, const int8_t *g, unsigned logn);
void falcon_keygen_sample_fg(falcon_prng *rng, int8_t *f, int8_t *g, unsigned logn);
int falcon_keygen_check_res_odd(const int8_t *f, const int8_t *g, unsigned logn);
int falcon_keygen_check_fg_sqnorm(const int8_t *f, const int8_t *g, unsigned logn);
int falcon_keygen_check_gs_norm(const int8_t *f, const int8_t *g, unsigned logn, double *tmp);
int falcon_keygen_check_ntru_eq(const int8_t *f, const int8_t *g,
                                const int8_t *F, const int8_t *G,
                                unsigned logn, int64_t *tmp);
int falcon_keygen_check_fg_range(const int8_t *f, const int8_t *g,
                                 const int8_t *F, const int8_t *G, unsigned logn);
int falcon_keygen_reduce(falcon_bi *F, falcon_bi *G,
                         const falcon_bi *f, const falcon_bi *g,
                         unsigned logn, double *ftmp,
                         uint32_t *bs, size_t bs_cap);
int falcon_keygen_ntrusolve(int8_t *F, int8_t *G,
                            const int8_t *f, const int8_t *g,
                            unsigned logn, void *scratch, size_t sc_len);
int falcon_keygen_ntrugen(falcon_prng *rng, int8_t *f, int8_t *g,
                          int8_t *F, int8_t *G, uint16_t *h,
                          unsigned logn, void *scratch, size_t sc_len);
int falcon_keygen_compute_h(uint16_t *h, const int8_t *f, const int8_t *g,
                            unsigned logn, uint16_t *tmp);
int falcon_keygen_complete_G(int8_t *G, const int8_t *f, const int8_t *g,
                             const int8_t *F, unsigned logn, uint16_t *tmp);
int falcon_keygen_pk_from_sk(uint16_t *h, const int8_t *f, const int8_t *g,
                             unsigned logn, uint16_t *tmp);

/*
 * Fast Fourier LDL* tree (Algorithm 9, Section 3.9, pp. 37-38).
 * Leaves store sigma / sqrt(d) (Q2); conversion to SamplerZ params lives in gauss.c.
 */
size_t falcon_ffldl_treesize(unsigned logn);
void falcon_ffldl_gram(double *g00, double *g01, double *g11,
                       const int8_t *f, const int8_t *g,
                       const int8_t *F, const int8_t *G,
                       unsigned logn, double *tmp);
void falcon_ffldl_build(double *tree, const double *g00, const double *g01,
                        const double *g11, unsigned logn, double *tmp);
int falcon_ffldl_normalize(double *tree, double sigma, unsigned logn);
int falcon_ffldl_expand_sk(double *tree, int8_t *G_out,
                           const int8_t *f, const int8_t *g, const int8_t *F,
                           double sigma, unsigned logn,
                           double *ftmp, uint16_t *ztmp);

/*
 * Fast Fourier sampling & signing (Algorithms 3, 10, 11, pp. 30, 39-40).
 * Zero heap allocation; caller provides documented scratch buffers.
 */
#define FALCON_NONCE_LEN 40u

void falcon_hash_to_point(uint16_t *c,
                          const uint8_t *nonce, size_t nonce_len,
                          const uint8_t *msg, size_t msg_len,
                          unsigned logn);
void falcon_ffsampling(double *z0, double *z1,
                       const double *t0, const double *t1,
                       const double *tree, double sigma_min,
                       falcon_prng *rng, unsigned logn, double *tmp);
size_t falcon_sig_compress_bytes(const int16_t *s2, unsigned logn);
int falcon_sign_check_and_norm(int16_t *s2_out, const int64_t *s0_i,
                               const int64_t *s1_i, size_t n,
                               uint64_t sqnorm_bound);
int falcon_sign_expanded(int16_t *s2_out, uint8_t *nonce_out,
                         const uint8_t *msg, size_t msg_len,
                         const int8_t *f, const int8_t *g,
                         const int8_t *F, const int8_t *G,
                         const double *tree, double sigma_min,
                         uint64_t sqnorm_bound, size_t sbytelen,
                         unsigned logn, falcon_prng *rng,
                         double *ftmp, int64_t *itmp, uint16_t *ztmp,
                         int *norm_resamples, int *comp_resamples);
int falcon_sign_dyn(int16_t *s2_out, uint8_t *nonce_out,
                    const uint8_t *msg, size_t msg_len,
                    const int8_t *f, const int8_t *g, const int8_t *F,
                    double sigma, double sigma_min,
                    uint64_t sqnorm_bound, size_t sbytelen,
                    unsigned logn, falcon_prng *rng,
                    double *tree_buf, double *ftmp, int64_t *itmp, uint16_t *ztmp,
                    int *norm_resamples, int *comp_resamples);
int falcon_verify_raw(const uint16_t *c, const int16_t *s2, const uint16_t *h,
                      unsigned logn, uint64_t sqnorm_bound, uint16_t *tmp);

/*
 * Canonical encodings (Algorithms 17-18, Section 3.11, pp. 46-50).
 */
int falcon_pk_encode(uint8_t *dst, size_t dst_len, const uint16_t *h, unsigned logn);
int falcon_pk_decode(uint16_t *h, unsigned logn, const uint8_t *src, size_t src_len);
int falcon_sk_encode(uint8_t *dst, size_t dst_len,
                     const int8_t *f, const int8_t *g, const int8_t *F,
                     unsigned logn);
int falcon_sk_decode(int8_t *f, int8_t *g, int8_t *F, int8_t *G,
                     unsigned logn, const uint8_t *src, size_t src_len,
                     uint16_t *ztmp);
size_t falcon_comp_encode(uint8_t *dst, size_t dst_len,
                          const int16_t *s, unsigned logn, int pad_full);
int falcon_comp_decode(int16_t *s, unsigned logn,
                       const uint8_t *src, size_t src_len, int require_minimal);
int falcon_uncomp_encode(uint8_t *dst, size_t dst_len,
                         const int16_t *s, unsigned logn);
int falcon_uncomp_decode(int16_t *s, unsigned logn,
                         const uint8_t *src, size_t src_len);
int falcon_sig_encode_comp(uint8_t *dst, size_t dst_len,
                           const uint8_t *nonce, const int16_t *s2, unsigned logn);
int falcon_sig_encode_uncomp(uint8_t *dst, size_t dst_len,
                             const uint8_t *nonce, const int16_t *s2, unsigned logn);
int falcon_sig_decode(uint8_t *nonce, int16_t *s2, unsigned logn,
                      const uint8_t *src, size_t src_len, size_t fixed_sig_len);
int falcon_nist_pack(uint8_t *sm, size_t *sm_len,
                     const uint8_t *nonce, const uint8_t *msg, size_t msg_len,
                     const int16_t *s2, unsigned logn, size_t max_esig_len);
int falcon_nist_unpack(uint8_t *nonce, int16_t *s2,
                       const uint8_t **msg_out, size_t *msg_len_out,
                       const uint8_t *sm, size_t sm_len,
                       unsigned logn, size_t max_esig_len);

#endif /* FALCON_INTERNAL_H */
