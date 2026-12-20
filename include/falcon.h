#ifndef FALCON_H
#define FALCON_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Return / error codes.
 */
#define FALCON_OK               0
#define FALCON_ERR_RANDOM      -1
#define FALCON_ERR_SIZE        -2
#define FALCON_ERR_FORMAT      -3
#define FALCON_ERR_BADSIG      -4
#define FALCON_ERR_BADARG      -5
#define FALCON_ERR_INTERNAL    -6

/*
 * Parameter constants common to all Falcon variants (Table 3.3, eq. 2.10).
 */
#define FALCON_Q               12289u
#define FALCON_NONCE_LEN       40u

/*
 * Standard parameter sets (Table 3.3, p. 51).
 */
#define FALCON_PK_SIZE(logn)   (1u + (((size_t)14u << (logn)) + 7u) / 8u)
#define FALCON_SIG_CT_SIZE(logn) (1u + FALCON_NONCE_LEN + (((size_t)12u << (logn)) + 7u) / 8u)
#define FALCON_SK_SIZE(logn) \
    (1u + (((size_t)(2u * ((logn) >= 10u ? 5u : ((logn) >= 8u ? 6u : ((logn) >= 6u ? 7u : 8u))) + 8u) << (logn)) / 8u))

#define FALCON_512_LOGN        9u
#define FALCON_512_N           512u
#define FALCON_512_PK_SIZE     897u
#define FALCON_512_SK_SIZE     1281u
#define FALCON_512_SIG_SIZE    666u
#define FALCON_512_SIG_CT_SIZE 809u
#define FALCON_512_NIST_BYTES  690u

#define FALCON_1024_LOGN       10u
#define FALCON_1024_N          1024u
#define FALCON_1024_PK_SIZE    1793u
#define FALCON_1024_SK_SIZE    2305u
#define FALCON_1024_SIG_SIZE   1280u
#define FALCON_1024_SIG_CT_SIZE 1577u
#define FALCON_1024_NIST_BYTES 1330u

/*
 * Caller-provided scratch buffer sizes (bytes; zero heap allocation).
 * Every scratch pointer passed to the public API MUST be 8-byte aligned;
 * misaligned pointers are rejected with FALCON_ERR_BADARG.
 *
 * Signature format note: falcon_sign and falcon_sign_expanded_api always emit
 * compressed (cc=01) signatures. Uncompressed 12-bit (cc=10) signatures are
 * decode-only in the public API (accepted by falcon_verify); the uncompressed
 * encoder is retained as a test hook for round-trip codec verification.
 */
#define FALCON_KEYGEN_TMP_SIZE(logn) \
    ((size_t)(512u * 1024u) + ((size_t)1u << (logn)) * 1024u)
#define FALCON_SIGN_TMP_SIZE(logn) \
    ((((size_t)16u << (logn)) * sizeof(double)) + \
     (((size_t)2u << (logn)) * sizeof(int64_t)) + \
     (((size_t)5u << (logn)) * sizeof(uint16_t)))
#define FALCON_VERIFY_TMP_SIZE(logn) \
    (((size_t)4u << (logn)) * sizeof(uint16_t))
#define FALCON_EXPAND_TMP_SIZE(logn) \
    ((((size_t)7u << (logn)) * sizeof(double)) + \
     (((size_t)5u << (logn)) * sizeof(uint16_t)))
#define FALCON_PK_FROM_SK_TMP_SIZE(logn) \
    (((size_t)5u << (logn)) * sizeof(uint16_t))

/*
 * Test-only reduced degrees (n = 8..256), gated behind FALCON_TEST_PARAMS.
 * These parameter sets provide NO cryptographic security.
 */
#ifdef FALCON_TEST_PARAMS
#define FALCON_MIN_LOGN        3u
#else
#define FALCON_MIN_LOGN        9u
#endif
#define FALCON_MAX_LOGN        10u

/*
 * SHAKE-256 context (FIPS 202, Section 3.7).
 */
typedef struct {
    uint64_t state[25];
    uint8_t buf[136];
    size_t pos;
    int finalized;
} falcon_shake256_ctx;

void falcon_shake256_init(falcon_shake256_ctx *ctx);
void falcon_shake256_inject(falcon_shake256_ctx *ctx, const uint8_t *in, size_t len);
void falcon_shake256_flip(falcon_shake256_ctx *ctx);
void falcon_shake256_extract(falcon_shake256_ctx *ctx, uint8_t *out, size_t len);
void falcon_shake256_oneshot(uint8_t *out, size_t outlen, const uint8_t *in, size_t inlen);
void falcon_shake256_wipe(falcon_shake256_ctx *ctx);

/*
 * Non-optimizable secret buffer wipe.
 */
void falcon_memzero(void *ptr, size_t len);

/*
 * Parameter descriptor (Table 3.3, p. 51).
 */
typedef struct {
    unsigned logn;
    size_t n;
    size_t pk_size;
    size_t sk_size;
    size_t sig_size;
    size_t sig_ct_size;
    size_t nist_bytes;
    double sigma;
    double sigma_min;
    uint64_t sqnorm_bound;
    unsigned max_fg_bits;
} falcon_params;

/*
 * Pre-expanded secret key (f, g, F, G, normalized ffLDL tree).
 * Wipe with falcon_memzero when finished.
 */
typedef struct {
    unsigned logn;
    int8_t f[1024];
    int8_t g[1024];
    int8_t F[1024];
    int8_t G[1024];
    double tree[11264];
} falcon_expanded_sk;

int falcon_get_params(unsigned logn, falcon_params *out);
int falcon_keygen(unsigned logn,
                  uint8_t *pk, size_t pk_len,
                  uint8_t *sk, size_t sk_len,
                  const uint8_t *seed, size_t seed_len,
                  void *scratch, size_t sc_len);
int falcon_pk_from_sk(uint8_t *pk, size_t pk_len,
                      const uint8_t *sk, size_t sk_len,
                      void *scratch, size_t sc_len);
int falcon_expand_sk(falcon_expanded_sk *esk,
                     const uint8_t *sk, size_t sk_len,
                     void *scratch, size_t sc_len);
int falcon_sign(uint8_t *sig, size_t *sig_len,
                const uint8_t *msg, size_t msg_len,
                const uint8_t *sk, size_t sk_len,
                const uint8_t *seed, size_t seed_len,
                void *scratch, size_t sc_len);
int falcon_sign_expanded_api(uint8_t *sig, size_t *sig_len,
                             const uint8_t *msg, size_t msg_len,
                             const falcon_expanded_sk *esk,
                             const uint8_t *seed, size_t seed_len,
                             void *scratch, size_t sc_len);
int falcon_verify(const uint8_t *sig, size_t sig_len,
                  const uint8_t *msg, size_t msg_len,
                  const uint8_t *pk, size_t pk_len,
                  void *scratch, size_t sc_len);
int falcon_nist_sign(uint8_t *sm, size_t *sm_len,
                     const uint8_t *msg, size_t msg_len,
                     const uint8_t *sk, size_t sk_len,
                     const uint8_t *seed, size_t seed_len,
                     void *scratch, size_t sc_len);
int falcon_nist_open(uint8_t *msg, size_t *msg_len,
                     const uint8_t *sm, size_t sm_len,
                     const uint8_t *pk, size_t pk_len,
                     void *scratch, size_t sc_len);

#ifdef __cplusplus
}
#endif

#endif /* FALCON_H */
