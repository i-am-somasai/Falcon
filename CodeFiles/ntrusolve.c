#include <complex.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define N 8  // Example size, should be a power of 2
#define Q 3  // Example modulus, should be adjusted based on requirements

void fft(complex double *a, int n) {
    if (n <= 1) return;

    // Divide
    complex double *even = malloc(n/2 * sizeof(complex double));
    complex double *odd = malloc(n/2 * sizeof(complex double));
    for (int i = 0; i < n/2; i++) {
        even[i] = a[i*2];
        odd[i] = a[i*2 + 1];
    }

    // Recursive FFT
    fft(even, n/2);
    fft(odd, n/2);

    // Combine
    for (int i = 0; i < n/2; i++) {
        complex double t = cexp(-2.0 * I * M_PI * i / n) * odd[i];
        a[i] = even[i] + t;
        a[i + n/2] = even[i] - t;
    }

    free(even);
    free(odd);
}

void ifft(complex double *a, int n) {
    // Conjugate
    for (int i = 0; i < n; i++) {
        a[i] = conj(a[i]);
    }

    // Forward FFT
    fft(a, n);

    // Conjugate and normalize
    for (int i = 0; i < n; i++) {
        a[i] = conj(a[i]) / n;
    }
}

void splitfft(complex double *fft_f, complex double *fft_f0, complex double *fft_f1, int n) {
    complex double *temp_f0 = malloc(n/2 * sizeof(complex double));
    complex double *temp_f1 = malloc(n/2 * sizeof(complex double));

    for (int i = 0; i < n/2; i++) {
        temp_f0[i] = (fft_f[i] + fft_f[n/2 + i]) / 2.0;
        temp_f1[i] = (fft_f[i] - fft_f[n/2 + i]) / (2.0 * I);
    }

    fft(temp_f0, n/2);
    fft(temp_f1, n/2);

    for (int i = 0; i < n/2; i++) {
        fft_f0[i] = temp_f0[i];
        fft_f1[i] = temp_f1[i];
    }

    free(temp_f0);
    free(temp_f1);
}

void extended_gcd(int a, int b, int *x, int *y) {
    if (a == 0) {
        *x = 0;
        *y = 1;
        return;
    }
    int x1, y1;
    extended_gcd(b % a, a, &x1, &y1);
    *x = y1 - (b / a) * x1;
    *y = x1;
}

void reduce(complex double *f, complex double *g, complex double *F, complex double *G, int n, int q) {
    complex double *f_star = malloc(n * sizeof(complex double));
    complex double *g_star = malloc(n * sizeof(complex double));
    complex double *temp_F = malloc(n * sizeof(complex double));
    complex double *temp_G = malloc(n * sizeof(complex double));

    // Assuming f_star and g_star are precomputed or provided
    // For demonstration, use f and g as their own stars
    for (int i = 0; i < n; i++) {
        f_star[i] = f[i];
        g_star[i] = g[i];
    }

    int k;
    complex double k_value;
    do {
        // Compute k = ⌊ (F f* + G g*) / (f f* + g g*) ⌉
        complex double numerator = 0.0;
        complex double denominator = 0.0;
        
        for (int i = 0; i < n; i++) {
            numerator += F[i] * f_star[i] + G[i] * g_star[i];
            denominator += f[i] * f_star[i] + g[i] * g_star[i];
        }

        if (creal(denominator) == 0 && cimag(denominator) == 0) {
            // Avoid division by zero
            k_value = 0.0;
        } else {
            k_value = numerator / denominator;
        }
        
        k = round(creal(k_value));  // Assuming the real part is used for k
        
        // Update F and G
        for (int i = 0; i < n; i++) {
            temp_F[i] = F[i] - k * f[i];
            temp_G[i] = G[i] - k * g[i];
        }

        for (int i = 0; i < n; i++) {
            F[i] = temp_F[i];
            G[i] = temp_G[i];
        }

    } while (k != 0);

    free(f_star);
    free(g_star);
    free(temp_F);
    free(temp_G);
}

void ntru_solve(complex double *f, complex double *g, int n, int q, complex double *F, complex double *G) {
    if (n == 1) {
        // Base case: Handle single coefficient polynomials
        int a = creal(f[0]);  // Real part of f(0)
        int b = creal(g[0]);  // Real part of g(0)

        int x, y;
        extended_gcd(a, b, &x, &y);

        // If gcd is not 1, abort
        if (a * x + b * y != 1) {
            printf("No solution found.\n");
            return;
        }

        // Set F and G
        F[0] = x * q;
        G[0] = y * q;

        return;
    }

    complex double *fft_f = malloc(n * sizeof(complex double));
    complex double *fft_g = malloc(n * sizeof(complex double));
    complex double *fft_f0 = malloc(n/2 * sizeof(complex double));
    complex double *fft_f1 = malloc(n/2 * sizeof(complex double));
    complex double *fft_g0 = malloc(n/2 * sizeof(complex double));
    complex double *fft_g1 = malloc(n/2 * sizeof(complex double));

    // Perform FFT on f and g
    fft(f, n);
    fft(g, n);

    // Split FFTs
    splitfft(f, fft_f0, fft_f1, n);
    splitfft(g, fft_g0, fft_g1, n);

    // Recursive call
    complex double *F0 = malloc(n/2 * sizeof(complex double));
    complex double *G0 = malloc(n/2 * sizeof(complex double));
    complex double *F1 = malloc(n/2 * sizeof(complex double));
    complex double *G1 = malloc(n/2 * sizeof(complex double));

    ntru_solve(fft_f0, fft_g0, n/2, q, F0, G0);

    // Construct F and G
    for (int i = 0; i < n/2; i++) {
        F[i] = F0[i] * cexp(I * M_PI * i / (n/2)) * fft_g1[n/2 - i - 1];
        G[i] = G0[i] * cexp(I * M_PI * i / (n/2)) * fft_f1[n/2 - i - 1];
    }

    // Reduce F and G
    reduce(f, g, F, G, n, q);

    // Clean up
    free(fft_f);
    free(fft_g);
    free(fft_f0);
    free(fft_f1);
    free(fft_g0);
    free(fft_g1);
    free(F0);
    free(G0);
    free(F1);
    free(G1);
}

int main() {
    // Example polynomials in FFT representation
    complex double f[N] = { /* Initialize with your polynomial coefficients */ };
    complex double g[N] = { /* Initialize with your polynomial coefficients */ };
    complex double F[N];
    complex double G[N];

    ntru_solve(f, g, N, Q, F, G);

    printf("F(x):\n");
    for (int i = 0; i < N; i++) {
        printf("%f + %fi\n", creal(F[i]), cimag(F[i]));
    }

    printf("G(x):\n");
    for (int i = 0; i < N; i++) {
        printf("%f + %fi\n", creal(G[i]), cimag(G[i]));
    }

    return 0;
}
