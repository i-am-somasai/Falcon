#include <stdint.h>
#include <stdio.h>

// The constants C used in the algorithm
uint64_t C[] = {
    0x00000004741183A3, 0x00000036548CFC06, 0x0000024FDCBF140A,
    0x0000171D939DE045, 0x0000D00CF58F6F84, 0x000680681CF796E3,
    0x002D82D8305B0FEA, 0x011111110E066FD0, 0x0555555555070F00,
    0x155555555581FF00, 0x400000000002B400, 0x7FFFFFFFFFFF4800,
    0x8000000000000000
};

// Function to simulate 128-bit multiplication and return the high 64 bits
uint64_t mul64_high(uint64_t a, uint64_t b) {
    // Split a and b into high and low 32-bit parts
    uint64_t a_high = a >> 32;
    uint64_t a_low = a & 0xFFFFFFFF;
    uint64_t b_high = b >> 32;
    uint64_t b_low = b & 0xFFFFFFFF;

    // Compute the partial products
    uint64_t high_high = a_high * b_high;
    uint64_t high_low = a_high * b_low;
    uint64_t low_high = a_low * b_high;
    uint64_t low_low = a_low * b_low;

    // Combine the results (we only need the high 64 bits)
    uint64_t mid = (low_low >> 32) + (high_low & 0xFFFFFFFF) + (low_high & 0xFFFFFFFF);
    return high_high + (high_low >> 32) + (low_high >> 32) + (mid >> 32);
}

// Function to compute the ApproxExp algorithm
uint64_t ApproxExp(double x, double ccs) {
    // Step 2: Initialize y
    uint64_t y = C[0];
    
    // Step 3: Convert x to fixed-point representation (scaled by 2^63)
    uint64_t z = (uint64_t)(x * (1ULL << 63));
    
    // Step 4: Iterative refinement
    for (int u = 1; u <= 12; u++) {
        // Refining y: y = C[u] - (z * y) >> 63
        uint64_t product_high = mul64_high(z, y); // 128-bit product, high 64 bits
        y = C[u] - product_high;                  // Use the top 64 bits
    }
    
    // Step 6: Convert ccs to fixed-point representation
    z = (uint64_t)(ccs * (1ULL << 63));
    
    // Step 7: Final adjustment
    uint64_t final_product_high = mul64_high(z, y); // 128-bit product, high 64 bits
    y = final_product_high;                         // Use the top 64 bits
    
    // Step 8: Return the result
    return y;
}

int main() {
    double x = 0.5;  // Example input for x
    double ccs = 0.8;  // Example input for ccs
    
    // Call the ApproxExp function
    uint64_t result = ApproxExp(x, ccs);
    
    // Print the result
    printf("ApproxExp(%.2f, %.2f) = %llu\n", x, ccs, result);
    
    return 0;
}
