#include "falcon_internal.h"
#include <stdio.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { \
        g_pass++; \
    } else { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_fail++; \
    } \
} while (0)

int main(void)
{
    static uint64_t kg_sc[FALCON_KEYGEN_TMP_SIZE(8u) / 8u];
    static uint8_t pk[512], pk2[512], sk[1024], sig[512], sm[600], opened[128];
    static int8_t f[256], g[256], F[256], G[256];
    static int64_t eqtmp[256];
    static falcon_expanded_sk esk;
    static const uint8_t msg[] = "Falcon reduced-degree API round-trip";
    size_t msg_len = sizeof(msg) - 1u;
    unsigned logn;

    for (logn = 3u; logn <= 8u; logn++) {
        falcon_params p;
        uint8_t seed_kg[32], seed_sg[32];
        size_t sig_len, sm_len, opened_len;
        int rc;

        memset(seed_kg, (int)(0x30u + logn), sizeof(seed_kg));
        memset(seed_sg, (int)(0x70u + logn), sizeof(seed_sg));

        rc = falcon_get_params(logn, &p);
        CHECK(rc == FALCON_OK && p.n == ((size_t)1u << logn), "get_params logn 3..8");

        CHECK(falcon_keygen(logn, pk, p.pk_size, sk, p.sk_size,
                            seed_kg, sizeof(seed_kg),
                            kg_sc, FALCON_KEYGEN_TMP_SIZE(logn)) == FALCON_OK,
              "keygen logn 3..8");

        /* Check sk decode, recomputed G, ranges, exact f*G - g*F = q */
        CHECK(falcon_sk_decode(f, g, F, G, logn, sk, p.sk_size, (uint16_t *)kg_sc) == FALCON_OK &&
              falcon_keygen_check_fg_range(f, g, F, G, logn) &&
              falcon_keygen_check_ntru_eq(f, g, F, G, logn, eqtmp),
              "sk decode + range + NTRU eq logn 3..8");

        /* pk_from_sk matches */
        CHECK(falcon_pk_from_sk(pk2, p.pk_size, sk, p.sk_size,
                                kg_sc, FALCON_PK_FROM_SK_TMP_SIZE(logn)) == FALCON_OK &&
              memcmp(pk, pk2, p.pk_size) == 0,
              "pk_from_sk exact match logn 3..8");

        /* Dynamic sign & verify */
        sig_len = sizeof(sig);
        CHECK(falcon_sign(sig, &sig_len, msg, msg_len, sk, p.sk_size,
                          seed_sg, sizeof(seed_sg),
                          kg_sc, falcon_ffldl_treesize(logn) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logn)) == FALCON_OK &&
              sig_len == p.sig_size,
              "sign logn 3..8");
        CHECK(falcon_verify(sig, sig_len, msg, msg_len, pk, p.pk_size,
                            kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK,
              "verify logn 3..8");
        sig[42] ^= 1u;
        CHECK(falcon_verify(sig, sig_len, msg, msg_len, pk, p.pk_size,
                            kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) != FALCON_OK,
              "verify rejects tampered sig logn 3..8");

        /* Expand + sign_expanded_api + verify */
        CHECK(falcon_expand_sk(&esk, sk, p.sk_size,
                               kg_sc, FALCON_EXPAND_TMP_SIZE(logn)) == FALCON_OK,
              "expand_sk logn 3..8");
        sig_len = sizeof(sig);
        CHECK(falcon_sign_expanded_api(sig, &sig_len, msg, msg_len, &esk,
                                       seed_sg, sizeof(seed_sg),
                                       kg_sc, FALCON_SIGN_TMP_SIZE(logn)) == FALCON_OK &&
              sig_len == p.sig_size,
              "sign_expanded_api logn 3..8");
        CHECK(falcon_verify(sig, sig_len, msg, msg_len, pk, p.pk_size,
                            kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK,
              "verify expanded sig logn 3..8");

        /* NIST sign & open */
        sm_len = sizeof(sm);
        CHECK(falcon_nist_sign(sm, &sm_len, msg, msg_len, sk, p.sk_size,
                               seed_sg, sizeof(seed_sg),
                               kg_sc, falcon_ffldl_treesize(logn) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logn)) == FALCON_OK,
              "nist_sign logn 3..8");
        opened_len = sizeof(opened);
        CHECK(falcon_nist_open(opened, &opened_len, sm, sm_len, pk, p.pk_size,
                               kg_sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK &&
              opened_len == msg_len && memcmp(opened, msg, msg_len) == 0,
              "nist_open logn 3..8");

        falcon_memzero(&esk, sizeof(esk));
        printf("  FALCON_TEST_PARAMS logn=%u (n=%u): pk=%zu sk=%zu sig=%zu sm=%zu OK\n",
               logn, (unsigned)p.n, p.pk_size, p.sk_size, p.sig_size, sm_len);
    }

    printf("params_api_test: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
