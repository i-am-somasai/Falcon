#include "falcon_internal.h"

/*
 * Pure portable C99 AES-256 and NIST SP 800-90A CTR_DRBG matching
 * refs/falcon-round3/KAT/generator/katrng.c. Used strictly for KATs.
 */

/* FIPS 197 Section 5.1.1 forward S-box */
static const uint8_t AES_SBOX[256] = {
    0x63, 0x7C, 0x77, 0x7B, 0xF2, 0x6B, 0x6F, 0xC5, 0x30, 0x01, 0x67, 0x2B, 0xFE, 0xD7, 0xAB, 0x76,
    0xCA, 0x82, 0xC9, 0x7D, 0xFA, 0x59, 0x47, 0xF0, 0xAD, 0xD4, 0xA2, 0xAF, 0x9C, 0xA4, 0x72, 0xC0,
    0xB7, 0xFD, 0x93, 0x26, 0x36, 0x3F, 0xF7, 0xCC, 0x34, 0xA5, 0xE5, 0xF1, 0x71, 0xD8, 0x31, 0x15,
    0x04, 0xC7, 0x23, 0xC3, 0x18, 0x96, 0x05, 0x9A, 0x07, 0x12, 0x80, 0xE2, 0xEB, 0x27, 0xB2, 0x75,
    0x09, 0x83, 0x2C, 0x1A, 0x1B, 0x6E, 0x5A, 0xA0, 0x52, 0x3B, 0xD6, 0xB3, 0x29, 0xE3, 0x2F, 0x84,
    0x53, 0xD1, 0x00, 0xED, 0x20, 0xFC, 0xB1, 0x5B, 0x6A, 0xCB, 0xBE, 0x39, 0x4A, 0x4C, 0x58, 0xCF,
    0xD0, 0xEF, 0xAA, 0xFB, 0x43, 0x4D, 0x33, 0x85, 0x45, 0xF9, 0x02, 0x7F, 0x50, 0x3C, 0x9F, 0xA8,
    0x51, 0xA3, 0x40, 0x8F, 0x92, 0x9D, 0x38, 0xF5, 0xBC, 0xB6, 0xDA, 0x21, 0x10, 0xFF, 0xF3, 0xD2,
    0xCD, 0x0C, 0x13, 0xEC, 0x5F, 0x97, 0x44, 0x17, 0xC4, 0xA7, 0x7E, 0x3D, 0x64, 0x5D, 0x19, 0x73,
    0x60, 0x81, 0x4F, 0xDC, 0x22, 0x2A, 0x90, 0x88, 0x46, 0xEE, 0xB8, 0x14, 0xDE, 0x5E, 0x0B, 0xDB,
    0xE0, 0x32, 0x3A, 0x0A, 0x49, 0x06, 0x24, 0x5C, 0xC2, 0xD3, 0xAC, 0x62, 0x91, 0x95, 0xE4, 0x79,
    0xE7, 0xC8, 0x37, 0x6D, 0x8D, 0xD5, 0x4E, 0xA9, 0x6C, 0x56, 0xF4, 0xEA, 0x65, 0x7A, 0xAE, 0x08,
    0xBA, 0x78, 0x25, 0x2E, 0x1C, 0xA6, 0xB4, 0xC6, 0xE8, 0xDD, 0x74, 0x1F, 0x4B, 0xBD, 0x8B, 0x8A,
    0x70, 0x3E, 0xB5, 0x66, 0x48, 0x03, 0xF6, 0x0E, 0x61, 0x35, 0x57, 0xB9, 0x86, 0xC1, 0x1D, 0x9E,
    0xE1, 0xF8, 0x98, 0x11, 0x69, 0xD9, 0x8E, 0x94, 0x9B, 0x1E, 0x87, 0xE9, 0xCE, 0x55, 0x28, 0xDF,
    0x8C, 0xA1, 0x89, 0x0D, 0xBF, 0xE6, 0x42, 0x68, 0x41, 0x99, 0x2D, 0x0F, 0xB0, 0x54, 0xBB, 0x16
};

static const uint8_t AES_RCON[7] = {
    0x01u, 0x02u, 0x04u, 0x08u, 0x10u, 0x20u, 0x40u
};

static uint32_t sub_word(uint32_t w)
{
    return ((uint32_t)AES_SBOX[(w >> 24u) & 0xFFu] << 24u)
        | ((uint32_t)AES_SBOX[(w >> 16u) & 0xFFu] << 16u)
        | ((uint32_t)AES_SBOX[(w >> 8u) & 0xFFu] << 8u)
        | (uint32_t)AES_SBOX[w & 0xFFu];
}

static uint8_t xtime(uint8_t x)
{
    return (uint8_t)((x << 1u) ^ (((x >> 7u) & 1u) * 0x1Bu));
}

static void aes256_expand_key(const uint8_t key[32], uint32_t rk[60])
{
    unsigned i;
    for (i = 0u; i < 8u; i++) {
        rk[i] = falcon_load32_be(key + (i * 4u));
    }
    for (i = 8u; i < 60u; i++) {
        uint32_t t = rk[i - 1u];
        if ((i % 8u) == 0u) {
            t = (t << 8u) | (t >> 24u);
            t = sub_word(t) ^ ((uint32_t)AES_RCON[(i / 8u) - 1u] << 24u);
        } else if ((i % 8u) == 4u) {
            t = sub_word(t);
        }
        rk[i] = rk[i - 8u] ^ t;
    }
}

static void add_round_key(uint8_t st[16], const uint32_t rk[4])
{
    unsigned i;
    for (i = 0u; i < 4u; i++) {
        uint32_t w = rk[i];
        st[i * 4u + 0u] ^= (uint8_t)(w >> 24u);
        st[i * 4u + 1u] ^= (uint8_t)(w >> 16u);
        st[i * 4u + 2u] ^= (uint8_t)(w >> 8u);
        st[i * 4u + 3u] ^= (uint8_t)w;
    }
}

static void shift_rows(uint8_t st[16])
{
    uint8_t t;
    /* Row 1: rotate left by 1 */
    t = st[1];
    st[1] = st[5];
    st[5] = st[9];
    st[9] = st[13];
    st[13] = t;
    /* Row 2: rotate left by 2 */
    t = st[2];
    st[2] = st[10];
    st[10] = t;
    t = st[6];
    st[6] = st[14];
    st[14] = t;
    /* Row 3: rotate left by 3 */
    t = st[15];
    st[15] = st[11];
    st[11] = st[7];
    st[7] = st[3];
    st[3] = t;
}

static void mix_columns(uint8_t st[16])
{
    unsigned c;
    for (c = 0u; c < 4u; c++) {
        uint8_t *col = st + (c * 4u);
        uint8_t a0 = col[0];
        uint8_t a1 = col[1];
        uint8_t a2 = col[2];
        uint8_t a3 = col[3];
        uint8_t t = (uint8_t)(a0 ^ a1 ^ a2 ^ a3);
        col[0] ^= (uint8_t)(t ^ xtime((uint8_t)(a0 ^ a1)));
        col[1] ^= (uint8_t)(t ^ xtime((uint8_t)(a1 ^ a2)));
        col[2] ^= (uint8_t)(t ^ xtime((uint8_t)(a2 ^ a3)));
        col[3] ^= (uint8_t)(t ^ xtime((uint8_t)(a3 ^ a0)));
    }
}

void falcon_aes256_block_encrypt(const uint8_t key[32], const uint8_t in[16], uint8_t out[16])
{
    uint32_t rk[60];
    uint8_t st[16];
    unsigned round, i;

    aes256_expand_key(key, rk);
    memcpy(st, in, 16u);
    add_round_key(st, rk);

    for (round = 1u; round <= 14u; round++) {
        for (i = 0u; i < 16u; i++) {
            st[i] = AES_SBOX[st[i]];
        }
        shift_rows(st);
        if (round < 14u) {
            mix_columns(st);
        }
        add_round_key(st, rk + (round * 4u));
    }

    memcpy(out, st, 16u);
    falcon_memzero(rk, sizeof(rk));
    falcon_memzero(st, sizeof(st));
}

static void inc_v_be(uint8_t v[16])
{
    int j;
    for (j = 15; j >= 0; j--) {
        if (v[j] == 0xFFu) {
            v[j] = 0x00u;
        } else {
            v[j]++;
            break;
        }
    }
}

void falcon_drbg_update(falcon_ctr_drbg *ctx, const uint8_t *provided_data)
{
    uint8_t temp[48];
    unsigned i;

    for (i = 0u; i < 3u; i++) {
        inc_v_be(ctx->v);
        falcon_aes256_block_encrypt(ctx->key, ctx->v, temp + (i * 16u));
    }
    if (provided_data != NULL) {
        for (i = 0u; i < 48u; i++) {
            temp[i] ^= provided_data[i];
        }
    }
    memcpy(ctx->key, temp, 32u);
    memcpy(ctx->v, temp + 32u, 16u);
    falcon_memzero(temp, sizeof(temp));
}

void falcon_drbg_init(falcon_ctr_drbg *ctx, const uint8_t entropy[48], const uint8_t *pers)
{
    uint8_t seed_material[48];

    memcpy(seed_material, entropy, 48u);
    if (pers != NULL) {
        unsigned i;
        for (i = 0u; i < 48u; i++) {
            seed_material[i] ^= pers[i];
        }
    }
    memset(ctx->key, 0, 32u);
    memset(ctx->v, 0, 16u);
    falcon_drbg_update(ctx, seed_material);
    ctx->reseed_counter = 1u;
    falcon_memzero(seed_material, sizeof(seed_material));
}

int falcon_drbg_generate(falcon_ctr_drbg *ctx, uint8_t *out, size_t outlen)
{
    uint8_t block[16];
    size_t off = 0u;

    while (outlen > 0u) {
        inc_v_be(ctx->v);
        falcon_aes256_block_encrypt(ctx->key, ctx->v, block);
        if (outlen > 15u) {
            memcpy(out + off, block, 16u);
            off += 16u;
            outlen -= 16u;
        } else {
            memcpy(out + off, block, outlen);
            outlen = 0u;
        }
    }
    falcon_drbg_update(ctx, NULL);
    ctx->reseed_counter++;
    falcon_memzero(block, sizeof(block));
    return FALCON_OK;
}
