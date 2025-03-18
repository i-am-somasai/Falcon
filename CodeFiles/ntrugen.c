#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>

#define MAX_DEGREE 4096
#define PI 3.14159265358979323846

void fft(complex double* poly, complex double* result, int n, int invert);
void fft_based_polynomial_mult(int* a, int* b, int* result, int n);
void fft_based_polynomial_divide(int* numerator, int* denominator, int* quotient, int n);
void fft_based_evaluate_at_roots(int* poly, int* result, int n);
void sample_Z(int* coeffs, int n, double sigma_star);
void polynomial_subtract(int* a, int* b, int* result, int n);
double compute_norm(int* poly, int n);
void ntru_solve(int n, int q, int* f, int* g, int* F, int* G);
void reduce(int* f, int* g, int* F, int* G, int n);
void extended_gcd(int f, int g, int* u, int* v);
int gcd(int a, int b);

void fft(complex double* poly, complex double* result, int n, int invert) {
    if (n == 1) {
        result[0] = poly[0];
        return;
    }
    complex double wn = cexp(2.0 * PI * I / n * (invert ? -1 : 1));
    complex double w = 1;
    complex double even[n / 2], odd[n / 2], even_res[n / 2], odd_res[n / 2];
    for (int i = 0; i < n / 2; i++) {
        even[i] = poly[i * 2];
        odd[i] = poly[i * 2 + 1];
    }
    fft(even, even_res, n / 2, invert);
    fft(odd, odd_res, n / 2, invert);
    for (int i = 0; i < n / 2; i++) {
        result[i] = even_res[i] + w * odd_res[i];
        result[i + n / 2] = even_res[i] - w * odd_res[i];
        if (invert) {
            result[i] /= 2;
            result[i + n / 2] /= 2;
        }
        w *= wn;
    }
}

void fft_based_polynomial_mult(int* a, int* b, int* result, int n) {
    complex double fa[n], fb[n], res[n];
    for (int i = 0; i < n; i++) {
        fa[i] = a[i];
        fb[i] = b[i];
    }
    fft(fa, fa, n, 0);
    fft(fb, fb, n, 0);
    for (int i = 0; i < n; i++) {
        res[i] = fa[i] * fb[i];
    }
    fft(res, res, n, 1);
    for (int i = 0; i < n; i++) {
        result[i] = round(creal(res[i]));
    }
}

void fft_based_polynomial_divide(int* numerator, int* denominator, int* quotient, int n) {
    complex double fn[n], fd[n], fq[n];
    for (int i = 0; i < n; i++) {
        fn[i] = numerator[i];
        fd[i] = denominator[i];
    }
    fft(fn, fn, n, 0);
    fft(fd, fd, n, 0);
    for (int i = 0; i < n; i++) {
        fq[i] = fn[i] / fd[i];
    }
    fft(fq, fq, n, 1);
    for (int i = 0; i < n; i++) {
        quotient[i] = round(creal(fq[i]));
    }
}

void fft_based_evaluate_at_roots(int* poly, int* result, int n) {
    complex double f[n];
    for (int i = 0; i < n; i++) {
        f[i] = poly[i];
    }
    fft(f, f, n, 0);
    for (int i = 0; i < n; i++) {
        result[i] = round(creal(f[i]));
    }
}

void sample_Z(int* coeffs, int n, double sigma_star) {
    for (int i = 0; i < n; i++) {
        double sample = sigma_star * ((double)rand() / RAND_MAX - 0.5) * 2;
        coeffs[i] = (int)round(sample);
    }
}

void polynomial_subtract(int* a, int* b, int* result, int n) {
    for (int i = 0; i < n; i++) {
        result[i] = a[i] - b[i];
    }
}

double compute_norm(int* poly, int n) {
    double norm = 0.0;
    for (int i = 0; i < n; i++) {
        norm += poly[i] * poly[i];
    }
    return sqrt(norm);
}

void ntru_solve(int n, int q, int* f, int* g, int* F, int* G) {
    if (n == 1) {
        int u, v;
        extended_gcd(f[0], g[0], &u, &v);
        if (gcd(f[0], g[0]) != 1) {
            F[0] = -1;
            G[0] = -1;
            return;
        }
        F[0] = v * q;
        G[0] = u * q;
        return;
    } else {
        int n_half = n / 2;
        int f_prime[n_half], g_prime[n_half], F_prime[n_half], G_prime[n_half];
        fft_based_evaluate_at_roots(f, f_prime, n);
        fft_based_evaluate_at_roots(g, g_prime, n);
        ntru_solve(n_half, q, f_prime, g_prime, F_prime, G_prime);
        for (int i = 0; i < n_half; i++) {
            F[i] = (F_prime[i] * g[i]) % q;
            G[i] = (G_prime[i] * f[i]) % q;
        }
        reduce(f, g, F, G, n);
        return;
    }
}

void reduce(int* f, int* g, int* F, int* G, int n) {
    int k[n];
    int Ff_star[n], Gg_star[n], ff_star[n], gg_star[n], numerator[n];
    int mod = 7;
    do {
        fft_based_polynomial_mult(F, f, Ff_star, n);
        fft_based_polynomial_mult(G, g, Gg_star, n);
        fft_based_polynomial_mult(f, f, ff_star, n);
        fft_based_polynomial_mult(g, g, gg_star, n);
        for (int i = 0; i < n; i++) {
            numerator[i] = (Ff_star[i] + Gg_star[i]) % mod;
        }
        int denominator[n];
        for (int i = 0; i < n; i++) {
            denominator[i] = (ff_star[i] + gg_star[i]) % mod;
        }
        fft_based_polynomial_divide(numerator, denominator, k, n);
        int kf[n], kg[n];
        fft_based_polynomial_mult(k, f, kf, n);
        fft_based_polynomial_mult(k, g, kg, n);
        for (int i = 0; i < n; i++) {
            F[i] = (F[i] - kf[i] + mod) % mod;
            G[i] = (G[i] - kg[i] + mod) % mod;
        }
        printf("k values: ");
        for (int i = 0; i < n; i++) {
            printf("%d ", k[i]);
        }
        printf("\n");
    } while (k[0] != 0 || k[1] != 0);
}

void extended_gcd(int f, int g, int* u, int* v) {
    if (g == 0) {
        *u = 1;
        *v = 0;
    } else {
        int u1, v1;
        extended_gcd(g, f % g, &u1, &v1);
        *u = v1;
        *v = u1 - (f / g) * v1;
    }
}

int gcd(int a, int b) {
    if (b == 0) return a;
    return gcd(b, a % b);
}

int main() {
    int n, q;
    printf("Enter the degree of the polynomials (must be a power of two): ");
    scanf("%d", &n);
    if (n & (n - 1) != 0) {
        printf("Degree must be a power of two.\n");
        return 1;
    }

    int f[n], g[n], F[n], G[n];
    printf("Enter the modulus q: ");
    scanf("%d", &q);

    printf("Enter the coefficients of polynomial f (of degree %d):\n", n - 1);
    for (int i = 0; i < n; i++) {
        printf("Coefficient of x^%d: ", i);
        scanf("%d", &f[i]);
    }

    printf("Enter the coefficients of polynomial g (of degree %d):\n", n - 1);
    for (int i = 0; i < n; i++) {
        printf("Coefficient of x^%d: ", i);
        scanf("%d", &g[i]);
    }

    srand(0);

    ntru_solve(n, q, f, g, F, G);

    printf("Results:\n");
    printf("F(x) = ");
    for (int i = 0; i < n; i++) {
        printf("%d ", F[i]);
    }
    printf("\n");

    printf("G(x) = ");
    for (int i = 0; i < n; i++) {
        printf("%d ", G[i]);
    }
    printf("\n");

    return 0;
}