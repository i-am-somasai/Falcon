# Falcon Benchmarks

Date: 2026-12-20
CPU: `AMD Ryzen 5 5500U with Radeon Graphics` (6C/12T, max 4056.8 MHz)
Governor: `performance`
Compiler: `gcc (GCC) 16.2.0`
Flags: `-std=c99 -O2 -ffp-contract=off` (no AVX2, no `-ffast-math`; reference built identically with `gcc -O2 -ffp-contract=off`)

## Method

- Harness: [tests/bench.c](../tests/bench.c) (`make bench`) vs standalone reference harness [tools/ref_bench.c](../tools/ref_bench.c) linked against `refs/falcon-impl/Falcon-impl-20211101`.
- Warm-up: 2 iterations for `keygen`, 10–20 iterations for all other operations.
- Timed iterations: **30** for `keygen`, **200** for `expand_sk`, `sign_dyn`, `sign_expanded`, `verify`, `pk_decode`, `sk_decode`.
- Cycle counts measured via `lfence; rdtsc`. Raw outputs stored in `docs/evidence/stage_b_*.txt`.

## Same-Machine Comparison (Ours after Stage B vs `refs/falcon-impl`)

| Operation | `n` | Baseline | Opt 1 (`bi_mul`) | Opt 2 (`prng`) | Opt 3 (`approx_exp`) | Ours ops/s | Ref median | Ref ops/s | Ratio (Ours/Ref) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `keygen` | 512 | `117.344 ms` | `112.606 ms` | **`96.877 ms`** | `97.616 ms` | `10.2` | `5.364 ms` | `186.4` | `18.2×` |
| `expand_sk` | 512 | `0.175 ms` | `0.175 ms` | **`0.175 ms`** | `0.175 ms` | `5,715.2` | `0.087 ms` | `11,516.2` | `2.01×` |
| `sign_dyn` | 512 | `0.480 ms` | `0.479 ms` | **`0.435 ms`** | `0.437 ms` | `2,287.9` | `0.262 ms` | `3,819.8` | `1.67×` |
| `sign_expanded` | 512 | `0.292 ms` | `0.291 ms` | **`0.246 ms`** | `0.250 ms` | `4,001.2` | `0.155 ms` | `6,454.0` | `1.61×` |
| `verify` | 512 | `0.037 ms` | `0.037 ms` | `0.037 ms` | **`0.037 ms`** | `27,070.9` | `0.029 ms` | `34,217.3` | `1.28×` |
| `pk_decode` | 512 | `0.001 ms` | `0.001 ms` | `0.001 ms` | `0.001 ms` | `1,061,571` | — | — | — |
| `sk_decode` | 512 | `0.079 ms` | `0.078 ms` | `0.079 ms` | `0.079 ms` | `12,737.4` | — | — | — |
| `keygen` | 1024 | `212.642 ms` | `188.258 ms` | **`168.983 ms`** | `170.256 ms` | `5.9` | `15.951 ms` | `62.7` | `10.7×` |
| `expand_sk` | 1024 | `0.369 ms` | `0.370 ms` | **`0.370 ms`** | `0.370 ms` | `2,706.2` | `0.182 ms` | `5,486.5` | `2.03×` |
| `sign_dyn` | 1024 | `0.974 ms` | `0.974 ms` | **`0.887 ms`** | `0.893 ms` | `1,119.5` | `0.533 ms` | `1,877.1` | `1.68×` |
| `sign_expanded` | 1024 | `0.576 ms` | `0.575 ms` | **`0.488 ms`** | `0.495 ms` | `2,019.6` | `0.308 ms` | `3,248.3` | `1.61×` |
| `verify` | 1024 | `0.078 ms` | `0.078 ms` | `0.078 ms` | **`0.078 ms`** | `12,824.3` | `0.063 ms` | `15,835.6` | `1.24×` |
| `pk_decode` | 1024 | `0.002 ms` | `0.002 ms` | `0.002 ms` | `0.002 ms` | `545,554` | — | — | — |
| `sk_decode` | 1024 | `0.164 ms` | `0.164 ms` | `0.164 ms` | `0.164 ms` | `6,097.9` | — | — | — |

### Detailed Final Run (`docs/evidence/stage_b_opt3_bench.txt`)

| Operation | `n` | Median | Min | Max | Std Dev | ops/s | Cycles (median) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `keygen` | 512 | `97.616 ms` | `26.326 ms` | `308.593 ms` | `68.586 ms` | `10.2` | `204,604,260` |
| `expand_sk` | 512 | `0.175 ms` | `0.175 ms` | `0.372 ms` | `0.015 ms` | `5,715.2` | `366,660` |
| `sign_dyn` | 512 | `0.437 ms` | `0.425 ms` | `0.497 ms` | `0.008 ms` | `2,287.9` | `916,041` |
| `sign_expanded` | 512 | `0.250 ms` | `0.240 ms` | `0.302 ms` | `0.007 ms` | `4,001.2` | `523,761` |
| `verify` | 512 | `0.037 ms` | `0.037 ms` | `0.043 ms` | `0.001 ms` | `27,070.9` | `77,343` |
| `keygen` | 1024 | `170.256 ms` | `95.289 ms` | `786.612 ms` | `177.493 ms` | `5.9` | `356,860,980` |
| `expand_sk` | 1024 | `0.370 ms` | `0.366 ms` | `0.454 ms` | `0.007 ms` | `2,706.2` | `774,459` |
| `sign_dyn` | 1024 | `0.893 ms` | `0.876 ms` | `1.042 ms` | `0.022 ms` | `1,119.5` | `1,872,255` |
| `sign_expanded` | 1024 | `0.495 ms` | `0.479 ms` | `1.000 ms` | `0.070 ms` | `2,019.6` | `1,037,736` |
| `verify` | 1024 | `0.078 ms` | `0.078 ms` | `0.105 ms` | `0.004 ms` | `12,824.3` | `163,359` |

## Published Reference Numbers (`https://falcon-sign.info/`)

Measured by the Falcon team on **Intel Core i5-8259U at 2.3 GHz (TurboBoost disabled)** (for context only; not directly comparable across CPUs):

| Variant | Keygen Time | Keygen RAM | Signing | Verification | PK Size | Sig Size |
|---|---:|---:|---:|---:|---:|---:|
| Falcon-512 | `8.64 ms` | `14,336 B` | `5,948.1 sign/s` | `27,933.0 verif/s` | `897 B` | `666 B` |
| Falcon-1024 | `27.45 ms` | `28,672 B` | `2,913.0 sign/s` | `13,650.0 verif/s` | `1,793 B` | `1,280 B` |

## Optimization Summary (all bit-exact, zero FP change, 200/200 KAT `sm`)

1. **Opt 1 (`src/bigint.c`, `781f9d4`):** Skip trailing zero limbs in `falcon_bi_mul` (eliminates ~99% of zero-limb multiplications for shifted Babai factors `k << shift`). Falcon-1024 keygen median `212.642 → 188.258 ms` (**−11.5%**), Falcon-512 `117.344 → 112.606 ms` (**−4.0%**).
2. **Opt 2 (`src/prng.c`, `5aced02`):** Scalar-register ChaCha20 refill with inline quarter-rounds (no `init[16]`/`st[16]` stack copies). `sign_expanded` **+18%** (`512`: `0.291 → 0.246 ms`, `1024`: `0.575 → 0.488 ms`); `keygen` **−10..14%** (`512`: `112.6 → 96.9 ms`, `1024`: `188.3 → 169.0 ms`).
3. **Opt 3 (`src/gauss.c`):** Explicitly unrolled 12-step Horner loop in `falcon_approx_exp`. Eliminates loop-exit conditional branches at `-O0`/`-O2`/`-O3` (`tools/check_ct_asm.sh`: **zero conditional jumps across all three optimization levels**). Speed impact was neutral-to-slightly-slower (~`+0.4–1.5%` on median due to instruction footprint/register scheduling). Retained strictly for branchless `-O0`/`-O2`/`-O3` CT assembly.

## Honest Explanation of Remaining Gaps vs `refs/falcon-impl`

- **`keygen` (`10.7–18.2×` slower; scratch `1,048,576 B` / `1,572,864 B` vs ref `FALCON_TMPSIZE_KEYGEN` `15,879 B` / `31,751 B` = `66.0×` / `49.5×`):**
  - `sample_fg` implements spec eq. (3.29) via full `falcon_sampler_z` (floating-point `ApproxExp`/`BerExp`, **42.4%** of profile across ~40–65 rejected attempts per key), whereas `refs/falcon-impl` uses the compact 27-entry integer CDF table `gauss_1024_12289[]`.
  - Our RNS/NTT bigint engine reserves fixed per-depth arenas (`1,048,576 B` for 512, `1,572,864 B` for 1024; measured HWM `451,620 B` = `28.4×` and `791,916 B` = `24.9×`) instead of the reference's in-place layout (`FALCON_TMPSIZE_KEYGEN(9) = 15,879 B`, `FALCON_TMPSIZE_KEYGEN(10) = 31,751 B`; `falcon-sign.info` lists `14,336 B` / `28,672 B` excluding `(3 << logn) + 7`).
- **`expand_sk` / `sign_dyn` / `sign_expanded` (`1.61–2.03×` slower):**
  - Our portable C99 `fft.c` uses separate real/imaginary passes over `double` arrays without the reference's fused butterfly layout, and `falcon_sign` does not use the reference's integer-only `fpr.c` or AVX2 paths.
  - `verify` (`1.24–1.28×` slower) is already close to reference performance using pure portable C99 NTT.
