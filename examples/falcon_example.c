/*
 * Minimal Falcon-512 example using only the public API (include/falcon.h).
 * Educational demonstration only; not for production use.
 */
#include "falcon.h"
#include <stdio.h>
#include <string.h>

int main(void)
{
    static uint64_t scratch[FALCON_KEYGEN_TMP_SIZE(FALCON_512_LOGN) / 8u];
    uint8_t pk[FALCON_512_PK_SIZE];
    uint8_t sk[FALCON_512_SK_SIZE];
    uint8_t sig[FALCON_512_SIG_SIZE];
    /* Fixed demonstration seeds; real callers MUST use fresh CSPRNG entropy. */
    static const uint8_t keygen_seed[32] = "falcon-example-keygen-seed-0001";
    static const uint8_t sign_seed[32] = "falcon-example-signing-seed-001";
    static const uint8_t msg[] = "Hello, Falcon-512 in portable C99!";
    size_t msg_len = sizeof(msg) - 1u;
    size_t sig_len = sizeof(sig);
    int rc;

    rc = falcon_keygen(FALCON_512_LOGN, pk, sizeof(pk), sk, sizeof(sk),
                       keygen_seed, sizeof(keygen_seed),
                       scratch, sizeof(scratch));
    if (rc != FALCON_OK) {
        fprintf(stderr, "falcon_keygen failed: %d\n", rc);
        return 1;
    }

    rc = falcon_sign(sig, &sig_len, msg, msg_len, sk, sizeof(sk),
                     sign_seed, sizeof(sign_seed),
                     scratch, sizeof(scratch));
    if (rc != FALCON_OK) {
        fprintf(stderr, "falcon_sign failed: %d\n", rc);
        falcon_memzero(sk, sizeof(sk));
        return 1;
    }

    rc = falcon_verify(sig, sig_len, msg, msg_len, pk, sizeof(pk),
                       scratch, FALCON_VERIFY_TMP_SIZE(FALCON_512_LOGN));
    printf("verify valid signature:   %s (sig_len=%zu bytes)\n",
           (rc == FALCON_OK) ? "PASS" : "FAIL", sig_len);

    sig[42] ^= 1u;
    rc = falcon_verify(sig, sig_len, msg, msg_len, pk, sizeof(pk),
                       scratch, FALCON_VERIFY_TMP_SIZE(FALCON_512_LOGN));
    printf("verify tampered signature: %s (rc=%d)\n",
           (rc == FALCON_ERR_BADSIG) ? "REJECTED" : "UNEXPECTED", rc);

    falcon_memzero(sk, sizeof(sk));
    falcon_memzero(scratch, sizeof(scratch));
    return 0;
}
