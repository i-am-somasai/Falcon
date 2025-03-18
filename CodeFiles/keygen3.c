#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>

#define MAX_DEGREE 4096  // Define maximum degree for polynomials
#define PI 3.14159265358979323846  // Value of pi for FFT calculations

// Function prototypes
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

// Divide two polynomials using FFT (not typically used in practical cases)
void fft_based_polynomial_divide(int* numerator, int* denominator, int* quotient, int n) {
    complex double fn[n], fd[n], fq[n];
    for (int i = 0; i < n; i++) {
        fn[i] = numerator[i];
        fd[i] = denominator[i];
    }
    fft(fn, fn, n, 0);  // FFT of numerator
    fft(fd, fd, n, 0);  // FFT of denominator
    for (int i = 0; i < n; i++) {
        fq[i] = fn[i] / fd[i];  // Divide in frequency domain
    }
    fft(fq, fq, n, 1);  // Perform inverse FFT
    for (int i = 0; i < n; i++) {
        quotient[i] = round(creal(fq[i]));  // Convert back to int
    }
}

// Evaluate a polynomial at its roots using FFT (used in reduction steps)
void fft_based_evaluate_at_roots(int* poly, int* result, int n) {
    complex double f[n];
    for (int i = 0; i < n; i++) {
        f[i] = poly[i];
    }
    fft(f, f, n, 0);  // Perform FFT
    for (int i = 0; i < n; i++) {
        result[i] = round(creal(f[i]));  // Convert back to int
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
        fft_based_evaluate_at_roots(f, f_prime, n);  // Evaluate polynomials at roots
        fft_based_evaluate_at_roots(g, g_prime, n);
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
        fft_based_polynomial_divide(numerator, denominator, k, n);  // Divide polynomials
        int kf[n], kg[n];
        fft_based_polynomial_mult(k, f, kf, n);  // Multiply k with polynomials
        fft_based_polynomial_mult(k, g, kg, n);
        polynomial_subtract(F, kf, F, n);  // Subtract result
        polynomial_subtract(G, kg, G, n);  // Subtract result
    } while (compute_norm(F, n) + compute_norm(G, n) >= compute_norm(f, n) + compute_norm(g, n));
}

// Extended GCD algorithm
void extended_gcd(int f, int g, int* u, int* v) {
    if (g == 0) {
        *u = 1;
        *v = 0;
        return;
    } else {
        int u1, v1;
        extended_gcd(g, f % g, &u1, &v1);  // Recursively compute GCD
        *u = v1;
        *v = u1 - (f / g) * v1;
    }
}

// Calculate GCD of two integers
int gcd(int a, int b) {
    while (b != 0) {
        int temp = b;
        b = a % b;
        a = temp;
    }
    return a;
}

int main() {
    int n, option;

    // User input for the degree of polynomials (size n)
    printf("Enter the size of the polynomials (must be a power of 2, e.g., 4, 8, 16, ...): ");
    scanf("%d", &n);

    int poly1[n], poly2[n], result[n];

    // Initialize arrays to 0
    for (int i = 0; i < n; i++) {
        poly1[i] = 0;
        poly2[i] = 0;
        result[i] = 0;
    }

    // Input coefficients for first polynomial
    printf("Enter the coefficients of the first polynomial (space-separated, highest degree first):\n");
    for (int i = 0; i < n; i++) {
        scanf("%d", &poly1[i]);
    }

    // Input coefficients for second polynomial
    printf("Enter the coefficients of the second polynomial (space-separated, highest degree first):\n");
    for (int i = 0; i < n; i++) {
        scanf("%d", &poly2[i]);
    }

    // Display options for the user to choose an operation
    printf("Choose an operation:\n");
    printf("1. FFT-based Polynomial Multiplication\n");
    printf("2. FFT-based Polynomial Division\n");
    printf("3. Evaluate Polynomial at Roots of Unity using FFT\n");
    scanf("%d", &option);

    switch (option) {
        case 1:
            // Perform FFT-based Polynomial Multiplication
            fft_based_polynomial_mult(poly1, poly2, result, n);
            printf("Result of Polynomial Multiplication:\n");
            for (int i = 0; i < n; i++) {
                printf("%d ", result[i]);
            }
            printf("\n");
            break;
        case 2:
            // Perform FFT-based Polynomial Division
            fft_based_polynomial_divide(poly1, poly2, result, n);
            printf("Result of Polynomial Division:\n");
            for (int i = 0; i < n; i++) {
                printf("%d ", result[i]);
            }
            printf("\n");
            break;
        case 3:
            // Evaluate Polynomial at Roots of Unity using FFT
            fft_based_evaluate_at_roots(poly1, result, n);
            printf("Polynomial evaluated at roots of unity:\n");
            for (int i = 0; i < n; i++) {
                printf("%d ", result[i]);
            }
            printf("\n");
            break;
        default:
            printf("Invalid option selected.\n");
            break;
    }

    return 0;
}
