#include <stdio.h>
#include <stdlib.h>
#include <complex.h>

int main() {
    int n;
    printf("Enter the degree of the polynomial: ");
    scanf("%d", &n);

    double complex *fft = malloc(n * sizeof(double complex));
    printf("Enter the coefficients of the polynomial:\n");
    for (int i = 0; i < n; i++) {
        double real, imag;
        printf("Coefficient %d (real, imag): ", i);
        scanf("%lf %lf", &real, &imag);
        fft[i] = real + imag * I;
    }

    double zeta_real, zeta_imag;
    printf("Enter the root zeta (real, imag): ");
    scanf("%lf %lf", &zeta_real, &zeta_imag);
    double complex zeta = zeta_real + zeta_imag * I;
    double complex zeta_prime = zeta * zeta;

    double complex *fft0 = malloc(n * sizeof(double complex));
    double complex *fft1 = malloc(n * sizeof(double complex));

    for (int i = 0; i < n; i++) {
        double complex f_zeta = fft[i];
        double complex f_neg_zeta = fft[(i + n/2) % n];
        fft0[i] = (f_zeta + f_neg_zeta) / 2;
        fft1[i] = (f_zeta - f_neg_zeta) / (2 * zeta);
    }

    printf("FFT(f0):\n");
    for (int i = 0; i < n; i++) {
        printf("%.2f + %.2fi\n", creal(fft0[i]), cimag(fft0[i]));
    }

    printf("FFT(f1):\n");
    for (int i = 0; i < n; i++) {
        printf("%.2f + %.2fi\n", creal(fft1[i]), cimag(fft1[i]));
    }

    free(fft);
    free(fft0);
    free(fft1);

    return 0;
}
