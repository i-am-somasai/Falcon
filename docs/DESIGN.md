# Falcon C99 Design Notes

This document records implementation choices, measured limits, and observed specification discrepancies.

## Memory & Performance Limits (Key Generation)

All operations avoid dynamic heap allocation; callers supply explicit scratch buffers:

| Parameter Set | `FALCON_KEYGEN_SCRATCH_SIZE(logn)` | Measured High-Water Mark | Per-Key Time (`-O2`, mean) | Range (min–max) | Acceptance Rate |
|---|---:|---:|---:|---:|---:|
| Falcon-512 (`n=512`) | `1,048,576 B` (1.0 MiB) | `451,620 B` (43.1%) | `134.52 ms` (60 keys) | `52.76–418.19 ms` | `2.17%` (2.41% pre-NTRUSolve) |
| Falcon-1024 (`n=1024`) | `1,572,864 B` (1.5 MiB) | `791,916 B` (50.3%) | `372.54 ms` (30 keys) | `224.18–627.93 ms` | `1.32%` (1.54% pre-NTRUSolve) |

For comparison, the optimized reference C implementation on `falcon-sign.info` (i5-8259U, 2.3 GHz) reports `8.64 ms` (Falcon-512) and `27.45 ms` (Falcon-1024) using `14,336 B` / `28,672 B` RAM with a 27-entry CDF table (`gauss_1024_12289[]`) and tighter in-place RNS/NTT buffer reuse. This implementation follows spec eq. (3.29) directly (`4096/n` `SamplerZ` calls per coefficient) and uses unaliased per-depth arenas and schoolbook `falcon_bi_mul` inside `Reduce`.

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
