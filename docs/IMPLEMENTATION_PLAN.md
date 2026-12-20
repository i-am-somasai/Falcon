# Falcon Portable C99 Implementation Plan

## 1. Architecture & Directory Layout

All production code is portable **C99** using only the C standard library (`<stdint.h>`, `<stddef.h>`, `<string.h>`, `<math.h>` — zero OpenSSL/GMP/external crypto libraries).
Compiler flags: `-std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off` (never `-ffast-math`).
No dynamic allocation (`malloc`/`calloc`/`free`) anywhere in the library (`keygen`, `sign`, or `verify`); all temporary storage uses caller-provided scratch buffers with documented macro sizes.
Reduced test-only degrees (`n = 8, 16, 32, 64, 128, 256`) are gated behind compile-time `#ifdef FALCON_TEST_PARAMS` (disabled by default; production builds expose only Falcon-512 and Falcon-1024).

```
implementing_falcon/
├── Makefile                  # Builds lib, tests (normal/ASan+UBSan/gcov), audit, bench, fuzz
├── include/
│   └── falcon.h              # Public API, parameter macros, scratch-buffer sizes, error codes
├── src/
│   ├── falcon_internal.h     # Internal module declarations, portable helpers, ct_wipe, macros
│   ├── shake256.c            # Keccak-f[1600], SHAKE-256 init/inject/flip/extract/one-shot/wipe
│   ├── prng.c                # ChaCha20 8-way interleaved sampling PRNG
│   ├── aes256_ctr_drbg.c     # Pure C99 AES-256 + NIST CTR_DRBG (KAT/test use only)
│   ├── zq.c                  # Mod q=12289 field ops, Montgomery, NTT/iNTT, poly ops
│   ├── fft.c                 # Double-precision half-spectrum FFT/iFFT, split/merge, LDL helpers
│   ├── gauss.c               # Constant-time BaseSampler (RCDT), ApproxExp, BerExp, SamplerZ
│   ├── bigint.c              # Fixed-cap signed bigint + poly arithmetic + RNS/CRT + XGCD + to_double
│   ├── keygen.c              # NTRUGen, NTRUSolve, Reduce, verify eq, h=g/f, G=(q+gF)/f, pk from sk
│   ├── ffldl.c               # Gram matrix, LDL*, ffLDL* tree build, normalize, sk->expanded tree
│   ├── ffsampling.c          # Recursive ffSampling over Falcon tree
│   ├── sign.c                # HashToPoint, nonce, Sign (padded & unpadded/NIST), norm check
│   ├── verify.c              # Verify (padded, unpadded, raw), centered lift, norm check
│   ├── codec.c               # pk/sk/sig (compressed & 12-bit uncompressed) + NIST sm codec
│   └── falcon.c              # Public API wrappers & parameter table (512, 1024, test-only 8..256)
├── tests/
│   ├── test_shake_prng_drbg.c
│   ├── test_zq.c
│   ├── test_fft.c
│   ├── test_gauss.c
│   ├── test_bigint_keygen.c
│   ├── test_ffldl.c
│   ├── test_ffsampling_sign.c
│   ├── test_verify_codec.c
│   ├── test_kat.c
│   ├── test_interop.c        # Cross-verify against refs/falcon-impl compiled separately
│   ├── bench.c               # Timing & throughput vs falcon-sign.info reference numbers
│   ├── dudect_sampler.c      # Welch t-test timing leakage test on SamplerZ / BaseSampler / codec
│   └── fuzz_verify_codec.c   # >= 10M fuzzing executions on verify + all decoders
├── tools/
│   ├── gen_tables.py         # Generates NTT/FFT twiddle tables & verifies against falcon.pdf/falcon.py
│   ├── gen_params.py         # Verifies parameter table & reduced-degree constants vs parameters.py
│   ├── check_oracle.py       # Cross-checks intermediate values against refs/falcon.py
│   ├── test_hooks.txt        # Explicit allow-list of test-only hook functions for audit.sh
│   └── audit.sh              # Enforces zero forbidden tokens, defined symbols, >=95% gcov, no skipped tests
├── docs/
│   ├── falcon.txt
│   ├── SPEC_NOTES.md
│   ├── IMPLEMENTATION_PLAN.md
│   ├── PROGRESS.md
│   ├── DESIGN.md             # (Phase 11)
│   └── BENCHMARKS.md         # (Phase 10)
├── README.md                 # (Phase 11)
└── refs/                     # Read-only downloaded official specs, ref C, KATs, falcon.py
```

---

## 2. Data Representations

1. **Integer polynomials mod `q = 12289` (`uint16_t[n]`):**
   - Standard domain: coefficients in `[0, q-1]`.
   - Centered domain (`int16_t[n]`): coefficients in `[-6144, +6144]`.
   - NTT domain (`uint16_t[n]`): evaluated at the `n` primitive `2n`-th roots of unity in bit-reversed order; Montgomery form (`x · 2^16 mod q`) used internally for NTT butterflies and pointwise products.
2. **FFT-domain half-spectrum polynomials (`double[n]`):**
   - Split-complex layout (§4.2.1, p. 55): for degree `n`, real parts occupy `a[0 .. n/2 - 1]`, imaginary parts occupy `a[n/2 .. n - 1]`.
   - Self-adjoint polynomials (`d⋆ = d`, e.g., `ff⋆ + gg⋆`, `D_{00}`, `D_{11}`) have purely real FFT representation; their imaginary half is identically zero.
   - Root ordering: bit-reversed order of `ζ_k = exp(i(2k+1)π/n)`, making the first FFT butterfly free and making `splitfft`/`mergefft` operate directly on adjacent halves/pairs.
   - Portable `double` (IEEE 754 binary64 enforced via static check / `-ffp-contract=off`).
3. **Small secret polynomials (`int8_t[n]`):**
   - `f, g, F, G` stored as signed 8-bit integers within each degree's allowed trimmed range (strictly excluding `-2^{b-1}`).
4. **Bigint & Bigint Polynomials (for `NTRUSolve`):**
   - Single representation: fixed-capacity **sign-magnitude** `falcon_bi` backed by caller-provided `uint32_t[]` scratch buffers with per-depth limb capacities (zero heap allocation). Each limb holds 31 magnitude bits (`uint32_t` with top bit 0 for branchless carry/borrow); sign is `int8_t` (`-1`, `0`, `+1`), active limb count is `size_t len`, capacity is `size_t cap`.
   - `NTRUSolve` Stage 1 (test-only oracle, gated by `FALCON_TEST_PARAMS`): schoolbook bigint polynomial multiplication and field norm (`f_0^2 - x f_1^2`).
   - `NTRUSolve` Stage 2 (production): RNS representation over 31-bit NTT-friendly primes `p_j ≡ 1 (mod 2048)`, `p_j < 2^31` (generated & verified by `tools/gen_tables.py`), enabling `O(n log n)` field norm `f(ω)f(-ω)`, lifting `F'(ω^2)g(-ω)`, and exact `F - k·f` products via NTT + CRT reconstruction back to `falcon_bi`. Cross-checked against Stage 1 schoolbook oracle in tests.
   - Base case (`n = 1`): spec's **binary GCD** (§4.4.3, pp. 59–60) over `falcon_bi` (no `bi_divmod`).
5. **Falcon Tree (`double[(logn + 1) * n]`):**
   - Flat contiguous pre-order array matching the inductive recurrence `s(0) = 1`, `s(κ) = 2^κ + 2 · s(κ-1) = (κ + 1) · 2^κ`:
     - Node root (`L_{10}` in FFT): `tree[0 .. n-1]`
     - Left subtree (`T_0`): `tree[n .. n + s(κ-1) - 1]`
     - Right subtree (`T_1`): `tree[n + s(κ-1) .. s(κ) - 1]`
   - Base case (`κ = 0`, `n = 1`): stores `tree[0] = σ_leaf = σ / √d` directly per Algorithm 4 line 7. Conversion to `1/σ_leaf` and `σ_min/σ_leaf` is isolated in one place inside `falcon_sampler_z`.
   - Expanded secret key buffer layout: `[b00 (n) | b01 (n) | b10 (n) | b11 (n) | tree ((logn+1)*n)]` = `(logn + 5) * n` doubles (`57344` B for `n=512`, `122880` B for `n=1024`).

---

## 3. Function Inventory

Every function declared in `include/falcon.h` or `src/falcon_internal.h` has a complete definition, a production caller (or public API entry point), and dedicated unit test(s). Test-only hooks explicitly allow-listed in `tools/test_hooks.txt` are accepted by `tools/audit.sh` without a production caller (but still require a full definition and test coverage).

### Module: `shake256.c` (FIPS 202, §3.7 p. 31)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `keccak_f1600` | `void falcon_keccak_f1600(uint64_t state[25])` | FIPS 202 §3.3 | `test_shake256_kat` |
| `shake256_init` | `void falcon_shake256_init(falcon_shake256_ctx *ctx)` | §3.7, FIPS 202 | `test_shake256_kat` |
| `shake256_inject` | `void falcon_shake256_inject(falcon_shake256_ctx *ctx, const uint8_t *in, size_t len)` | §3.7 | `test_shake256_chunked` |
| `shake256_flip` | `void falcon_shake256_flip(falcon_shake256_ctx *ctx)` | §3.7 | `test_shake256_kat` |
| `shake256_extract` | `void falcon_shake256_extract(falcon_shake256_ctx *ctx, uint8_t *out, size_t len)` | §3.7 | `test_shake256_squeeze_long` |
| `shake256_oneshot` | `void falcon_shake256_oneshot(uint8_t *out, size_t outlen, const uint8_t *in, size_t inlen)` | §3.7 | `test_shake256_kat` |
| `shake256_wipe` | `void falcon_shake256_wipe(falcon_shake256_ctx *ctx)` | Eng. req. | `test_shake256_wipe` |
| `falcon_memzero` | `void falcon_memzero(void *ptr, size_t len)` | Eng. req. | `test_memzero` |

### Module: `prng.c` (ChaCha20 sampling PRNG, cross-checked vs `refs/falcon.py/rng.py` & `rng.c`)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `prng_seed` | `void falcon_prng_seed(falcon_prng *p, falcon_shake256_ctx *src)` | PRNG / `rng.c` | `test_prng_vectors` |
| `prng_refill` | `void falcon_prng_refill(falcon_prng *p)` | PRNG / `rng.py` | `test_prng_refill_interleave` |
| `prng_get_bytes` | `void falcon_prng_get_bytes(falcon_prng *p, uint8_t *dst, size_t len)` | PRNG | `test_prng_get_bytes` |
| `prng_get_u8` | `uint8_t falcon_prng_get_u8(falcon_prng *p)` | PRNG | `test_prng_u8_u64` |
| `prng_get_u64` | `uint64_t falcon_prng_get_u64(falcon_prng *p)` | PRNG | `test_prng_u8_u64` |
| `prng_wipe` | `void falcon_prng_wipe(falcon_prng *p)` | Eng. req. | `test_prng_wipe` |

### Module: `aes256_ctr_drbg.c` (NIST KAT `katrng.c` only)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `aes256_block_encrypt` | `void falcon_aes256_block_encrypt(const uint8_t key[32], const uint8_t in[16], uint8_t out[16])` | FIPS 197 | `test_aes256_fips197` |
| `drbg_update` | `void falcon_drbg_update(falcon_ctr_drbg *ctx, const uint8_t *provided_data)` | SP 800-90A / `katrng.c` | `test_drbg_kat` |
| `drbg_init` | `void falcon_drbg_init(falcon_ctr_drbg *ctx, const uint8_t entropy[48], const uint8_t *pers)` | `katrng.c` | `test_drbg_kat` |
| `drbg_generate` | `int falcon_drbg_generate(falcon_ctr_drbg *ctx, uint8_t *out, size_t outlen)` | `katrng.c` | `test_drbg_kat` |

### Module: `zq.c` (Mod `q = 12289`, §3.5, §4.2.2 pp. 55–56)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `mq_add` | `uint32_t falcon_mq_add(uint32_t a, uint32_t b)` | §4.2.2 | `test_mq_arith` |
| `mq_sub` | `uint32_t falcon_mq_sub(uint32_t a, uint32_t b)` | §4.2.2 | `test_mq_arith` |
| `mq_montymul` | `uint32_t falcon_mq_montymul(uint32_t a, uint32_t b)` | §4.2.2 | `test_mq_montymul` |
| `mq_mul` | `uint32_t falcon_mq_mul(uint32_t a, uint32_t b)` | §4.2.2 | `test_mq_arith` |
| `mq_pow` | `uint32_t falcon_mq_pow(uint32_t a, uint32_t e)` | §4.2.2 | `test_mq_pow_inv` |
| `mq_inv` | `uint32_t falcon_mq_inv(uint32_t a)` | §4.2.2 | `test_mq_pow_inv` |
| `mq_center` | `int16_t falcon_mq_center(uint32_t a)` | §3.10.2 | `test_mq_center` |
| `zq_ntt` | `void falcon_zq_ntt(uint16_t *a, unsigned logn)` | §3.5, §4.2.2 | `test_zq_ntt_roundtrip` |
| `zq_intt` | `void falcon_zq_intt(uint16_t *a, unsigned logn)` | §3.5, §4.2.2 | `test_zq_ntt_roundtrip` |
| `zq_ntt_mul` | `void falcon_zq_ntt_mul(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn)` | §3.5 | `test_zq_poly_ops` |
| `zq_poly_add` | `void falcon_zq_poly_add(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn)` | §3.5 | `test_zq_poly_ops` |
| `zq_poly_sub` | `void falcon_zq_poly_sub(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn)` | §3.5 | `test_zq_poly_ops` |
| `zq_poly_mul` | `void falcon_zq_poly_mul(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn, uint16_t *tmp)` | §3.5 | `test_zq_poly_ops` |
| `zq_poly_div` | `int falcon_zq_poly_div(uint16_t *d, const uint16_t *a, const uint16_t *b, unsigned logn, uint16_t *tmp)` | §3.4.3, §3.11.5 | `test_zq_poly_div_inv` |
| `zq_poly_inv` | `int falcon_zq_poly_inv(uint16_t *d, const uint16_t *a, unsigned logn, uint16_t *tmp)` | §3.8.2 | `test_zq_poly_div_inv` |
| `zq_is_invertible` | `int falcon_zq_is_invertible(const int8_t *f, unsigned logn, uint16_t *tmp)` | Alg. 5 line 7 | `test_zq_is_invertible` |
| `zq_twiddle_check` | (internal table generated by `tools/gen_tables.py`) | §4.2.2 | `test_zq_twiddles` |

### Module: `fft.c` (Double-precision half-spectrum, §3.5–3.6, §4.2.1 pp. 54–55)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `fft` | `void falcon_fft(double *f, unsigned logn)` | §3.5, §4.2.1 | `test_fft_roundtrip` |
| `ifft` | `void falcon_ifft(double *f, unsigned logn)` | §3.5, §4.2.1 | `test_fft_roundtrip` |
| `fft_split` | `void falcon_fft_split(double *f0, double *f1, const double *f, unsigned logn)` | Alg. 1 | `test_fft_split_merge` |
| `fft_merge` | `void falcon_fft_merge(double *f, const double *f0, const double *f1, unsigned logn)` | Alg. 2 | `test_fft_split_merge` |
| `fft_add` | `void falcon_fft_add(double *a, const double *b, unsigned logn)` | §3.5 | `test_fft_alg_ops` |
| `fft_sub` | `void falcon_fft_sub(double *a, const double *b, unsigned logn)` | §3.5 | `test_fft_alg_ops` |
| `fft_neg` | `void falcon_fft_neg(double *a, unsigned logn)` | §3.5 | `test_fft_alg_ops` |
| `fft_adj` | `void falcon_fft_adj(double *a, unsigned logn)` | eq. (3.6), §4.2.1 | `test_fft_alg_ops` |
| `fft_mul` | `void falcon_fft_mul(double *a, const double *b, unsigned logn)` | §3.5 | `test_fft_alg_ops` |
| `fft_mul_adj` | `void falcon_fft_mul_adj(double *a, const double *b, unsigned logn)` | §3.5 | `test_fft_alg_ops` |
| `fft_mul_selfadj` | `void falcon_fft_mul_selfadj(double *a, const double *b, unsigned logn)` | §4.2.1 | `test_fft_alg_ops` |
| `fft_mul_const` | `void falcon_fft_mul_const(double *a, double x, unsigned logn)` | §3.5 | `test_fft_alg_ops` |
| `fft_div` | `void falcon_fft_div(double *a, const double *b, unsigned logn)` | §3.5 | `test_fft_div_invnorm2` |
| `fft_invnorm2` | `void falcon_fft_invnorm2(double *d, const double *a, const double *b, unsigned logn)` | eq. (3.28), Alg. 5 | `test_fft_div_invnorm2` |
| `fft_add_mul_adj_self` | `void falcon_fft_add_mul_adj_self(double *d, const double *a, const double *b, unsigned logn)` | Alg. 4, 8 | `test_fft_ldl_helpers` |
| `fft_ldl_mv` | `void falcon_fft_ldl_mv(double *d11, double *l10, const double *g00, const double *g01, const double *g11, unsigned logn)` | Alg. 8 | `test_fft_ldl_helpers` |
| `fft_from_i8` | `void falcon_fft_from_i8(double *d, const int8_t *src, unsigned logn)` | §3.8.1 | `test_fft_convert` |
| `fft_from_u16` | `void falcon_fft_from_u16(double *d, const uint16_t *src, unsigned logn)` | §3.9.1 | `test_fft_convert` |
| `fft_round_to_i64` | `void falcon_fft_round_to_i64(int64_t *dst, const double *src, unsigned logn)` | Alg. 7, §4.4.3 | `test_fft_convert` |
| `fft_round_to_i16` | `void falcon_fft_round_to_i16(int16_t *dst, const double *src, unsigned logn)` | Alg. 10 | `test_fft_convert` |

### Module: `gauss.c` (§3.9.3, pp. 40–44, Tables 3.1 & 3.2)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `base_sampler_core` | `int falcon_base_sampler_core(uint64_t lo, uint8_t hi)` | Alg. 12, Table 3.1 | `test_base_sampler_dist` |
| `gauss_base_sampler` | `int falcon_base_sampler(falcon_prng *p)` (LE PRNG draw) | Alg. 12, `sign.c` | `test_base_sampler_dist` |
| `gauss_base_sampler_bytes` | `int falcon_base_sampler_from_bytes(const uint8_t u_be[9])` *(test hook)* | Alg. 12, Table 3.2 | `test_samplerz_table32` |
| `gauss_approx_exp` | `uint64_t falcon_approx_exp(double x, double ccs)` | Alg. 13 | `test_approx_exp` |
| `gauss_ber_exp` | `int falcon_ber_exp(falcon_prng *p, double x, double ccs)` | Alg. 14 | `test_ber_exp` |
| `gauss_ber_exp_with_fn` | `int falcon_ber_exp_with_fn(double x, double ccs, uint8_t (*get_u8)(void *), void *ctx)` *(test hook)* | Alg. 14, Table 3.2 | `test_samplerz_table32` |
| `gauss_sampler_z` | `int falcon_sampler_z(falcon_prng *p, double mu, double sigma, double sigma_min)` | Alg. 15 | `test_samplerz_dist` |
| `gauss_sampler_z_with_fn` | `int falcon_sampler_z_with_fn(double mu, double sigma, double sigma_min, uint8_t (*get_u8)(void *), void *ctx)` *(test hook)* | Alg. 15, Table 3.2 | `test_samplerz_table32` |

`falcon_base_sampler_core(uint64_t lo, uint8_t hi)` performs the single constant-time 18-entry RCDT scan, shared by both `falcon_base_sampler` (LE PRNG draw: `prng_get_u64` + `prng_get_u8`) and `falcon_base_sampler_from_bytes` (BE 9-byte array for Table 3.2 and `test-vector-sampler-*.txt`).

### Module: `bigint.c` (Fixed-cap sign-magnitude base-`2^31` bigints + binary GCD + RNS/NTT, §4.4.3 pp. 58–61)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `bi_init` | `void falcon_bi_init(falcon_bi *a, uint32_t *limbs, size_t cap)` | §4.4.3 | `test_bi_basic` |
| `bi_zero` | `void falcon_bi_zero(falcon_bi *a)` | §4.4.3 | `test_bi_basic` |
| `bi_from_i64` | `void falcon_bi_from_i64(falcon_bi *a, int64_t v)` | §4.4.3 | `test_bi_basic` |
| `bi_copy` | `void falcon_bi_copy(falcon_bi *dst, const falcon_bi *src)` | §4.4.3 | `test_bi_basic` |
| `bi_neg` | `void falcon_bi_neg(falcon_bi *a)` | §4.4.3 | `test_bi_basic` |
| `bi_cmp_abs` | `int falcon_bi_cmp_abs(const falcon_bi *a, const falcon_bi *b)` | §4.4.3 | `test_bi_basic` |
| `bi_cmp` | `int falcon_bi_cmp(const falcon_bi *a, const falcon_bi *b)` | §4.4.3 | `test_bi_basic` |
| `bi_bitlen` | `size_t falcon_bi_bitlen(const falcon_bi *a)` | §4.4.3 | `test_bi_shifts` |
| `bi_add` | `int falcon_bi_add(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b)` | §4.4.3 | `test_bi_add_sub` |
| `bi_sub` | `int falcon_bi_sub(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b)` | §4.4.3 | `test_bi_add_sub` |
| `bi_mul_small` | `int falcon_bi_mul_small(falcon_bi *dst, const falcon_bi *a, uint32_t m)` | §4.4.3 | `test_bi_mul` |
| `bi_mul` | `int falcon_bi_mul(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b)` | §4.4.3 | `test_bi_mul` |
| `bi_lshift` | `int falcon_bi_lshift(falcon_bi *dst, const falcon_bi *a, size_t bits)` | §4.4.3 | `test_bi_shifts` |
| `bi_rshift` | `void falcon_bi_rshift(falcon_bi *dst, const falcon_bi *a, size_t bits)` | §4.4.3 | `test_bi_shifts` |
| `bi_binary_gcd` | `int falcon_bi_binary_gcd(falcon_bi *g, falcon_bi *u, falcon_bi *v, const falcon_bi *f, const falcon_bi *h, uint32_t *scratch, size_t sc_cap)` | Alg. 6, §4.4.3 pp. 59–60 | `test_bi_binary_gcd` |
| `bi_to_double` | `double falcon_bi_to_double(const falcon_bi *a, int *exp_out)` | Alg. 7, §4.4.3 | `test_bi_to_double` |
| `bi_mod_p` | `uint32_t falcon_bi_mod_p(const falcon_bi *a, uint32_t p, uint32_t p0i)` | §4.4.3 RNS | `test_bi_rns_crt` |
| `bi_rns_crt_step` | `int falcon_bi_rns_crt_step(falcon_bi *acc, falcon_bi *prod, uint32_t r, uint32_t p, uint32_t p0i, uint32_t *scratch, size_t sc_cap)` | §4.4.3 RNS/CRT | `test_bi_rns_crt` |
| `bi_rns_center` | `int falcon_bi_rns_center(falcon_bi *a, const falcon_bi *prod, const falcon_bi *half_prod)` | §4.4.3 RNS/CRT | `test_bi_rns_crt` |
| `rns_ntt` | `void falcon_rns_ntt(uint32_t *a, unsigned logn, const falcon_rns_prime *pr)` | §4.4.3 | `test_bi_rns_ntt` |
| `rns_intt` | `void falcon_rns_intt(uint32_t *a, unsigned logn, const falcon_rns_prime *pr)` | §4.4.3 | `test_bi_rns_ntt` |
| `bipoly_mul_mod_phi` | `int falcon_bipoly_mul_mod_phi(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b, unsigned logn, uint32_t *scratch, size_t sc_cap)` | Alg. 6, 7 | `test_bipoly_ops` |
| `bipoly_field_norm` | `int falcon_bipoly_field_norm(falcon_bi *dst, const falcon_bi *f, unsigned logn, uint32_t *scratch, size_t sc_cap)` | eq. (3.25), (3.26) | `test_bipoly_field_norm` |
| `bipoly_schoolbook_mul_mod_phi` | `int falcon_bipoly_schoolbook_mul_mod_phi(falcon_bi *dst, const falcon_bi *a, const falcon_bi *b, unsigned logn, uint32_t *scratch, size_t sc_cap)` *(test hook)* | Stage 1 oracle | `test_bipoly_ops` |
| `bipoly_schoolbook_field_norm` | `int falcon_bipoly_schoolbook_field_norm(falcon_bi *dst, const falcon_bi *f, unsigned logn, uint32_t *scratch, size_t sc_cap)` *(test hook)* | Stage 1 oracle | `test_bipoly_field_norm` |

### Module: `keygen.c` (Alg. 4–7, §3.8, §4.4)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `keygen_sample_fg` | `void falcon_keygen_sample_fg(falcon_prng *rng, int8_t *f, int8_t *g, unsigned logn)` | Alg. 5 lines 1–6, eq. (3.29) | `test_keygen_sample_fg` |
| `keygen_check_res_odd` | `int falcon_keygen_check_res_odd(const int8_t *f, const int8_t *g, unsigned logn)` | §4.4.2 p. 57 | `test_keygen_filters` |
| `keygen_check_fg_sqnorm` | `int falcon_keygen_check_fg_sqnorm(const int8_t *f, const int8_t *g, unsigned logn)` | Alg. 5, `keygen.c` | `test_keygen_filters` |
| `keygen_check_gs_norm` | `int falcon_keygen_check_gs_norm(const int8_t *f, const int8_t *g, unsigned logn, double *tmp)` | Alg. 5 line 9, eq. (3.28) | `test_keygen_filters` |
| `keygen_check_ntru_eq` | `int falcon_keygen_check_ntru_eq(const int8_t *f, const int8_t *g, const int8_t *F, const int8_t *G, unsigned logn, int64_t *tmp)` | eq. (3.15) | `test_ntru_verify_eq` |
| `keygen_check_fg_range` | `int falcon_keygen_check_fg_range(const int8_t *f, const int8_t *g, const int8_t *F, const int8_t *G, unsigned logn)` | §3.11.5 | `test_keygen_filters` |
| `keygen_reduce` | `int falcon_keygen_reduce(falcon_bi *F, falcon_bi *G, const falcon_bi *f, const falcon_bi *g, unsigned logn, double *ftmp, uint32_t *bs, size_t bs_cap)` | Alg. 7, §4.4.3 | `test_ntrusolve_reduce` |
| `keygen_ntrusolve` | `int falcon_keygen_ntrusolve(int8_t *F, int8_t *G, const int8_t *f, const int8_t *g, unsigned logn, void *scratch, size_t sc_len)` | Alg. 6 | `test_ntrusolve_all_degrees` |
| `keygen_ntrugen` | `int falcon_keygen_ntrugen(falcon_prng *rng, int8_t *f, int8_t *g, int8_t *F, int8_t *G, uint16_t *h, unsigned logn, void *scratch, size_t sc_len)` | Alg. 5 | `test_ntrugen` |
| `keygen_compute_h` | `int falcon_keygen_compute_h(uint16_t *h, const int8_t *f, const int8_t *g, unsigned logn, uint16_t *tmp)` | Alg. 4 line 9, eq. (3.17) | `test_keygen_h_and_complete` |
| `keygen_complete_G` | `int falcon_keygen_complete_G(int8_t *G, const int8_t *f, const int8_t *g, const int8_t *F, unsigned logn, uint16_t *tmp)` | eq. (3.35) | `test_keygen_h_and_complete` |
| `keygen_pk_from_sk` | `int falcon_keygen_pk_from_sk(uint16_t *h, const int8_t *f, const int8_t *g, unsigned logn, uint16_t *tmp)` | §3.4.3 | `test_keygen_pk_from_sk` |

### Module: `ffldl.c` (Alg. 4, 8, 9, §3.8.3)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `ffldl_treesize` | `size_t falcon_ffldl_treesize(unsigned logn)` | §3.4.2, §3.8.3 | `test_ffldl_treesize` |
| `ffldl_gram_matrix` | `void falcon_ffldl_gram_matrix(double *g00, double *g01, double *g11, const double *b00, const double *b01, const double *b10, const double *b11, unsigned logn)` | Alg. 4 line 4 | `test_ffldl_gram` |
| `ffldl_build` | `void falcon_ffldl_build(double *tree, const double *g00, const double *g01, const double *g11, unsigned logn, double *tmp)` | Alg. 9 | `test_ffldl_build` |
| `ffldl_normalize` | `void falcon_ffldl_normalize(double *tree, unsigned orig_logn, unsigned logn)` | Alg. 4 lines 6–7 | `test_ffldl_normalize` |
| `ffldl_expand_sk` | `void falcon_ffldl_expand_sk(double *expanded_sk, const int8_t *f, const int8_t *g, const int8_t *F, const int8_t *G, unsigned logn, double *tmp)` | Alg. 4 lines 2–8 | `test_ffldl_expand_sk` |

### Module: `ffsampling.c` (Alg. 11, §3.9.2)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `ffsampling` | `void falcon_ffsampling(falcon_prng *rng, double *z0, double *z1, const double *tree, const double *t0, const double *t1, unsigned logn, double sigma_min, double *tmp)` | Alg. 11 | `test_ffsampling_vs_oracle` |

### Module: `sign.c` (Alg. 3, 10, §3.7, §3.9.1)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `hash_to_point` | `void falcon_hash_to_point(falcon_shake256_ctx *ctx, uint16_t *c, unsigned logn)` | Alg. 3 | `test_hash_to_point_vectors` |
| `is_short_sqnorm` | `int falcon_is_short_sqnorm(const int16_t *s1, const int16_t *s2, unsigned logn)` | Alg. 10 line 8, Alg. 16 line 6 | `test_sqnorm_overflow` |
| `sign_expanded_raw` | `int falcon_sign_expanded_raw(falcon_prng *rng, int16_t *s2, const double *expanded_sk, const uint16_t *hm, unsigned logn, double *tmp)` | Alg. 10 lines 3–9 | `test_sign_raw_verify` |
| `sign_message` | `int falcon_sign_message(falcon_prng *rng, uint8_t *sig, size_t *sig_len, int sig_type, const uint8_t *sk, size_t sk_len, const uint8_t *msg, size_t msg_len, const uint8_t nonce[40], uint8_t *tmp, size_t tmp_len)` | Alg. 10, §3.11.3 | `test_sign_message_all_modes` |

`falcon_sign_message` and `falcon_sign` compose `falcon_ffldl_expand_sk` + `falcon_sign_expanded_raw` (no separate `sign_dyn_raw` path). Candidate `s_1`/`s_2` narrowing to `int16_t` rejects (resamples) any coefficient with `|s_i| > 2047`.

### Module: `verify.c` (Alg. 16, §3.10)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `verify_raw` | `int falcon_verify_raw(const uint16_t *hm, const int16_t *s2, const uint16_t *h_ntt, unsigned logn, uint16_t *tmp)` | Alg. 16 lines 5–9 | `test_verify_raw` |
| `verify_message` | `int falcon_verify_message(const uint8_t *sig, size_t sig_len, int sig_type, const uint8_t *pk, size_t pk_len, const uint8_t *msg, size_t msg_len, uint8_t *tmp, size_t tmp_len)` | Alg. 16, §3.11.3 | `test_verify_message_malformed` |

### Module: `codec.c` (Alg. 17–18, §3.11)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `codec_pk_encode` | `size_t falcon_pk_encode(uint8_t *out, size_t out_len, const uint16_t *h, unsigned logn)` | §3.11.4 | `test_codec_pk` |
| `codec_pk_decode` | `int falcon_pk_decode(uint16_t *h, unsigned logn, const uint8_t *in, size_t in_len)` | §3.11.4 | `test_codec_pk_malformed` |
| `codec_sk_encode` | `size_t falcon_sk_encode(uint8_t *out, size_t out_len, const int8_t *f, const int8_t *g, const int8_t *F, unsigned logn)` | §3.11.5 | `test_codec_sk` |
| `codec_sk_decode` | `int falcon_sk_decode(int8_t *f, int8_t *g, int8_t *F, unsigned logn, const uint8_t *in, size_t in_len)` | §3.11.5 | `test_codec_sk_malformed` |
| `codec_compress` | `size_t falcon_sig_compress(uint8_t *out, size_t out_len, const int16_t *s, unsigned logn)` | Alg. 17 | `test_codec_compress` |
| `codec_decompress` | `size_t falcon_sig_decompress(int16_t *s, unsigned logn, const uint8_t *in, size_t in_len)` | Alg. 18 | `test_codec_decompress_canonical` |
| `codec_uncomp_encode` | `size_t falcon_sig_uncomp_encode(uint8_t *out, size_t out_len, const int16_t *s, unsigned logn)` | §3.11.3 (`cc=10`) | `test_codec_uncomp` |
| `codec_uncomp_decode` | `size_t falcon_sig_uncomp_decode(int16_t *s, unsigned logn, const uint8_t *in, size_t in_len)` | §3.11.3 (`cc=10`) | `test_codec_uncomp_malformed` |
| `codec_nist_pack_sm` | `size_t falcon_nist_pack_sm(uint8_t *sm, const uint8_t nonce[40], const uint8_t *msg, size_t msg_len, const uint8_t *esig, size_t esig_len)` | §3.11.6 | `test_codec_nist_sm` |
| `codec_nist_unpack_sm` | `int falcon_nist_unpack_sm(const uint8_t **nonce, const uint8_t **msg, size_t *msg_len, const uint8_t **esig, size_t *esig_len, const uint8_t *sm, size_t sm_len)` | §3.11.6 | `test_codec_nist_sm_malformed` |

### Module: `falcon.c` (Public API in `include/falcon.h`)
| Function | Prototype | Spec Ref | Test |
|---|---|---|---|
| `falcon_get_params` | `const falcon_params *falcon_get_params(unsigned logn)` | Table 3.3, §2.6 | `test_public_api_params` |
| `falcon_keygen` | `int falcon_keygen(falcon_shake256_ctx *rng, unsigned logn, uint8_t *pk, size_t pk_len, uint8_t *sk, size_t sk_len, uint8_t *tmp, size_t tmp_len)` | Alg. 4, §3.11 | `test_public_api_roundtrip` |
| `falcon_pk_from_sk` | `int falcon_pk_from_sk(unsigned logn, uint8_t *pk, size_t pk_len, const uint8_t *sk, size_t sk_len, uint8_t *tmp, size_t tmp_len)` | §3.4.3, §3.11.5 | `test_public_api_pk_from_sk` |
| `falcon_expand_sk` | `int falcon_expand_sk(unsigned logn, double *expanded_sk, size_t expanded_len, const uint8_t *sk, size_t sk_len, uint8_t *tmp, size_t tmp_len)` | Alg. 4, eq. (3.35) | `test_public_api_roundtrip` |
| `falcon_sign` | `int falcon_sign(falcon_shake256_ctx *rng, unsigned logn, uint8_t *sig, size_t *sig_len, int sig_type, const uint8_t *sk, size_t sk_len, const uint8_t *msg, size_t msg_len, uint8_t *tmp, size_t tmp_len)` | Alg. 10 | `test_public_api_roundtrip` |
| `falcon_sign_expanded` | `int falcon_sign_expanded(falcon_shake256_ctx *rng, unsigned logn, uint8_t *sig, size_t *sig_len, int sig_type, const double *expanded_sk, const uint8_t *msg, size_t msg_len, uint8_t *tmp, size_t tmp_len)` | Alg. 10 | `test_public_api_expanded` |
| `falcon_verify` | `int falcon_verify(unsigned logn, const uint8_t *sig, size_t sig_len, int sig_type, const uint8_t *pk, size_t pk_len, const uint8_t *msg, size_t msg_len, uint8_t *tmp, size_t tmp_len)` | Alg. 16 | `test_public_api_roundtrip` |
| `falcon_nist_sign` | `int falcon_nist_sign(falcon_ctr_drbg *drbg, unsigned logn, uint8_t *sm, size_t *sm_len, const uint8_t *msg, size_t msg_len, const uint8_t *sk, uint8_t *tmp, size_t tmp_len)` | §3.11.6, `nist.c` | `test_kat` |
| `falcon_nist_open` | `int falcon_nist_open(unsigned logn, uint8_t *msg, size_t *msg_len, const uint8_t *sm, size_t sm_len, const uint8_t *pk, uint8_t *tmp, size_t tmp_len)` | §3.11.6, `nist.c` | `test_kat` |

---

## 4. Spec Traceability Matrix

| Spec Algorithm / Section | Implementing Function(s) | Test(s) |
|---|---|---|
| Alg. 1 `splitfft` (§3.6, p. 29) | `falcon_fft_split` | `test_fft_split_merge` |
| Alg. 2 `mergefft` (§3.6, p. 29) | `falcon_fft_merge` | `test_fft_split_merge` |
| Alg. 3 `HashToPoint` (§3.7, p. 31) | `falcon_hash_to_point`, `falcon_shake256_*` | `test_hash_to_point_vectors` |
| Alg. 4 `Keygen` (§3.8.1, p. 33) | `falcon_keygen`, `falcon_keygen_ntrugen`, `falcon_ffldl_expand_sk` | `test_public_api_roundtrip`, `test_kat` |
| Alg. 5 `NTRUGen` (§3.8.2, p. 34) | `falcon_keygen_ntrugen`, `falcon_keygen_sample_fg`, `falcon_keygen_check_*` | `test_ntrugen`, `test_keygen_filters` |
| Alg. 6 `NTRUSolve` (§3.8.2, p. 35) | `falcon_keygen_ntrusolve`, `falcon_bi_binary_gcd`, `falcon_bipoly_field_norm` | `test_ntrusolve_all_degrees` |
| Alg. 7 `Reduce` (§3.8.2, p. 35) | `falcon_keygen_reduce`, `falcon_bi_to_double`, `falcon_fft_*` | `test_ntrusolve_reduce` |
| Alg. 8 `LDL⋆` (§3.8.3, p. 37) | `falcon_fft_ldl_mv` | `test_fft_ldl_helpers` |
| Alg. 9 `ffLDL⋆` (§3.8.3, p. 37) | `falcon_ffldl_build`, `falcon_ffldl_normalize`, `falcon_ffldl_treesize` | `test_ffldl_build`, `test_ffldl_normalize` |
| Alg. 10 `Sign` (§3.9.1, p. 39) | `falcon_sign`, `falcon_sign_expanded`, `falcon_sign_message`, `falcon_sign_expanded_raw` | `test_sign_raw_verify`, `test_public_api_roundtrip`, `test_interop` |
| Alg. 11 `ffSampling_n` (§3.9.2, p. 40) | `falcon_ffsampling` | `test_ffsampling_vs_oracle` |
| Alg. 12 `BaseSampler` (§3.9.3, p. 41) | `falcon_base_sampler_core`, `falcon_base_sampler`, `falcon_base_sampler_from_bytes` | `test_base_sampler_dist`, `test_samplerz_table32` |
| Alg. 13 `ApproxExp` (§3.9.3, p. 42) | `falcon_approx_exp` | `test_approx_exp`, `test_samplerz_table32` |
| Alg. 14 `BerExp` (§3.9.3, p. 43) | `falcon_ber_exp`, `falcon_ber_exp_with_fn` | `test_ber_exp`, `test_samplerz_table32` |
| Alg. 15 `SamplerZ` (§3.9.3, p. 43) | `falcon_sampler_z`, `falcon_sampler_z_with_fn` | `test_samplerz_table32`, `test_samplerz_dist`, `dudect_sampler` |
| Alg. 16 `Verify` (§3.10.2, p. 45) | `falcon_verify`, `falcon_verify_message`, `falcon_verify_raw` | `test_verify_raw`, `test_verify_message_malformed`, `test_kat`, `fuzz_verify_codec` |
| Alg. 17 `Compress` (§3.11.2, p. 47) | `falcon_sig_compress` | `test_codec_compress` |
| Alg. 18 `Decompress` (§3.11.3, p. 48) | `falcon_sig_decompress` | `test_codec_decompress_canonical`, `fuzz_verify_codec` |
| Table 3.1 `RCDT` (§3.9.3, p. 41) | Constant table in `gauss.c` (verified by `gen_tables.py`) | `test_base_sampler_dist`, `test_samplerz_table32` |
| Table 3.2 `SamplerZ` KATs (§3.9.3, p. 44) | `test_gauss.c` | `test_samplerz_table32` |
| Table 3.3 Parameters (§3.13, p. 51) | `falcon.c` parameter table (verified by `gen_params.py`) | `test_public_api_params` |
| Public Key encoding (§3.11.4, p. 49) | `falcon_pk_encode`, `falcon_pk_decode` | `test_codec_pk`, `test_codec_pk_malformed` |
| Private Key encoding (§3.11.5, p. 49) | `falcon_sk_encode`, `falcon_sk_decode`, `falcon_keygen_complete_G` | `test_codec_sk`, `test_codec_sk_malformed` |
| Signature uncompressed `cc=10` (§3.11.3, p. 48) | `falcon_sig_uncomp_encode`, `falcon_sig_uncomp_decode` | `test_codec_uncomp`, `test_codec_uncomp_malformed` |
| NIST API format (§3.11.6, p. 50) | `falcon_nist_pack_sm`, `falcon_nist_unpack_sm`, `falcon_nist_sign`, `falcon_nist_open` | `test_codec_nist_sm`, `test_kat` |
| SHAKE-256 XOF (§3.7, p. 31) | `falcon_keccak_f1600`, `falcon_shake256_*` | `test_shake256_kat` |
| ChaCha20 PRNG (`rng.c`, `rng.py`) | `falcon_prng_*` | `test_prng_vectors`, `test_prng_refill_interleave` |
| AES-256 CTR DRBG (`katrng.c`) | `falcon_aes256_block_encrypt`, `falcon_drbg_*` | `test_aes256_fips197`, `test_drbg_kat` |
| Mod `q` NTT & Montgomery (§4.2.2) | `falcon_mq_*`, `falcon_zq_*` | `test_mq_*`, `test_zq_*` |
| Keygen eq. (3.35) `G = (q+gF)/f` (§3.11.5) | `falcon_keygen_complete_G` | `test_keygen_h_and_complete` |
| Binary GCD (§4.4.3, p. 59) | `falcon_bi_binary_gcd` | `test_bi_binary_gcd` |

---

## 5. Bit-Width & Floating-Point Error Analysis

### 5.1 `NTRUSolve` Bigint Bit-Widths (§4.4.3, p. 59)
Empirical maximum coefficient bit-lengths (mean + 6σ safety margin):
- Depth 10 (`n = 1`, `F, G` from XGCD of `f, g`): `6308 + 6×25 ≈ 6458` bits (`f, g`), `6320 + 6×25 ≈ 6470` bits (`F, G`).
- Depth 9 (`n = 2`, unreduced `F, G` before Babai): `9403 + 6×28 ≈ 9571` bits! (Max across the entire recursion.)
- **RNS modulus selection:** Each prime `p_j ≡ 1 (mod 2048)` with `p_j < 2^31` provides `~30.9` bits.
  - To represent signed integers up to `±2^{9571}` cleanly (`|x| < (∏ p_j) / 2`), we use up to 320 NTT-friendly primes `p_j ≡ 1 (mod 2048)`, `p_j < 2^31`, generated and verified by `tools/gen_tables.py`.
  - At each recursion depth `d`, the active prime count is sized dynamically from the actual operand bit-length bound `n · max(|F'|) · max(|g|)` so `NTRUSolve` stays both fast and overflow-free without truncation.
- **Per-depth base-`2^31` limb capacity:** `ceil(10240 / 31) = 331` limbs worst-case (depth 9), shrinking by roughly half per level up to depth 0. All buffers are carved from a single caller-provided scratch buffer with documented per-depth sizes (zero heap allocation).
- **Exactness check:** At the end of `NTRUSolve`, `fG - gF = q` is verified explicitly over exact integers (`int64_t` accumulator since `|f_i|, |g_i| ≤ 127` and `|F_i|, |G_i| ≤ 127`, max sum `1024 · 2 · 127^2 = 3.3 × 10^7 ≪ 2^63`).

### 5.2 Floating-Point Precision Analysis (§2.5.2, p. 17; §4.1, p. 53)
- IEEE 754 `double` (`binary64`): 53-bit significand, exponent range `[-1022, +1023]`.
- Compiled with `-ffp-contract=off` (prevents FMA contraction surprises across platforms, guarantees reproducible rounding).
- **In `ffSampling` / `Sign`:**
  - Spec §2.5.2 shows average-case Rényi divergence bound requires `δ_c + δ_σ ≤ 2^{-46}`; experiments at 53 bits yield `δ_c + δ_σ ≤ 2^{-40}` (6-bit gap, deemed purely theoretical by §2.5.2 for `λ ≤ 256, Q_s ≤ 2^64`).
  - `t = (-(1/q) FFT(c) ⊙ FFT(F), (1/q) FFT(c) ⊙ FFT(f))`: coefficients of `c` in `[0, q-1]`, `F, f` in `[-127, 127]`, FFT amplifies by at most `√n ≤ 32`. Max intermediate value `≪ 2^30`, exact integer rounding of `s_1, s_2` has > 20 bits of error margin!
  - In `ffLDL`: `G_{00}` is strictly positive (since `f` is invertible mod `q` and nonzero), bounded below by `~1` and above by `~1.17^2 · q ≈ 16822`. All leaves `σ_leaf ∈ [σ_min, σ_max]` (checked explicitly!).
- **In Babai `Reduce` (Alg. 7, §4.4.3):**
  - `bi_to_double` extracts the top 53 significant bits of each bigint coefficient along with its binary exponent `exp`, normalizing `ḟ, ġ` relative to `e_fg = max(exp(f), exp(g))` and `Ḟ, Ġ` relative to `e_FG = max(exp(F), exp(G))` so no intermediate ever underflows/overflows `double` even at 9600 bits!
  - Compute `k_real = (Ḟ ḟ⋆ + Ġ ġ⋆) / (ḟ ḟ⋆ + ġ ġ⋆)` in FFT domain, where `|k_real|` can be up to `2^{e_FG - e_fg}` times `O(1)`.
  - Shift `k` down to fit safely inside `int64_t` (shift step `s = max(0, e_FG - e_fg - 30)` bits), round to integer `k_int`, and perform exact bigint subtraction `F -= (k_int << s) · f`, `G -= (k_int << s) · g`.
  - Reduces `max(|F|, |G|)` by ~30 bits per iteration (converging in ~100–320 iterations at depth 9). Stops when `s == 0 && k_int == 0` or max bit-length stops shrinking.
- **In `ApproxExp` / `BerExp` / `SamplerZ`:**
  - `ApproxExp` uses pure 64-bit integer Horner evaluation with portable `64×64 → 128` high-word multiplication (no `__int128` extension).
  - `x ∈ [0, ln(2)]` ⇒ `⌊2^{63} · x⌋ < 2^{63}`.
  - `r = x - s · ln(2)`: guard against floating-point rounding making `r < 0` or `r ≥ ln(2)`.
  - `SamplerZ` asserts/guarantees `σ' ∈ [σ_min, σ_max]`; clamps tiny negative `-0.0` rounding artifacts in `x` to `0.0`.

### 5.3 Constant-Time Strategy
- **Constant-time required:**
  - `falcon_base_sampler` (full 18-entry RCDT scan, bitwise borrow/comparison, no branches, no secret-indexed lookups)
  - `falcon_approx_exp` (fixed 12-iteration Horner loop, pure integer arithmetic)
  - `falcon_sampler_z` sign bit `b` and `z = b + (2b - 1) * z0`
  - `falcon_is_short_sqnorm` (branchless overflow-tracking squared norm comparison)
  - `falcon_sk_encode` / `falcon_sk_decode` bit-packing loops
  - `falcon_sig_uncomp_encode` / `falcon_sig_uncomp_decode` (`cc = 10` format)
- **Intentionally variable-time (with justification):**
  - `HashToPoint` rejection loop (Alg. 3): message is public (or spec explicitly notes this in §3.7; required for KAT/interoperability).
  - `BerExp` lazy byte-draw loop (Alg. 14 line 9): spec explicitly notes *"This loop does not need to be done in constant-time"* (p. 43).
  - `SamplerZ` outer rejection loop (Alg. 15): inherent to rejection sampling; iteration count leaks nothing about secret key because `ccs = σ_min / σ'` normalizes acceptance probability independently of `σ'` (spec §3.9.3, p. 43).
  - `NTRUGen` restarts / `NTRUSolve` / `Reduce` iteration count: standard rejection sampling during keygen.
  - `Verify` and compressed `Decompress`: public inputs only (signature and public key are public).
- **Wiping:** `falcon_memzero` uses `volatile uint8_t *` loop (non-optimizable in C99) and is called on secret buffers (`f, g, F, G`, `expanded_sk`, PRNG/SHAKE states, scratch buffers) on exit.

---

## 6. Per-Phase Test Plan & `tools/audit.sh`

Every phase writes tests **first**, runs normal + `-fsanitize=address,undefined` builds, and finishes with `make audit` passing:
1. **Forbidden tokens check** (`grep -rniE` over `include/`, `src/`, `tests/`, `tools/`): fails on `TODO`, `FIXME`, `XXX`, `stub`, `placeholder`, `not implemented`, `simplified`, `for brevity`, `omitted`, `left as an exercise`, `#if 0`, etc. (excluding `audit.sh` itself and `refs/`).
2. **Undefined symbol & caller check:** link with `-Wl,--no-undefined` and verify every declared function in `include/falcon.h` and `src/falcon_internal.h` has a defined text symbol in `nm` and is called from production code / public API (or explicitly listed in `tools/test_hooks.txt`).
3. **Coverage check (`gcov`):** run full test suite compiled with `--coverage`, fail if any function in `src/` has 0% coverage or if total line coverage of `src/` is `< 95%`.
4. **No skipped tests check:** grep for `skip`, `SKIP`, `DISABLED`, `xfail` in `tests/`.

Phase breakdown:
1. **Phase 1 (SHAKE256 + PRNG + AES-256 CTR DRBG):** FIPS 202 SHAKE-256 vectors (empty, short, multi-block, chunked absorb/squeeze, long squeeze); ChaCha20 PRNG cross-checked byte-for-byte against `refs/falcon.py/rng.py` and `refs/falcon-impl`; FIPS 197 AES-256 block KAT + NIST SP 800-90A CTR_DRBG output checked against `falcon512-KAT.rsp` seeds/messages!
2. **Phase 2 (`zq` + NTT):** Exhaustive `mq_add`/`sub`/`mul`/`montymul`/`pow`/`inv` tests (including `0`, `1`, `q-1`), NTT/iNTT round-trip for `logn = 1..10`, cross-check against schoolbook `Z_q[x]/(x^n+1)` multiplication and `refs/falcon.py/ntt.py`, non-invertible zero-in-NTT failure reporting.
3. **Phase 3 (`fft`):** `tools/gen_tables.py` twiddle verification, FFT/iFFT round-trip for `logn = 1..10`, `splitfft`/`mergefft` commutativity with coefficient `split`/`merge` (fig. 3.2), algebraic ops vs schoolbook, `LDL_mv` identity `L D L⋆ = G`, cross-check vs `refs/falcon.py/fft.py`.
4. **Phase 4 (`gauss`):** Table 3.1 exact sum check, all 16 Table 3.2 vectors, **full** `test-vector-sampler-falcon512.txt` and `test-vector-sampler-falcon1024.txt` validation, chi-square / empirical mean-and-variance check on `BaseSampler`, `BerExp`, `SamplerZ` (plus `x = 0, ccs = 1` and `s ≥ 64` edge cases).
5. **Phase 5 (`bigint` + `keygen`):** Bigint add/sub/mul/shift/binary-GCD/to_double/RNS-CRT tests (up to 10,000 bits, cross-checked against Python big integers); Stage 1 schoolbook polynomial mul and field norm oracle cross-checked against `refs/falcon.py`; Stage 2 RNS/NTT cross-checked against Stage 1; `NTRUSolve` for `n = 8..1024` verifying exact `fG - gF = q` over `Z[x]/(x^n+1)`, `h = g/f mod q`, `G` recomputation eq. (3.35), cheap `||(g, -f)||^2 ≤ 16822` check before GS check, filter rejections (non-invertible `f`, even resultant, high norm).
6. **Phase 6 (`ffldl`):** `treesize`, Gram matrix self-adjointness, `ffLDL*` tree build cross-checked vs `refs/falcon.py/ffsampling.py` on fixed keys, leaf normalization bounds `σ_leaf ∈ [σ_min, σ_max]`.
7. **Phase 7 (`ffsampling` + `sign`):** `ffSampling` cross-checked against `refs/falcon.py/ffsampling.py`, `HashToPoint` cross-checked vs `falcon.py` and `test-vector-sampler-falcon512.txt`, `is_short_sqnorm` overflow edge cases, candidate `|s_i| > 2047` narrowing guard, full `Sign` round-trip for `n = 8..1024` (using `expand + sign_expanded`), resampling loop coverage (exercised naturally on small `n`).
8. **Phase 8 (`verify` + `codec`):** Public/private/compressed/uncompressed/NIST-SM encode-decode round-trips, **all** canonicality rejections (wrong header, negative zero, nonzero trailing bits, partial padding, out-of-range `h_i ≥ q`, forbidden `-2^{b-1}`, `|s_i| > 2047`, trailing bytes, truncated input, invalid recomputed `G`), `Verify` accepts valid & rejects bit-flipped/norm-exceeded signatures.
9. **Phase 9 (KAT harness + interop):**
   - **Required:** parse and verify all 100 `falcon512-KAT.rsp` and 100 `falcon1024-KAT.rsp` signatures; recompute `pk` and `G` from every KAT `sk` and compare byte-for-byte / element-for-element; cross-verify our signer → `refs/falcon-impl` verifier AND `refs/falcon-impl` signer → our verifier.
   - **Out of scope:** byte-exact keygen reproduction (`refs/falcon-impl/keygen.c` uses `gauss_1024_12289[]` rather than spec eq. (3.29)).
   - **Best-effort:** byte-exact signing reproduction from a known KAT `sk` + DRBG seed.
10. **Phase 10 (Benchmarks + dudect + fuzzing):** Measure keygen/sign/verify throughput vs `falcon-sign.info` (i5-8259U 2.3 GHz reference); run Welch t-test `dudect` (outside `make audit`, pinned core, repeated runs, `≥ 1M` traces, `|t| < 4.5` strict on `BaseSampler`/`ApproxExp` and informational on `SamplerZ`); fuzz `verify` and all decoders for `≥ 10,000,000` executions with zero crashes/ASan/UBSan findings. Write `docs/BENCHMARKS.md`.
11. **Phase 11 (Final audit):** Walk every entry of `docs/SPEC_NOTES.md` with exact file:line + test name proof, run `make audit` + full test suites for Falcon-512 and Falcon-1024, write `README.md` and `DESIGN.md`.

---

## 7. Approved Design Decisions

1. **Test-only reduced degrees (`n = 8..256`):** Approved, gated by compile-time `FALCON_TEST_PARAMS` (off by default).
2. **`ffLDL` leaf value convention:** Approved, store `σ_leaf = σ / √d` per Algorithm 4; isolate conversion in one place inside `falcon_sampler_z`.
3. **`BaseSampler` byte order:** Approved and empirically verified against `refs/falcon.py/samplerz.py` and Table 3.2 (`0x0FC5442FF043D66E91` → `z_0 = 3` BE, `1` LE; all 8 tested Table 3.2 vectors pass 100% BE including 2-byte `BerExp` vector 9). One constant-time core `falcon_base_sampler_core(uint64_t lo, uint8_t hi)`, LE PRNG wrapper for production, BE test hook `falcon_base_sampler_from_bytes` in `tools/test_hooks.txt`.
4. **`NTRUSolve` arithmetic:** Approved in two stages — Stage 1 schoolbook bigint oracle (`tools/test_hooks.txt`), Stage 2 RNS + 31-bit NTT primes cross-checked against it; binary GCD for base case (no `bi_divmod`); per-depth buffer sizes, zero heap.
5. **Phase 10 `dudect`:** Approved — `|t| < 4.5`, `≥ 1M` traces, pinned core, repeated runs, outside `make audit`; strict on `BaseSampler`/`ApproxExp`, informational on `SamplerZ`.
