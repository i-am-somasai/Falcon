#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>
#include <time.h>

#define N 16 // Degree n (should be a power of 2 for FFT/NTT)
#define PI 3.14159265358979323846
#define Q 4589 // Example modulus, adjust as needed

typedef struct {
    double complex coeff[N]; // Array to hold polynomial coefficients
} PolynomialFFT;

// Forward declarations of all required algorithms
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
    int n = N;
    for (int k = 0; k < n; k++) {
        F.coeff[k] = 0;
        for (int j = 0; j < n; j++) {
            F.coeff[k] += f.coeff[j] * cexp(-2.0 * I * PI * k * j / n); // FFT formula
        }
    }
    return F;
}

// IFFT algorithm for polynomials
PolynomialFFT ifft(PolynomialFFT F) {
    PolynomialFFT f;
    int n = N;
    for (int k = 0; k < n; k++) {
        f.coeff[k] = 0;
        for (int j = 0; j < n; j++) {
            f.coeff[k] += F.coeff[j] * cexp(2.0 * I * PI * k * j / n); // IFFT formula
        }
        f.coeff[k] /= n; // Normalize the result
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
    for (int i = 0; i < N; i++) {
        L->coeff[i] = 0.0;
        D->coeff[i] = G.coeff[i];
    }

    // Simple diagonalization
    for (int i = 0; i < N; i++) {
        if (i == 0) {
            D->coeff[i] = G.coeff[i];
        } else {
            L->coeff[i] = G.coeff[i] / D->coeff[i-1];
            D->coeff[i] = G.coeff[i] - L->coeff[i] * D->coeff[i-1];
        }
    }
}

// Recursive FFT-based LDL decomposition
// Performs recursive LDL decomposition on polynomial G
void ffLDL(PolynomialFFT G, PolynomialFFT *T) {
    PolynomialFFT L, D;
    LDL(G, &L, &D);
    T->coeff[0] = L.coeff[0]; // Store result
    if (N > 2) {
        PolynomialFFT G0, G1;
        splitfft(D, &G0, &G1);
        ffLDL(G0, T);  // Recursive calls for further decomposition
        ffLDL(G1, T + N/2);
    }
}

// FFT Split function (splits the polynomial)
// Splits the polynomial into even and odd indexed parts
void splitfft(PolynomialFFT f, PolynomialFFT *f0, PolynomialFFT *f1) {
    for (int k = 0; k < N / 2; ++k) {
        f0->coeff[k] = 0.5 * (f.coeff[k] + f.coeff[N / 2 + k]);
        f1->coeff[k] = 0.5 * (f.coeff[k] - f.coeff[N / 2 + k]);
    }
}

// Reduce algorithm (to reduce F and G based on f and g)
// Updates F and G based on polynomials f and g
void reduce(PolynomialFFT *f, PolynomialFFT *g, PolynomialFFT *F, PolynomialFFT *G) {
    PolynomialFFT k;
    for (int i = 0; i < N; ++i) {
        k.coeff[i] = (F->coeff[i] * conj(f->coeff[i]) + G->coeff[i] * conj(g->coeff[i])) /
                     (f->coeff[i] * conj(f->coeff[i]) + g->coeff[i] * conj(g->coeff[i]));
    }

    for (int i = 0; i < N; ++i) {
        F->coeff[i] -= k.coeff[i] * f->coeff[i];
        G->coeff[i] -= k.coeff[i] * g->coeff[i];
    }
}

// ApproxExp algorithm (approximates the exponential function for polynomials)
// Uses series expansion or other approximation method
PolynomialFFT approxexp(PolynomialFFT f) {
    PolynomialFFT result;
    result.coeff[0] = 1.0;
    for (int i = 1; i < N; ++i) {
        result.coeff[i] = f.coeff[i] / i; // Simplified, should be adjusted
    }
    return result;
}

// BerExp algorithm (computes Bernstein expansion or coefficients for polynomials)
// Example: Computes Bernstein coefficients
PolynomialFFT berexp(PolynomialFFT f) {
    PolynomialFFT result;
    for (int i = 0; i < N; ++i) {
        result.coeff[i] = f.coeff[i] * i; // Simplified, should be adjusted
    }
    return result;
}

// NTRUGen algorithm (generates polynomials f and g and computes public key)
PolynomialFFT NTRUGen(int q, PolynomialFFT *f, PolynomialFFT *g) {
    PolynomialFFT pk;
    
    double mu = 0.0, sigma = 1.17 * sqrt(q) / (2 * N);
    for (int i = 0; i < N; ++i) {
        f->coeff[i] = SamplerZ(mu, sigma);
        g->coeff[i] = SamplerZ(mu, sigma);
    }

    PolynomialFFT fft_f = fft(*f);
    PolynomialFFT fft_g = fft(*g);

    PolynomialFFT f_inv = ifft(fft_f); // Inverse FFT to get f^-1
    for (int i = 0; i < N; ++i) {
        pk.coeff[i] = fft_g.coeff[i] / f_inv.coeff[i]; // Simplified
    }
    
    return pk;
}

// NTRUSolve algorithm (solves polynomial equations)
// Placeholder implementation
PolynomialFFT NTRUSolve(PolynomialFFT f, PolynomialFFT g, PolynomialFFT *h) {
    PolynomialFFT result;
    for (int i = 0; i < N; ++i) {
        result.coeff[i] = f.coeff[i] + g.coeff[i]; // Simplified
    }
    return result;
}

// Keygen algorithm (automatically generates SK and PK)
// Generates secret key polynomials and computes public key
void Keygen(int q) {
    PolynomialFFT f, g, h;

    h = NTRUGen(q, &f, &g);

    printf("Secret Key (SK):\n");
    for (int i = 0; i < N; ++i) {
        printf("f[%d]: %.2f + %.2fi, g[%d]: %.2f + %.2fi\n", i, creal(f.coeff[i]), cimag(f.coeff[i]), 
               i, creal(g.coeff[i]), cimag(g.coeff[i]));
    }

    printf("\nPublic Key (PK):\n");
    for (int i = 0; i < N; ++i) {
        printf("h[%d]: %.2f + %.2fi\n", i, creal(h.coeff[i]), cimag(h.coeff[i]));
    }
}

int main() {
    srand(time(0)); // Seed for random number generation
    int q;

    printf("Enter modulus q: ");
    scanf("%d", &q);
    
    Keygen(q);
    
    return 0;
}