#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>

#define MAX_DEGREE 4096  // Define maximum degree for polynomials
#define PI 3.14159265358979323846  // Value of pi for FFT calculations

// Function prototypes
void fft(complex double* poly, complex double* result, int n, int invert);
void fft_based_polynomial_mult(int* a, int* b, int* result, int n);
void sample_Z(int* coeffs, int n, double sigma_star);
void polynomial_subtract(int* a, int* b, int* result, int n);
double compute_norm(int* poly, int n);
void ntru_solve(int n, int q, int* f, int* g, int* F, int* G);
void reduce(int* f, int* g, int* F, int* G, int n);
void extended_gcd(int f, int g, int* u, int* v);
int gcd(int a, int b);

// New function prototypes for LDL, splitfft, and mergefft
void ldl(int* matrix, int* L, int* D, int n);
void splitfft(int* poly, int* even, int* odd, int n);
void mergefft(int* poly, int* even, int* odd, int n);
void ffldl(int* matrix, int* L, int* D, int n);  // Placeholder for FFT-based LDL

// Perform FFT (Fast Fourier Transform) or its inverse
void fft(complex double* poly, complex double* result, int n, int invert) {
    if (n == 1) {
        result[0] = poly[0];
        return;
    }
    complex double wn = cexp(2.0 * PI * I / n * (invert ? -1 : 1));  // Root of unity
    complex double w = 1;
    complex double even[n / 2], odd[n / 2], even_res[n / 2], odd_res[n / 2];
    for (int i = 0; i < n / 2; i++) {
        even[i] = poly[i * 2];       // Even indexed elements
        odd[i] = poly[i * 2 + 1];    // Odd indexed elements
    }
    fft(even, even_res, n / 2, invert);  // Recursively FFT even part
    fft(odd, odd_res, n / 2, invert);   // Recursively FFT odd part
    for (int i = 0; i < n / 2; i++) {
        result[i] = even_res[i] + w * odd_res[i];       // Compute result for even indices
        result[i + n / 2] = even_res[i] - w * odd_res[i]; // Compute result for odd indices
        if (invert) {
            result[i] /= 2;
            result[i + n / 2] /= 2;
        }
        w *= wn;  // Update w to next power of root of unity
    }
}

// Multiply two polynomials using FFT
void fft_based_polynomial_mult(int* a, int* b, int* result, int n) {
    complex double fa[n], fb[n], res[n];
    for (int i = 0; i < n; i++) {
        fa[i] = a[i];  // Convert int to complex double
        fb[i] = b[i];  // Convert int to complex double
    }
    fft(fa, fa, n, 0);  // Perform FFT on first polynomial
    fft(fb, fb, n, 0);  // Perform FFT on second polynomial
    for (int i = 0; i < n; i++) {
        res[i] = fa[i] * fb[i];  // Multiply in frequency domain
    }
    fft(res, res, n, 1);  // Perform inverse FFT
    for (int i = 0; i < n; i++) {
        result[i] = round(creal(res[i]));  // Convert back to int
    }
}

// Sample random coefficients for polynomials
void sample_Z(int* coeffs, int n, double sigma_star) {
    for (int i = 0; i < n; i++) {
        double sample = sigma_star * ((double)rand() / RAND_MAX - 0.5) * 2;  // Random sample
        coeffs[i] = (int)round(sample);  // Round to nearest integer
    }
}

// Subtract two polynomials
void polynomial_subtract(int* a, int* b, int* result, int n) {
    for (int i = 0; i < n; i++) {
        result[i] = a[i] - b[i];  // Perform subtraction
    }
}

// Compute the Euclidean norm of a polynomial
double compute_norm(int* poly, int n) {
    double norm = 0.0;
    for (int i = 0; i < n; i++) {
        norm += poly[i] * poly[i];  // Sum of squares
    }
    return sqrt(norm);  // Square root of sum
}

// Solve NTRU problem
void ntru_solve(int n, int q, int* f, int* g, int* F, int* G) {
    if (n == 1) {
        int u, v;
        extended_gcd(f[0], g[0], &u, &v);  // Compute extended GCD
        if (gcd(f[0], g[0]) != 1) {  // Check if gcd is 1
            F[0] = -1;
            G[0] = -1;
            return;
        }
        F[0] = v * q;  // Compute result
        G[0] = u * q;  // Compute result
        return;
    } else {
        int n_half = n / 2;
        int f_prime[n_half], g_prime[n_half], F_prime[n_half], G_prime[n_half];
        fft_based_polynomial_mult(f, g, f_prime, n);  // Polynomial multiplication
        fft_based_polynomial_mult(g, g_prime, g_prime, n);
        ntru_solve(n_half, q, f_prime, g_prime, F_prime, G_prime);  // Recursively solve
        for (int i = 0; i < n_half; i++) {
            F[i] = (F_prime[i] * g[i]) % q;  // Compute new coefficients
            G[i] = (G_prime[i] * f[i]) % q;
        }
        reduce(f, g, F, G, n);  // Reduce polynomials
        return;
    }
}

// Reduce polynomials F and G to ensure they satisfy certain properties
void reduce(int* f, int* g, int* F, int* G, int n) {
    int k[n];
    int Ff_star[n], Gg_star[n], ff_star[n], gg_star[n], numerator[n];
    int mod = 7; // Example modulus q
    do {
        fft_based_polynomial_mult(F, f, Ff_star, n);  // Polynomial multiplications
        fft_based_polynomial_mult(G, g, Gg_star, n);
        fft_based_polynomial_mult(f, f, ff_star, n);
        fft_based_polynomial_mult(g, g, gg_star, n);
        for (int i = 0; i < n; i++) {
            numerator[i] = (Ff_star[i] + Gg_star[i]) % mod;  // Compute numerator
        }
        int denominator[n];
        for (int i = 0; i < n; i++) {
            denominator[i] = (ff_star[i] + gg_star[i]) % mod;  // Compute denominator
        }
        fft_based_polynomial_mult(numerator, denominator, k, n);  // k = numerator / denominator
        polynomial_subtract(F, k, F, n);  // F = F - k
        polynomial_subtract(G, k, G, n);  // G = G - k
    } while (compute_norm(F, n) > 1);  // Check norm condition
}

// Extended GCD for solving Diophantine equations
void extended_gcd(int f, int g, int* u, int* v) {
    if (g == 0) {
        *u = 1;
        *v = 0;
        return;
    }
    int u1, v1;
    extended_gcd(g, f % g, &u1, &v1);  // Recursively compute GCD
    *u = v1;
    *v = u1 - (f / g) * v1;
}

// Compute GCD of two integers
int gcd(int a, int b) {
    if (b == 0) return a;
    return gcd(b, a % b);
}

// LDL Decomposition (placeholder implementation)
void ldl(int* matrix, int* L, int* D, int n) {
    // Basic LDL decomposition logic would go here
    // For a symmetric matrix A, find L and D such that A = L * D * L^T
    // This is a simplified placeholder version
    for (int i = 0; i < n; i++) {
        L[i] = 1;  // Example L values
        D[i] = matrix[i];  // Example D values (diagonal)
    }
}

// FFT splitting (even and odd-indexed elements)
void splitfft(int* poly, int* even, int* odd, int n) {
    for (int i = 0; i < n / 2; i++) {
        even[i] = poly[i * 2];       // Even indexed elements
        odd[i] = poly[i * 2 + 1];    // Odd indexed elements
    }
}

// FFT merging (combine even and odd parts)
void mergefft(int* poly, int* even, int* odd, int n) {
    for (int i = 0; i < n / 2; i++) {
        poly[i] = even[i] + odd[i];  // Example merge logic
        poly[i + n / 2] = even[i] - odd[i];
    }
}

// FFT-based LDL decomposition (placeholder)
void ffldl(int* matrix, int* L, int* D, int n) {
    // FFT-based optimization of LDL decomposition would go here
    // This is a simplified placeholder version using FFT for matrix operations
    ldl(matrix, L, D, n);  // Placeholder: calling standard LDL decomposition
}

int main() {
    int n, q;

    // Solve the NTRU problem
    printf("Solving the NTRU problem...\n");
    printf("Enter the degree of the polynomials (n): ");
    scanf("%d", &n);
    printf("Enter the modulus (q): ");
    scanf("%d", &q);

    int f[MAX_DEGREE], g[MAX_DEGREE], F[MAX_DEGREE], G[MAX_DEGREE];

    printf("Enter the coefficients of polynomial f (space-separated):\n");
    for (int i = 0; i < n; i++) {
        printf("Coefficient %d: ", i);
        scanf("%d", &f[i]);
    }

    printf("Enter the coefficients of polynomial g (space-separated):\n");
    for (int i = 0; i < n; i++) {
        printf("Coefficient %d: ", i);
        scanf("%d", &g[i]);
    }

    ntru_solve(n, q, f, g, F, G);

    printf("Resulting polynomial F:\n");
    for (int i = 0; i < n; i++) {
        printf("Coefficient %d: %d\n", i, F[i]);
    }

    printf("Resulting polynomial G:\n");
    for (int i = 0; i < n; i++) {
        printf("Coefficient %d: %d\n", i, G[i]);
    }

    // Perform FFT-based polynomial multiplication
    printf("Performing FFT-based polynomial multiplication...\n");
    printf("Enter the degree of the polynomials (n): ");
    scanf("%d", &n);

    int a[MAX_DEGREE], b[MAX_DEGREE], result[MAX_DEGREE];

    printf("Enter the coefficients of polynomial a (space-separated):\n");
    for (int i = 0; i < n; i++) {
        printf("Coefficient %d: ", i);
        scanf("%d", &a[i]);
    }

    printf("Enter the coefficients of polynomial b (space-separated):\n");
    for (int i = 0; i < n; i++) {
        printf("Coefficient %d: ", i);
        scanf("%d", &b[i]);
    }

    fft_based_polynomial_mult(a, b, result, n);

    printf("Resulting polynomial (after multiplication):\n");
    for (int i = 0; i < n; i++) {
        printf("Coefficient %d: %d\n", i, result[i]);
    }

    // Perform LDL decomposition
    printf("Performing LDL decomposition...\n");
    printf("Enter the size of the matrix (n x n): ");
    scanf("%d", &n);

    int matrix[MAX_DEGREE], L[MAX_DEGREE], D[MAX_DEGREE];

    printf("Enter the elements of the matrix (row-major order):\n");
    for (int i = 0; i < n * n; i++) {
        printf("Element %d: ", i);
        scanf("%d", &matrix[i]);
    }

    ldl(matrix, L, D, n);

    printf("L matrix:\n");
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            printf("%d ", L[i * n + j]);
        }
        printf("\n");
    }

    printf("D matrix:\n");
    for (int i = 0; i < n; i++) {
        printf("%d ", D[i]);
    }
    printf("\n");

    // Perform FFT-based LDL decomposition
    printf("Performing FFT-based LDL decomposition...\n");
    printf("Enter the size of the matrix (n x n): ");
    scanf("%d", &n);

    int fft_matrix[MAX_DEGREE], fft_L[MAX_DEGREE], fft_D[MAX_DEGREE];

    printf("Enter the elements of the matrix (row-major order):\n");
    for (int i = 0; i < n * n; i++) {
        printf("Element %d: ", i);
        scanf("%d", &fft_matrix[i]);
    }

    ffldl(fft_matrix, fft_L, fft_D, n);

    printf("L matrix (FFT-based):\n");
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            printf("%d ", fft_L[i * n + j]);
        }
        printf("\n");
    }

    printf("D matrix (FFT-based):\n");
    for (int i = 0; i < n; i++) {
        printf("%d ", fft_D[i]);
    }
    printf("\n");

    return 0;
}
