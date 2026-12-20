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

#define FALCON_QR(a, b, c, d) do { \
    a += b; d = rotl32(d ^ a, 16u); \
    c += d; b = rotl32(b ^ c, 12u); \
    a += b; d = rotl32(d ^ a, 8u);  \
    c += d; b = rotl32(b ^ c, 7u);  \
} while (0)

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
    uint32_t s0 = p->s[0], s1 = p->s[1], s2 = p->s[2], s3 = p->s[3];
    uint32_t s4 = p->s[4], s5 = p->s[5], s6 = p->s[6], s7 = p->s[7];
    uint32_t s8 = p->s[8], s9 = p->s[9], s10 = p->s[10], s11 = p->s[11];
    size_t u;

    /*
     * Produce 8 consecutive ChaCha20 blocks interleaved word-by-word
     * (matching refs/falcon.py/rng.py and the AVX2 8-way layout in rng.c).
     * Scalar register state avoids stack copies inside the 10-round loop.
     */
    for (u = 0u; u < 8u; u++) {
        uint32_t x0 = CHACHA_CW[0], x1 = CHACHA_CW[1], x2 = CHACHA_CW[2], x3 = CHACHA_CW[3];
        uint32_t x4 = s0, x5 = s1, x6 = s2, x7 = s3;
        uint32_t x8 = s4, x9 = s5, x10 = s6, x11 = s7;
        uint32_t x12 = s8, x13 = s9;
        uint32_t i14 = s10 ^ (uint32_t)cc;
        uint32_t i15 = s11 ^ (uint32_t)(cc >> 32u);
        uint32_t x14 = i14, x15 = i15;
        unsigned round;

        for (round = 0u; round < 10u; round++) {
            FALCON_QR(x0, x4, x8,  x12);
            FALCON_QR(x1, x5, x9,  x13);
            FALCON_QR(x2, x6, x10, x14);
            FALCON_QR(x3, x7, x11, x15);
            FALCON_QR(x0, x5, x10, x15);
            FALCON_QR(x1, x6, x11, x12);
            FALCON_QR(x2, x7, x8,  x13);
            FALCON_QR(x3, x4, x9,  x14);
        }

        falcon_store32_le(p->buf + (u << 2u) + (0u  << 5u), x0  + CHACHA_CW[0]);
        falcon_store32_le(p->buf + (u << 2u) + (1u  << 5u), x1  + CHACHA_CW[1]);
        falcon_store32_le(p->buf + (u << 2u) + (2u  << 5u), x2  + CHACHA_CW[2]);
        falcon_store32_le(p->buf + (u << 2u) + (3u  << 5u), x3  + CHACHA_CW[3]);
        falcon_store32_le(p->buf + (u << 2u) + (4u  << 5u), x4  + s0);
        falcon_store32_le(p->buf + (u << 2u) + (5u  << 5u), x5  + s1);
        falcon_store32_le(p->buf + (u << 2u) + (6u  << 5u), x6  + s2);
        falcon_store32_le(p->buf + (u << 2u) + (7u  << 5u), x7  + s3);
        falcon_store32_le(p->buf + (u << 2u) + (8u  << 5u), x8  + s4);
        falcon_store32_le(p->buf + (u << 2u) + (9u  << 5u), x9  + s5);
        falcon_store32_le(p->buf + (u << 2u) + (10u << 5u), x10 + s6);
        falcon_store32_le(p->buf + (u << 2u) + (11u << 5u), x11 + s7);
        falcon_store32_le(p->buf + (u << 2u) + (12u << 5u), x12 + s8);
        falcon_store32_le(p->buf + (u << 2u) + (13u << 5u), x13 + s9);
        falcon_store32_le(p->buf + (u << 2u) + (14u << 5u), x14 + i14);
        falcon_store32_le(p->buf + (u << 2u) + (15u << 5u), x15 + i15);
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
