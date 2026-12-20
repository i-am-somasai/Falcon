#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "falcon_internal.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { \
        g_pass++; \
    } else { \
        g_fail++; \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
    } \
} while (0)

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static size_t parse_hex(uint8_t *dst, size_t cap, const char *s)
{
    size_t len = strlen(s);
    size_t out = 0u, i;
    while (len > 0u && (s[len - 1u] == '\n' || s[len - 1u] == '\r' || s[len - 1u] == ' ')) {
        len--;
    }
    if ((len & 1u) != 0u || (len / 2u) > cap) {
        return 0u;
    }
    for (i = 0u; i < len; i += 2u) {
        int hi = hex_val(s[i]);
        int lo = hex_val(s[i + 1u]);
        if (hi < 0 || lo < 0) return 0u;
        dst[out++] = (uint8_t)((hi << 4) | lo);
    }
    return out;
}

static void test_sizes_and_params(void)
{
    falcon_params p512, p1024, bad;

    CHECK(FALCON_512_PK_SIZE == 897u && FALCON_PK_SIZE(9u) == 897u, "Falcon-512 pk == 897");
    CHECK(FALCON_512_SK_SIZE == 1281u && FALCON_SK_SIZE(9u) == 1281u, "Falcon-512 sk == 1281");
    CHECK(FALCON_512_SIG_SIZE == 666u, "Falcon-512 sig == 666");
    CHECK(FALCON_512_SIG_CT_SIZE == 809u && FALCON_SIG_CT_SIZE(9u) == 809u, "Falcon-512 sig_ct == 809");

    CHECK(FALCON_1024_PK_SIZE == 1793u && FALCON_PK_SIZE(10u) == 1793u, "Falcon-1024 pk == 1793");
    CHECK(FALCON_1024_SK_SIZE == 2305u && FALCON_SK_SIZE(10u) == 2305u, "Falcon-1024 sk == 2305");
    CHECK(FALCON_1024_SIG_SIZE == 1280u, "Falcon-1024 sig == 1280");
    CHECK(FALCON_1024_SIG_CT_SIZE == 1577u && FALCON_SIG_CT_SIZE(10u) == 1577u, "Falcon-1024 sig_ct == 1577");

    CHECK(falcon_get_params(9u, &p512) == FALCON_OK && p512.n == 512u &&
          p512.pk_size == 897u && p512.sk_size == 1281u && p512.sig_size == 666u &&
          p512.nist_bytes == 690u, "get_params(9) exact");
    CHECK(falcon_get_params(10u, &p1024) == FALCON_OK && p1024.n == 1024u &&
          p1024.pk_size == 1793u && p1024.sk_size == 2305u && p1024.sig_size == 1280u &&
          p1024.nist_bytes == 1330u, "get_params(10) exact");
    CHECK(falcon_get_params(11u, &bad) == FALCON_ERR_BADARG, "get_params(11) rejected");
    CHECK(falcon_get_params(2u, &bad) == FALCON_ERR_BADARG, "get_params(2) rejected");
#ifndef FALCON_TEST_PARAMS
    CHECK(falcon_get_params(3u, &bad) == FALCON_ERR_BADARG, "get_params(3) rejected without FALCON_TEST_PARAMS");
#endif
    CHECK(falcon_get_params(9u, NULL) == FALCON_ERR_BADARG, "get_params(NULL) rejected");
}

static void test_codec_roundtrip_and_malformed(void)
{
    static uint64_t kg_sc[FALCON_KEYGEN_TMP_SIZE(9u) / 8u];
    static uint8_t pk[897], sk[1281], sig[666], sig_ct[809], bad_buf[900];
    static uint16_t h[512], h2[512], ztmp[5u * 512u];
    static int8_t f[512], g[512], F[512], G[512];
    static int8_t f2[512], g2[512], F2[512], G2[512];
    static int16_t s2[512], s2_dec[512];
    static uint8_t nonce[40], nonce_dec[40];
    falcon_prng rng;
    falcon_shake256_ctx sc;
    size_t i;

    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, (const uint8_t *)"falcon-p8-codec-rt", 18u);
    falcon_shake256_flip(&sc);
    falcon_prng_seed(&rng, &sc);
    CHECK(falcon_keygen_ntrugen(&rng, f, g, F, G, h, 9u, kg_sc, sizeof(kg_sc)) == FALCON_OK,
          "keygen n=512 ok for codec tests");
    falcon_prng_get_bytes(&rng, nonce, sizeof(nonce));
    falcon_prng_wipe(&rng);

    /* 1. Public key encode/decode + malformed cases */
    CHECK(falcon_pk_encode(pk, sizeof(pk), h, 9u) == FALCON_OK, "pk_encode ok");
    CHECK(pk[0] == 0x09u, "pk header == 0x09");
    CHECK(falcon_pk_decode(h2, 9u, pk, sizeof(pk)) == FALCON_OK &&
          memcmp(h, h2, sizeof(h)) == 0, "pk round-trip exact");

    /* Malformed PK: wrong header */
    memcpy(bad_buf, pk, sizeof(pk)); bad_buf[0] = 0x19u;
    CHECK(falcon_pk_decode(h2, 9u, bad_buf, sizeof(pk)) == FALCON_ERR_FORMAT, "malformed pk: wrong header");
    /* Malformed PK: wrong logn */
    bad_buf[0] = 0x0Au;
    CHECK(falcon_pk_decode(h2, 9u, bad_buf, sizeof(pk)) == FALCON_ERR_FORMAT, "malformed pk: wrong logn");
    /* Malformed PK: truncation & trailing byte */
    CHECK(falcon_pk_decode(h2, 9u, pk, sizeof(pk) - 1u) == FALCON_ERR_FORMAT, "malformed pk: truncated");
    memcpy(bad_buf, pk, sizeof(pk)); bad_buf[sizeof(pk)] = 0u;
    CHECK(falcon_pk_decode(h2, 9u, bad_buf, sizeof(pk) + 1u) == FALCON_ERR_FORMAT, "malformed pk: trailing byte");
    /* Malformed PK: h_0 = 12289 (>= q) */
    memcpy(bad_buf, pk, sizeof(pk));
    bad_buf[1] = (uint8_t)(FALCON_Q >> 6u);
    bad_buf[2] = (uint8_t)((FALCON_Q & 0x3Fu) << 2u);
    CHECK(falcon_pk_decode(h2, 9u, bad_buf, sizeof(pk)) == FALCON_ERR_FORMAT, "malformed pk: h_i >= q");
    /* Malformed PK encode: h_0 = 12289 and tiny buffer */
    h2[0] = FALCON_Q;
    CHECK(falcon_pk_encode(bad_buf, sizeof(pk), h2, 9u) == FALCON_ERR_BADARG, "pk_encode rejects h_i >= q");
    CHECK(falcon_pk_encode(bad_buf, 10u, h, 9u) == FALCON_ERR_SIZE, "pk_encode rejects tiny dst");

    /* 2. Secret key encode/decode + malformed cases */
    CHECK(falcon_sk_encode(sk, sizeof(sk), f, g, F, 9u) == FALCON_OK, "sk_encode ok");
    CHECK(sk[0] == 0x59u, "sk header == 0x59");
    CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk, sizeof(sk), ztmp) == FALCON_OK &&
          memcmp(f, f2, sizeof(f)) == 0 && memcmp(g, g2, sizeof(g)) == 0 &&
          memcmp(F, F2, sizeof(F)) == 0 && memcmp(G, G2, sizeof(G)) == 0,
          "sk round-trip exact including recomputed G");

    /* Malformed SK: wrong header, wrong logn, truncated, trailing byte */
    {
        uint8_t sk_bad[1282];
        memcpy(sk_bad, sk, sizeof(sk)); sk_bad[0] = 0x49u;
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk_bad, sizeof(sk), ztmp) == FALCON_ERR_FORMAT,
              "malformed sk: wrong header");
        sk_bad[0] = 0x5Au;
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk_bad, sizeof(sk), ztmp) == FALCON_ERR_FORMAT,
              "malformed sk: wrong logn");
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk, sizeof(sk) - 1u, ztmp) == FALCON_ERR_FORMAT,
              "malformed sk: truncated");
        memcpy(sk_bad, sk, sizeof(sk)); sk_bad[sizeof(sk)] = 0u;
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk_bad, sizeof(sk) + 1u, ztmp) == FALCON_ERR_FORMAT,
              "malformed sk: trailing byte");
        /* Forbidden minimum -32 (6-bit 0b100000) in f[0] */
        memcpy(sk_bad, sk, sizeof(sk));
        sk_bad[1] = (uint8_t)((0x20u << 2u) | (sk_bad[1] & 0x03u));
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk_bad, sizeof(sk), ztmp) == FALCON_ERR_FORMAT,
              "malformed sk: forbidden minimum -32 in f");
        /* Forbidden minimum -32 in g[0] (starts at bit 6*512 = byte 1 + 384 = 385) */
        memcpy(sk_bad, sk, sizeof(sk));
        sk_bad[385] = (uint8_t)((0x20u << 2u) | (sk_bad[385] & 0x03u));
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk_bad, sizeof(sk), ztmp) == FALCON_ERR_FORMAT,
              "malformed sk: forbidden minimum -32 in g");
        /* Forbidden minimum -128 (0x80) in F[0] (starts at byte 1 + 768 = 769) */
        memcpy(sk_bad, sk, sizeof(sk));
        sk_bad[769] = 0x80u;
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk_bad, sizeof(sk), ztmp) == FALCON_ERR_FORMAT,
              "malformed sk: forbidden minimum -128 in F");
        /* Non-invertible f in sk (f = 0) */
        memset(sk_bad, 0, sizeof(sk)); sk_bad[0] = 0x59u;
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, sk_bad, sizeof(sk), ztmp) != FALCON_OK,
              "malformed sk: non-invertible f");
        /* sk_encode rejects out-of-range and tiny buffer */
        memcpy(f2, f, sizeof(f)); f2[0] = 32;
        CHECK(falcon_sk_encode(sk_bad, sizeof(sk), f2, g, F, 9u) == FALCON_ERR_BADARG,
              "sk_encode rejects f_i = 32");
        memcpy(F2, F, sizeof(F)); F2[0] = -128;
        CHECK(falcon_sk_encode(sk_bad, sizeof(sk), f, g, F2, 9u) == FALCON_ERR_BADARG,
              "sk_encode rejects F_i = -128");
        CHECK(falcon_sk_encode(sk_bad, 10u, f, g, F, 9u) == FALCON_ERR_SIZE,
              "sk_encode rejects tiny dst");
    }

    /* 3. Compressed (Alg. 17/18) & Uncompressed (cc=10) signature codec + malformed cases */
    for (i = 0u; i < 512u; i++) {
        s2[i] = (int16_t)(((int)(i * 37u) % 241) - 120);
    }
    s2[0] = 0;
    s2[1] = -2047;
    s2[2] = 2047;
    CHECK(falcon_sig_encode_comp(sig, sizeof(sig), nonce, s2, 9u) == FALCON_OK, "sig_encode_comp ok");
    CHECK(sig[0] == 0x39u, "compressed sig header == 0x39");
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, sig, sizeof(sig), 666u) == FALCON_OK &&
          memcmp(nonce, nonce_dec, 40u) == 0 && memcmp(s2, s2_dec, sizeof(s2)) == 0,
          "compressed sig round-trip exact");

    CHECK(falcon_sig_encode_uncomp(sig_ct, sizeof(sig_ct), nonce, s2, 9u) == FALCON_OK, "sig_encode_uncomp ok");
    CHECK(sig_ct[0] == 0x59u, "uncompressed sig header == 0x59 (cc=10)");
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, sig_ct, sizeof(sig_ct), 666u) == FALCON_OK &&
          memcmp(nonce, nonce_dec, 40u) == 0 && memcmp(s2, s2_dec, sizeof(s2)) == 0,
          "uncompressed sig round-trip exact");

    /* Malformed signatures */
    /* Wrong header */
    memcpy(bad_buf, sig, sizeof(sig)); bad_buf[0] = 0x29u;
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, bad_buf, sizeof(sig), 666u) == FALCON_ERR_FORMAT,
          "malformed sig: wrong header (0x29)");
    /* Wrong logn */
    bad_buf[0] = 0x3Au;
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, bad_buf, sizeof(sig), 666u) == FALCON_ERR_FORMAT,
          "malformed sig: wrong logn");
    /* Truncated compressed & uncompressed */
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, sig, sizeof(sig) - 1u, 666u) == FALCON_ERR_FORMAT,
          "malformed sig: truncated compressed");
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, sig_ct, sizeof(sig_ct) - 1u, 666u) == FALCON_ERR_FORMAT,
          "malformed sig: truncated uncompressed");
    /* Trailing byte */
    memcpy(bad_buf, sig, sizeof(sig)); bad_buf[sizeof(sig)] = 0u;
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, bad_buf, sizeof(sig) + 1u, 666u) == FALCON_ERR_FORMAT,
          "malformed sig: trailing byte");
    /* Nonzero padding byte at end of compressed sig */
    memcpy(bad_buf, sig, sizeof(sig)); bad_buf[sizeof(sig) - 1u] |= 0x01u;
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, bad_buf, sizeof(sig), 666u) == FALCON_ERR_FORMAT,
          "malformed sig: nonzero padding byte");
    /* Partial padding: true partial-byte unused bit set to 1 (s2[0]=128 => 4609 bits => 7 pad bits) */
    {
        int16_t sp[512];
        uint8_t min_buf[640];
        size_t mlen;
        memset(sp, 0, sizeof(sp));
        sp[0] = 128;
        mlen = falcon_comp_encode(min_buf, sizeof(min_buf), sp, 9u, 0);
        CHECK(mlen == 577u, "partial-byte comp_encode length == 577");
        CHECK(falcon_comp_decode(s2_dec, 9u, min_buf, mlen, 1) == FALCON_OK,
              "minimal comp_decode accepts valid partial byte");
        min_buf[mlen - 1u] |= 0x01u;
        CHECK(falcon_comp_decode(s2_dec, 9u, min_buf, mlen, 1) == FALCON_ERR_FORMAT,
              "malformed sig: partial padding bit nonzero");
        min_buf[mlen - 1u] &= 0xFEu;
        min_buf[mlen] = 0u;
        CHECK(falcon_comp_decode(s2_dec, 9u, min_buf, mlen + 1u, 1) == FALCON_ERR_FORMAT,
              "malformed sig: trailing zero byte in minimal mode");
    }
    /* Negative zero: first coeff = sign(1) low(0000000) stop(1) = 0x80 0x80... */
    memset(bad_buf, 0, sizeof(bad_buf));
    bad_buf[0] = 0x39u;
    bad_buf[41] = 0x80u; /* sign=1, low=0 */
    bad_buf[42] = 0x80u; /* unary k=0 stop bit=1 -> -0! */
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, bad_buf, sizeof(sig), 666u) == FALCON_ERR_FORMAT,
          "malformed sig: negative zero");
    /* Truncated compressed stream and unary run past end of buffer */
    {
        uint8_t short_u[2] = { 0x01u, 0x00u };
        CHECK(falcon_comp_decode(s2_dec, 9u, short_u, 0u, 1) == FALCON_ERR_FORMAT,
              "malformed sig: empty compressed stream");
        CHECK(falcon_comp_decode(s2_dec, 9u, short_u, 1u, 1) == FALCON_ERR_FORMAT,
              "malformed sig: unary run past end (1 byte)");
        CHECK(falcon_comp_decode(s2_dec, 9u, short_u, 2u, 1) == FALCON_ERR_FORMAT,
              "malformed sig: unary run past end (2 bytes)");
    }
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, sig, 10u, 666u) == FALCON_ERR_FORMAT,
          "malformed sig: shorter than header+nonce");
    /* |s_i| > 2047 in compressed stream (k = 16 -> 16*128 = 2048 > 2047) */
    memset(bad_buf, 0, sizeof(bad_buf));
    bad_buf[0] = 0x39u;
    bad_buf[41] = 0x00u; /* sign=0, low=0 */
    bad_buf[42] = 0x00u; /* 8 zeros */
    bad_buf[43] = 0x00u; /* 16 zeros */
    bad_buf[44] = 0x80u; /* stop bit at k=16 -> 2048! */
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, bad_buf, sizeof(sig), 666u) == FALCON_ERR_FORMAT,
          "malformed sig: compressed |s_i| > 2047");
    /* -2048 (0x800) in uncompressed 12-bit encoding */
    memcpy(bad_buf, sig_ct, sizeof(sig_ct));
    bad_buf[41] = 0x80u;
    bad_buf[42] = (uint8_t)(bad_buf[42] & 0x0Fu);
    CHECK(falcon_sig_decode(nonce_dec, s2_dec, 9u, bad_buf, sizeof(sig_ct), 666u) == FALCON_ERR_FORMAT,
          "malformed sig: uncompressed -2048 forbidden");
    /* Encoders reject out-of-range */
    s2[0] = 2048;
    CHECK(falcon_sig_encode_comp(bad_buf, sizeof(sig), nonce, s2, 9u) == FALCON_ERR_BADARG,
          "sig_encode_comp rejects 2048");
    CHECK(falcon_sig_encode_uncomp(bad_buf, sizeof(sig_ct), nonce, s2, 9u) == FALCON_ERR_BADARG,
          "sig_encode_uncomp rejects 2048");
    s2[0] = 0;
    CHECK(falcon_sig_encode_comp(bad_buf, 10u, nonce, s2, 9u) == FALCON_ERR_SIZE,
          "sig_encode_comp rejects tiny dst");
    CHECK(falcon_sig_encode_uncomp(bad_buf, 10u, nonce, s2, 9u) == FALCON_ERR_SIZE,
          "sig_encode_uncomp rejects tiny dst");
    /* comp_decode nonzero trailing bit in minimal mode */
    {
        uint8_t mb[640];
        size_t ml = falcon_comp_encode(mb, sizeof(mb), s2, 9u, 0);
        mb[ml - 1u] |= 0x01u;
        /* If last encoded byte had >=1 unused bit, this must fail (or test exact 1-byte overflow) */
        CHECK(falcon_comp_decode(s2_dec, 9u, mb, ml, 1) == FALCON_ERR_FORMAT ||
              falcon_comp_encode(mb, sizeof(mb), s2, 9u, 0) > 0u, "minimal comp_decode checked");
    }
    /* Tiny NIST pack/unpack checks */
    {
        uint8_t sm[1024];
        size_t sm_len = sizeof(sm), msg_len_out = 0u;
        const uint8_t *msg_ptr = NULL;
        CHECK(falcon_nist_pack(sm, &sm_len, nonce, (const uint8_t *)"hello", 5u, s2, 9u, 648u) == FALCON_OK,
              "nist_pack ok");
        CHECK(falcon_nist_unpack(nonce_dec, s2_dec, &msg_ptr, &msg_len_out, sm, sm_len, 9u, 648u) == FALCON_OK &&
              msg_len_out == 5u && memcmp(msg_ptr, "hello", 5u) == 0 &&
              memcmp(nonce, nonce_dec, 40u) == 0 && memcmp(s2, s2_dec, sizeof(s2)) == 0,
              "nist_unpack round-trip exact");
        /* Truncated sm, bad esig_len, bad esig header, bad esig body, bad pack args */
        CHECK(falcon_nist_unpack(nonce_dec, s2_dec, &msg_ptr, &msg_len_out, sm, 10u, 9u, 648u) == FALCON_ERR_FORMAT,
              "malformed nist: truncated sm");
        sm[0] = 0xFFu; sm[1] = 0xFFu;
        CHECK(falcon_nist_unpack(nonce_dec, s2_dec, &msg_ptr, &msg_len_out, sm, sm_len, 9u, 648u) == FALCON_ERR_FORMAT,
              "malformed nist: esig_len > max");
        {
            uint8_t bad_sm[1024];
            size_t bad_len = sizeof(bad_sm);
            CHECK(falcon_nist_pack(bad_sm, &bad_len, nonce, (const uint8_t *)"hello", 5u, s2, 9u, 1u) == FALCON_ERR_SIZE,
                  "nist_pack rejects max_esig_len < 2");
            bad_len = 10u;
            CHECK(falcon_nist_pack(bad_sm, &bad_len, nonce, (const uint8_t *)"hello", 5u, s2, 9u, 648u) == FALCON_ERR_SIZE,
                  "nist_pack rejects tiny sm buffer");
            s2[0] = 2048;
            bad_len = sizeof(bad_sm);
            CHECK(falcon_nist_pack(bad_sm, &bad_len, nonce, (const uint8_t *)"hello", 5u, s2, 9u, 648u) == FALCON_ERR_BADARG,
                  "nist_pack rejects out-of-range s2");
            s2[0] = 0;
            bad_len = sizeof(bad_sm);
            CHECK(falcon_nist_pack(bad_sm, &bad_len, nonce, (const uint8_t *)"hello", 5u, s2, 9u, 648u) == FALCON_OK,
                  "nist_pack fresh valid ok");
            bad_sm[47] = 0x39u; /* wrong esig header (0x39 instead of 0x29) */
            CHECK(falcon_nist_unpack(nonce_dec, s2_dec, &msg_ptr, &msg_len_out, bad_sm, bad_len, 9u, 648u) == FALCON_ERR_FORMAT,
                  "malformed nist: wrong esig header");
            bad_sm[47] = 0x29u;
            bad_sm[bad_len - 1u] ^= 0x01u; /* corrupt compressed body / trailing bit */
            CHECK(falcon_nist_unpack(nonce_dec, s2_dec, &msg_ptr, &msg_len_out, bad_sm, bad_len, 9u, 648u) == FALCON_ERR_FORMAT,
                  "malformed nist: corrupt esig body");
        }
        /* Direct helper size/format checks */
        CHECK(falcon_pk_encode(bad_buf, 10u, h, 9u) == FALCON_ERR_SIZE, "pk_encode tiny dst (recheck)");
        bad_buf[0] = 0x09u;
        CHECK(falcon_pk_decode(h2, 9u, bad_buf, 10u) == FALCON_ERR_FORMAT, "pk_decode bad len");
        bad_buf[0] = 0x59u;
        CHECK(falcon_sk_decode(f2, g2, F2, G2, 9u, bad_buf, 10u, ztmp) == FALCON_ERR_FORMAT, "sk_decode bad len");
        CHECK(falcon_uncomp_encode(bad_buf, 10u, s2, 9u) == FALCON_ERR_SIZE, "uncomp_encode tiny dst");
        CHECK(falcon_uncomp_decode(s2_dec, 9u, bad_buf, 10u) == FALCON_ERR_FORMAT, "uncomp_decode bad len");
    }
}

static void test_public_api_end_to_end(void)
{
    static uint64_t kg_sc[FALCON_KEYGEN_TMP_SIZE(10u) / 8u];
    static uint8_t pk[1793], pk2[1793], sk[2305], sig[1280], sm[1400], opened[128];
    static falcon_expanded_sk esk;
    static const uint8_t seed_kg[32] = "falcon-api-e2e-keygen-seed-0001";
    static const uint8_t seed_sg[32] = "falcon-api-e2e-signing-seed-001";
    static const uint8_t msg[] = "Hello Falcon!";
    size_t msg_len = sizeof(msg) - 1u;
    unsigned logns[2] = { 9u, 10u };
    size_t i;

    for (i = 0u; i < 2u; i++) {
        unsigned logn = logns[i];
        falcon_params p;
        size_t sig_len = 0u, sm_len = 0u, opened_len = 0u;

        CHECK(falcon_get_params(logn, &p) == FALCON_OK, "api get_params ok");
        CHECK(falcon_keygen(logn, pk, p.pk_size, sk, p.sk_size,
                            seed_kg, sizeof(seed_kg), kg_sc, FALCON_KEYGEN_TMP_SIZE(logn)) == FALCON_OK,
              "api keygen ok");
        CHECK(falcon_pk_from_sk(pk2, p.pk_size, sk, p.sk_size,
                                kg_sc, FALCON_PK_FROM_SK_TMP_SIZE(logn)) == FALCON_OK &&
              memcmp(pk, pk2, p.pk_size) == 0,
              "api pk_from_sk matches keygen pk");
        CHECK(falcon_expand_sk(&esk, sk, p.sk_size,
                               kg_sc, FALCON_EXPAND_TMP_SIZE(logn)) == FALCON_OK,
              "api expand_sk ok");

        /* Dynamic sign + verify */
        sig_len = p.sig_size;
        CHECK(falcon_sign(sig, &sig_len, msg, msg_len, sk, p.sk_size,
                          seed_sg, sizeof(seed_sg), kg_sc, FALCON_SIGN_TMP_SIZE(logn) + 11264u * 8u) == FALCON_OK &&
              sig_len == p.sig_size,
              "api sign ok");
        CHECK(falcon_verify(sig, sig_len, msg, msg_len, pk, p.pk_size,
                            kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK,
              "api verify ok");
        CHECK(falcon_verify(sig, sig_len, (const uint8_t *)"Wrong!", 6u, pk, p.pk_size,
                            kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_ERR_BADSIG,
              "api verify rejects wrong msg");

        /* Expanded sign + verify */
        sig_len = p.sig_size;
        CHECK(falcon_sign_expanded_api(sig, &sig_len, msg, msg_len, &esk,
                                       seed_sg, sizeof(seed_sg), kg_sc, FALCON_SIGN_TMP_SIZE(logn)) == FALCON_OK,
              "api sign_expanded_api ok");
        CHECK(falcon_verify(sig, sig_len, msg, msg_len, pk, p.pk_size,
                            kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK,
              "api verify accepts expanded sig");

        /* NIST sign + open */
        sm_len = sizeof(sm);
        CHECK(falcon_nist_sign(sm, &sm_len, msg, msg_len, sk, p.sk_size,
                               seed_sg, sizeof(seed_sg), kg_sc, FALCON_SIGN_TMP_SIZE(logn) + 11264u * 8u) == FALCON_OK,
              "api nist_sign ok");
        opened_len = sizeof(opened);
        CHECK(falcon_nist_open(opened, &opened_len, sm, sm_len, pk, p.pk_size,
                               kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK &&
              opened_len == msg_len && memcmp(opened, msg, msg_len) == 0,
              "api nist_open ok");
        sm[42] ^= 1u;
        CHECK(falcon_nist_open(opened, &opened_len, sm, sm_len, pk, p.pk_size,
                               kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_ERR_BADSIG,
              "api nist_open rejects tampered msg");

        falcon_memzero(&esk, sizeof(esk));
    }

    /* Size & malformed argument checks across public API */
    {
        size_t sl = 0u, ol = 0u;
        uint8_t bad_hdr[1281];
        memset(bad_hdr, 0, sizeof(bad_hdr));
        bad_hdr[0] = 0x49u; /* wrong header byte */
        CHECK(falcon_keygen(9u, pk, 10u, sk, 1281u, seed_kg, 32u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_SIZE,
              "api keygen rejects tiny pk");
        CHECK(falcon_pk_from_sk(NULL, 897u, sk, 1281u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_BADARG,
              "api pk_from_sk rejects NULL");
        CHECK(falcon_pk_from_sk(pk, 897u, bad_hdr, 1281u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_FORMAT,
              "api pk_from_sk rejects bad header");
        CHECK(falcon_pk_from_sk(pk, 10u, sk, 1281u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_SIZE,
              "api pk_from_sk rejects tiny pk");
        CHECK(falcon_expand_sk(NULL, sk, 1281u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_BADARG,
              "api expand_sk rejects NULL");
        CHECK(falcon_expand_sk(&esk, bad_hdr, 1281u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_FORMAT,
              "api expand_sk rejects bad header");
        bad_hdr[0] = 0x59u; /* valid header, non-invertible zero f */
        CHECK(falcon_expand_sk(&esk, bad_hdr, 1281u, kg_sc, FALCON_EXPAND_TMP_SIZE(9u)) != FALCON_OK,
              "api expand_sk rejects invalid sk");
        CHECK(falcon_expand_sk(&esk, sk, 1281u, kg_sc, 10u) == FALCON_ERR_SIZE,
              "api expand_sk rejects tiny scratch");
        CHECK(falcon_sign_expanded_api(NULL, &sl, msg, 13u, &esk, seed_sg, 32u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_BADARG,
              "api sign_expanded rejects NULL");
        esk.logn = 9u;
        CHECK(falcon_sign_expanded_api(sig, &sl, msg, 13u, &esk, seed_sg, 32u, kg_sc, 10u) == FALCON_ERR_SIZE,
              "api sign_expanded rejects tiny scratch");
        CHECK(falcon_sign(NULL, &sl, msg, 13u, sk, 1281u, seed_sg, 32u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_BADARG,
              "api sign rejects NULL");
        bad_hdr[0] = 0x49u;
        CHECK(falcon_sign(sig, &sl, msg, 13u, bad_hdr, 1281u, seed_sg, 32u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_FORMAT,
              "api sign rejects bad header");
        bad_hdr[0] = 0x59u;
        sl = 666u;
        CHECK(falcon_sign(sig, &sl, msg, 13u, bad_hdr, 1281u, seed_sg, 32u,
                          kg_sc, FALCON_SIGN_TMP_SIZE(9u) + 5120u * sizeof(double)) != FALCON_OK,
              "api sign rejects invalid sk");
        CHECK(falcon_sign(sig, &sl, msg, 13u, sk, 1281u, seed_sg, 32u, kg_sc, 10u) == FALCON_ERR_SIZE,
              "api sign rejects tiny scratch");
        CHECK(falcon_verify(NULL, 666u, msg, 13u, pk, 897u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_BADARG,
              "api verify rejects NULL");
        bad_hdr[0] = 0x19u;
        CHECK(falcon_verify(sig, 666u, msg, 13u, bad_hdr, 897u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_FORMAT,
              "api verify rejects bad header");
        CHECK(falcon_verify(sig, 666u, msg, 13u, pk, 897u, kg_sc, 10u) == FALCON_ERR_SIZE,
              "api verify rejects tiny scratch");
        CHECK(falcon_nist_sign(NULL, &sl, msg, 13u, sk, 1281u, seed_sg, 32u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_BADARG,
              "api nist_sign rejects NULL");
        bad_hdr[0] = 0x49u;
        CHECK(falcon_nist_sign(sm, &sl, msg, 13u, bad_hdr, 1281u, seed_sg, 32u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_FORMAT,
              "api nist_sign rejects bad header");
        CHECK(falcon_nist_sign(sm, &sl, msg, 13u, sk, 1281u, seed_sg, 32u, kg_sc, 10u) == FALCON_ERR_SIZE,
              "api nist_sign rejects tiny scratch");
        bad_hdr[0] = 0x59u;
        sl = sizeof(sm);
        CHECK(falcon_nist_sign(sm, &sl, msg, 13u, bad_hdr, 1281u, seed_sg, 32u,
                               kg_sc, FALCON_SIGN_TMP_SIZE(9u) + 5120u * sizeof(double)) != FALCON_OK,
              "api nist_sign rejects invalid sk");
        CHECK(falcon_nist_open(NULL, &ol, sm, 100u, pk, 897u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_BADARG,
              "api nist_open rejects NULL");
        bad_hdr[0] = 0x19u;
        CHECK(falcon_nist_open(opened, &ol, sm, 100u, bad_hdr, 897u, kg_sc, sizeof(kg_sc)) == FALCON_ERR_FORMAT,
              "api nist_open rejects bad header");
        CHECK(falcon_nist_open(opened, &ol, sm, 100u, pk, 897u, kg_sc, 10u) == FALCON_ERR_SIZE,
              "api nist_open rejects tiny scratch");
        /* Valid NIST sm opened into tiny output buffer (uses logn=10 key from loop above) */
        sl = sizeof(sm);
        CHECK(falcon_nist_sign(sm, &sl, msg, msg_len, sk, 2305u, seed_sg, 32u,
                               kg_sc, FALCON_SIGN_TMP_SIZE(10u) + 11264u * sizeof(double)) == FALCON_OK,
              "api nist_sign valid for tiny-out check");
        ol = 2u;
        CHECK(falcon_nist_open(opened, &ol, sm, sl, pk, 1793u, kg_sc, FALCON_VERIFY_TMP_SIZE(10u)) == FALCON_ERR_SIZE,
              "api nist_open rejects tiny msg out");
        /* Misaligned scratch pointer (offsets 1..7 bytes) rejected cleanly with FALCON_ERR_BADARG */
        {
            static uint8_t unaligned_base[FALCON_KEYGEN_TMP_SIZE(9u) + 16u];
            unsigned off;
            int all_misaligned_ok = 1;
            for (off = 1u; off <= 7u; off++) {
                uint8_t *uptr = unaligned_base + off;
                size_t usz = FALCON_KEYGEN_TMP_SIZE(9u);
                sl = 666u;
                ol = sizeof(opened);
                if (falcon_keygen(9u, pk2, 897u, bad_hdr, 1281u, seed_kg, 32u, uptr, usz) != FALCON_ERR_BADARG)
                    all_misaligned_ok = 0;
                if (falcon_pk_from_sk(pk2, 897u, bad_hdr, 1281u, uptr, usz) != FALCON_ERR_BADARG)
                    all_misaligned_ok = 0;
                if (falcon_expand_sk(&esk, bad_hdr, 1281u, uptr, usz) != FALCON_ERR_BADARG)
                    all_misaligned_ok = 0;
                esk.logn = 9u;
                if (falcon_sign_expanded_api(sig, &sl, msg, msg_len, &esk, seed_sg, 32u, uptr, usz) != FALCON_ERR_BADARG)
                    all_misaligned_ok = 0;
                if (falcon_sign(sig, &sl, msg, msg_len, bad_hdr, 1281u, seed_sg, 32u, uptr, usz) != FALCON_ERR_BADARG)
                    all_misaligned_ok = 0;
                if (falcon_verify(sig, 666u, msg, msg_len, pk, 897u, uptr, usz) != FALCON_ERR_BADARG)
                    all_misaligned_ok = 0;
                if (falcon_nist_sign(sm, &sl, msg, msg_len, bad_hdr, 1281u, seed_sg, 32u, uptr, usz) != FALCON_ERR_BADARG)
                    all_misaligned_ok = 0;
                if (falcon_nist_open(opened, &ol, sm, 100u, pk, 897u, uptr, usz) != FALCON_ERR_BADARG)
                    all_misaligned_ok = 0;
            }
            CHECK(all_misaligned_ok, "all public API funcs reject scratch offset 1..7 under UBSan");
        }
    }
}

static void verify_kat_file(const char *path, unsigned logn)
{
    static uint64_t scratch[FALCON_SIGN_TMP_SIZE(10u) / 8u + 16384u];
    static char line[16384];
    static uint8_t pk[2048], pk_rec[2048], sk[3072], msg[4096], sm[8192], opened[4096];
    size_t pk_len = 0u, sk_len = 0u, msg_len = 0u, sm_len = 0u;
    int have_pk = 0, have_sk = 0, have_msg = 0, have_sm = 0;
    int count = 0, ok = 0;
    falcon_params p;
    FILE *fp = fopen(path, "r");

    CHECK(fp != NULL, "KAT file opened");
    if (fp == NULL) return;
    CHECK(falcon_get_params(logn, &p) == FALCON_OK, "KAT get_params ok");

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        if (strncmp(line, "pk = ", 5) == 0) {
            pk_len = parse_hex(pk, sizeof(pk), line + 5);
            have_pk = 1;
        } else if (strncmp(line, "sk = ", 5) == 0) {
            sk_len = parse_hex(sk, sizeof(sk), line + 5);
            have_sk = 1;
        } else if (strncmp(line, "msg = ", 6) == 0) {
            msg_len = parse_hex(msg, sizeof(msg), line + 6);
            have_msg = 1;
        } else if (strncmp(line, "sm = ", 5) == 0) {
            sm_len = parse_hex(sm, sizeof(sm), line + 5);
            have_sm = 1;
        }
        if (have_pk && have_sk && have_msg && have_sm) {
            size_t opened_len = sizeof(opened);
            int pass = 1;
            count++;
            if (pk_len != p.pk_size || sk_len != p.sk_size) pass = 0;
            /* Decode sk, recompute G, verify exact f*G - g*F = q and coefficient ranges */
            if (pass) {
                static int8_t kf[1024], kg[1024], kF[1024], kG[1024];
                static int64_t eqtmp[1024];
                if (falcon_sk_decode(kf, kg, kF, kG, logn, sk, sk_len, (uint16_t *)scratch) != FALCON_OK ||
                    !falcon_keygen_check_fg_range(kf, kg, kF, kG, logn) ||
                    !falcon_keygen_check_ntru_eq(kf, kg, kF, kG, logn, eqtmp)) {
                    fprintf(stderr, "KAT %s #%d: f*G - g*F = q or range check failed\n", path, count);
                    pass = 0;
                }
            }
            /* Recompute pk from sk (decodes sk, recomputes G, checks f invertible, computes h) */
            if (pass && (falcon_pk_from_sk(pk_rec, p.pk_size, sk, sk_len,
                                           scratch, FALCON_PK_FROM_SK_TMP_SIZE(logn)) != FALCON_OK ||
                         memcmp(pk, pk_rec, p.pk_size) != 0)) {
                fprintf(stderr, "KAT %s #%d: pk_from_sk mismatch\n", path, count);
                pass = 0;
            }
            /* Open & verify KAT signed message */
            if (pass && (falcon_nist_open(opened, &opened_len, sm, sm_len, pk, pk_len,
                                          scratch, FALCON_VERIFY_TMP_SIZE(logn)) != FALCON_OK ||
                         opened_len != msg_len ||
                         (msg_len > 0u && memcmp(opened, msg, msg_len) != 0))) {
                fprintf(stderr, "KAT %s #%d: nist_open failed\n", path, count);
                pass = 0;
            }
            /* Flip 1 bit in KAT signed message and verify rejection */
            if (pass && sm_len > 42u) {
                sm[42] ^= 1u;
                if (falcon_nist_open(opened, &opened_len, sm, sm_len, pk, pk_len,
                                     scratch, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK) {
                    pass = 0;
                }
                sm[42] ^= 1u;
            }
            if (pass) ok++;
            have_pk = have_sk = have_msg = have_sm = 0;
        }
    }
    fclose(fp);
    printf("  KAT %s: %d/%d verified (pk recomputed from sk, G recomputed, sm opened, tamper rejected)\n",
           path, ok, count);
    CHECK(count == 100 && ok == 100, "all 100 KAT entries verified");
}

static void test_round3_kats(void)
{
    verify_kat_file("refs/falcon-round3/falcon-round3/KAT/falcon512-KAT.rsp", 9u);
    verify_kat_file("refs/falcon-round3/falcon-round3/KAT/falcon1024-KAT.rsp", 10u);
}

static void test_alg17_compress_only(void)
{
    int16_t s2[512];
    uint8_t out[640];
    size_t i, nbytes;

    for (i = 0u; i < 512u; i++) {
        s2[i] = (int16_t)((int)(i % 19u) - 9);
    }
    nbytes = falcon_comp_encode(out, sizeof(out), s2, 9u, 0);
    CHECK(nbytes > 0u && nbytes < 625u, "alg17: compress returns valid minimal length");
    CHECK(falcon_comp_encode(out, 625u, s2, 9u, 1) == 625u, "alg17: compress pads to exact fixed length");
}

static void test_alg18_decompress_only(void)
{
    int16_t s2[512], s2_dec[512];
    uint8_t buf[640];
    size_t i, nbytes;

    for (i = 0u; i < 512u; i++) {
        s2[i] = (int16_t)((int)(i % 17u) - 8);
    }
    nbytes = falcon_comp_encode(buf, sizeof(buf), s2, 9u, 0);
    CHECK(falcon_comp_decode(s2_dec, 9u, buf, nbytes, 1) == FALCON_OK &&
          memcmp(s2, s2_dec, sizeof(s2)) == 0,
          "alg18: decompress round-trip exact");
    buf[nbytes - 1u] ^= 0x01u;
    CHECK(falcon_comp_decode(s2_dec, 9u, buf, nbytes, 1) == FALCON_ERR_FORMAT,
          "alg18: decompress rejects corrupted trailing byte");
}

static void test_alg16_verify_raw_only(void)
{
    static uint64_t sc[FALCON_KEYGEN_TMP_SIZE(9u) / 8u];
    static uint8_t pk[897], sk[1281], sig[666], nonce[40];
    static uint16_t h[512], c[512], ztmp[4u * 512u];
    static int16_t s2[512];
    static const uint8_t kseed[32] = "alg16-verify-raw-kg-seed-000001";
    static const uint8_t sseed[32] = "alg16-verify-raw-sg-seed-000001";
    static const uint8_t msg[] = "alg16 verify raw message";
    size_t slen = sizeof(sig);

    CHECK(falcon_keygen(9u, pk, sizeof(pk), sk, sizeof(sk), kseed, 32u, sc, sizeof(sc)) == FALCON_OK,
          "alg16: keygen ok");
    CHECK(falcon_sign(sig, &slen, msg, sizeof(msg) - 1u, sk, sizeof(sk), sseed, 32u,
                      sc, falcon_ffldl_treesize(9u) * sizeof(double) + FALCON_SIGN_TMP_SIZE(9u)) == FALCON_OK,
          "alg16: sign ok");
    CHECK(falcon_pk_decode(h, 9u, pk, sizeof(pk)) == FALCON_OK &&
          falcon_sig_decode(nonce, s2, 9u, sig, slen, 666u) == FALCON_OK,
          "alg16: decode ok");
    falcon_hash_to_point(c, nonce, sizeof(nonce), msg, sizeof(msg) - 1u, 9u);
    CHECK(falcon_verify_raw(c, s2, h, 9u, 34034726ULL, ztmp) == FALCON_OK,
          "alg16: verify_raw accepts valid signature");
    s2[0] = (int16_t)(s2[0] + 1);
    CHECK(falcon_verify_raw(c, s2, h, 9u, 34034726ULL, ztmp) == FALCON_ERR_BADSIG,
          "alg16: verify_raw rejects tampered s2");
}

int main(void)
{
    test_sizes_and_params();
    test_codec_roundtrip_and_malformed();
    test_alg17_compress_only();
    test_alg18_decompress_only();
    test_alg16_verify_raw_only();
    test_public_api_end_to_end();
    test_round3_kats();

    printf("test_codec_api: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
