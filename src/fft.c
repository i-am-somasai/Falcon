#include "falcon_internal.h"
#include "fft_tables.h"
#include <math.h>

void falcon_fft(double *f, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t t = hn;
    size_t m = 2u;

    /*
     * Stage 1 (splitting real input into f[k] + i*f[k+hn]) is implicit in
     * the split-complex layout (Section 4.2.1, p. 55).
     */
    while (m < n) {
        size_t ht = t >> 1u;
        size_t hm = m >> 1u;
        size_t i1;
        for (i1 = 0u; i1 < hm; i1++) {
            size_t j1 = i1 * t;
            size_t j2 = j1 + ht;
            double s_re = FALCON_FFT_GM_RE[m + i1];
            double s_im = FALCON_FFT_GM_IM[m + i1];
            size_t j;
            for (j = j1; j < j2; j++) {
                double x_re = f[j];
                double x_im = f[j + hn];
                double y_re = f[j + ht];
                double y_im = f[j + ht + hn];
                double t_re = y_re * s_re - y_im * s_im;
                double t_im = y_re * s_im + y_im * s_re;
                f[j] = x_re + t_re;
                f[j + hn] = x_im + t_im;
                f[j + ht] = x_re - t_re;
                f[j + ht + hn] = x_im - t_im;
            }
        }
        t = ht;
        m <<= 1u;
    }
}

void falcon_ifft(double *f, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t t = 1u;
    size_t m = n;
    double ni;
    size_t j;

    while (m > 2u) {
        size_t hm = m >> 1u;
        size_t dt = t << 1u;
        size_t j1 = 0u;
        size_t i1;
        for (i1 = 0u; i1 < (hm >> 1u); i1++) {
            double s_re = FALCON_FFT_GM_RE[hm + i1];
            double s_im = -FALCON_FFT_GM_IM[hm + i1];
            for (j = j1; j < j1 + t; j++) {
                double x_re = f[j];
                double x_im = f[j + hn];
                double y_re = f[j + t];
                double y_im = f[j + t + hn];
                double d_re = x_re - y_re;
                double d_im = x_im - y_im;
                f[j] = x_re + y_re;
                f[j + hn] = x_im + y_im;
                f[j + t] = d_re * s_re - d_im * s_im;
                f[j + t + hn] = d_re * s_im + d_im * s_re;
            }
            j1 += dt;
        }
        t = dt;
        m = hm;
    }

    ni = 1.0 / (double)hn;
    for (j = 0u; j < n; j++) {
        f[j] *= ni;
    }
}

void falcon_fft_split(double *f0, double *f1, const double *f, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t qn = hn >> 1u;
    size_t u;

    if (n == 2u) {
        f0[0] = f[0];
        f1[0] = f[1];
        return;
    }
    for (u = 0u; u < qn; u++) {
        double a_re = f[2u * u];
        double a_im = f[2u * u + hn];
        double b_re = f[2u * u + 1u];
        double b_im = f[2u * u + 1u + hn];
        double d_re = a_re - b_re;
        double d_im = a_im - b_im;
        double s_re = FALCON_FFT_GM_RE[hn + u];
        double s_im = -FALCON_FFT_GM_IM[hn + u];
        f0[u] = 0.5 * (a_re + b_re);
        f0[u + qn] = 0.5 * (a_im + b_im);
        f1[u] = 0.5 * (d_re * s_re - d_im * s_im);
        f1[u + qn] = 0.5 * (d_re * s_im + d_im * s_re);
    }
}

void falcon_fft_merge(double *f, const double *f0, const double *f1, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t qn = hn >> 1u;
    size_t u;

    if (n == 2u) {
        f[0] = f0[0];
        f[1] = f1[0];
        return;
    }
    for (u = 0u; u < qn; u++) {
        double a_re = f0[u];
        double a_im = f0[u + qn];
        double b_re = f1[u];
        double b_im = f1[u + qn];
        double s_re = FALCON_FFT_GM_RE[hn + u];
        double s_im = FALCON_FFT_GM_IM[hn + u];
        double t_re = b_re * s_re - b_im * s_im;
        double t_im = b_re * s_im + b_im * s_re;
        f[2u * u] = a_re + t_re;
        f[2u * u + hn] = a_im + t_im;
        f[2u * u + 1u] = a_re - t_re;
        f[2u * u + 1u + hn] = a_im - t_im;
    }
}

void falcon_fft_add(double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        a[i] += b[i];
    }
}

void falcon_fft_sub(double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        a[i] -= b[i];
    }
}

void falcon_fft_neg(double *a, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        a[i] = -a[i];
    }
}

void falcon_fft_adj(double *a, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;
    for (i = hn; i < n; i++) {
        a[i] = -a[i];
    }
}

void falcon_fft_mul(double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;
    for (i = 0u; i < hn; i++) {
        double a_re = a[i];
        double a_im = a[i + hn];
        double b_re = b[i];
        double b_im = b[i + hn];
        a[i] = a_re * b_re - a_im * b_im;
        a[i + hn] = a_re * b_im + a_im * b_re;
    }
}

void falcon_fft_mul_adj(double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;
    for (i = 0u; i < hn; i++) {
        double a_re = a[i];
        double a_im = a[i + hn];
        double b_re = b[i];
        double b_im = -b[i + hn];
        a[i] = a_re * b_re - a_im * b_im;
        a[i + hn] = a_re * b_im + a_im * b_re;
    }
}

void falcon_fft_mul_selfadj(double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;
    for (i = 0u; i < hn; i++) {
        double s = b[i];
        a[i] *= s;
        a[i + hn] *= s;
    }
}

void falcon_fft_mul_const(double *a, double x, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        a[i] *= x;
    }
}

void falcon_fft_div(double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;
    for (i = 0u; i < hn; i++) {
        double a_re = a[i];
        double a_im = a[i + hn];
        double b_re = b[i];
        double b_im = b[i + hn];
        double inv = 1.0 / (b_re * b_re + b_im * b_im);
        a[i] = (a_re * b_re + a_im * b_im) * inv;
        a[i + hn] = (a_im * b_re - a_re * b_im) * inv;
    }
}

void falcon_fft_invnorm2(double *d, const double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;
    for (i = 0u; i < hn; i++) {
        double x = a[i] * a[i] + a[i + hn] * a[i + hn];
        double y = b[i] * b[i] + b[i + hn] * b[i + hn];
        d[i] = 1.0 / (x + y);
        d[i + hn] = 0.0;
    }
}

void falcon_fft_add_mul_adj_self(double *d, const double *a, const double *b, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;
    for (i = 0u; i < hn; i++) {
        double x = a[i] * a[i] + a[i + hn] * a[i + hn];
        double y = b[i] * b[i] + b[i + hn] * b[i + hn];
        d[i] = x + y;
        d[i + hn] = 0.0;
    }
}

void falcon_fft_ldl_mv(double *d11, double *l10, const double *g00,
                       const double *g01, const double *g11, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t hn = n >> 1u;
    size_t i;

    /*
     * Algorithm 8 (LDL*, p. 37): given self-adjoint G = [[g00, g01], [g01*, g11]],
     * G00 and G11 are purely real in FFT domain; G10 = conj(G01).
     *   L10 = G10 / G00 = conj(G01) / G00
     *   D11 = G11 - L10 * conj(L10) * G00 = G11 - |G01|^2 / G00
     */
    for (i = 0u; i < hn; i++) {
        double g00_r = g00[i];
        double g01_r = g01[i];
        double g01_i = g01[i + hn];
        double inv_g00 = 1.0 / g00_r;
        double l_r = g01_r * inv_g00;
        double l_i = -g01_i * inv_g00;
        l10[i] = l_r;
        l10[i + hn] = l_i;
        d11[i] = g11[i] - (l_r * l_r + l_i * l_i) * g00_r;
        d11[i + hn] = 0.0;
    }
}

void falcon_fft_from_i8(double *d, const int8_t *src, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        d[i] = (double)src[i];
    }
}

void falcon_fft_from_u16(double *d, const uint16_t *src, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        d[i] = (double)src[i];
    }
}

void falcon_fft_round_to_i64(int64_t *dst, const double *src, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        dst[i] = (int64_t)rint(src[i]);
    }
}

void falcon_fft_round_to_i16(int16_t *dst, const double *src, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t i;
    for (i = 0u; i < n; i++) {
        dst[i] = (int16_t)rint(src[i]);
    }
}
