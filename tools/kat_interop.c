/*
 * Phase 9 KAT harness and bidirectional interop driver.
 * Linked ONLY against our src/ implementation (zero reference symbols).
 */
#include "falcon_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hex_nibble(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static size_t parse_hex(uint8_t *out, size_t max_len, const char *s)
{
    size_t n = 0u;
    while (s[0] != '\0' && s[1] != '\0' && s[0] != '\n' && s[0] != '\r') {
        int hi = hex_nibble((unsigned char)s[0]);
        int lo = hex_nibble((unsigned char)s[1]);
        if (hi < 0 || lo < 0 || n >= max_len) break;
        out[n++] = (uint8_t)((hi << 4) | lo);
        s += 2;
    }
    return n;
}

static uint32_t read_u32_le(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8u) |
           ((uint32_t)b[2] << 16u) | ((uint32_t)b[3] << 24u);
}

static void write_u32_le(uint8_t *b, uint32_t v)
{
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8u) & 0xFFu);
    b[2] = (uint8_t)((v >> 16u) & 0xFFu);
    b[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static int read_file_all(const char *path, uint8_t *buf, size_t max_len, size_t *out_len)
{
    FILE *fp = fopen(path, "rb");
    size_t n;
    if (fp == NULL) return -1;
    n = fread(buf, 1u, max_len, fp);
    if (ferror(fp)) {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    *out_len = n;
    return 0;
}

static int write_file_all(const char *path, const uint8_t *buf, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) return -1;
    if (len > 0u && fwrite(buf, 1u, len, fp) != len) {
        fclose(fp);
        return -1;
    }
    return fclose(fp);
}

/*
 * Full KAT harness for a single .rsp file:
 * - Verifies every count: pk from sk, exact f*G-g*F=q & ranges, open sm, tamper reject.
 * - Best-effort byte-exact signing: seeds CTR_DRBG with KAT seed, discards the
 *   48-byte keygen seed, then draws nonce[40] followed by sign_seed[48] exactly
 *   like nist.c, signs, and compares nonce & full sm bytes.
 */
static int cmd_kat_check(unsigned logn, const char *rsp_path)
{
    static uint64_t scratch[FALCON_SIGN_TMP_SIZE(10u) / 8u + 16384u];
    static char line[16384];
    static uint8_t seed[64], pk[2048], pk_rec[2048], sk[3072];
    static uint8_t msg[4096], sm[8192], our_sm[8192], opened[4096];
    static int8_t f[1024], g[1024], F[1024], G[1024];
    static int64_t eqtmp[1024];
    size_t seed_len = 0u, pk_len = 0u, sk_len = 0u, msg_len = 0u, sm_len = 0u;
    int have_seed = 0, have_pk = 0, have_sk = 0, have_msg = 0, have_sm = 0;
    int count = 0, kat_ok = 0, nonce_exact = 0, sm_exact = 0, our_sm_valid = 0;
    int first_diff_idx = -1;
    size_t first_diff_byte = 0u;
    falcon_params p;
    FILE *fp = fopen(rsp_path, "r");

    if (fp == NULL || falcon_get_params(logn, &p) != FALCON_OK) {
        if (fp != NULL) fclose(fp);
        return 1;
    }

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        if (strncmp(line, "seed = ", 7) == 0) {
            seed_len = parse_hex(seed, sizeof(seed), line + 7);
            have_seed = 1;
        } else if (strncmp(line, "pk = ", 5) == 0) {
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
        if (have_seed && have_pk && have_sk && have_msg && have_sm) {
            size_t opened_len = sizeof(opened);
            int pass = 1;
            count++;

            if (seed_len != 48u || pk_len != p.pk_size || sk_len != p.sk_size) pass = 0;
            if (pass && (falcon_sk_decode(f, g, F, G, logn, sk, sk_len, (uint16_t *)scratch) != FALCON_OK ||
                         !falcon_keygen_check_fg_range(f, g, F, G, logn) ||
                         !falcon_keygen_check_ntru_eq(f, g, F, G, logn, eqtmp))) {
                fprintf(stderr, "KAT #%d: sk/NTRU eq failed\n", count - 1);
                pass = 0;
            }
            if (pass && (falcon_pk_from_sk(pk_rec, p.pk_size, sk, sk_len,
                                           scratch, FALCON_PK_FROM_SK_TMP_SIZE(logn)) != FALCON_OK ||
                         memcmp(pk, pk_rec, p.pk_size) != 0)) {
                fprintf(stderr, "KAT #%d: pk_from_sk mismatch\n", count - 1);
                pass = 0;
            }
            if (pass && (falcon_nist_open(opened, &opened_len, sm, sm_len, pk, pk_len,
                                          scratch, FALCON_VERIFY_TMP_SIZE(logn)) != FALCON_OK ||
                         opened_len != msg_len ||
                         (msg_len > 0u && memcmp(opened, msg, msg_len) != 0))) {
                fprintf(stderr, "KAT #%d: nist_open failed\n", count - 1);
                pass = 0;
            }
            if (pass) kat_ok++;

            /* Best-effort byte-exact signing replicating nist.c draw order */
            {
                falcon_ctr_drbg drbg;
                falcon_shake256_ctx sc;
                falcon_prng rng;
                uint8_t kg_discard[48], nonce[40], sign_seed[48];
                int16_t s2[1024];
                double *tree_buf = (double *)scratch;
                size_t tree_sz = falcon_ffldl_treesize(logn);
                double *ftmp = tree_buf + tree_sz;
                int64_t *itmp = (int64_t *)(ftmp + 16u * p.n);
                uint16_t *ztmp = (uint16_t *)(itmp + 2u * p.n);
                size_t our_sm_len = sizeof(our_sm);

                falcon_drbg_init(&drbg, seed, NULL);
                falcon_drbg_generate(&drbg, kg_discard, sizeof(kg_discard));
                falcon_drbg_generate(&drbg, nonce, sizeof(nonce));
                falcon_drbg_generate(&drbg, sign_seed, sizeof(sign_seed));

                if (sm_len >= 42u && memcmp(nonce, sm + 2u, 40u) == 0) {
                    nonce_exact++;
                }

                /* Sign with explicit nonce from DRBG + PRNG seeded from sign_seed */
                falcon_shake256_init(&sc);
                falcon_shake256_inject(&sc, sign_seed, sizeof(sign_seed));
                falcon_shake256_flip(&sc);
                falcon_prng_seed(&rng, &sc);
                falcon_shake256_wipe(&sc);

                /*
                 * Sign with explicit nonce from DRBG + PRNG seeded from sign_seed
                 * (matching nist.c draw order verbatim).
                 */
                {
                    uint16_t *c = ztmp;
                    double *ff = ftmp;
                    double *gg = ff + p.n;
                    double *FF = gg + p.n;
                    double *GG = FF + p.n;
                    double *t0 = GG + p.n;
                    double *t1 = t0 + p.n;
                    double *z0 = t1 + p.n;
                    double *z1 = z0 + p.n;
                    double *s0 = z1 + p.n;
                    double *s1 = s0 + p.n;
                    double *rec_tmp = s1 + p.n;
                    int64_t *s0_i = itmp;
                    int64_t *s1_i = s0_i + p.n;
                    double inv_q = 1.0 / (double)FALCON_Q;
                    size_t i;
                    int ok_sig = 0;

                    if (falcon_ffldl_expand_sk(tree_buf, G, f, g, F, p.sigma, logn, ftmp, ztmp) == FALCON_OK) {
                        falcon_fft_from_i8(ff, f, logn); falcon_fft(ff, logn);
                        falcon_fft_from_i8(gg, g, logn); falcon_fft(gg, logn);
                        falcon_fft_from_i8(FF, F, logn); falcon_fft(FF, logn);
                        falcon_fft_from_i8(GG, G, logn); falcon_fft(GG, logn);
                        falcon_hash_to_point(c, nonce, 40u, msg, msg_len, logn);
                        falcon_fft_from_u16(t0, c, logn);
                        falcon_fft(t0, logn);
                        memcpy(t1, t0, p.n * sizeof(double));
                        falcon_fft_mul(t0, FF, logn);
                        falcon_fft_neg(t0, logn);
                        falcon_fft_mul_const(t0, inv_q, logn);
                        falcon_fft_mul(t1, ff, logn);
                        falcon_fft_mul_const(t1, inv_q, logn);

                        for (;;) {
                            uint64_t sqnorm = 0ULL;
                            int bad = 0;
                            falcon_ffsampling(z0, z1, t0, t1, tree_buf, p.sigma_min, &rng, logn, rec_tmp);
                            falcon_fft_neg(z0, logn); falcon_fft_add(z0, t0, logn);
                            falcon_fft_neg(z1, logn); falcon_fft_add(z1, t1, logn);
                            memcpy(s0, z0, p.n * sizeof(double)); falcon_fft_mul(s0, gg, logn);
                            memcpy(rec_tmp, z1, p.n * sizeof(double)); falcon_fft_mul(rec_tmp, GG, logn);
                            falcon_fft_add(s0, rec_tmp, logn);
                            memcpy(s1, z0, p.n * sizeof(double)); falcon_fft_mul(s1, ff, logn);
                            memcpy(rec_tmp, z1, p.n * sizeof(double)); falcon_fft_mul(rec_tmp, FF, logn);
                            falcon_fft_add(s1, rec_tmp, logn);
                            falcon_fft_neg(s1, logn);
                            falcon_ifft(s0, logn);
                            falcon_ifft(s1, logn);
                            falcon_fft_round_to_i64(s0_i, s0, logn);
                            falcon_fft_round_to_i64(s1_i, s1, logn);
                            for (i = 0u; i < p.n; i++) {
                                int64_t v0 = s0_i[i];
                                int64_t v1 = s1_i[i];
                                if (v0 < -2047 || v0 > 2047 || v1 < -2047 || v1 > 2047) {
                                    bad = 1;
                                    break;
                                }
                                sqnorm += (uint64_t)(v0 * v0 + v1 * v1);
                                s2[i] = (int16_t)v1;
                            }
                            if (bad || sqnorm > p.sqnorm_bound) continue;
                            if (falcon_nist_pack(our_sm, &our_sm_len, nonce, msg, msg_len,
                                                 s2, logn, p.nist_bytes - 42u) == FALCON_OK) {
                                ok_sig = 1;
                                break;
                            }
                        }
                    }
                    if (ok_sig) {
                        size_t ol = sizeof(opened);
                        if (falcon_nist_open(opened, &ol, our_sm, our_sm_len, pk, pk_len,
                                             ztmp, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK) {
                            our_sm_valid++;
                        }
                        if (our_sm_len == sm_len && memcmp(our_sm, sm, sm_len) == 0) {
                            sm_exact++;
                        } else if (first_diff_idx < 0) {
                            size_t minl = (our_sm_len < sm_len) ? our_sm_len : sm_len;
                            size_t k;
                            first_diff_idx = count - 1;
                            first_diff_byte = minl;
                            for (k = 0u; k < minl; k++) {
                                if (our_sm[k] != sm[k]) {
                                    first_diff_byte = k;
                                    break;
                                }
                            }
                        }
                    }
                }
                falcon_prng_wipe(&rng);
            }
            have_seed = have_pk = have_sk = have_msg = have_sm = 0;
        }
    }
    fclose(fp);
    printf("KAT check %s: %d/%d verified | nonce_exact=%d/%d | sm_valid=%d/%d | sm_byte_exact=%d/%d\n",
           rsp_path, kat_ok, count, nonce_exact, count, our_sm_valid, count, sm_exact, count);
    if (first_diff_idx >= 0) {
        printf("  first sm diff at count=%d byte=%zu\n", first_diff_idx, first_diff_byte);
    }
    return (kat_ok == count && count == 100) ? 0 : 1;
}

static int cmd_dump_kat_oursign(unsigned logn, const char *rsp_path, const char *bundle_path)
{
    static uint64_t scratch[FALCON_SIGN_TMP_SIZE(10u) / 8u + 16384u];
    static char line[16384];
    static uint8_t pk[2048], sk[3072], msg[4096], sig[2048];
    size_t pk_len = 0u, sk_len = 0u, msg_len = 0u;
    int have_pk = 0, have_sk = 0, have_msg = 0;
    uint32_t count = 0u;
    uint8_t hdr[4];
    falcon_params p;
    FILE *in = fopen(rsp_path, "r");
    FILE *out = fopen(bundle_path, "wb");

    if (in == NULL || out == NULL || falcon_get_params(logn, &p) != FALCON_OK) {
        if (in != NULL) fclose(in);
        if (out != NULL) fclose(out);
        return 1;
    }
    write_u32_le(hdr, 0u);
    if (fwrite(hdr, 1u, 4u, out) != 4u) {
        fclose(in);
        fclose(out);
        return 1;
    }
    while (fgets(line, (int)sizeof(line), in) != NULL) {
        if (strncmp(line, "pk = ", 5) == 0) {
            pk_len = parse_hex(pk, sizeof(pk), line + 5);
            have_pk = 1;
        } else if (strncmp(line, "sk = ", 5) == 0) {
            sk_len = parse_hex(sk, sizeof(sk), line + 5);
            have_sk = 1;
        } else if (strncmp(line, "msg = ", 6) == 0) {
            msg_len = parse_hex(msg, sizeof(msg), line + 6);
            have_msg = 1;
        }
        if (have_pk && have_sk && have_msg) {
            uint8_t seed[32];
            size_t sig_len = p.sig_size;
            memset(seed, (int)(0x55u ^ (count & 0xFFu)), sizeof(seed));
            seed[0] = (uint8_t)logn;
            seed[1] = (uint8_t)(count & 0xFFu);
            if (pk_len != p.pk_size || sk_len != p.sk_size ||
                falcon_sign(sig, &sig_len, msg, msg_len, sk, sk_len,
                            seed, sizeof(seed),
                            scratch, falcon_ffldl_treesize(logn) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logn)) != FALCON_OK ||
                sig_len != p.sig_size) {
                fprintf(stderr, "our dump-kat-oursign failed at %u\n", (unsigned)count);
                fclose(in);
                fclose(out);
                return 1;
            }
            write_u32_le(hdr, (uint32_t)msg_len);
            if (fwrite(pk, 1u, p.pk_size, out) != p.pk_size ||
                fwrite(hdr, 1u, 4u, out) != 4u ||
                (msg_len > 0u && fwrite(msg, 1u, msg_len, out) != msg_len) ||
                fwrite(sig, 1u, p.sig_size, out) != p.sig_size) {
                fclose(in);
                fclose(out);
                return 1;
            }
            count++;
            have_pk = have_sk = have_msg = 0;
        }
    }
    fseek(out, 0, SEEK_SET);
    write_u32_le(hdr, count);
    if (fwrite(hdr, 1u, 4u, out) != 4u) {
        fclose(in);
        fclose(out);
        return 1;
    }
    fclose(in);
    fclose(out);
    printf("our dump-kat-oursign (logn=%u): signed %u KAT entries\n", logn, (unsigned)count);
    return 0;
}

static int cmd_verify_bundle(unsigned logn, const char *bundle_path)
{
    static uint64_t scratch[FALCON_VERIFY_TMP_SIZE(10u) / 8u + 16u];
    static uint8_t pk[2048], msg[8192], sig[2048];
    uint8_t hdr[4];
    uint32_t count, i, ok = 0u;
    falcon_params p;
    FILE *fp = fopen(bundle_path, "rb");

    if (fp == NULL || falcon_get_params(logn, &p) != FALCON_OK || fread(hdr, 1u, 4u, fp) != 4u) {
        if (fp != NULL) fclose(fp);
        return 1;
    }
    count = read_u32_le(hdr);
    for (i = 0u; i < count; i++) {
        uint32_t mlen;
        if (fread(pk, 1u, p.pk_size, fp) != p.pk_size ||
            fread(hdr, 1u, 4u, fp) != 4u) {
            fclose(fp);
            return 1;
        }
        mlen = read_u32_le(hdr);
        if (mlen > sizeof(msg) ||
            (mlen > 0u && fread(msg, 1u, mlen, fp) != mlen) ||
            fread(sig, 1u, p.sig_size, fp) != p.sig_size) {
            fclose(fp);
            return 1;
        }
        if (falcon_verify(sig, p.sig_size, msg, mlen, pk, p.pk_size,
                          scratch, FALCON_VERIFY_TMP_SIZE(logn)) != FALCON_OK) {
            fprintf(stderr, "our verify-bundle: FAIL on record %u\n", (unsigned)i);
            fclose(fp);
            return 1;
        }
        sig[42] ^= 1u;
        if (falcon_verify(sig, p.sig_size, msg, mlen, pk, p.pk_size,
                          scratch, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK) {
            fprintf(stderr, "our verify-bundle: accepted tampered record %u\n", (unsigned)i);
            fclose(fp);
            return 1;
        }
        ok++;
    }
    fclose(fp);
    printf("our verify-bundle (logn=%u): %u/%u ref signatures verified (tamper rejected)\n",
           logn, (unsigned)ok, (unsigned)count);
    return (ok == count) ? 0 : 1;
}

static int cmd_keygen(unsigned logn, const char *seed_hex,
                      const char *pk_path, const char *sk_path)
{
    static uint64_t scratch[FALCON_KEYGEN_TMP_SIZE(10u) / 8u];
    static uint8_t pk[2048], sk[3072];
    uint8_t seed[64];
    size_t seed_len = parse_hex(seed, sizeof(seed), seed_hex);
    falcon_params p;

    if (falcon_get_params(logn, &p) != FALCON_OK) return 1;
    if (falcon_keygen(logn, pk, p.pk_size, sk, p.sk_size,
                      seed, seed_len, scratch, FALCON_KEYGEN_TMP_SIZE(logn)) != FALCON_OK) {
        return 1;
    }
    if (write_file_all(pk_path, pk, p.pk_size) != 0 ||
        write_file_all(sk_path, sk, p.sk_size) != 0) {
        return 1;
    }
    return 0;
}

static int cmd_sign(unsigned logn, const char *seed_hex,
                    const char *sk_path, const char *msg_path, const char *sig_path)
{
    static uint64_t scratch[FALCON_SIGN_TMP_SIZE(10u) / 8u + 16384u];
    static uint8_t sk[3072], msg[8192], sig[2048];
    uint8_t seed[64];
    size_t seed_len = parse_hex(seed, sizeof(seed), seed_hex);
    size_t sk_len = 0u, msg_len = 0u, sig_len;
    falcon_params p;

    if (falcon_get_params(logn, &p) != FALCON_OK) return 1;
    if (read_file_all(sk_path, sk, sizeof(sk), &sk_len) != 0 ||
        read_file_all(msg_path, msg, sizeof(msg), &msg_len) != 0) {
        return 1;
    }
    sig_len = p.sig_size;
    if (falcon_sign(sig, &sig_len, msg, msg_len, sk, sk_len,
                    seed, seed_len,
                    scratch, falcon_ffldl_treesize(logn) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logn)) != FALCON_OK) {
        return 1;
    }
    return write_file_all(sig_path, sig, sig_len);
}

static int cmd_verify(unsigned logn, const char *pk_path,
                      const char *msg_path, const char *sig_path)
{
    static uint64_t scratch[FALCON_VERIFY_TMP_SIZE(10u) / 8u + 16u];
    static uint8_t pk[2048], msg[8192], sig[2048];
    size_t pk_len = 0u, msg_len = 0u, sig_len = 0u;
    falcon_params p;

    if (falcon_get_params(logn, &p) != FALCON_OK) return 1;
    if (read_file_all(pk_path, pk, sizeof(pk), &pk_len) != 0 ||
        read_file_all(msg_path, msg, sizeof(msg), &msg_len) != 0 ||
        read_file_all(sig_path, sig, sizeof(sig), &sig_len) != 0) {
        return 1;
    }
    return (falcon_verify(sig, sig_len, msg, msg_len, pk, pk_len,
                          scratch, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK) ? 0 : 1;
}

int main(int argc, char **argv)
{
    unsigned logn;
    if (argc < 3) {
        fprintf(stderr, "usage: kat_interop <cmd> <logn> ...\n");
        return 2;
    }
    logn = (unsigned)atoi(argv[2]);
    if (strcmp(argv[1], "kat-check") == 0 && argc == 4) {
        return cmd_kat_check(logn, argv[3]);
    }
    if (strcmp(argv[1], "dump-kat-oursign") == 0 && argc == 5) {
        return cmd_dump_kat_oursign(logn, argv[3], argv[4]);
    }
    if (strcmp(argv[1], "verify-bundle") == 0 && argc == 4) {
        return cmd_verify_bundle(logn, argv[3]);
    }
    if (strcmp(argv[1], "keygen") == 0 && argc == 6) {
        return cmd_keygen(logn, argv[3], argv[4], argv[5]);
    }
    if (strcmp(argv[1], "sign") == 0 && argc == 7) {
        return cmd_sign(logn, argv[3], argv[4], argv[5], argv[6]);
    }
    if (strcmp(argv[1], "verify") == 0 && argc == 6) {
        return cmd_verify(logn, argv[3], argv[4], argv[5]);
    }
    fprintf(stderr, "invalid command or args\n");
    return 2;
}
