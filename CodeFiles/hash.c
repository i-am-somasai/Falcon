#include <stdio.h>
#include <stdlib.h>
#include <openssl/evp.h>
#include <openssl/sha.h>
#include <stdint.h>

EVP_MD_CTX* SHAKE_256_Init() {
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_shake256(), NULL);
    return ctx;
}

void SHAKE_256_Inject(EVP_MD_CTX* ctx, const char* str) {
    EVP_DigestUpdate(ctx, str, strlen(str));
}

void SHAKE_256_Extract(EVP_MD_CTX* ctx, uint8_t* output, size_t outlen) {
    EVP_DigestFinalXOF(ctx, output, outlen);
}

void HashToPoint(const char* str, int q, int n, uint8_t* c) {
    int k = (1 << 16) / q;  
    EVP_MD_CTX* ctx = SHAKE_256_Init(); 
    SHAKE_256_Inject(ctx, str);

    int i = 0;
    while (i < n) {
        uint8_t t[16];  
        SHAKE_256_Extract(ctx, t, 16);  

        uint32_t t_val = *(uint32_t*)t; 

        if (t_val < k * q) {
            c[i] = t_val % q;  
            i++;
        }
    }

    EVP_MD_CTX_free(ctx); 
}

int main() {
    const char* str = "input_string";
    int q = 65537; 
    int n = 5;

    uint8_t* c = malloc(n * sizeof(uint8_t));

    HashToPoint(str, q, n, c);

    printf("Polynomial coefficients:\n");
    for (int i = 0; i < n; i++) {
        printf("c[%d] = %d\n", i, c[i]);
    }

    free(c);

    return 0;
}
