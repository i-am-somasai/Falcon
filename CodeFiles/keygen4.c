#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <complex.h>

#define MAX_N 1024 // Maximum degree of polynomials

int Q; // Declare Q as a global variable

// Helper function to print polynomials
void print_poly(const char* name, int* poly, int n) {
    printf("%s = ", name);
    for (int i = 0; i < n; i++) {
        printf("%d ", poly[i]);
    }
    printf("\n");
}

// Helper function to perform modular arithmetic
int mod(int a, int q) {
    int r = a % q;
    return r < 0 ? r + q : r;
}

// Extended GCD algorithm to compute the inverse of a mod q
int gcd_extended(int a, int b, int* x, int* y) {
    if (a == 0) {
        *x = 0;
        *y = 1;
        return b;
    }

    int x1, y1;
    int gcd = gcd_extended(b % a, a, &x1, &y1);

    *x = y1 - (b / a) * x1;
    *y = x1;

    return gcd;
}

int mod_inv(int a, int q) {
    int x, y;
    int gcd = gcd_extended(a, q, &x, &y);
    if (gcd != 1) {
        printf("Inverse doesn't exist\n");
        exit(1);
    }
    return mod(x, q);
}

// FFT (Cooley-Tukey algorithm)
void fft(complex double* a, int n) {
    if (n <= 1) return;

    complex double even[n/2], odd[n/2];
    for (int i = 0; i < n/2; i++) {
        even[i] = a[i*2];
        odd[i] = a[i*2 + 1];
    }

    fft(even, n/2);
    fft(odd, n/2);

    for (int i = 0; i < n/2; i++) {
        complex double t = cexp(-2.0 * I * M_PI * i / n) * odd[i];
        a[i] = even[i] + t;
        a[i + n/2] = even[i] - t;
    }
}

// Inverse FFT
void ifft(complex double* a, int n) {
    for (int i = 0; i < n; i++) {
        a[i] = conj(a[i]);
    }

    fft(a, n);

    for (int i = 0; i < n; i++) {
        a[i] = conj(a[i]) / n;
    }
}

// Polynomial multiplication using FFT
void poly_multiply_fft(int* a, int* b, int* result, int n) {
    complex double A[n], B[n], C[n];

    for (int i = 0; i < n; i++) {
        A[i] = a[i];
        B[i] = b[i];
    }

    fft(A, n);
    fft(B, n);

    for (int i = 0; i < n; i++) {
        C[i] = A[i] * B[i];
    }

    ifft(C, n);

    for (int i = 0; i < n; i++) {
        result[i] = mod((int)round(creal(C[i])), Q); // Using the global Q
    }
}

// LDL* Decomposition (for 2x2 Gram matrix)
void ldl_decompose(int G[2][2], int L[2][2], int D[2][2]) {
    D[0][0] = G[0][0];
    L[1][0] = mod(G[1][0] * mod_inv(G[0][0], Q), Q); // Using the global Q
    D[1][1] = mod(G[1][1] - L[1][0] * G[1][0], Q);

    L[0][0] = 1;
    L[0][1] = 0;
    L[1][1] = 1;
}

// NTRU Reduce Algorithm
void reduce(int* f, int* g, int* F, int* G, int n) {
    int f_star[MAX_N], g_star[MAX_N];
    int ff_star[MAX_N], gg_star[MAX_N];
    int k; // Declare k

    do {
        // Compute k = round((F * f_star + G * g_star) / (ff_star + gg_star)) mod (x^n + 1)
        k = 0; // Placeholder for k calculation

        for (int i = 0; i < n; i++) {
            F[i] = mod(F[i] - k * f[i], Q); // Using the global Q
            G[i] = mod(G[i] - k * g[i], Q);
        }
    } while (k != 0);
}

// NTRU Solve (Recursive)
void ntru_solve(int n, int q, int* f, int* g, int* F, int* G) {
    if (n == 1) {
        int u, v;
        int gcd_fg = gcd_extended(f[0], g[0], &u, &v);

        if (gcd_fg != 1) {
            printf("Abort: gcd(f, g) ≠ 1\n");
            exit(1);
        }

        F[0] = v * q;
        G[0] = u * q;
        return;
    } else {
        int f_prime[MAX_N/2], g_prime[MAX_N/2];
        int F_prime[MAX_N/2], G_prime[MAX_N/2];

        for (int i = 0; i < MAX_N/2; i++) {
            f_prime[i] = f[i * 2];
            g_prime[i] = g[i * 2];
        }

        ntru_solve(n/2, q, f_prime, g_prime, F_prime, G_prime);

        for (int i = 0; i < MAX_N/2; i++) {
            F[i * 2] = F_prime[i];
            G[i * 2] = G_prime[i];
        }

        reduce(f, g, F, G, n);
    }
}

// NTRUGen algorithm
void ntrugen(int* f, int* g, int* F, int* G, int n, int q) {
    for (int i = 0; i < n; i++) {
        f[i] = rand() % q;
        g[i] = rand() % q;
    }

    while (1) {
        int invertible = 1;

        for (int i = 0; i < n; i++) {
            if (f[i] == 0) {
                invertible = 0;
                break;
            }
        }

        if (invertible) break;
        for (int i = 0; i < n; i++) {
            f[i] = rand() % q;
        }
    }

    ntru_solve(n, q, f, g, F, G);
}

// FFT-based LDL* decomposition
void ffldl(int* G, int n) {
    int L[2][2], D[2][2];
    ldl_decompose((int(*)[2])G, L, D);

    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 2; j++) {
            G[i * 2 + j] = mod(D[i][j], Q); // Using the global Q
        }
    }
}

// Keygen algorithm
void keygen(int* sk, int* pk, int n, int q) {
    int f[MAX_N], g[MAX_N], F[MAX_N], G[MAX_N];
    ntrugen(f, g, F, G, n, q);

    complex double B_fft[2][2][MAX_N];
    fft((complex double*)g, n);
    fft((complex double*)f, n); // -f
    fft((complex double*)G, n);
    fft((complex double*)F, n); // -F

    int Gram_matrix[2][2] = {
        { mod(g[0] * g[0] + f[0] * f[0], q), mod(g[0] * G[0] + f[0] * F[0], q) },
        { mod(G[0] * g[0] + F[0] * f[0], q), mod(G[0] * G[0] + F[0] * F[0], q) }
    };

    ffldl((int*)Gram_matrix, n);

    sk[0] = f[0];
    pk[0] = g[0];
}

void menu() {
    int choice, n, q;
    int sk[MAX_N], pk[MAX_N];

    while (1) {
        printf("\nUser-Driven NTRU Cryptosystem\n");
        printf("1. Generate Key Pair\n");
        printf("2. Exit\n");
        printf("Enter your choice: ");
        scanf("%d", &choice);

        switch (choice) {
            case 1:
                printf("Enter polynomial degree N (power of 2): ");
                scanf("%d", &n);
                printf("Enter modulus Q: ");
                scanf("%d", &q);

                keygen(sk, pk, n, q);

                printf("Secret Key: %d\n", sk[0]);
                printf("Public Key: %d\n", pk[0]);
                break;
            case 2:
                exit(0);
            default:
                printf("Invalid choice! Please try again.\n");
        }
    }
}

int main() {
    menu();
    return 0;
}