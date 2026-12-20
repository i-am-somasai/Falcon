#include "falcon_internal.h"

/*
 * ChaCha20 constants ("expand 32-byte k", RFC 8439 / refs/falcon.py/rng.py).
 */
static const uint32_t CHACHA_CW[4] = {
    0x61707865u, 0x3320646Eu, 0x79622D32u, 0x6B206574u
};

static inline uint32_t rotl32(uint32_t x, unsigned n)
{
    return (x << n) | (x >> (32u - n));
}

static void quarter_round(uint32_t st[16], unsigned a, unsigned b, unsigned c, unsigned d)
{
    st[a] += st[b];
    st[d] = rotl32(st[d] ^ st[a], 16u);
    st[c] += st[d];
    st[b] = rotl32(st[b] ^ st[c], 12u);
    st[a] += st[b];
    st[d] = rotl32(st[d] ^ st[a], 8u);
    st[c] += st[d];
    st[b] = rotl32(st[b] ^ st[c], 7u);
}

void falcon_prng_seed(falcon_prng *p, falcon_shake256_ctx *src)
{
    uint8_t raw[56];
    size_t i;

    falcon_shake256_extract(src, raw, sizeof(raw));
    for (i = 0u; i < 12u; i++) {
        p->s[i] = falcon_load32_le(raw + (i * 4u));
    }
    p->ctr = falcon_load64_le(raw + 48u);
    falcon_memzero(raw, sizeof(raw));
    falcon_prng_refill(p);
}

void falcon_prng_refill(falcon_prng *p)
{
    uint64_t cc = p->ctr;
    size_t u, v;

    /*
     * Produce 8 consecutive ChaCha20 blocks interleaved word-by-word
     * (matching refs/falcon.py/rng.py and the AVX2 8-way layout in rng.c).
     */
    for (u = 0u; u < 8u; u++) {
        uint32_t init[16];
        uint32_t st[16];
        unsigned round;

        for (v = 0u; v < 4u; v++) {
            init[v] = CHACHA_CW[v];
        }
        for (v = 0u; v < 10u; v++) {
            init[4u + v] = p->s[v];
        }
        init[14] = p->s[10] ^ (uint32_t)cc;
        init[15] = p->s[11] ^ (uint32_t)(cc >> 32u);
        memcpy(st, init, sizeof(st));

        for (round = 0u; round < 10u; round++) {
            quarter_round(st, 0u, 4u, 8u, 12u);
            quarter_round(st, 1u, 5u, 9u, 13u);
            quarter_round(st, 2u, 6u, 10u, 14u);
            quarter_round(st, 3u, 7u, 11u, 15u);
            quarter_round(st, 0u, 5u, 10u, 15u);
            quarter_round(st, 1u, 6u, 11u, 12u);
            quarter_round(st, 2u, 7u, 8u, 13u);
            quarter_round(st, 3u, 4u, 9u, 14u);
        }

        for (v = 0u; v < 16u; v++) {
            falcon_store32_le(p->buf + (u << 2u) + (v << 5u), st[v] + init[v]);
        }
        cc++;
    }

    p->ctr = cc;
    p->ptr = 0u;
}

void falcon_prng_get_bytes(falcon_prng *p, uint8_t *dst, size_t len)
{
    while (len > 0u) {
        size_t avail = sizeof(p->buf) - p->ptr;
        if (avail > len) {
            avail = len;
        }
        memcpy(dst, p->buf + p->ptr, avail);
        dst += avail;
        len -= avail;
        p->ptr += avail;
        if (p->ptr == sizeof(p->buf)) {
            falcon_prng_refill(p);
        }
    }
}

uint8_t falcon_prng_get_u8(falcon_prng *p)
{
    uint8_t v = p->buf[p->ptr++];
    if (p->ptr == sizeof(p->buf)) {
        falcon_prng_refill(p);
    }
    return v;
}

uint64_t falcon_prng_get_u64(falcon_prng *p)
{
    size_t u = p->ptr;
    /*
     * Matches refs/falcon-impl/inner.h: refill when fewer than 9 bytes
     * remain so a subsequent get_u8 always stays in-buffer cleanly.
     */
    if (u >= sizeof(p->buf) - 9u) {
        falcon_prng_refill(p);
        u = 0u;
    }
    p->ptr = u + 8u;
    return falcon_load64_le(p->buf + u);
}

void falcon_prng_wipe(falcon_prng *p)
{
    falcon_memzero(p, sizeof(*p));
}
