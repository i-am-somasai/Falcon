#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>

#define N 1024  // Size of polynomials
#define Q 12289 // Modulus

typedef struct {
    int coeffs[N];
} poly_t;

// Function Prototypes
void fft(poly_t *a, int inverse);
void ifft(poly_t *a);
void poly_reduce(poly_t *a);
void ldl(poly_t *a);
void ffldl(poly_t *a);
void ntru_keygen(poly_t *f, poly_t *g, poly_t *h);
void ntru_solve(poly_t *f, poly_t *g, poly_t *h);
void extended_gcd(poly_t *f, poly_t *g, poly_t *x, poly_t *y);

// Utility functions
void poly_add(poly_t *result, const poly_t *a, const poly_t *b);
void poly_sub(poly_t *result, const poly_t *a, const poly_t *b);
void poly_mul(poly_t *result, const poly_t *a, const poly_t *b);
void poly_mod_q(poly_t *a);

int mod_inverse(int a, int q);
int gcd(int a, int b);

// FFT and IFFT implementation
void fft(poly_t *a, int inverse) {
    int i, j, len, k;
    double complex w, wn, u, t;

    for (i = 1, j = 0; i < N; i++) {
        int bit = N >> 1;
        while (!((j ^= bit) & bit)) bit >>= 1;
        if (i < j) {
            int temp = a->coeffs[i];
            a->coeffs[i] = a->coeffs[j];
            a->coeffs[j] = temp;
        }
    }

    for (len = 2; len <= N; len <<= 1) {
        double angle = 2 * M_PI / len * (inverse ? -1 : 1);
        wn = cos(angle) + I * sin(angle);
        for (i = 0; i < N; i += len) {
            w = 1.0 + 0.0 * I;
            for (j = 0; j < len / 2; j++) {
                u = a->coeffs[i + j];
                t = w * a->coeffs[i + j + len / 2];
                a->coeffs[i + j] = u + t;
                a->coeffs[i + j + len / 2] = u - t;
                w *= wn;
            }
        }
    }

    if (inverse) {
        for (i = 0; i < N; i++) {
            a->coeffs[i] /= N;
        }
    }
}

void ifft(poly_t *a) {
    fft(a, 1);
}

// Polynomial Reduction mod Q
void poly_reduce(poly_t *a) {
    for (int i = 0; i < N; i++) {
        a->coeffs[i] %= Q;
        if (a->coeffs[i] < 0) a->coeffs[i] += Q;
    }
}

// LDL decomposition
void ldl(poly_t *a) {
    // Basic LDL decomposition applied to polynomials (simple case for diagonal and sub-diagonal)
    for (int i = 0; i < N; i++) {
        int d = a->coeffs[i];  // Diagonal element
        for (int j = i + 1; j < N; j++) {
            a->coeffs[j] -= a->coeffs[i] * a->coeffs[j] / d;
            a->coeffs[j] %= Q;
        }
    }
}

// Fast Fourier LDL decomposition (based on FFT)
void ffldl(poly_t *a) {
    // Perform LDL decomposition after FFT
    fft(a, 0);
    ldl(a);  // Apply LDL decomposition in the frequency domain
    ifft(a); // Convert back to time domain
}

// NTRU Key Generation
void ntru_keygen(poly_t *f, poly_t *g, poly_t *h) {
    // Polynomial f and g are secret keys
    // h = g * f_inv mod q, represents the public key
    poly_t f_inv;

    // Compute f_inv, the inverse of f mod q
    ntru_solve(f, &f_inv, h);

    poly_mul(h, g, &f_inv);
    poly_reduce(h);
}

// NTRU Solve (for computing inverses)
void ntru_solve(poly_t *f, poly_t *g, poly_t *h) {
    poly_t x, y;

    extended_gcd(f, g, &x, &y);

    // h = x mod q
    *h = x;
    poly_reduce(h);
}

// Extended GCD for polynomials
void extended_gcd(poly_t *f, poly_t *g, poly_t *x, poly_t *y) {
    // Implement Extended GCD algorithm for polynomials
    // Similar to regular extended GCD but in the ring of polynomials mod q
    poly_t r = *f, r_next = *g;
    poly_t s = {{1}}, s_next = {{0}};
    poly_t t = {{0}}, t_next = {{1}};

    while (!is_zero(&r_next)) {
        poly_t q;
        poly_div(&q, &r, &r_next);  // Polynomial division

        poly_t temp_r = r_next;
        poly_t temp_s = s_next;
        poly_t temp_t = t_next;

        poly_mul(&q, &q, &r_next);
        poly_sub(&r_next, &r, &q);

        poly_mul(&q, &q, &s_next);
        poly_sub(&s_next, &s, &q);

        poly_mul(&q, &q, &t_next);
        poly_sub(&t_next, &t, &q);

        r = temp_r;
        s = temp_s;
        t = temp_t;
    }

    *x = s;
    *y = t;
}

// Additional utility functions
void poly_add(poly_t *result, const poly_t *a, const poly_t *b) {
    for (int i = 0; i < N; i++) {
        result->coeffs[i] = (a->coeffs[i] + b->coeffs[i]) % Q;
    }
}

void poly_sub(poly_t *result, const poly_t *a, const poly_t *b) {
    for (int i = 0; i < N; i++) {
        result->coeffs[i] = (a->coeffs[i] - b->coeffs[i] + Q) % Q;
    }
}

void poly_mul(poly_t *result, const poly_t *a, const poly_t *b) {
    // Naive polynomial multiplication (can be optimized with FFT)
    poly_t temp = {0};
    for (int i = 0; i < N; i++) {
        for (int j = 0; j < N; j++) {
            temp.coeffs[(i + j) % N] += a->coeffs[i] * b->coeffs[j];
            temp.coeffs[(i + j) % N] %= Q;
        }
    }
    *result = temp;
}

void poly_mod_q(poly_t *a) {
    for (int i = 0; i < N; i++) {
        a->coeffs[i] %= Q;
        if (a->coeffs[i] < 0) a->coeffs[i] += Q;
    }
}

int mod_inverse(int a, int q) {
    // Extended Euclidean Algorithm for modular inverse
    int t = 0, newt = 1;
    int r = q, newr = a;

    while (newr != 0) {
        int quotient = r / newr;
        t = t - quotient * newt;
        newt = t + quotient * newt;
        r = r - quotient * newr;
        newr = r + quotient * newr;
    }

    if (r > 1) return -1;  // No inverse exists
    if (t < 0) t += q;

    return t;
}

int gcd(int a, int b) {
    while (b != 0) {
        int temp = b;
        b = a % b;
        a = temp;
    }
    return a;
}

int main() {
    // Example usage of the NTRU key generation and solving
    poly_t f = {0}, g = {0}, h = {0};

    ntru_keygen(&f, &g, &h);
    printf("NTRU Keygen complete.\n");

    return 0;
}
