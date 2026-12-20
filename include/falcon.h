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

#define FALCON_512_LOGN        9u
#define FALCON_512_N           512u
#define FALCON_512_PK_SIZE     897u
#define FALCON_512_SK_SIZE     1281u
#define FALCON_512_SIG_SIZE    666u

#define FALCON_1024_LOGN       10u
#define FALCON_1024_N          1024u
#define FALCON_1024_PK_SIZE    1793u
#define FALCON_1024_SK_SIZE    2305u
#define FALCON_1024_SIG_SIZE   1280u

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

#ifdef __cplusplus
}
#endif

#endif /* FALCON_H */
