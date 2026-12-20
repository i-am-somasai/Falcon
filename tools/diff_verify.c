/*
 * Differential verifier driver (Stage D.4):
 * Generates N mutated signatures (bit flips, truncations, trailing bytes,
 * padding changes, header changes, plus periodic valid originals) for
 * Falcon-512 and Falcon-1024, runs our falcon_verify, writes the batch for
 * tools/ref_tool diff-verify, and compares every accept/reject verdict.
 */
#include "falcon_internal.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t g_rng = 0x517CC1B727220A95ULL;

static uint64_t rng_u64(void)
{
    uint64_t x = g_rng;
    x ^= x << 13u;
    x ^= x >> 7u;
    x ^= x << 17u;
    g_rng = x;
    return x;
}

static void write_u32_le(uint8_t *b, uint32_t v)
{
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8u) & 0xFFu);
    b[2] = (uint8_t)((v >> 16u) & 0xFFu);
    b[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static size_t gen_mutated_sig(uint8_t *out, const uint8_t *valid, size_t vsz, unsigned logn, size_t idx)
{
    uint32_t mode;
    size_t len = vsz;
    memcpy(out, valid, vsz);

    /* Keep 1% valid unmodified signatures to verify accept agreement too. */
    if ((idx % 100u) == 0u) {
        return vsz;
    }
    mode = (uint32_t)(rng_u64() % 5u);
    if (mode == 0u) {
        /* 1..3 bit flips anywhere */
        unsigned nf = 1u + (unsigned)(rng_u64() % 3u);
        unsigned k;
        for (k = 0u; k < nf; k++) {
            size_t pos = (size_t)(rng_u64() % vsz);
            out[pos] ^= (uint8_t)(1u << (rng_u64() % 8u));
        }
    } else if (mode == 1u) {
        /* Truncation */
        len = (size_t)(rng_u64() % vsz);
    } else if (mode == 2u) {
        /* Trailing bytes */
        size_t extra = 1u + (size_t)(rng_u64() % 8u);
        size_t k;
        for (k = 0u; k < extra; k++) {
            out[vsz + k] = (uint8_t)(rng_u64() & 0xFFu);
        }
        len = vsz + extra;
    } else if (mode == 3u) {
        /* Padding tail mutations (last 16 bytes) */
        size_t pos = vsz - 1u - (size_t)(rng_u64() % 16u);
        out[pos] ^= (uint8_t)(1u + (rng_u64() % 255u));
    } else {
        /* Header mutations (including 0x20/0x30/0x40/0x50 + logn/wrong logn) */
        static const uint8_t hdrs[8] = { 0x00u, 0x20u, 0x30u, 0x40u, 0x50u, 0x31u, 0x39u, 0xFFu };
        uint8_t h = hdrs[rng_u64() % 8u];
        if ((rng_u64() & 1u) == 0u) {
            out[0] = (uint8_t)((h & 0xF0u) | logn);
        } else {
            out[0] = h;
        }
    }
    return len;
}

int main(int argc, char **argv)
{
    unsigned logn;
    size_t count;
    const char *batch_path, *ours_path, *ref_path;
    static uint64_t sc[FALCON_KEYGEN_TMP_SIZE(10u) / 8u];
    static uint8_t pk[2048], sk[3072], sig[2048], mut[2100];
    static const uint8_t msg[] = "Differential verification test payload";
    size_t msg_len = sizeof(msg) - 1u;
    falcon_params p;
    uint8_t kseed[32], sseed[32], hdr[4];
    size_t slen, i;

    if (argc == 5 && strcmp(argv[1], "gen") == 0) {
        /* gen <logn> <count> <batch_out> */
        fprintf(stderr, "use: diff_verify gen <logn> <count> <batch_out> <ours_out> OR compare <ours> <ref> <count>\n");
        return 2;
    }
    if (argc == 6 && strcmp(argv[1], "gen") == 0) {
        FILE *fb, *fo;
        size_t our_acc = 0u;
        logn = (unsigned)atoi(argv[2]);
        count = (size_t)strtoull(argv[3], NULL, 10);
        batch_path = argv[4];
        ours_path = argv[5];
        if (falcon_get_params(logn, &p) != FALCON_OK) return 1;
        memset(kseed, (int)(0x61u + logn), sizeof(kseed));
        memset(sseed, (int)(0x91u + logn), sizeof(sseed));
        if (falcon_keygen(logn, pk, p.pk_size, sk, p.sk_size,
                          kseed, sizeof(kseed), sc, FALCON_KEYGEN_TMP_SIZE(logn)) != FALCON_OK) return 1;
        slen = p.sig_size;
        if (falcon_sign(sig, &slen, msg, msg_len, sk, p.sk_size,
                        sseed, sizeof(sseed), sc,
                        falcon_ffldl_treesize(logn) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logn)) != FALCON_OK) return 1;

        fb = fopen(batch_path, "wb");
        fo = fopen(ours_path, "wb");
        if (!fb || !fo) return 1;
        if (fwrite(pk, 1u, p.pk_size, fb) != p.pk_size) return 1;
        write_u32_le(hdr, (uint32_t)msg_len);
        if (fwrite(hdr, 1u, 4u, fb) != 4u || fwrite(msg, 1u, msg_len, fb) != msg_len) return 1;
        write_u32_le(hdr, (uint32_t)count);
        if (fwrite(hdr, 1u, 4u, fb) != 4u) return 1;

        for (i = 0u; i < count; i++) {
            size_t mlen = gen_mutated_sig(mut, sig, p.sig_size, logn, i);
            uint8_t v = (falcon_verify(mut, mlen, msg, msg_len, pk, p.pk_size,
                                       sc, FALCON_VERIFY_TMP_SIZE(logn)) == FALCON_OK) ? 1u : 0u;
            our_acc += (size_t)v;
            write_u32_le(hdr, (uint32_t)mlen);
            if (fwrite(hdr, 1u, 4u, fb) != 4u ||
                (mlen > 0u && fwrite(mut, 1u, mlen, fb) != mlen) ||
                fwrite(&v, 1u, 1u, fo) != 1u) {
                fclose(fb); fclose(fo);
                return 1;
            }
        }
        fclose(fb);
        fclose(fo);
        printf("diff_verify gen (logn=%u): generated %zu mutations (ours accepted %zu)\n",
               logn, count, our_acc);
        return 0;
    }
    if (argc == 5 && strcmp(argv[1], "compare") == 0) {
        FILE *fo, *fr;
        size_t total = 0u, agree = 0u, disagree = 0u;
        size_t o_acc = 0u, r_acc = 0u, o_only = 0u, r_only = 0u;
        int co, cr;
        ours_path = argv[2];
        ref_path = argv[3];
        count = (size_t)strtoull(argv[4], NULL, 10);
        fo = fopen(ours_path, "rb");
        fr = fopen(ref_path, "rb");
        if (!fo || !fr) return 1;
        while ((co = fgetc(fo)) != EOF && (cr = fgetc(fr)) != EOF) {
            total++;
            o_acc += (co != 0) ? 1u : 0u;
            r_acc += (cr != 0) ? 1u : 0u;
            if (co == cr) {
                agree++;
            } else {
                disagree++;
                if (co != 0) o_only++;
                else r_only++;
            }
        }
        fclose(fo);
        fclose(fr);
        printf("diff_verify compare: total=%zu/%zu agree=%zu disagree=%zu (ours_acc=%zu ref_acc=%zu ours_only=%zu ref_only=%zu)\n",
               total, count, agree, disagree, o_acc, r_acc, o_only, r_only);
        return (total == count && disagree == 0u) ? 0 : 1;
    }
    fprintf(stderr, "invalid args\n");
    return 2;
}
