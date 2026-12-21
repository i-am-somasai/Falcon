#include "falcon_internal.h"

/*
 * Public API implementation (include/falcon.h).
 * Zero heap allocation; caller provides documented scratch buffers.
 */

static int scratch_aligned(const void *ptr)
{
    return (((uintptr_t)ptr) & 7u) == 0u;
}

static void seed_prng_from_bytes(falcon_prng *rng, const uint8_t *seed, size_t seed_len)
{
    falcon_shake256_ctx sc;
    falcon_shake256_init(&sc);
    falcon_shake256_inject(&sc, seed, seed_len);
    falcon_shake256_flip(&sc);
    falcon_prng_seed(rng, &sc);
    falcon_shake256_wipe(&sc);
}

int falcon_get_params(unsigned logn, falcon_params *out)
{
    if (out == NULL) {
        return FALCON_ERR_BADARG;
    }
#ifdef FALCON_TEST_PARAMS
    switch (logn) {
    case 3u:
        out->sigma = 148.83587593064718; out->sigma_min = 1.147528535373367;
        out->sqnorm_bound = 428865ULL; out->sig_size = 52u; out->nist_bytes = 60u;
        break;
    case 4u:
        out->sigma = 151.78340713845503; out->sigma_min = 1.170254078853483;
        out->sqnorm_bound = 892039ULL; out->sig_size = 63u; out->nist_bytes = 72u;
        break;
    case 5u:
        out->sigma = 154.6747794602761; out->sigma_min = 1.1925466358390344;
        out->sqnorm_bound = 1852696ULL; out->sig_size = 82u; out->nist_bytes = 92u;
        break;
    case 6u:
        out->sigma = 157.51308555044122; out->sigma_min = 1.2144300507766141;
        out->sqnorm_bound = 3842630ULL; out->sig_size = 122u; out->nist_bytes = 136u;
        break;
    case 7u:
        out->sigma = 160.30114421975344; out->sigma_min = 1.235926056771981;
        out->sqnorm_bound = 7959734ULL; out->sig_size = 200u; out->nist_bytes = 216u;
        break;
    case 8u:
        out->sigma = 163.04153322607107; out->sigma_min = 1.2570545284063217;
        out->sqnorm_bound = 16468416ULL; out->sig_size = 356u; out->nist_bytes = 376u;
        break;
    case 9u:
        out->sigma = 165.7366171829776; out->sigma_min = 1.2778336969128337;
        out->sqnorm_bound = 34034726ULL; out->sig_size = FALCON_512_SIG_SIZE;
        out->nist_bytes = FALCON_512_NIST_BYTES;
        break;
    case 10u:
        out->sigma = 168.38857144654395; out->sigma_min = 1.298280334344292;
        out->sqnorm_bound = 70265242ULL; out->sig_size = FALCON_1024_SIG_SIZE;
        out->nist_bytes = FALCON_1024_NIST_BYTES;
        break;
    default:
        return FALCON_ERR_BADARG;
    }
#else
    if (logn == 9u) {
        out->sigma = 165.7366171829776;
        out->sigma_min = 1.2778336969128337;
        out->sqnorm_bound = 34034726ULL;
        out->sig_size = FALCON_512_SIG_SIZE;
        out->nist_bytes = FALCON_512_NIST_BYTES;
    } else if (logn == 10u) {
        out->sigma = 168.38857144654395;
        out->sigma_min = 1.298280334344292;
        out->sqnorm_bound = 70265242ULL;
        out->sig_size = FALCON_1024_SIG_SIZE;
        out->nist_bytes = FALCON_1024_NIST_BYTES;
    } else {
        return FALCON_ERR_BADARG;
    }
#endif
    out->logn = logn;
    out->n = (size_t)1u << logn;
    out->pk_size = FALCON_PK_SIZE(logn);
    out->sk_size = FALCON_SK_SIZE(logn);
    out->sig_ct_size = FALCON_SIG_CT_SIZE(logn);
    out->max_fg_bits = falcon_max_fg_bits(logn);
    return FALCON_OK;
}

int falcon_keygen(unsigned logn,
                  uint8_t *pk, size_t pk_len,
                  uint8_t *sk, size_t sk_len,
                  const uint8_t *seed, size_t seed_len,
                  void *scratch, size_t sc_len)
{
    falcon_params p;
    falcon_prng rng;
    int8_t f[1024], g[1024], F[1024], G[1024];
    uint16_t h[1024];
    int rc;

    rc = falcon_get_params(logn, &p);
    if (rc != FALCON_OK) return rc;
    if (pk == NULL || sk == NULL || seed == NULL || scratch == NULL || !scratch_aligned(scratch)) {
        return FALCON_ERR_BADARG;
    }
    if (pk_len < p.pk_size || sk_len < p.sk_size || sc_len < FALCON_KEYGEN_TMP_SIZE(logn)) {
        return FALCON_ERR_SIZE;
    }
    seed_prng_from_bytes(&rng, seed, seed_len);
    rc = falcon_keygen_ntrugen(&rng, f, g, F, G, h, logn, scratch, sc_len);
    falcon_prng_wipe(&rng);
    if (rc == FALCON_OK) {
        rc = falcon_pk_encode(pk, pk_len, h, logn);
    }
    if (rc == FALCON_OK) {
        rc = falcon_sk_encode(sk, sk_len, f, g, F, logn);
    }
    falcon_memzero(f, sizeof(f));
    falcon_memzero(g, sizeof(g));
    falcon_memzero(F, sizeof(F));
    falcon_memzero(G, sizeof(G));
    return rc;
}

int falcon_pk_from_sk(uint8_t *pk, size_t pk_len,
                      const uint8_t *sk, size_t sk_len,
                      void *scratch, size_t sc_len)
{
    falcon_params p;
    unsigned logn;
    int8_t f[1024], g[1024], F[1024], G[1024];
    uint16_t h[1024];
    int rc;

    if (pk == NULL || sk == NULL || scratch == NULL || !scratch_aligned(scratch) || sk_len < 1u) {
        return FALCON_ERR_BADARG;
    }
    if ((sk[0] & 0xF0u) != 0x50u) {
        return FALCON_ERR_FORMAT;
    }
    logn = (unsigned)(sk[0] & 0x0Fu);
    rc = falcon_get_params(logn, &p);
    if (rc != FALCON_OK) return rc;
    if (pk_len < p.pk_size || sc_len < FALCON_PK_FROM_SK_TMP_SIZE(logn)) {
        return FALCON_ERR_SIZE;
    }
    rc = falcon_sk_decode(f, g, F, G, logn, sk, sk_len, (uint16_t *)scratch);
    if (rc == FALCON_OK) {
        rc = falcon_keygen_pk_from_sk(h, f, g, logn, (uint16_t *)scratch);
    }
    if (rc == FALCON_OK) {
        rc = falcon_pk_encode(pk, pk_len, h, logn);
    }
    falcon_memzero(f, sizeof(f));
    falcon_memzero(g, sizeof(g));
    falcon_memzero(F, sizeof(F));
    falcon_memzero(G, sizeof(G));
    return rc;
}

int falcon_expand_sk(falcon_expanded_sk *esk,
                     const uint8_t *sk, size_t sk_len,
                     void *scratch, size_t sc_len)
{
    falcon_params p;
    unsigned logn;
    double *ftmp;
    uint16_t *ztmp;
    int rc;

    if (esk == NULL || sk == NULL || scratch == NULL || !scratch_aligned(scratch) || sk_len < 1u) {
        return FALCON_ERR_BADARG;
    }
    if ((sk[0] & 0xF0u) != 0x50u) {
        return FALCON_ERR_FORMAT;
    }
    logn = (unsigned)(sk[0] & 0x0Fu);
    rc = falcon_get_params(logn, &p);
    if (rc != FALCON_OK) return rc;
    if (sc_len < FALCON_EXPAND_TMP_SIZE(logn)) {
        return FALCON_ERR_SIZE;
    }
    {
        uint8_t *raw = (uint8_t *)scratch;
        ftmp = (double *)scratch;
        ztmp = (uint16_t *)(void *)(raw + 7u * p.n * sizeof(double));
    }
    rc = falcon_sk_decode(esk->f, esk->g, esk->F, esk->G, logn, sk, sk_len, ztmp);
    if (rc != FALCON_OK) {
        falcon_memzero(esk, sizeof(*esk));
        return rc;
    }
    esk->logn = logn;
    rc = falcon_ffldl_expand_sk(esk->tree, esk->G, esk->f, esk->g, esk->F,
                                p.sigma, logn, ftmp, ztmp);
    if (rc != FALCON_OK) {
        falcon_memzero(esk, sizeof(*esk));
    }
    return rc;
}

static void split_sign_scratch(void *scratch, size_t n,
                               double **ftmp, int64_t **itmp, uint16_t **ztmp)
{
    uint8_t *raw = (uint8_t *)scratch;
    *ftmp = (double *)scratch;
    *itmp = (int64_t *)(void *)(raw + 16u * n * sizeof(double));
    *ztmp = (uint16_t *)(void *)(raw + 16u * n * sizeof(double) + 2u * n * sizeof(int64_t));
}

int falcon_sign_expanded_api(uint8_t *sig, size_t *sig_len,
                             const uint8_t *msg, size_t msg_len,
                             const falcon_expanded_sk *esk,
                             const uint8_t *seed, size_t seed_len,
                             void *scratch, size_t sc_len)
{
    falcon_params p;
    falcon_prng rng;
    double *ftmp;
    int64_t *itmp;
    uint16_t *ztmp;
    uint8_t nonce[FALCON_NONCE_LEN];
    int16_t s2[1024];
    int rc;

    if (sig == NULL || sig_len == NULL || esk == NULL || seed == NULL ||
        scratch == NULL || !scratch_aligned(scratch)) {
        return FALCON_ERR_BADARG;
    }
    rc = falcon_get_params(esk->logn, &p);
    if (rc != FALCON_OK) return rc;
    if (*sig_len < p.sig_size || sc_len < FALCON_SIGN_TMP_SIZE(esk->logn)) {
        return FALCON_ERR_SIZE;
    }
    split_sign_scratch(scratch, p.n, &ftmp, &itmp, &ztmp);
    seed_prng_from_bytes(&rng, seed, seed_len);
    rc = falcon_sign_expanded(s2, nonce, msg, msg_len,
                              esk->f, esk->g, esk->F, esk->G,
                              esk->tree, p.sigma_min, p.sqnorm_bound, p.sig_size,
                              esk->logn, &rng, ftmp, itmp, ztmp, NULL, NULL);
    falcon_prng_wipe(&rng);
    if (rc == FALCON_OK) {
        rc = falcon_sig_encode_comp(sig, p.sig_size, nonce, s2, esk->logn);
        if (rc == FALCON_OK) {
            *sig_len = p.sig_size;
        }
    }
    return rc;
}

int falcon_sign(uint8_t *sig, size_t *sig_len,
                const uint8_t *msg, size_t msg_len,
                const uint8_t *sk, size_t sk_len,
                const uint8_t *seed, size_t seed_len,
                void *scratch, size_t sc_len)
{
    falcon_params p;
    falcon_prng rng;
    unsigned logn;
    size_t tree_sz, tree_bytes;
    int8_t f[1024], g[1024], F[1024], G[1024];
    double *tree_buf, *ftmp;
    int64_t *itmp;
    uint16_t *ztmp;
    uint8_t nonce[FALCON_NONCE_LEN];
    int16_t s2[1024];
    int rc;

    if (sig == NULL || sig_len == NULL || sk == NULL || seed == NULL ||
        scratch == NULL || !scratch_aligned(scratch) || sk_len < 1u) {
        return FALCON_ERR_BADARG;
    }
    if ((sk[0] & 0xF0u) != 0x50u) {
        return FALCON_ERR_FORMAT;
    }
    logn = (unsigned)(sk[0] & 0x0Fu);
    rc = falcon_get_params(logn, &p);
    if (rc != FALCON_OK) return rc;
    tree_sz = falcon_ffldl_treesize(logn);
    tree_bytes = tree_sz * sizeof(double);
    if (*sig_len < p.sig_size || sc_len < tree_bytes + FALCON_SIGN_TMP_SIZE(logn)) {
        return FALCON_ERR_SIZE;
    }
    tree_buf = (double *)scratch;
    split_sign_scratch((uint8_t *)scratch + tree_bytes, p.n, &ftmp, &itmp, &ztmp);

    rc = falcon_sk_decode(f, g, F, G, logn, sk, sk_len, ztmp);
    if (rc != FALCON_OK) {
        falcon_memzero(f, sizeof(f));
        falcon_memzero(g, sizeof(g));
        falcon_memzero(F, sizeof(F));
        falcon_memzero(G, sizeof(G));
        return rc;
    }
    seed_prng_from_bytes(&rng, seed, seed_len);
    rc = falcon_sign_dyn(s2, nonce, msg, msg_len, f, g, F,
                         p.sigma, p.sigma_min, p.sqnorm_bound, p.sig_size,
                         logn, &rng, tree_buf, ftmp, itmp, ztmp, NULL, NULL);
    falcon_prng_wipe(&rng);
    falcon_memzero(f, sizeof(f));
    falcon_memzero(g, sizeof(g));
    falcon_memzero(F, sizeof(F));
    falcon_memzero(G, sizeof(G));
    if (rc == FALCON_OK) {
        rc = falcon_sig_encode_comp(sig, p.sig_size, nonce, s2, logn);
        if (rc == FALCON_OK) {
            *sig_len = p.sig_size;
        }
    }
    return rc;
}

int falcon_verify(const uint8_t *sig, size_t sig_len,
                  const uint8_t *msg, size_t msg_len,
                  const uint8_t *pk, size_t pk_len,
                  void *scratch, size_t sc_len)
{
    falcon_params p;
    unsigned logn;
    uint16_t h[1024], c[1024];
    uint8_t nonce[FALCON_NONCE_LEN];
    int16_t s2[1024];
    int rc;

    if (sig == NULL || pk == NULL || scratch == NULL || !scratch_aligned(scratch) || pk_len < 1u) {
        return FALCON_ERR_BADARG;
    }
    if ((pk[0] & 0xF0u) != 0x00u) {
        return FALCON_ERR_FORMAT;
    }
    logn = (unsigned)(pk[0] & 0x0Fu);
    rc = falcon_get_params(logn, &p);
    if (rc != FALCON_OK) return rc;
    if (sc_len < FALCON_VERIFY_TMP_SIZE(logn)) {
        return FALCON_ERR_SIZE;
    }
    rc = falcon_pk_decode(h, logn, pk, pk_len);
    if (rc != FALCON_OK) return rc;
    rc = falcon_sig_decode(nonce, s2, logn, sig, sig_len, p.sig_size);
    if (rc != FALCON_OK) return rc;

    falcon_hash_to_point(c, nonce, FALCON_NONCE_LEN, msg, msg_len, logn);
    return falcon_verify_raw(c, s2, h, logn, p.sqnorm_bound, (uint16_t *)scratch);
}

int falcon_nist_sign(uint8_t *sm, size_t *sm_len,
                     const uint8_t *msg, size_t msg_len,
                     const uint8_t *sk, size_t sk_len,
                     const uint8_t *seed, size_t seed_len,
                     void *scratch, size_t sc_len)
{
    falcon_params p;
    falcon_prng rng;
    unsigned logn;
    size_t tree_sz, tree_bytes;
    int8_t f[1024], g[1024], F[1024], G[1024];
    double *tree_buf, *ftmp;
    int64_t *itmp;
    uint16_t *ztmp;
    uint8_t nonce[FALCON_NONCE_LEN];
    int16_t s2[1024];
    int rc;

    if (sm == NULL || sm_len == NULL || sk == NULL || seed == NULL ||
        scratch == NULL || !scratch_aligned(scratch) || sk_len < 1u) {
        return FALCON_ERR_BADARG;
    }
    if ((sk[0] & 0xF0u) != 0x50u) {
        return FALCON_ERR_FORMAT;
    }
    logn = (unsigned)(sk[0] & 0x0Fu);
    rc = falcon_get_params(logn, &p);
    if (rc != FALCON_OK) return rc;
    tree_sz = falcon_ffldl_treesize(logn);
    tree_bytes = tree_sz * sizeof(double);
    if (sc_len < tree_bytes + FALCON_SIGN_TMP_SIZE(logn)) {
        return FALCON_ERR_SIZE;
    }
    tree_buf = (double *)scratch;
    split_sign_scratch((uint8_t *)scratch + tree_bytes, p.n, &ftmp, &itmp, &ztmp);

    rc = falcon_sk_decode(f, g, F, G, logn, sk, sk_len, ztmp);
    if (rc != FALCON_OK) {
        falcon_memzero(f, sizeof(f));
        falcon_memzero(g, sizeof(g));
        falcon_memzero(F, sizeof(F));
        falcon_memzero(G, sizeof(G));
        return rc;
    }
    seed_prng_from_bytes(&rng, seed, seed_len);
    rc = falcon_sign_dyn(s2, nonce, msg, msg_len, f, g, F,
                         p.sigma, p.sigma_min, p.sqnorm_bound, p.sig_size,
                         logn, &rng, tree_buf, ftmp, itmp, ztmp, NULL, NULL);
    falcon_prng_wipe(&rng);
    falcon_memzero(f, sizeof(f));
    falcon_memzero(g, sizeof(g));
    falcon_memzero(F, sizeof(F));
    falcon_memzero(G, sizeof(G));
    if (rc != FALCON_OK) {
        return rc;
    }
    return falcon_nist_pack(sm, sm_len, nonce, msg, msg_len, s2, logn, p.nist_bytes - 42u);
}

int falcon_nist_open(uint8_t *msg, size_t *msg_len,
                     const uint8_t *sm, size_t sm_len,
                     const uint8_t *pk, size_t pk_len,
                     void *scratch, size_t sc_len)
{
    falcon_params p;
    unsigned logn;
    uint16_t h[1024], c[1024];
    uint8_t nonce[FALCON_NONCE_LEN];
    int16_t s2[1024];
    const uint8_t *m_ptr = NULL;
    size_t m_len = 0u;
    int rc;

    if (msg == NULL || msg_len == NULL || sm == NULL || pk == NULL ||
        scratch == NULL || !scratch_aligned(scratch) || pk_len < 1u) {
        return FALCON_ERR_BADARG;
    }
    if ((pk[0] & 0xF0u) != 0x00u) {
        return FALCON_ERR_FORMAT;
    }
    logn = (unsigned)(pk[0] & 0x0Fu);
    rc = falcon_get_params(logn, &p);
    if (rc != FALCON_OK) return rc;
    if (sc_len < FALCON_VERIFY_TMP_SIZE(logn)) {
        return FALCON_ERR_SIZE;
    }
    rc = falcon_pk_decode(h, logn, pk, pk_len);
    if (rc != FALCON_OK) return rc;
    rc = falcon_nist_unpack(nonce, s2, &m_ptr, &m_len, sm, sm_len, logn, p.nist_bytes - 42u);
    if (rc != FALCON_OK) return rc;

    falcon_hash_to_point(c, nonce, FALCON_NONCE_LEN, m_ptr, m_len, logn);
    rc = falcon_verify_raw(c, s2, h, logn, p.sqnorm_bound, (uint16_t *)scratch);
    if (rc != FALCON_OK) {
        return rc;
    }
    if (*msg_len < m_len) {
        return FALCON_ERR_SIZE;
    }
    if (m_len > 0u) {
        memmove(msg, m_ptr, m_len);
    }
    *msg_len = m_len;
    return FALCON_OK;
}
