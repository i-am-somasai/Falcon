#define _POSIX_C_SOURCE 200809L
#include "falcon.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t read_tsc(void)
{
#if defined(__x86_64__) || defined(_M_X64)
    unsigned lo, hi;
    __asm__ __volatile__("lfence; rdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32u) | (uint64_t)lo;
#else
    return 0ULL;
#endif
}

static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static int cmp_double(const void *a, const void *b)
{
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

static void print_stats(const char *label, unsigned n, double *ns, uint64_t *cyc, size_t count)
{
    double sum = 0.0, sq = 0.0, med, mn, mx, mean, sd, ops, cmed;
    double *cd = (double *)malloc(count * sizeof(double));
    size_t i;

    qsort(ns, count, sizeof(double), cmp_double);
    for (i = 0u; i < count; i++) {
        sum += ns[i];
        cd[i] = (double)cyc[i];
    }
    qsort(cd, count, sizeof(double), cmp_double);
    mean = sum / (double)count;
    for (i = 0u; i < count; i++) {
        double d = ns[i] - mean;
        sq += d * d;
    }
    sd = sqrt(sq / (double)count);
    med = ns[count / 2u];
    mn = ns[0];
    mx = ns[count - 1u];
    cmed = cd[count / 2u];
    ops = 1e9 / med;
    printf("| %-13s | %4u | %8.3f ms | %8.3f | %8.3f | %8.3f | %10.1f | %10.0f |\n",
           label, n, med * 1e-6, mn * 1e-6, mx * 1e-6, sd * 1e-6, ops, cmed);
    free(cd);
}

static void bench_degree(unsigned logn)
{
    static uint8_t tmp[FALCON_TMPSIZE_SIGNDYN(10)];
    static uint8_t pk[FALCON_PUBKEY_SIZE(10)], sk[FALCON_PRIVKEY_SIZE(10)];
    static uint8_t expkey[FALCON_EXPANDEDKEY_SIZE(10)];
    static uint8_t sig[FALCON_SIG_PADDED_SIZE(10)];
    static const uint8_t msg[] = "Falcon benchmark message payload";
    size_t msg_len = sizeof(msg) - 1u;
    size_t pk_sz = FALCON_PUBKEY_SIZE(logn), sk_sz = FALCON_PRIVKEY_SIZE(logn);
    size_t sig_sz = FALCON_SIG_PADDED_SIZE(logn);
    unsigned n = 1u << logn;
    const size_t n_kg = 30u, n_op = 200u;
    double ns[200];
    uint64_t cyc[200];
    uint8_t seed[32];
    shake256_context rng;
    size_t sig_len, i;

    /* keygen */
    for (i = 0u; i < 2u; i++) {
        memset(seed, (int)(0x10u + i), sizeof(seed));
        shake256_init_prng_from_seed(&rng, seed, sizeof(seed));
        if (falcon_keygen_make(&rng, logn, sk, sk_sz, pk, pk_sz, tmp, FALCON_TMPSIZE_KEYGEN(logn)) != 0) exit(1);
    }
    for (i = 0u; i < n_kg; i++) {
        double t0, t1; uint64_t c0, c1;
        memset(seed, (int)(0x20u + i), sizeof(seed));
        shake256_init_prng_from_seed(&rng, seed, sizeof(seed));
        t0 = now_ns(); c0 = read_tsc();
        if (falcon_keygen_make(&rng, logn, sk, sk_sz, pk, pk_sz, tmp, FALCON_TMPSIZE_KEYGEN(logn)) != 0) exit(1);
        c1 = read_tsc(); t1 = now_ns();
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("keygen", n, ns, cyc, n_kg);

    /* expand_sk */
    for (i = 0u; i < 10u; i++) {
        if (falcon_expand_privkey(expkey, FALCON_EXPANDEDKEY_SIZE(logn), sk, sk_sz,
                                  tmp, FALCON_TMPSIZE_EXPANDPRIV(logn)) != 0) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0 = now_ns(); uint64_t c0 = read_tsc();
        if (falcon_expand_privkey(expkey, FALCON_EXPANDEDKEY_SIZE(logn), sk, sk_sz,
                                  tmp, FALCON_TMPSIZE_EXPANDPRIV(logn)) != 0) exit(1);
        uint64_t c1 = read_tsc(); double t1 = now_ns();
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("expand_sk", n, ns, cyc, n_op);

    /* sign_dyn */
    for (i = 0u; i < 10u; i++) {
        memset(seed, (int)(0x40u + i), sizeof(seed));
        shake256_init_prng_from_seed(&rng, seed, sizeof(seed));
        sig_len = sig_sz;
        if (falcon_sign_dyn(&rng, sig, &sig_len, FALCON_SIG_PADDED, sk, sk_sz,
                            msg, msg_len, tmp, FALCON_TMPSIZE_SIGNDYN(logn)) != 0) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0, t1; uint64_t c0, c1;
        memset(seed, (int)i, sizeof(seed));
        shake256_init_prng_from_seed(&rng, seed, sizeof(seed));
        sig_len = sig_sz;
        t0 = now_ns(); c0 = read_tsc();
        if (falcon_sign_dyn(&rng, sig, &sig_len, FALCON_SIG_PADDED, sk, sk_sz,
                            msg, msg_len, tmp, FALCON_TMPSIZE_SIGNDYN(logn)) != 0) exit(1);
        c1 = read_tsc(); t1 = now_ns();
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("sign_dyn", n, ns, cyc, n_op);

    /* sign_expanded */
    for (i = 0u; i < 10u; i++) {
        memset(seed, (int)(0x80u + i), sizeof(seed));
        shake256_init_prng_from_seed(&rng, seed, sizeof(seed));
        sig_len = sig_sz;
        if (falcon_sign_tree(&rng, sig, &sig_len, FALCON_SIG_PADDED, expkey,
                             msg, msg_len, tmp, FALCON_TMPSIZE_SIGNTREE(logn)) != 0) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0, t1; uint64_t c0, c1;
        memset(seed, (int)(i ^ 0x5Au), sizeof(seed));
        shake256_init_prng_from_seed(&rng, seed, sizeof(seed));
        sig_len = sig_sz;
        t0 = now_ns(); c0 = read_tsc();
        if (falcon_sign_tree(&rng, sig, &sig_len, FALCON_SIG_PADDED, expkey,
                             msg, msg_len, tmp, FALCON_TMPSIZE_SIGNTREE(logn)) != 0) exit(1);
        c1 = read_tsc(); t1 = now_ns();
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("sign_expanded", n, ns, cyc, n_op);

    /* verify */
    for (i = 0u; i < 20u; i++) {
        if (falcon_verify(sig, sig_sz, FALCON_SIG_PADDED, pk, pk_sz,
                          msg, msg_len, tmp, FALCON_TMPSIZE_VERIFY(logn)) != 0) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0 = now_ns(); uint64_t c0 = read_tsc();
        if (falcon_verify(sig, sig_sz, FALCON_SIG_PADDED, pk, pk_sz,
                          msg, msg_len, tmp, FALCON_TMPSIZE_VERIFY(logn)) != 0) exit(1);
        uint64_t c1 = read_tsc(); double t1 = now_ns();
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("verify", n, ns, cyc, n_op);
}

int main(void)
{
    printf("| Operation     |    n |      Median |      Min |      Max |      Std |      ops/s |     Cycles |\n");
    printf("|---------------|-----:|------------:|---------:|---------:|---------:|-----------:|-----------:|\n");
    bench_degree(9u);
    bench_degree(10u);
    return 0;
}
