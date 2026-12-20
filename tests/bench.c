#define _POSIX_C_SOURCE 200809L
#include "falcon_internal.h"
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
    double sum = 0.0, sq = 0.0, csum = 0.0;
    double med, mn, mx, mean, sd, ops, cmed;
    size_t i;
    double *cd = (double *)malloc(count * sizeof(double));

    qsort(ns, count, sizeof(double), cmp_double);
    for (i = 0u; i < count; i++) {
        sum += ns[i];
        cd[i] = (double)cyc[i];
        csum += cd[i];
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
    (void)csum;
    printf("| %-13s | %4u | %8.3f ms | %8.3f | %8.3f | %8.3f | %10.1f | %10.0f |\n",
           label, n, med * 1e-6, mn * 1e-6, mx * 1e-6, sd * 1e-6, ops, cmed);
    free(cd);
}

static void bench_degree(unsigned logn)
{
    static uint64_t sc[FALCON_KEYGEN_TMP_SIZE(10u) / 8u];
    static uint8_t pk[2048], sk[3072], sig[2048];
    static uint16_t h[1024];
    static int8_t f[1024], g[1024], F[1024], G[1024];
    static falcon_expanded_sk esk;
    static const uint8_t msg[] = "Falcon benchmark message payload";
    size_t msg_len = sizeof(msg) - 1u;
    falcon_params p;
    unsigned n = 1u << logn;
    const size_t n_kg = 30u;
    const size_t n_op = 200u;
    double ns[200];
    uint64_t cyc[200];
    uint8_t seed[32];
    size_t sig_len, i;
    int rc;

    if (falcon_get_params(logn, &p) != FALCON_OK) {
        fprintf(stderr, "get_params failed\n");
        exit(1);
    }

    /* Keygen: 2 warm-up + 30 timed */
    for (i = 0u; i < 2u; i++) {
        memset(seed, (int)(0x10u + i), sizeof(seed));
        rc = falcon_keygen(logn, pk, p.pk_size, sk, p.sk_size,
                           seed, sizeof(seed), sc, FALCON_KEYGEN_TMP_SIZE(logn));
        if (rc != FALCON_OK) exit(1);
    }
    for (i = 0u; i < n_kg; i++) {
        double t0, t1;
        uint64_t c0, c1;
        memset(seed, (int)(0x20u + i), sizeof(seed));
        t0 = now_ns(); c0 = read_tsc();
        rc = falcon_keygen(logn, pk, p.pk_size, sk, p.sk_size,
                           seed, sizeof(seed), sc, FALCON_KEYGEN_TMP_SIZE(logn));
        c1 = read_tsc(); t1 = now_ns();
        if (rc != FALCON_OK) exit(1);
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("keygen", n, ns, cyc, n_kg);

    /* expand_sk */
    for (i = 0u; i < 10u; i++) {
        rc = falcon_expand_sk(&esk, sk, p.sk_size, sc, FALCON_EXPAND_TMP_SIZE(logn));
        if (rc != FALCON_OK) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0 = now_ns(); uint64_t c0 = read_tsc();
        rc = falcon_expand_sk(&esk, sk, p.sk_size, sc, FALCON_EXPAND_TMP_SIZE(logn));
        uint64_t c1 = read_tsc(); double t1 = now_ns();
        if (rc != FALCON_OK) exit(1);
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("expand_sk", n, ns, cyc, n_op);

    /* sign_dyn */
    for (i = 0u; i < 10u; i++) {
        memset(seed, (int)(0x40u + i), sizeof(seed));
        sig_len = p.sig_size;
        rc = falcon_sign(sig, &sig_len, msg, msg_len, sk, p.sk_size,
                         seed, sizeof(seed), sc,
                         falcon_ffldl_treesize(logn) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logn));
        if (rc != FALCON_OK) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0, t1;
        uint64_t c0, c1;
        memset(seed, (int)i, sizeof(seed));
        seed[1] = (uint8_t)(i >> 8u);
        sig_len = p.sig_size;
        t0 = now_ns(); c0 = read_tsc();
        rc = falcon_sign(sig, &sig_len, msg, msg_len, sk, p.sk_size,
                         seed, sizeof(seed), sc,
                         falcon_ffldl_treesize(logn) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logn));
        c1 = read_tsc(); t1 = now_ns();
        if (rc != FALCON_OK) exit(1);
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("sign_dyn", n, ns, cyc, n_op);

    /* sign_expanded */
    for (i = 0u; i < 10u; i++) {
        memset(seed, (int)(0x80u + i), sizeof(seed));
        sig_len = p.sig_size;
        rc = falcon_sign_expanded_api(sig, &sig_len, msg, msg_len, &esk,
                                      seed, sizeof(seed), sc, FALCON_SIGN_TMP_SIZE(logn));
        if (rc != FALCON_OK) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0, t1;
        uint64_t c0, c1;
        memset(seed, (int)(i ^ 0x5Au), sizeof(seed));
        sig_len = p.sig_size;
        t0 = now_ns(); c0 = read_tsc();
        rc = falcon_sign_expanded_api(sig, &sig_len, msg, msg_len, &esk,
                                      seed, sizeof(seed), sc, FALCON_SIGN_TMP_SIZE(logn));
        c1 = read_tsc(); t1 = now_ns();
        if (rc != FALCON_OK) exit(1);
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("sign_expanded", n, ns, cyc, n_op);

    /* verify */
    for (i = 0u; i < 20u; i++) {
        rc = falcon_verify(sig, p.sig_size, msg, msg_len, pk, p.pk_size,
                           sc, FALCON_VERIFY_TMP_SIZE(logn));
        if (rc != FALCON_OK) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0 = now_ns(); uint64_t c0 = read_tsc();
        rc = falcon_verify(sig, p.sig_size, msg, msg_len, pk, p.pk_size,
                           sc, FALCON_VERIFY_TMP_SIZE(logn));
        uint64_t c1 = read_tsc(); double t1 = now_ns();
        if (rc != FALCON_OK) exit(1);
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("verify", n, ns, cyc, n_op);

    /* pk_decode */
    for (i = 0u; i < 20u; i++) {
        rc = falcon_pk_decode(h, logn, pk, p.pk_size);
        if (rc != FALCON_OK) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0 = now_ns(); uint64_t c0 = read_tsc();
        rc = falcon_pk_decode(h, logn, pk, p.pk_size);
        uint64_t c1 = read_tsc(); double t1 = now_ns();
        if (rc != FALCON_OK) exit(1);
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("pk_decode", n, ns, cyc, n_op);

    /* sk_decode (includes G recomputation) */
    for (i = 0u; i < 10u; i++) {
        rc = falcon_sk_decode(f, g, F, G, logn, sk, p.sk_size, (uint16_t *)sc);
        if (rc != FALCON_OK) exit(1);
    }
    for (i = 0u; i < n_op; i++) {
        double t0 = now_ns(); uint64_t c0 = read_tsc();
        rc = falcon_sk_decode(f, g, F, G, logn, sk, p.sk_size, (uint16_t *)sc);
        uint64_t c1 = read_tsc(); double t1 = now_ns();
        if (rc != FALCON_OK) exit(1);
        ns[i] = t1 - t0; cyc[i] = c1 - c0;
    }
    print_stats("sk_decode", n, ns, cyc, n_op);
}

int main(void)
{
    printf("| Operation     |    n |      Median |      Min |      Max |      Std |      ops/s |     Cycles |\n");
    printf("|---------------|-----:|------------:|---------:|---------:|---------:|-----------:|-----------:|\n");
    bench_degree(9u);
    bench_degree(10u);
    return 0;
}
