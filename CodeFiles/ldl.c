#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>
#include <time.h>

// Forward declarations of all required algorithms
typedef struct {
    double complex *coeff; // Pointer to dynamically allocated array for polynomial coefficients
    int degree; // Degree of the polynomial
} PolynomialFFT;

PolynomialFFT fft(PolynomialFFT f);
PolynomialFFT ifft(PolynomialFFT f);
void splitfft(PolynomialFFT f, PolynomialFFT *f0, PolynomialFFT *f1);
void reduce(PolynomialFFT *f, PolynomialFFT *g, PolynomialFFT *F, PolynomialFFT *G);
int BaseSampler();
int SamplerZ(double mu, double sigma);
void LDL(PolynomialFFT G, PolynomialFFT *L, PolynomialFFT *D);
void ffLDL(PolynomialFFT G, PolynomialFFT *T);
PolynomialFFT NTRUGen(int q, PolynomialFFT *f, PolynomialFFT *g);
PolynomialFFT NTRUSolve(PolynomialFFT f, PolynomialFFT g, PolynomialFFT *h);
PolynomialFFT approxexp(PolynomialFFT f);
PolynomialFFT berexp(PolynomialFFT f);

// FFT algorithm for polynomials
PolynomialFFT fft(PolynomialFFT f) {
    PolynomialFFT F;
    F.degree = f.degree;
    F.coeff = (double complex *)malloc(F.degree * sizeof(double complex));
    int n = F.degree;

    for (int i = 0; i < n; i++) {
        F.coeff[i] = 0;
        for (int j = 0; j < n; j++) {
            F.coeff[i] += f.coeff[j] * cexp(-2.0 * I * M_PI * i * j / n); // FFT formula
        }
    }
    return F;
}

// IFFT algorithm for polynomials
PolynomialFFT ifft(PolynomialFFT F) {
    PolynomialFFT f;
    f.degree = F.degree;
    f.coeff = (double complex *)malloc(f.degree * sizeof(double complex));
    int n = f.degree;

    for (int i = 0; i < n; i++) {
        f.coeff[i] = 0;
        for (int j = 0; j < n; j++) {
            f.coeff[i] += F.coeff[j] * cexp(2.0 * I * M_PI * i * j / n); // IFFT formula
        }
        f.coeff[i] /= n; // Normalize the result
    }
    return f;
}

// BaseSampler (used in SamplerZ)
// Simulates base sampler output in range {0...18}
int BaseSampler() {
    return rand() % 19;
}

// SamplerZ algorithm (Gaussian sampler)
// Samples an integer from a Gaussian distribution
int SamplerZ(double mu, double sigma) {
    double r = mu - floor(mu);
    while (1) {
        int z0 = BaseSampler();
        int b = rand() % 2;
        int z = b + (2 * b - 1) * z0;
        double x = (pow(z - r, 2) / (2 * pow(sigma, 2))) - (pow(z0, 2) / (2 * pow(sigma, 2)));
        if (exp(-x) >= rand() / (RAND_MAX + 1.0)) {
            return z + (int)floor(mu); // Return sampled value
        }
    }
}

// LDL Decomposition algorithm
// Performs LDL decomposition on polynomial G
void LDL(PolynomialFFT G, PolynomialFFT *L, PolynomialFFT *D) {
    D->coeff[0] = G.coeff[0];
    L->coeff[1] = G.coeff[1] / G.coeff[0];
    D->coeff[1] = G.coeff[1] - L->coeff[1] * conj(L->coeff[1]) * G.coeff[0];
}

// Recursive FFT-based LDL decomposition
// Performs recursive LDL decomposition on polynomial G
void ffLDL(PolynomialFFT G, PolynomialFFT *T) {
    PolynomialFFT L, D;
    LDL(G, &L, &D);
    T->coeff[0] = L.coeff[1];  // Storing LDL result
    if (G.degree == 2) {
        T->coeff[1] = D.coeff[0]; // Assign left and right children in binary tree
        T->coeff[2] = D.coeff[1];
    } else {
        PolynomialFFT G0, G1;
        splitfft(D, &G0, &G1);
        ffLDL(G0, T);  // Recursive calls for further decomposition
        ffLDL(G1, T + 1);
    }
}

// FFT Split function (splits the polynomial)
// Splits the polynomial into even and odd indexed parts
void splitfft(PolynomialFFT f, PolynomialFFT *f0, PolynomialFFT *f1) {
    int n = f.degree;
    for (int k = 0; k < n / 2; ++k) {
        double complex zeta = cexp(I * 2 * M_PI * k / n);
        f0->coeff[k] = 0.5 * (f.coeff[k] + f.coeff[n - k - 1]);
        f1->coeff[k] = 0.5 * (f.coeff[k] - f.coeff[n - k - 1]) / zeta;
    }
}

// Reduce algorithm (to reduce F and G based on f and g)
// Updates F and G based on polynomials f and g
void reduce(PolynomialFFT *f, PolynomialFFT *g, PolynomialFFT *F, PolynomialFFT *G) {
    PolynomialFFT k;
    while (1) {
        // Compute k using FFT representation
        for (int i = 0; i < F->degree; ++i) {
            k.coeff[i] = (F->coeff[i] * conj(f->coeff[i]) + G->coeff[i] * conj(g->coeff[i])) /
                         (f->coeff[i] * conj(f->coeff[i]) + g->coeff[i] * conj(g->coeff[i]));
        }

        // Update F and G
        for (int i = 0; i < F->degree; ++i) {
            F->coeff[i] -= k.coeff[i] * f->coeff[i];
            G->coeff[i] -= k.coeff[i] * g->coeff[i];
        }

        // Exit loop if k is sufficiently small (e.g., all zeros)
        int zero = 1;
        for (int i = 0; i < F->degree; ++i) {
            if (creal(k.coeff[i]) != 0 || cimag(k.coeff[i]) != 0) {
                zero = 0;
                break;
            }
        }
        if (zero) break;
    }
}

// ApproxExp algorithm (approximates the exponential function for polynomials)
// Uses series expansion or other approximation method
PolynomialFFT approxexp(PolynomialFFT f) {
    PolynomialFFT result;
    result.degree = f.degree;
    result.coeff = (double complex *)malloc(result.degree * sizeof(double complex));
    // Simple polynomial approximation of exponential function
    // Example: result = 1 + f + f^2/2! + f^3/3! + ...
    result.coeff[0] = 1.0;
    for (int i = 1; i < result.degree; ++i) {
        result.coeff[i] = f.coeff[i] / i; // Simplified, should be adjusted
    }
    return result;
}

// BerExp algorithm (computes Bernstein expansion or coefficients for polynomials)
// Example: Computes Bernstein coefficients
PolynomialFFT berexp(PolynomialFFT f) {
    PolynomialFFT result;
    result.degree = f.degree;
    result.coeff = (double complex *)malloc(result.degree * sizeof(double complex));
    // Example Bernstein expansion (placeholder implementation)
    for (int i = 0; i < result.degree; ++i) {
        result.coeff[i] = f.coeff[i] * i; // Simplified, should be adjusted
    }
    return result;
}

// NTRUGen algorithm (generates polynomials f and g and computes public key)
PolynomialFFT NTRUGen(int q, PolynomialFFT *f, PolynomialFFT *g) {
    PolynomialFFT pk;
    pk.degree = f->degree;
    pk.coeff = (double complex *)malloc(pk.degree * sizeof(double complex));

    // Sample polynomials f and g
    double mu = 0.0, sigma = 1.17 * sqrt(q) / (2 * f->degree);
    for (int i = 0; i < f->degree; ++i) {
        f->coeff[i] = SamplerZ(mu, sigma);
        g->coeff[i] = SamplerZ(mu, sigma);
    }

    // Compute FFT for f and g
    PolynomialFFT fft_f = fft(*f);
    PolynomialFFT fft_g = fft(*g);

    // Compute public key h = (q * g) * f^{-1} mod q
    PolynomialFFT f_inv = ifft(fft_f); // Placeholder for inverse FFT
    for (int i = 0; i < pk.degree; ++i) {
        pk.coeff[i] = (q * g->coeff[i]) * f_inv.coeff[i]; // Simplified calculation
    }

    return pk;
}

// NTRUSolve algorithm (solves NTRU problem to generate h)
PolynomialFFT NTRUSolve(PolynomialFFT f, PolynomialFFT g, PolynomialFFT *h) {
    PolynomialFFT result;
    result.degree = f.degree;
    result.coeff = (double complex *)malloc(result.degree * sizeof(double complex));

    // Solve the NTRU problem
    // Placeholder implementation for demonstration
    for (int i = 0; i < result.degree; ++i) {
        result.coeff[i] = f.coeff[i] * g.coeff[i]; // Simplified calculation
    }

    return result;
}

int main() {
    int degree;
    printf("Enter polynomial degree (N): ");
    scanf("%d", &degree);

    PolynomialFFT f, g, h;
    f.degree = g.degree = h.degree = degree;
    f.coeff = (double complex *)malloc(f.degree * sizeof(double complex));
    g.coeff = (double complex *)malloc(g.degree * sizeof(double complex));
    h.coeff = (double complex *)malloc(h.degree * sizeof(double complex));

    int q = 12889;
    PolynomialFFT pk = NTRUGen(q, &f, &g);
    PolynomialFFT sk = NTRUSolve(f, g, &h);

    printf("Secret Key (SK):\n");
    for (int i = 0; i < f.degree; ++i) {
        printf("f[%d]: %.2f + %.2fi, g[%d]: %.2f + %.2fi\n", i, creal(f.coeff[i]), cimag(f.coeff[i]), i, creal(g.coeff[i]), cimag(g.coeff[i]));
    }

    printf("Public Key (PK):\n");
    for (int i = 0; i < pk.degree; ++i) {
        printf("h[%d]: %.2f + %.2fi\n", i, creal(pk.coeff[i]), cimag(pk.coeff[i]));
    }

    free(f.coeff);
    free(g.coeff);
    free(h.coeff);
    free(pk.coeff);
    free(sk.coeff);

    return 0;
}