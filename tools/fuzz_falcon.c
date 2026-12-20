/*
 * Deterministic mutational fuzzer for Falcon decoders and verifiers.
 * No libFuzzer/AFL available on this machine; uses seeded xorshift64 with
 * bit flips, byte replacement, insertion, deletion, splice, and Falcon header
 * dictionary mutations, compiled under ASan+UBSan.
 *
 * Targets (8):
 *   verify, pk_decode, sk_decode, comp_decode, uncomp_decode,
 *   sig_decode, nist_unpack, nist_open
 *
 * Property checks enforced on every accepted input:
 *   - Canonical decoders satisfy encode(decode(x)) == x byte-for-byte
 *   - sig_decode rejects any distinct encoding of the valid seed (nonce, s2)
 *   - verify rejects any mutated signature of a valid (pk, msg) unless byte-identical
 *
 * Usage: fuzz_falcon <iters_per_target> <seed_hex_or_dec> [target_0_to_7]
 */
#define _POSIX_C_SOURCE 200809L
#include "falcon_internal.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static uint64_t g_rng = 0xD1B54A32D192ED03ULL;

static uint64_t rng_u64(void)
{
    uint64_t x = g_rng;
    x ^= x << 13u;
    x ^= x >> 7u;
    x ^= x << 17u;
    g_rng = x;
    return x;
}

static size_t rng_range(size_t max_excl)
{
    return (max_excl == 0u) ? 0u : (size_t)(rng_u64() % max_excl);
}

static const uint8_t HEADER_DICT[] = {
    0x09u, 0x0Au, 0x29u, 0x2Au, 0x39u, 0x3Au, 0x59u, 0x5Au,
    0x00u, 0xFFu, 0x80u, 0x7Fu, 0x01u, 0x49u, 0x4Au
};

static size_t mutate_buf(uint8_t *dst, size_t max_len,
                         const uint8_t *base, size_t base_len,
                         const uint8_t *splice_src, size_t splice_len)
{
    size_t len = (base_len <= max_len) ? base_len : max_len;
    unsigned nmut = 1u + (unsigned)rng_range(4u);
    unsigned m;

    if (len > 0u) {
        memcpy(dst, base, len);
    }
    for (m = 0u; m < nmut; m++) {
        unsigned op = (unsigned)rng_range(6u);
        if (op == 0u && len > 0u) {
            /* Single bit flip */
            size_t pos = rng_range(len);
            dst[pos] ^= (uint8_t)(1u << rng_range(8u));
        } else if (op == 1u && len > 0u) {
            /* Random byte replacement */
            dst[rng_range(len)] = (uint8_t)(rng_u64() & 0xFFu);
        } else if (op == 2u && len < max_len) {
            /* Insert 1 byte */
            size_t pos = rng_range(len + 1u);
            if (pos < len) memmove(dst + pos + 1u, dst + pos, len - pos);
            dst[pos] = (uint8_t)(rng_u64() & 0xFFu);
            len++;
        } else if (op == 3u && len > 1u) {
            /* Delete 1 byte */
            size_t pos = rng_range(len);
            if (pos + 1u < len) memmove(dst + pos, dst + pos + 1u, len - pos - 1u);
            len--;
        } else if (op == 4u && len > 0u) {
            /* Dictionary header/boundary byte overwrite */
            size_t pos = (rng_range(2u) == 0u) ? 0u : rng_range(len);
            dst[pos] = HEADER_DICT[rng_range(sizeof(HEADER_DICT))];
        } else if (splice_len > 0u && len > 0u) {
            /* Splice a short slice */
            size_t slen = 1u + rng_range((splice_len < 16u) ? splice_len : 16u);
            size_t src_off = rng_range(splice_len - slen + 1u);
            size_t dst_off = rng_range(len);
            if (dst_off + slen > len) slen = len - dst_off;
            memcpy(dst + dst_off, splice_src + src_off, slen);
        }
    }
    return len;
}

static void die_prop(const char *target, size_t iter, const char *reason)
{
    fprintf(stderr, "FUZZ PROPERTY FAILURE in %s at iter %zu: %s\n", target, iter, reason);
    exit(1);
}

int main(int argc, char **argv)
{
    size_t iters = 100000u;
    static uint64_t sc[FALCON_KEYGEN_TMP_SIZE(10u) / 8u];
    static uint8_t pk[2][2048], sk[2][3072], sig[2][2048], sig_ct[2][2048];
    static uint8_t sm[2][2048], comp_min[2][2048];
    static int16_t seed_s2[2][1024];
    static uint8_t seed_nonce[2][40];
    size_t sm_len[2], comp_len[2];
    static const uint8_t msg[] = "Falcon fuzzing reference message";
    size_t msg_len = sizeof(msg) - 1u;
    unsigned logns[2] = { 9u, 10u };
    falcon_params ps[2];
    int only_tgt = -1;
    double t_start;
    size_t k, i;

    if (argc >= 2) iters = (size_t)strtoull(argv[1], NULL, 10);
    if (argc >= 3) g_rng = strtoull(argv[2], NULL, 0);
    if (argc >= 4) only_tgt = atoi(argv[3]);
    t_start = now_sec();

    printf("fuzz_falcon: iters_per_target=%zu seed=0x%016llx target=%d\n",
           iters, (unsigned long long)g_rng, only_tgt);

    /* Generate real valid seed corpus for both Falcon-512 and Falcon-1024 */
    for (k = 0u; k < 2u; k++) {
        uint8_t kseed[32], sseed[32];
        size_t sl;
        uint16_t ztmp[5u * 1024u];
        int8_t f[1024], g[1024], F[1024], G[1024];
        memset(kseed, (int)(0x33u + k * 0x44u), sizeof(kseed));
        memset(sseed, (int)(0x55u + k * 0x22u), sizeof(sseed));
        if (falcon_get_params(logns[k], &ps[k]) != FALCON_OK) exit(2);
        if (falcon_keygen(logns[k], pk[k], ps[k].pk_size, sk[k], ps[k].sk_size,
                          kseed, sizeof(kseed), sc, FALCON_KEYGEN_TMP_SIZE(logns[k])) != FALCON_OK) exit(2);
        sl = ps[k].sig_size;
        if (falcon_sign(sig[k], &sl, msg, msg_len, sk[k], ps[k].sk_size,
                        sseed, sizeof(sseed), sc,
                        falcon_ffldl_treesize(logns[k]) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logns[k])) != FALCON_OK) exit(2);
        if (falcon_sig_decode(seed_nonce[k], seed_s2[k], logns[k],
                              sig[k], ps[k].sig_size, ps[k].sig_size) != FALCON_OK) exit(2);
        if (falcon_sig_encode_uncomp(sig_ct[k], ps[k].sig_ct_size,
                                     seed_nonce[k], seed_s2[k], logns[k]) != FALCON_OK) exit(2);
        comp_len[k] = falcon_comp_encode(comp_min[k], sizeof(comp_min[k]),
                                         seed_s2[k], logns[k], 0);
        if (comp_len[k] == 0u) exit(2);
        sm_len[k] = sizeof(sm[k]);
        if (falcon_nist_sign(sm[k], &sm_len[k], msg, msg_len, sk[k], ps[k].sk_size,
                             sseed, sizeof(sseed), sc,
                             falcon_ffldl_treesize(logns[k]) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logns[k])) != FALCON_OK) exit(2);
        if (falcon_sk_decode(f, g, F, G, logns[k], sk[k], ps[k].sk_size, ztmp) != FALCON_OK) exit(2);
    }

    /* 1. pk_decode */
    if (only_tgt < 0 || only_tgt == 0) {
        uint8_t buf[2048], reenc[2048];
        uint16_t h[1024];
        size_t accepted = 0u;
        for (i = 0u; i < iters; i++) {
            size_t d = rng_range(2u);
            size_t blen = mutate_buf(buf, sizeof(buf), pk[d], ps[d].pk_size, pk[1u - d], ps[1u - d].pk_size);
            if (falcon_pk_decode(h, logns[d], buf, blen) == FALCON_OK) {
                accepted++;
                if (falcon_pk_encode(reenc, ps[d].pk_size, h, logns[d]) != FALCON_OK ||
                    blen != ps[d].pk_size || memcmp(buf, reenc, blen) != 0) {
                    die_prop("pk_decode", i, "encode(decode(x)) != x");
                }
            }
        }
        printf("  [1/8] pk_decode:     %zu execs, %zu accepted (canonical OK)\n", iters, accepted);
    }

    /* 2. sk_decode */
    if (only_tgt < 0 || only_tgt == 1) {
        uint8_t buf[3072], reenc[3072];
        int8_t f[1024], g[1024], F[1024], G[1024];
        uint16_t ztmp[5u * 1024u];
        size_t accepted = 0u;
        for (i = 0u; i < iters; i++) {
            size_t d = rng_range(2u);
            size_t blen = mutate_buf(buf, sizeof(buf), sk[d], ps[d].sk_size, sk[1u - d], ps[1u - d].sk_size);
            if (falcon_sk_decode(f, g, F, G, logns[d], buf, blen, ztmp) == FALCON_OK) {
                accepted++;
                if (falcon_sk_encode(reenc, ps[d].sk_size, f, g, F, logns[d]) != FALCON_OK ||
                    blen != ps[d].sk_size || memcmp(buf, reenc, blen) != 0) {
                    die_prop("sk_decode", i, "encode(decode(x)) != x");
                }
            }
        }
        printf("  [2/8] sk_decode:     %zu execs, %zu accepted (canonical OK)\n", iters, accepted);
    }

    /* 3. comp_decode (minimal mode canonical check) */
    if (only_tgt < 0 || only_tgt == 2) {
        uint8_t buf[2048], reenc[2048];
        int16_t s[1024];
        size_t accepted = 0u;
        for (i = 0u; i < iters; i++) {
            size_t d = rng_range(2u);
            size_t blen = mutate_buf(buf, sizeof(buf), comp_min[d], comp_len[d],
                                     comp_min[1u - d], comp_len[1u - d]);
            if (falcon_comp_decode(s, logns[d], buf, blen, 1) == FALCON_OK) {
                size_t rl = falcon_comp_encode(reenc, sizeof(reenc), s, logns[d], 0);
                accepted++;
                if (rl != blen || memcmp(buf, reenc, blen) != 0) {
                    die_prop("comp_decode", i, "encode(decode(x)) != x");
                }
            }
        }
        printf("  [3/8] comp_decode:   %zu execs, %zu accepted (canonical OK)\n", iters, accepted);
    }

    /* 4. uncomp_decode */
    if (only_tgt < 0 || only_tgt == 3) {
        uint8_t buf[2048], reenc[2048];
        int16_t s[1024];
        size_t body0 = ps[0].sig_ct_size - 41u;
        size_t body1 = ps[1].sig_ct_size - 41u;
        size_t accepted = 0u;
        for (i = 0u; i < iters; i++) {
            size_t d = rng_range(2u);
            size_t bsz = (d == 0u) ? body0 : body1;
            size_t osz = (d == 0u) ? body1 : body0;
            size_t blen = mutate_buf(buf, sizeof(buf), sig_ct[d] + 41u, bsz,
                                     sig_ct[1u - d] + 41u, osz);
            if (falcon_uncomp_decode(s, logns[d], buf, blen) == FALCON_OK) {
                accepted++;
                if (falcon_uncomp_encode(reenc, bsz, s, logns[d]) != FALCON_OK ||
                    blen != bsz || memcmp(buf, reenc, blen) != 0) {
                    die_prop("uncomp_decode", i, "encode(decode(x)) != x");
                }
            }
        }
        printf("  [4/8] uncomp_decode: %zu execs, %zu accepted (canonical OK)\n", iters, accepted);
    }

    /* 5. sig_decode (canonical round-trip + no two distinct encodings of same (nonce,s2)) */
    if (only_tgt < 0 || only_tgt == 4) {
        uint8_t buf[2048], reenc[2048], nout[40];
        int16_t s[1024];
        size_t accepted = 0u;
        for (i = 0u; i < iters; i++) {
            size_t d = rng_range(2u);
            int use_ct = (int)rng_range(2u);
            const uint8_t *base = use_ct ? sig_ct[d] : sig[d];
            size_t base_sz = use_ct ? ps[d].sig_ct_size : ps[d].sig_size;
            size_t blen = mutate_buf(buf, sizeof(buf), base, base_sz, sig[1u - d], ps[1u - d].sig_size);
            if (falcon_sig_decode(nout, s, logns[d], buf, blen, ps[d].sig_size) == FALCON_OK) {
                accepted++;
                if (buf[0] == (uint8_t)(0x30u + logns[d])) {
                    if (falcon_sig_encode_comp(reenc, ps[d].sig_size, nout, s, logns[d]) != FALCON_OK ||
                        blen != ps[d].sig_size || memcmp(buf, reenc, blen) != 0) {
                        die_prop("sig_decode", i, "comp encode(decode(x)) != x");
                    }
                    if (memcmp(nout, seed_nonce[d], 40u) == 0 &&
                        memcmp(s, seed_s2[d], ps[d].n * sizeof(int16_t)) == 0 &&
                        (blen != ps[d].sig_size || memcmp(buf, sig[d], ps[d].sig_size) != 0)) {
                        die_prop("sig_decode", i, "two distinct comp encodings of same (nonce,s2)");
                    }
                } else {
                    if (falcon_sig_encode_uncomp(reenc, ps[d].sig_ct_size, nout, s, logns[d]) != FALCON_OK ||
                        blen != ps[d].sig_ct_size || memcmp(buf, reenc, blen) != 0) {
                        die_prop("sig_decode", i, "uncomp encode(decode(x)) != x");
                    }
                    if (memcmp(nout, seed_nonce[d], 40u) == 0 &&
                        memcmp(s, seed_s2[d], ps[d].n * sizeof(int16_t)) == 0 &&
                        (blen != ps[d].sig_ct_size || memcmp(buf, sig_ct[d], ps[d].sig_ct_size) != 0)) {
                        die_prop("sig_decode", i, "two distinct uncomp encodings of same (nonce,s2)");
                    }
                }
            }
        }
        printf("  [5/8] sig_decode:    %zu execs, %zu accepted (canonical + unique OK)\n", iters, accepted);
    }

    /* 6. nist_unpack */
    if (only_tgt < 0 || only_tgt == 5) {
        uint8_t buf[2048], reenc[2048], nout[40];
        int16_t s[1024];
        const uint8_t *mp = NULL;
        size_t mlo = 0u, accepted = 0u;
        for (i = 0u; i < iters; i++) {
            size_t d = rng_range(2u);
            size_t blen = mutate_buf(buf, sizeof(buf), sm[d], sm_len[d], sm[1u - d], sm_len[1u - d]);
            if (falcon_nist_unpack(nout, s, &mp, &mlo, buf, blen, logns[d], ps[d].nist_bytes - 42u) == FALCON_OK) {
                size_t rl = sizeof(reenc);
                accepted++;
                if (falcon_nist_pack(reenc, &rl, nout, mp, mlo, s, logns[d], ps[d].nist_bytes - 42u) != FALCON_OK ||
                    rl != blen || memcmp(buf, reenc, blen) != 0) {
                    die_prop("nist_unpack", i, "pack(unpack(x)) != x");
                }
            }
        }
        printf("  [6/8] nist_unpack:   %zu execs, %zu accepted (canonical OK)\n", iters, accepted);
    }

    /* 7. falcon_verify (50% structured valid pk+msg with mutated sig, 50% fully mutated) */
    if (only_tgt < 0 || only_tgt == 6) {
        uint8_t sbuf[2048], pbuf[2048], mbuf[256];
        size_t accepted = 0u;
        for (i = 0u; i < iters; i++) {
            size_t d = rng_range(2u);
            if ((i & 1u) == 0u) {
                size_t slen = mutate_buf(sbuf, sizeof(sbuf), sig[d], ps[d].sig_size, sig[1u - d], ps[1u - d].sig_size);
                if (falcon_verify(sbuf, slen, msg, msg_len, pk[d], ps[d].pk_size,
                                  sc, FALCON_VERIFY_TMP_SIZE(logns[d])) == FALCON_OK) {
                    accepted++;
                    if (slen != ps[d].sig_size || memcmp(sbuf, sig[d], ps[d].sig_size) != 0) {
                        die_prop("verify", i, "accepted mutated signature for valid (pk,msg)");
                    }
                }
            } else {
                size_t slen = mutate_buf(sbuf, sizeof(sbuf), sig[d], ps[d].sig_size, sig[1u - d], ps[1u - d].sig_size);
                size_t plen = mutate_buf(pbuf, sizeof(pbuf), pk[d], ps[d].pk_size, pk[1u - d], ps[1u - d].pk_size);
                size_t mlen = mutate_buf(mbuf, sizeof(mbuf), msg, msg_len, msg, msg_len);
                if (falcon_verify(sbuf, slen, mbuf, mlen, pbuf, plen,
                                  sc, FALCON_VERIFY_TMP_SIZE(logns[d])) == FALCON_OK) {
                    accepted++;
                }
            }
        }
        printf("  [7/8] verify:        %zu execs, %zu accepted (unforgeability prop OK)\n", iters, accepted);
    }

    /* 8. falcon_nist_open */
    if (only_tgt < 0 || only_tgt == 7) {
        uint8_t sbuf[2048], out[2048];
        size_t accepted = 0u;
        for (i = 0u; i < iters; i++) {
            size_t d = rng_range(2u);
            size_t blen = mutate_buf(sbuf, sizeof(sbuf), sm[d], sm_len[d], sm[1u - d], sm_len[1u - d]);
            size_t olen = sizeof(out);
            if (falcon_nist_open(out, &olen, sbuf, blen, pk[d], ps[d].pk_size,
                                 sc, FALCON_VERIFY_TMP_SIZE(logns[d])) == FALCON_OK) {
                accepted++;
                if (blen != sm_len[d] || memcmp(sbuf, sm[d], sm_len[d]) != 0) {
                    die_prop("nist_open", i, "accepted mutated signed message");
                }
            }
        }
        printf("  [8/8] nist_open:     %zu execs, %zu accepted (unforgeability prop OK)\n", iters, accepted);
    }

    printf("fuzz_falcon: PASSED (target=%d, execs=%zu, elapsed=%.2fs, 0 crashes, 0 property failures)\n",
           only_tgt, (only_tgt < 0) ? (iters * 8u) : iters, now_sec() - t_start);
    return 0;
}
