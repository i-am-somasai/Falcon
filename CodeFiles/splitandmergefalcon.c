#include <stdio.h>
#include <stdlib.h>
#include <complex.h>
typedef double complex cptr;
void splitfft(cptr *fft, int n, cptr *fft0, cptr *fft1, cptr zeta, cptr zeta_prime) 
{
    for (int i = 0; i < n; i++) 
    {
        cptr f_zeta = fft[i];
        cptr f_neg_zeta = fft[(i + n / 2) % n];
        fft0[i] = (f_zeta + f_neg_zeta) / 2;
        fft1[i] = (f_zeta - f_neg_zeta) / (2 * zeta_prime);
    }
}
void mergefft(cptr *fft0, cptr *fft1, int n, cptr *fft, cptr zeta, cptr zeta_prime) 
{
    for (int i = 0; i < n; i++) 
    {
        cptr f0_zeta_prime = fft0[i];
        cptr f1_zeta_prime = fft1[i];
        fft[i] = f0_zeta_prime + f1_zeta_prime * zeta_prime;  // here we are multiplying with zeta_prime due to we are dividing by zeta_prime in split function.
    }
}
int main() 
{
    int n;
    printf("Enter the degree of the polynomial: ");
    scanf("%d", &n);
    cptr *fft = malloc(n * sizeof(cptr));
    printf("Enter the coefficients of the polynomial:\n");
    for (int i = 0; i < n; i++) 
    {
        double real, imag;
        printf("Coefficient %d (real, imag): ", i);
        scanf("%lf %lf", &real, &imag);
        fft[i] = real + imag * I;
    }
    double zeta_real, zeta_imag;
    printf("Enter the root zeta real and img: ");
    scanf("%lf %lf", &zeta_real, &zeta_imag);
    cptr zeta = zeta_real + zeta_imag * I;
    cptr zeta_prime = zeta * zeta;
    cptr *fft0 = malloc(n * sizeof(cptr));
    cptr *fft1 = malloc(n * sizeof(cptr));
    splitfft(fft, n,fft0,fft1, zeta, zeta_prime);
    printf("FFT(f0):\n");
    for (int i = 0; i < n; i++) 
    {
        printf("%.2f + %.2fi\n", creal(fft0[i]), cimag(fft0[i]));
    }
    printf("FFT(f1):\n");
    for (int i = 0; i < n; i++) 
    {
        printf("%.2f + %.2fi\n", creal(fft1[i]), cimag(fft1[i]));
    }
    mergefft(fft0,fft1, n,fft, zeta, zeta_prime);
    printf("Merged FFT(f):\n");
    for (int i = 0; i < n; i++) 
    {
        printf("%.2f + %.2fi\n", creal(fft[i]), cimag(fft[i]));
    }
    free(fft);
    free(fft0);
    free(fft1);
    return 0;
}
