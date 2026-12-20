/*
 * libFuzzer harness for Falcon decoders and verifier (compiled in CI with clang):
 *   clang -std=c99 -O2 -g -fsanitize=fuzzer,address,undefined \
 *         -DFUZZ_TARGET=<0..7> -Iinclude -Isrc tools/fuzz_libfuzzer.c <src files> -lm
 *
 * Targets:
 *   0: pk_decode   1: sk_decode   2: comp_decode   3: uncomp_decode
 *   4: sig_decode  5: nist_unpack 6: falcon_verify 7: falcon_nist_open
 */
#include "falcon_internal.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef FUZZ_TARGET
#define FUZZ_TARGET 6
#endif

static int g_init = 0;
static uint8_t g_pk[897];
static uint8_t g_sk[1281];
static const uint8_t g_msg[] = "Falcon libFuzzer seed message";

static void ensure_init(void)
{
    static uint64_t sc[FALCON_KEYGEN_TMP_SIZE(9u) / 8u];
    uint8_t kseed[32];
    if (g_init) return;
    memset(kseed, 0x42, sizeof(kseed));
    if (falcon_keygen(9u, g_pk, sizeof(g_pk), g_sk, sizeof(g_sk),
                      kseed, sizeof(kseed), sc, sizeof(sc)) == FALCON_OK) {
        g_init = 1;
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static uint64_t sc[FALCON_VERIFY_TMP_SIZE(10u) / 8u + 16u];
    static uint16_t ztmp[5u * 1024u];
    static uint16_t h[1024];
    static int8_t f[1024], g[1024], F[1024], G[1024];
    static int16_t s[1024];
    static uint8_t nonce[40], out[4096];
    const uint8_t *mp = NULL;
    size_t mlen = 0u, olen = sizeof(out);
    unsigned logn = 9u;

    ensure_init();

#if FUZZ_TARGET == 0
    (void)falcon_pk_decode(h, logn, data, size);
#elif FUZZ_TARGET == 1
    (void)falcon_sk_decode(f, g, F, G, logn, data, size, ztmp);
#elif FUZZ_TARGET == 2
    (void)falcon_comp_decode(s, logn, data, size, 1);
#elif FUZZ_TARGET == 3
    (void)falcon_uncomp_decode(s, logn, data, size);
#elif FUZZ_TARGET == 4
    (void)falcon_sig_decode(nonce, s, logn, data, size, FALCON_512_SIG_SIZE);
#elif FUZZ_TARGET == 5
    (void)falcon_nist_unpack(nonce, s, &mp, &mlen, data, size, logn, FALCON_512_NIST_BYTES - 42u);
#elif FUZZ_TARGET == 6
    (void)falcon_verify(data, size, g_msg, sizeof(g_msg) - 1u, g_pk, sizeof(g_pk),
                        sc, FALCON_VERIFY_TMP_SIZE(9u));
#elif FUZZ_TARGET == 7
    (void)falcon_nist_open(out, &olen, data, size, g_pk, sizeof(g_pk),
                           sc, FALCON_VERIFY_TMP_SIZE(9u));
#else
#error "FUZZ_TARGET must be 0..7"
#endif
    (void)h; (void)f; (void)g; (void)F; (void)G; (void)s;
    (void)nonce; (void)out; (void)mp; (void)mlen; (void)olen; (void)ztmp; (void)sc;
    (void)g_msg; (void)logn;
    return 0;
}
