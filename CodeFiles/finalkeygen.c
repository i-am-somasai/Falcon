#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>
#include <time.h>
#include <stdint.h>  // Include this header for int64_t

// Define a structure for polynomials with coefficients and degree
typedef struct {
    double complex *coeff; // Pointer to dynamically allocated array for polynomial coefficients
    int degree; // Degree of the polynomial
} PolynomialFFT;

// Function prototypes
PolynomialFFT fft(PolynomialFFT f);
PolynomialFFT ifft(PolynomialFFT f);
void splitfft(PolynomialFFT f, PolynomialFFT *f0, PolynomialFFT *f1);
void reduce(PolynomialFFT *f, PolynomialFFT *g, PolynomialFFT *F, PolynomialFFT *G);
int BaseSampler();
int SamplerZ(double mu, double sigma);
void LDL(PolynomialFFT G, PolynomialFFT *L, PolynomialFFT *D);
void ffLDL(PolynomialFFT G, PolynomialFFT *T);
PolynomialFFT NTRUGen(int q, PolynomialFFT *f, PolynomialFFT *g);
PolynomialFFT NTRUSolve(PolynomialFFT f, PolynomialFFT g);
PolynomialFFT ApproxExp(double r, int ccs);
int BerExp(double x, int ccs);

// Compute the FFT (Fast Fourier Transform) of a polynomial
PolynomialFFT fft(PolynomialFFT f) {
    PolynomialFFT F;
    F.degree = f.degree;
    F.coeff = (double complex *)malloc(F.degree * sizeof(double complex)); // Allocate memory for FFT result
    int n = F.degree;

    // Compute the FFT
    for (int i = 0; i < n; i++) {
        F.coeff[i] = 0;
        for (int j = 0; j < n; j++) {
            // FFT formula for discrete Fourier transform
            F.coeff[i] += f.coeff[j] * cexp(-2.0 * I * M_PI * i * j / n);
        }
    }
    return F;
}

// Compute the IFFT (Inverse Fast Fourier Transform) of a polynomial
PolynomialFFT ifft(PolynomialFFT F) {
    PolynomialFFT f;
    f.degree = F.degree;
    f.coeff = (double complex *)malloc(f.degree * sizeof(double complex)); // Allocate memory for IFFT result
    int n = f.degree;

    // Compute the IFFT
    for (int i = 0; i < n; i++) {
        f.coeff[i] = 0;
        for (int j = 0; j < n; j++) {
            // IFFT formula for inverse discrete Fourier transform
            f.coeff[i] += F.coeff[j] * cexp(2.0 * I * M_PI * i * j / n);
        }
        f.coeff[i] /= n; // Normalize the result
    }
    return f;
}

// BaseSampler: Simulates base sampler output in the range {0...18}
int BaseSampler() {
    return rand() % 19;
}

// SamplerZ: Samples an integer from a Gaussian distribution
int SamplerZ(double mu, double sigma) {
    double r = mu - floor(mu); // Fractional part of mu
    while (1) {
        int z0 = BaseSampler(); // Sample base integer
        int b = rand() % 2; // Randomly select 0 or 1
        int z = b + (2 * b - 1) * z0; // Generate integer z
        // Calculate Gaussian probability density function
        double x = (pow(z - r, 2) / (2 * pow(sigma, 2))) - (pow(z0, 2) / (2 * pow(sigma, 2)));
        // Accept or reject the sample based on probability
        if (exp(-x) >= rand() / (RAND_MAX + 1.0)) {
            return z + (int)floor(mu); // Return the sampled value
        }
    }
}

// LDL Decomposition: Performs LDL decomposition on a polynomial G
void LDL(PolynomialFFT G, PolynomialFFT *L, PolynomialFFT *D) {
    L->degree = 2;
    D->degree = 2;
    L->coeff = (double complex *)malloc(L->degree * sizeof(double complex));
    D->coeff = (double complex *)malloc(D->degree * sizeof(double complex));
    
    D->coeff[0] = G.coeff[0]; // Diagonal element of D
    L->coeff[1] = G.coeff[1] / G.coeff[0]; // Lower triangular matrix L
    D->coeff[1] = G.coeff[1] - L->coeff[1] * conj(L->coeff[1]) * G.coeff[0]; // Update D
}

// Recursive FFT-based LDL Decomposition: Performs recursive LDL decomposition on polynomial G
void ffLDL(PolynomialFFT G, PolynomialFFT *T) {
    PolynomialFFT L, D;
    LDL(G, &L, &D); // Perform LDL decomposition
    T->coeff[0] = L.coeff[1];  // Storing result of LDL decomposition
    if (G.degree == 2) {
        T->coeff[1] = D.coeff[0]; // Assign left child
        T->coeff[2] = D.coeff[1]; // Assign right child
    } else {
        PolynomialFFT G0, G1;
        splitfft(D, &G0, &G1); // Split polynomial D into two parts
        ffLDL(G0, T);  // Recursive call for the first part
        ffLDL(G1, T + 1); // Recursive call for the second part
    }
}

// SplitFFT: Splits a polynomial into even and odd indexed parts
void splitfft(PolynomialFFT f, PolynomialFFT *f0, PolynomialFFT *f1) {
    int n = f.degree;
    f0->degree = f1->degree = n / 2;
    f0->coeff = (double complex *)malloc(f0->degree * sizeof(double complex));
    f1->coeff = (double complex *)malloc(f1->degree * sizeof(double complex));
    
    for (int k = 0; k < n / 2; ++k) {
        double complex zeta = cexp(I * 2 * M_PI * k / n); // Calculate twiddle factor
        f0->coeff[k] = 0.5 * (f.coeff[k] + f.coeff[n - k - 1]); // Even indexed part
        f1->coeff[k] = 0.5 * (f.coeff[k] - f.coeff[n - k - 1]) / zeta; // Odd indexed part
    }
}

// Reduce: Reduces polynomials F and G based on polynomials f and g
void reduce(PolynomialFFT *f, PolynomialFFT *g, PolynomialFFT *F, PolynomialFFT *G) {
    PolynomialFFT k;
    k.degree = F->degree;
    k.coeff = (double complex *)malloc(k.degree * sizeof(double complex));

    while (1) {
        // Compute k using FFT representation
        for (int i = 0; i < F->degree; ++i) {
            k.coeff[i] = (F->coeff[i] * conj(f->coeff[i]) + G->coeff[i] * conj(g->coeff[i])) /
                         (f->coeff[i] * conj(f->coeff[i]) + g->coeff[i] * conj(g->coeff[i]));
        }

        // Update F and G
        for (int i = 0; i < F->degree; ++i) {
            F->coeff[i] -= k.coeff[i] * f->coeff[i]; // Update F
            G->coeff[i] -= k.coeff[i] * g->coeff[i]; // Update G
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

    free(k.coeff);
}

// ApproxExp: Approximates the exponential function for polynomials
PolynomialFFT ApproxExp(double r, int ccs) {
    PolynomialFFT result;
    result.degree = 1; // Simple approximation, adjust degree as needed
    result.coeff = (double complex *)malloc(result.degree * sizeof(double complex));
    
    // Polynomial approximation of the exponential function
    result.coeff[0] = ccs * exp(r);
    
    return result;
}

// BerExp: Computes Bernoulli expansion or coefficients
int BerExp(double x, int ccs) {
    int s = (int)floor(x / log(2.0));
    double r = x - s * log(2.0);
    s = (s > 63) ? 63 : s;

    // Approximate exponential function
    PolynomialFFT approxExpResult = ApproxExp(r, ccs);

    int64_t z = (int64_t)((2.0 * creal(approxExpResult.coeff[0]) - 1.0) * (1 << s));
    free(approxExpResult.coeff); // Free allocated memory

    return (int)z;
}

// NTRUGen: Generates polynomials f and g and computes the public key
PolynomialFFT NTRUGen(int q, PolynomialFFT *f, PolynomialFFT *g) {
    PolynomialFFT pk;
    pk.degree = f->degree;
    pk.coeff = (double complex *)malloc(pk.degree * sizeof(double complex)); // Allocate memory for public key

    // Sample polynomials f and g
    double mu = 0.0, sigma = 1.17 * sqrt(q) / (2 * f->degree);
    for (int i = 0; i < f->degree; ++i) {
        f->coeff[i] = SamplerZ(mu, sigma); // Sample coefficients for f
        g->coeff[i] = SamplerZ(mu, sigma); // Sample coefficients for g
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

// NTRUSolve: Solves the NTRU problem to generate h
PolynomialFFT NTRUSolve(PolynomialFFT f, PolynomialFFT g) {
    PolynomialFFT result;
    result.degree = f.degree;
    result.coeff = (double complex *)malloc(result.degree * sizeof(double complex)); // Allocate memory for result

    // Solve the NTRU problem
    // Simplified calculation: element-wise multiplication for demonstration
    for (int i = 0; i < result.degree; ++i) {
        result.coeff[i] = f.coeff[i] * g.coeff[i];
    }

    return result;
}

// Main function: Entry point of the program
int main() {
    int degree;
    printf("Enter polynomial degree (N): ");
    scanf("%d", &degree); // Get polynomial degree from the user

    // Initialize polynomials f, g, and h
    PolynomialFFT f, g, h;
    f.degree = g.degree = h.degree = degree;
    f.coeff = (double complex *)malloc(f.degree * sizeof(double complex));
    g.coeff = (double complex *)malloc(g.degree * sizeof(double complex));
    h.coeff = (double complex *)malloc(h.degree * sizeof(double complex));

    int q = 12889; // Example modulus for public key computation
    PolynomialFFT pk = NTRUGen(q, &f, &g); // Generate public key
    h = NTRUSolve(f, g); // Compute secret key

    // Output the secret key
    printf("Secret Key (SK):\n");
    for (int i = 0; i < f.degree; ++i) {
        printf("f[%d]: %.2f + %.2fi, g[%d]: %.2f + %.2fi\n", i, creal(f.coeff[i]), cimag(f.coeff[i]), i, creal(g.coeff[i]), cimag(g.coeff[i]));
    }
    // Output the public key
    printf("Public Key (PK):\n");
    for (int i = 0; i < pk.degree; ++i) {
        printf("h[%d]: %.2f + %.2fi\n", i, creal(pk.coeff[i]), cimag(pk.coeff[i]));
    }

    // Free allocated memory
    free(f.coeff);
    free(g.coeff);
    free(h.coeff);
    free(pk.coeff);

    return 0;
}