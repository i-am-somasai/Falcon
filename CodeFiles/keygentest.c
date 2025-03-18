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

// FFT algorithm for polynomials
PolynomialFFT fft(PolynomialFFT f) {
    PolynomialFFT F;
    int n = N;
    for (int i = 0; i < n; i++) {
        F.coeff[i] = 0;
        for (int j = 0; j < n; j++) {
            F.coeff[i] += f.coeff[j] * cexp(-2.0 * I * PI * i * j / n); // FFT formula
        }
    }
    return F;
}

// IFFT algorithm for polynomials
PolynomialFFT ifft(PolynomialFFT F) {
    PolynomialFFT f;
    int n = N;
    for (int i = 0; i < n; i++) {
        f.coeff[i] = 0;
        for (int j = 0; j < n; j++) {
            f.coeff[i] += F.coeff[j] * cexp(2.0 * I * PI * i * j / n); // IFFT formula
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
    if (N == 2) {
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
    for (int k = 0; k < N / 2; ++k) {
        double complex zeta = cexp(I * 2 * PI * k / N);
        f0->coeff[k] = 0.5 * (f.coeff[k] + f.coeff[N - k]);
        f1->coeff[k] = 0.5 * (f.coeff[k] - f.coeff[N - k]) / zeta;
    }
}

// Reduce algorithm (to reduce F and G based on f and g)
// Updates F and G based on polynomials f and g
void reduce(PolynomialFFT *f, PolynomialFFT *g, PolynomialFFT *F, PolynomialFFT *G) {
    PolynomialFFT k;
    while (1) {
        // Compute k using FFT representation
        for (int i = 0; i < N; ++i) {
            k.coeff[i] = (F->coeff[i] * conj(f->coeff[i]) + G->coeff[i] * conj(g->coeff[i])) /
                         (f->coeff[i] * conj(f->coeff[i]) + g->coeff[i] * conj(g->coeff[i]));
        }

        // Update F and G
        for (int i = 0; i < N; ++i) {
            F->coeff[i] -= k.coeff[i] * f->coeff[i];
            G->coeff[i] -= k.coeff[i] * g->coeff[i];
        }

        // Exit loop if k is sufficiently small (e.g., all zeros)
        int zero = 1;
        for (int i = 0; i < N; ++i) {
            if (creal(k.coeff[i]) != 0 || cimag(k.coeff[i]) != 0) {
                zero = 0;
                break;
            }
        }
        if (zero) break;
    }
}

// NTRUGen algorithm (generates polynomials f and g and computes public key)
PolynomialFFT NTRUGen(int q, PolynomialFFT *f, PolynomialFFT *g) {
    PolynomialFFT pk;
    
    // Sample polynomials f and g
    double mu = 0.0, sigma = 1.17 * sqrt(q) / (2 * N);
    for (int i = 0; i < N; ++i) {
        f->coeff[i] = SamplerZ(mu, sigma);
        g->coeff[i] = SamplerZ(mu, sigma);
    }

    // Compute FFT for f and g
    PolynomialFFT fft_f = fft(*f);
    PolynomialFFT fft_g = fft(*g);

    // Compute public key h = (q * g) * f^{-1} mod q
    PolynomialFFT f_inv = ifft(fft_f); // Inverse FFT to get f^-1
    PolynomialFFT h;
    for (int i = 0; i < N; ++i) {
        h.coeff[i] = (q * g->coeff[i] * conj(f_inv.coeff[i])) / q; // Simplified, needs actual modular inversion
    }
    
    return h;
}

// NTRUSolve algorithm (solves polynomial equations)
PolynomialFFT NTRUSolve(PolynomialFFT f, PolynomialFFT g, PolynomialFFT *h) {
    PolynomialFFT result;
    
    // Example solution using polynomial arithmetic and FFT
    PolynomialFFT fft_f = fft(f);
    PolynomialFFT fft_g = fft(g);
    PolynomialFFT fft_h = fft(*h);
    
    // Solve equations using polynomial arithmetic
    // Placeholder for actual solving logic
    for (int i = 0; i < N; ++i) {
        result.coeff[i] = fft_h.coeff[i] / (fft_f.coeff[i] + fft_g.coeff[i]); // Simplified
    }
    
    return result;
}

// Keygen algorithm (automatically generates SK and PK)
// Generates secret key polynomials and computes public key
void Keygen(int q) {
    PolynomialFFT f, g, h;

    // Generate keys using NTRUGen
    h = NTRUGen(q, &f, &g);

    // Print Secret Key (SK)
    printf("Secret Key (SK):\n");
    for (int i = 0; i < N; ++i) {
        printf("f[%d]: %.2f + %.2fi, g[%d]: %.2f + %.2fi\n", i, creal(f.coeff[i]), cimag(f.coeff[i]), 
               i, creal(g.coeff[i]), cimag(g.coeff[i]));
    }

    // Print Public Key (PK)
    printf("\nPublic Key (PK):\n");
    for (int i = 0; i < N; ++i) {
        printf("h[%d]: %.2f + %.2fi\n", i, creal(h.coeff[i]), cimag(h.coeff[i]));
    }
}

int main() {
    srand(time(0)); // Seed for random number generation
    int q;

    // Prompt the user for modulus q
    printf("Enter modulus q: ");
    scanf("%d", &q);
    
    // Generate keys and display them
    Keygen(q);
    
    return 0;
}
