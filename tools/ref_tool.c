/*
 * Standalone interoperability wrapper linked ONLY against refs/falcon-impl.
 * Exchanges keys, messages, and signatures with our implementation via files.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "falcon.h"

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

static int cmd_keygen(unsigned logn, const char *seed_hex,
                      const char *pk_path, const char *sk_path)
{
    static uint8_t tmp[FALCON_TMPSIZE_KEYGEN(10)];
    static uint8_t pk[FALCON_PUBKEY_SIZE(10)], sk[FALCON_PRIVKEY_SIZE(10)];
    uint8_t seed[64];
    size_t seed_len = parse_hex(seed, sizeof(seed), seed_hex);
    shake256_context rng;
    int r;

    shake256_init_prng_from_seed(&rng, seed, seed_len);
    r = falcon_keygen_make(&rng, logn, sk, FALCON_PRIVKEY_SIZE(logn),
                           pk, FALCON_PUBKEY_SIZE(logn),
                           tmp, FALCON_TMPSIZE_KEYGEN(logn));
    if (r != 0) {
        fprintf(stderr, "ref falcon_keygen_make failed: %d\n", r);
        return 1;
    }
    if (write_file_all(pk_path, pk, FALCON_PUBKEY_SIZE(logn)) != 0 ||
        write_file_all(sk_path, sk, FALCON_PRIVKEY_SIZE(logn)) != 0) {
        fprintf(stderr, "ref keygen write failed\n");
        return 1;
    }
    return 0;
}

static int cmd_sign(unsigned logn, const char *seed_hex,
                    const char *sk_path, const char *msg_path, const char *sig_path)
{
    static uint8_t tmp[FALCON_TMPSIZE_SIGNDYN(10)];
    static uint8_t sk[FALCON_PRIVKEY_SIZE(10)], msg[8192], sig[FALCON_SIG_PADDED_SIZE(10)];
    uint8_t seed[64];
    size_t sk_len = 0u, msg_len = 0u, sig_len = FALCON_SIG_PADDED_SIZE(logn);
    size_t seed_len = parse_hex(seed, sizeof(seed), seed_hex);
    shake256_context rng;
    int r;

    if (read_file_all(sk_path, sk, sizeof(sk), &sk_len) != 0 ||
        read_file_all(msg_path, msg, sizeof(msg), &msg_len) != 0) {
        return 1;
    }
    shake256_init_prng_from_seed(&rng, seed, seed_len);
    r = falcon_sign_dyn(&rng, sig, &sig_len, FALCON_SIG_PADDED,
                        sk, sk_len, msg, msg_len,
                        tmp, FALCON_TMPSIZE_SIGNDYN(logn));
    if (r != 0) {
        fprintf(stderr, "ref falcon_sign_dyn failed: %d\n", r);
        return 1;
    }
    if (write_file_all(sig_path, sig, sig_len) != 0) {
        return 1;
    }
    return 0;
}

static int cmd_verify(unsigned logn, const char *pk_path,
                      const char *msg_path, const char *sig_path)
{
    static uint8_t tmp[FALCON_TMPSIZE_VERIFY(10)];
    static uint8_t pk[FALCON_PUBKEY_SIZE(10)], msg[8192], sig[FALCON_SIG_PADDED_SIZE(10)];
    size_t pk_len = 0u, msg_len = 0u, sig_len = 0u;
    int r;

    if (read_file_all(pk_path, pk, sizeof(pk), &pk_len) != 0 ||
        read_file_all(msg_path, msg, sizeof(msg), &msg_len) != 0 ||
        read_file_all(sig_path, sig, sizeof(sig), &sig_len) != 0) {
        return 1;
    }
    r = falcon_verify(sig, sig_len, FALCON_SIG_PADDED, pk, pk_len,
                      msg, msg_len, tmp, FALCON_TMPSIZE_VERIFY(logn));
    if (r != 0) {
        fprintf(stderr, "ref falcon_verify failed: %d\n", r);
        return 1;
    }
    return 0;
}

/*
 * Batch verify bundle produced by kat_interop:
 *   count (u32 LE), then for each record:
 *     pk (pk_size bytes), msg_len (u32 LE), msg (msg_len bytes), sig (sig_size bytes)
 */
static int cmd_batch_verify(unsigned logn, const char *bundle_path)
{
    static uint8_t tmp[FALCON_TMPSIZE_VERIFY(10)];
    static uint8_t pk[FALCON_PUBKEY_SIZE(10)], msg[8192], sig[FALCON_SIG_PADDED_SIZE(10)];
    uint8_t hdr[4];
    size_t pk_sz = FALCON_PUBKEY_SIZE(logn);
    size_t sig_sz = FALCON_SIG_PADDED_SIZE(logn);
    uint32_t count, i, ok = 0u;
    FILE *fp = fopen(bundle_path, "rb");

    if (fp == NULL || fread(hdr, 1u, 4u, fp) != 4u) {
        fprintf(stderr, "ref batch-verify: cannot open %s\n", bundle_path);
        if (fp != NULL) fclose(fp);
        return 1;
    }
    count = read_u32_le(hdr);
    for (i = 0u; i < count; i++) {
        uint32_t mlen;
        if (fread(pk, 1u, pk_sz, fp) != pk_sz ||
            fread(hdr, 1u, 4u, fp) != 4u) {
            fclose(fp);
            return 1;
        }
        mlen = read_u32_le(hdr);
        if (mlen > sizeof(msg) ||
            (mlen > 0u && fread(msg, 1u, mlen, fp) != mlen) ||
            fread(sig, 1u, sig_sz, fp) != sig_sz) {
            fclose(fp);
            return 1;
        }
        if (falcon_verify(sig, sig_sz, FALCON_SIG_PADDED, pk, pk_sz,
                          msg, mlen, tmp, FALCON_TMPSIZE_VERIFY(logn)) != 0) {
            fprintf(stderr, "ref batch-verify: FAIL on record %u\n", (unsigned)i);
            fclose(fp);
            return 1;
        }
        /* Confirm 1-bit tamper is rejected */
        sig[42] ^= 1u;
        if (falcon_verify(sig, sig_sz, FALCON_SIG_PADDED, pk, pk_sz,
                          msg, mlen, tmp, FALCON_TMPSIZE_VERIFY(logn)) == 0) {
            fprintf(stderr, "ref batch-verify: accepted tampered record %u\n", (unsigned)i);
            fclose(fp);
            return 1;
        }
        ok++;
    }
    fclose(fp);
    printf("ref batch-verify (logn=%u): %u/%u our signatures verified (tamper rejected)\n",
           logn, (unsigned)ok, (unsigned)count);
    return (ok == count) ? 0 : 1;
}

/*
 * Batch sign KAT .rsp entries with reference falcon_sign_dyn (FALCON_SIG_PADDED),
 * writing bundle for kat_interop verify-bundle.
 */
static int cmd_batch_sign_kat(unsigned logn, const char *rsp_path, const char *bundle_path)
{
    static uint8_t tmp[FALCON_TMPSIZE_SIGNDYN(10)];
    static char line[16384];
    static uint8_t pk[FALCON_PUBKEY_SIZE(10)], sk[FALCON_PRIVKEY_SIZE(10)];
    static uint8_t msg[4096], sig[FALCON_SIG_PADDED_SIZE(10)];
    size_t pk_sz = FALCON_PUBKEY_SIZE(logn), sk_sz = FALCON_PRIVKEY_SIZE(logn);
    size_t sig_sz = FALCON_SIG_PADDED_SIZE(logn);
    size_t pk_len = 0u, sk_len = 0u, msg_len = 0u;
    int have_pk = 0, have_sk = 0, have_msg = 0;
    uint32_t count = 0u;
    uint8_t hdr[4];
    FILE *in = fopen(rsp_path, "r");
    FILE *out = fopen(bundle_path, "wb");

    if (in == NULL || out == NULL) {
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
            shake256_context rng;
            size_t slen = sig_sz;
            memset(seed, (int)(0xA0u ^ (count & 0xFFu)), sizeof(seed));
            seed[0] = (uint8_t)logn;
            seed[1] = (uint8_t)(count & 0xFFu);
            shake256_init_prng_from_seed(&rng, seed, sizeof(seed));
            if (pk_len != pk_sz || sk_len != sk_sz ||
                falcon_sign_dyn(&rng, sig, &slen, FALCON_SIG_PADDED,
                                sk, sk_len, msg, msg_len,
                                tmp, FALCON_TMPSIZE_SIGNDYN(logn)) != 0 ||
                slen != sig_sz) {
                fprintf(stderr, "ref batch-sign-kat failed at %u\n", (unsigned)count);
                fclose(in);
                fclose(out);
                return 1;
            }
            write_u32_le(hdr, (uint32_t)msg_len);
            if (fwrite(pk, 1u, pk_sz, out) != pk_sz ||
                fwrite(hdr, 1u, 4u, out) != 4u ||
                (msg_len > 0u && fwrite(msg, 1u, msg_len, out) != msg_len) ||
                fwrite(sig, 1u, sig_sz, out) != sig_sz) {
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
    printf("ref batch-sign-kat (logn=%u): signed %u KAT entries\n", logn, (unsigned)count);
    return 0;
}

/*
 * Differential batch verify:
 *   Reads: pk (pk_size), msg_len (u32 LE), msg (msg_len), count (u32 LE),
 *          then count records of: sig_len (u32 LE), sig (sig_len bytes).
 *   Writes: count bytes (1 = accept, 0 = reject) using sig_type = FALCON_SIG_PADDED.
 */
static int cmd_diff_verify(unsigned logn, const char *in_path, const char *out_path)
{
    static uint8_t tmp[FALCON_TMPSIZE_VERIFY(10)];
    static uint8_t pk[FALCON_PUBKEY_SIZE(10)], msg[4096], sig[4096];
    uint8_t hdr[4];
    size_t pk_sz = FALCON_PUBKEY_SIZE(logn);
    uint32_t mlen, count, i;
    FILE *in = fopen(in_path, "rb");
    FILE *out = fopen(out_path, "wb");

    if (in == NULL || out == NULL) {
        if (in != NULL) fclose(in);
        if (out != NULL) fclose(out);
        return 1;
    }
    if (fread(pk, 1u, pk_sz, in) != pk_sz || fread(hdr, 1u, 4u, in) != 4u) {
        fclose(in); fclose(out);
        return 1;
    }
    mlen = read_u32_le(hdr);
    if (mlen > sizeof(msg) || (mlen > 0u && fread(msg, 1u, mlen, in) != mlen) ||
        fread(hdr, 1u, 4u, in) != 4u) {
        fclose(in); fclose(out);
        return 1;
    }
    count = read_u32_le(hdr);
    for (i = 0u; i < count; i++) {
        uint32_t slen;
        uint8_t res;
        if (fread(hdr, 1u, 4u, in) != 4u) {
            fclose(in); fclose(out);
            return 1;
        }
        slen = read_u32_le(hdr);
        if (slen > sizeof(sig) || (slen > 0u && fread(sig, 1u, slen, in) != slen)) {
            fclose(in); fclose(out);
            return 1;
        }
        res = (falcon_verify(sig, slen, FALCON_SIG_PADDED, pk, pk_sz,
                             msg, mlen, tmp, FALCON_TMPSIZE_VERIFY(logn)) == 0) ? 1u : 0u;
        if (fwrite(&res, 1u, 1u, out) != 1u) {
            fclose(in); fclose(out);
            return 1;
        }
    }
    fclose(in);
    fclose(out);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: ref_tool <cmd> <logn> ...\n");
        return 2;
    }
    {
        unsigned logn = (unsigned)atoi(argv[2]);
        if (logn != 9u && logn != 10u) {
            fprintf(stderr, "logn must be 9 or 10\n");
            return 2;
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
        if (strcmp(argv[1], "batch-verify") == 0 && argc == 4) {
            return cmd_batch_verify(logn, argv[3]);
        }
        if (strcmp(argv[1], "batch-sign-kat") == 0 && argc == 5) {
            return cmd_batch_sign_kat(logn, argv[3], argv[4]);
        }
        if (strcmp(argv[1], "diff-verify") == 0 && argc == 5) {
            return cmd_diff_verify(logn, argv[3], argv[4]);
        }
    }
    fprintf(stderr, "invalid command or args\n");
    return 2;
}
