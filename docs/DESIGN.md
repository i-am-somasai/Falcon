# Falcon C99 Design Notes

This document records implementation choices, measured limits, and observed specification discrepancies.

## Memory & Performance Limits (Key Generation)

All operations avoid dynamic heap allocation; callers supply explicit scratch buffers:

| Parameter Set | `FALCON_KEYGEN_TMP_SIZE(logn)` | Measured High-Water Mark | Per-Key Time (`-O2`, mean) | Range (min–max) | Acceptance Rate |
|---|---:|---:|---:|---:|---:|
| Falcon-512 (`n=512`) | `1,048,576 B` (1.0 MiB) | `451,620 B` (43.1%) | `134.52 ms` (60 keys) | `52.76–418.19 ms` | `2.17%` (2.41% pre-NTRUSolve) |
| Falcon-1024 (`n=1024`) | `1,572,864 B` (1.5 MiB) | `791,916 B` (50.3%) | `372.54 ms` (30 keys) | `224.18–627.93 ms` | `1.32%` (1.54% pre-NTRUSolve) |

For comparison, Thomas Pornin's `refs/falcon-impl/Falcon-impl-20211101/falcon.h` defines `FALCON_TMPSIZE_KEYGEN(logn) = ((logn <= 3 ? 272u : (28u << logn)) + (3u << logn) + 7)`, yielding **`15,879 B`** (Falcon-512) and **`31,751 B`** (Falcon-1024). Our `FALCON_KEYGEN_TMP_SIZE` is **66.0×** (512) and **49.5×** (1024) larger (measured HWM: **28.4×** and **24.9×**). The `falcon-sign.info` table (i5-8259U, 2.3 GHz) reports `8.64 ms` / `27.45 ms` and `14,336 B` / `28,672 B` (excluding `(3 << logn) + 7`). This implementation follows spec eq. (3.29) directly (`4096/n` `SamplerZ` calls per coefficient) and uses unaliased per-depth arenas and schoolbook `falcon_bi_mul` inside `Reduce`.

Stack usage:
- `falcon_rns_ntt` / `falcon_rns_intt`: `4,096 B` each (non-recursive).
- `ntrusolve_rec`: recursion depth `logn + 1` (max `11` frames for Falcon-1024), `< 256 B` stack per frame (bigint limbs and descriptors live in caller scratch).

## Signing Time Breakdown (`-O2`)

Measured across batch signing (50 signatures each at `n = 8..64`, 10 each at `n = 512, 1024`):

| Degree `n` | `expand_sk` (`complete_G` + Gram + `ffLDL` + norm) | `sign_expanded` (mean/sig) | Dynamic total (`expand + sign`) |
|---:|---:|---:|---:|
| 8 | `0.012 ms` | `0.008 ms` | `0.020 ms` |
| 16 | `0.005 ms` | `0.014 ms` | `0.019 ms` |
| 32 | `0.007 ms` | `0.022 ms` | `0.029 ms` |
| 64 | `0.012 ms` | `0.039 ms` | `0.051 ms` |
| 512 | `0.135 ms` | `0.285 ms` (~3,509 sig/s) | `0.420 ms` (~2,381 sig/s) |
| 1024 | `0.270 ms` | `0.566 ms` (~1,767 sig/s) | `0.836 ms` (~1,196 sig/s) |

## Spec §4.4.3 Bit-Length Table Observation

In `falcon.pdf` §4.4.3 (p. 59), the reported Falcon-1024 depth-10 `max f, g` mean is **`6307.52 ± 24.48`** bits, whereas twice the spec's own depth-9 value is `2 × 3138.35 = 6276.70` bits (~31 bits lower). Across 30 real Falcon-1024 keys generated in `tests/long_keygen_5c.c`, we measure:

- depth 9 `max f, g`: **`3137.87 ± 9.69`** bits (`max = 3162`), matching spec `3138.35 ± 12.25`
- depth 9 `max F, G`: **`9405.47 ± 23.71`** bits (`max = 9441`), matching spec `9403.29 ± 27.55`
- depth 10 `max f, g`: **`6275.60 ± 19.32`** bits (`max = 6324`), matching `2 × depth_9` (`6275.74`) and independent simulation (`~6278`)
- depth 10 `max F, G`: **`6287.53 ± 19.74`** bits (`max = 6336`), vs spec `6319.66 ± 24.51`

Because our `depth_limb_cap(0) = 224` limbs (`6,944` bits) comfortably exceeds both values, key generation has large headroom regardless.

## `Reduce` Termination Guard

`falcon_keygen_reduce` enforces:
1. Break when all rounded `k_i == 0` (Alg. 7 convergence).
2. Break when `new_max > max_FG` (divergence guard; `>` rather than `>=` so equal-bitlen steps that still reduce Euclidean norm complete cleanly — observed 1 time in 60 Falcon-512 keys and 3 times in 30 Falcon-1024 keys).
3. Hard cap `FALCON_REDUCE_MAX_ITERS = 512`, returning `FALCON_ERR_INTERNAL` if reached without converging.

## `rns.c` CRT Capacity Invariant

In `falcon_rns_crt_to_bi`, internal scratch arrays `x`, `M`, and `twice` are allocated with `mcap = k + 2` limbs (`31*(k+2)` bits). Because `0 <= x < M = prod_{i<k} p_i < (2^31)^k` and `0 <= 2*x < 2^(31k + 1)`, every internal `mul_small`, `add`, `lshift`, and `sub` on `x`, `M`, and `twice` is guaranteed to fit within `mcap` without overflow. Only the final `falcon_bi_copy(dst, &x)` checks caller capacity.

## Constant-Time Scope & Measured Results (`dudect`)

What **is** implemented branchlessly and verified by both `tools/check_ct_asm.sh` (x86-64 disassembly with `gcc 16.2.0`) and `tests/dudect.c` (Welch's t-test, `N = 1,000,000` measurements × `3` runs, pinned to core 0, threshold `|t| < 4.5`; raw logs in `docs/evidence/dudect/`):

- **`falcon_base_sampler_core`** (RCDT scan): zero conditional jumps at `-O2`/`-O3`. Measured `max|t|`: all-zero vs rand `0.883–1.184`, all-ones vs rand `0.464–1.738`.
- **`falcon_approx_exp`** (unrolled Horner minimax polynomial): zero conditional jumps at `-O0`/`-O2`/`-O3`. Measured `max|t|`: `0.862–2.491`.
- **`falcon_sk_encode` success path (Falcon-512)**: measured `max|t|`: `1.318–2.032`.
- **`falcon_sk_decode` success path (Falcon-512)**: the initial `dudect` run caught a real secret-sign-dependent branch in `trim_i8_decode` (`max|t| = 143.302–206.885` in `docs/evidence/dudect/stage_c_dudect.txt`). Replacing the sign-extension and forbidden-minimum branches with branchless masks reduced `max|t|` to **`1.150–2.467`** (`docs/evidence/dudect/stage_c_dudect_after_fix.txt`).
- **Controls:** positive control (early-exit compare) `max|t| = 107,781–162,097` (flagged as required); negative control (rand vs rand on `BaseSampler`) `max|t| = 0.569–1.385`.
- **Informational:** `falcon_sampler_z` measured `max|t| = 0.761–1.259` in this test harness, though its rejection loop is algorithmically variable-time.

What is **NOT** constant-time (and not claimed to be):

- `HashToPoint` (Alg. 3): variable-time rejection loop (`< 61445`), required for Round-3 interoperability.
- `BerExp` (Alg. 14): variable-length byte-reading loop over `s`.
- `SamplerZ` (Alg. 15): variable-time rejection loop over candidate samples.
- `keygen` (`NTRUGen`, `NTRUSolve`, `Reduce`, `sample_fg`): variable-time retries and bigint lengths.
- `verify` and decoders on public inputs (`pk_decode`, `sig_decode`, `comp_decode`, `uncomp_decode`, `nist_unpack`).
- Floating-point (`double`) operations inside `ffSampling`, `ffLDL`, `FFT`, and `iFFT` are **not** guaranteed constant-time on all hardware (rounding latency, subnormals, microarchitectural effects).

## Key Design Decisions & Spec Discrepancies

- **Data layouts:** polynomials in `Z_q` use `uint16_t[n]` in `[0, 12288]`; FFT half-spectrum stores `n/2` real parts followed by `n/2` imaginary parts in `double[n]`; `falcon_bi` uses fixed-capacity sign-magnitude base-`2^31` limbs (`uint32_t`) in caller scratch; RNS/NTT uses 384 primes `< 2^31` (`p ≡ 1 mod 2048`, pure `uint64_t`, no `__int128`); `ffLDL` leaves store `σ / √d` per Alg. 4 with conversion isolated in `src/gauss.c`.
- **Zero heap allocation & alignment:** all API calls use caller-provided scratch buffers; `src/falcon.c` enforces 8-byte alignment and returns `FALCON_ERR_BADARG` otherwise.
- **Uncompressed `cc=10` signatures:** decode-only in the public API (`falcon_verify`); `falcon_sign` always emits compressed `cc=01` signatures.
- **Observed spec discrepancies:**
  1. `ApproxExp` (Alg. 13, p. 42): typos `1 = 1..12` and `C[u]` mean `i = 1..12` and `C[i]`.
  2. `BerExp` (Alg. 14, p. 43): comment writes `x = 2^s · r`; actual decomposition is `x = s · ln(2) + r`.
  3. `Decompress` (Alg. 18, p. 48): `Require:` and `Ensure:` headers are swapped.
  4. `NTRUSolve` (Alg. 6, p. 35): line 10 omits explicit `⊥` propagation from recursive call.
  5. `mq_montymul` (§4.2.2, p. 56): prose writes `1/q mod 2^16`; code requires `-q^{-1} mod 2^16 = 12287`.
  6. eq. (2.6) writes `0.262 · B`; `parameters.py` and Table 3.3 use `0.265 · B`.
  7. `BaseSampler` byte order: Table 3.2 prints 9-byte `u` big-endian; `refs/falcon.py/samplerz.py` and `refs/falcon-impl/sign.c` draw little-endian (`u64 + u8`).
  8. `refs/falcon-impl/keygen.c` samples `f, g` using `gauss_1024_12289[]` CDF table instead of eq. (3.29) (hence byte-exact keygen is out of scope).
  9. `falcon.pdf` §4.4.3 Falcon-1024 depth-10 `max f, g` row reports `6307.52 ± 24.48` vs `2 × depth_9 = 6276.70` and our measured `6275.60 ± 19.32`.
  10. `refs/falcon-impl/rng.c:369` omits `+ p->ptr` in `prng_get_bytes` (unused by ref signer); our implementation indexes correctly.
