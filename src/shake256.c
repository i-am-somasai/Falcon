#include "falcon_internal.h"

#define SHAKE256_RATE 136u

static inline uint64_t rotl64(uint64_t x, unsigned n)
{
    return (x << n) | (x >> (64u - n));
}

void falcon_memzero(void *ptr, size_t len)
{
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len > 0u) {
        *p++ = 0u;
        len--;
    }
}

/*
 * Keccak-f[1600] round constants (FIPS 202, Section 3.2.5, Table 2).
 */
static const uint64_t KECCAK_RC[24] = {
    0x0000000000000001ULL, 0x0000000000008082ULL,
    0x800000000000808AULL, 0x8000000080008000ULL,
    0x000000000000808BULL, 0x0000000080000001ULL,
    0x8000000080008081ULL, 0x8000000000008009ULL,
    0x000000000000008AULL, 0x0000000000000088ULL,
    0x0000000080008009ULL, 0x000000008000000AULL,
    0x000000008000808BULL, 0x800000000000008BULL,
    0x8000000000008089ULL, 0x8000000000008003ULL,
    0x8000000000008002ULL, 0x8000000000000080ULL,
    0x000000000000800AULL, 0x800000008000000AULL,
    0x8000000080008081ULL, 0x8000000000008080ULL,
    0x0000000080000001ULL, 0x8000000080008008ULL
};

/*
 * Rho rotation offsets for lane indices 1..24 in pi-permutation order
 * (FIPS 202, Section 3.2.2, Table 2).
 */
static const unsigned KECCAK_ROTC[24] = {
    1u,  3u,  6u,  10u, 15u, 21u, 28u, 36u,
    45u, 55u, 2u,  14u, 27u, 41u, 56u, 8u,
    25u, 43u, 62u, 18u, 39u, 61u, 20u, 44u
};

/*
 * Pi lane destination indices (FIPS 202, Section 3.2.3).
 */
static const unsigned KECCAK_PILN[24] = {
    10u, 7u,  11u, 17u, 18u, 3u,  5u,  16u,
    8u,  21u, 24u, 4u,  15u, 23u, 19u, 13u,
    12u, 2u,  20u, 14u, 22u, 9u,  6u,  1u
};

void falcon_keccak_f1600(uint64_t state[25])
{
    uint64_t bc[5];
    unsigned round, i, j;

    for (round = 0u; round < 24u; round++) {
        /* Theta */
        for (i = 0u; i < 5u; i++) {
            bc[i] = state[i] ^ state[i + 5u] ^ state[i + 10u]
                ^ state[i + 15u] ^ state[i + 20u];
        }
        for (i = 0u; i < 5u; i++) {
            uint64_t t = bc[(i + 4u) % 5u] ^ rotl64(bc[(i + 1u) % 5u], 1u);
            for (j = 0u; j < 25u; j += 5u) {
                state[j + i] ^= t;
            }
        }

        /* Rho and Pi */
        {
            uint64_t t = state[1];
            for (i = 0u; i < 24u; i++) {
                unsigned dst = KECCAK_PILN[i];
                uint64_t tmp = state[dst];
                state[dst] = rotl64(t, KECCAK_ROTC[i]);
                t = tmp;
            }
        }

        /* Chi */
        for (j = 0u; j < 25u; j += 5u) {
            for (i = 0u; i < 5u; i++) {
                bc[i] = state[j + i];
            }
            for (i = 0u; i < 5u; i++) {
                state[j + i] ^= (~bc[(i + 1u) % 5u]) & bc[(i + 2u) % 5u];
            }
        }

        /* Iota */
        state[0] ^= KECCAK_RC[round];
    }
}

static void absorb_block(falcon_shake256_ctx *ctx)
{
    size_t i;
    for (i = 0u; i < SHAKE256_RATE / 8u; i++) {
        ctx->state[i] ^= falcon_load64_le(ctx->buf + (i * 8u));
    }
    falcon_keccak_f1600(ctx->state);
}

static void squeeze_block(falcon_shake256_ctx *ctx)
{
    size_t i;
    for (i = 0u; i < SHAKE256_RATE / 8u; i++) {
        falcon_store64_le(ctx->buf + (i * 8u), ctx->state[i]);
    }
}

void falcon_shake256_init(falcon_shake256_ctx *ctx)
{
    falcon_memzero(ctx, sizeof(*ctx));
}

void falcon_shake256_inject(falcon_shake256_ctx *ctx, const uint8_t *in, size_t len)
{
    while (len > 0u) {
        size_t take = SHAKE256_RATE - ctx->pos;
        if (take > len) {
            take = len;
        }
        memcpy(ctx->buf + ctx->pos, in, take);
        ctx->pos += take;
        in += take;
        len -= take;
        if (ctx->pos == SHAKE256_RATE) {
            absorb_block(ctx);
            ctx->pos = 0u;
        }
    }
}

void falcon_shake256_flip(falcon_shake256_ctx *ctx)
{
    if (ctx->finalized) {
        return;
    }
    /* SHAKE-256 domain separation suffix 0x1F and pad10*1 final bit 0x80 */
    memset(ctx->buf + ctx->pos, 0, SHAKE256_RATE - ctx->pos);
    ctx->buf[ctx->pos] = 0x1Fu;
    ctx->buf[SHAKE256_RATE - 1u] |= 0x80u;
    absorb_block(ctx);
    squeeze_block(ctx);
    ctx->pos = 0u;
    ctx->finalized = 1;
}

void falcon_shake256_extract(falcon_shake256_ctx *ctx, uint8_t *out, size_t len)
{
    while (len > 0u) {
        size_t take = SHAKE256_RATE - ctx->pos;
        if (take > len) {
            take = len;
        }
        memcpy(out, ctx->buf + ctx->pos, take);
        ctx->pos += take;
        out += take;
        len -= take;
        if (ctx->pos == SHAKE256_RATE && len > 0u) {
            falcon_keccak_f1600(ctx->state);
            squeeze_block(ctx);
            ctx->pos = 0u;
        }
    }
}

void falcon_shake256_oneshot(uint8_t *out, size_t outlen, const uint8_t *in, size_t inlen)
{
    falcon_shake256_ctx ctx;
    falcon_shake256_init(&ctx);
    if (inlen > 0u) {
        falcon_shake256_inject(&ctx, in, inlen);
    }
    falcon_shake256_flip(&ctx);
    falcon_shake256_extract(&ctx, out, outlen);
    falcon_shake256_wipe(&ctx);
}

void falcon_shake256_wipe(falcon_shake256_ctx *ctx)
{
    falcon_memzero(ctx, sizeof(*ctx));
}
