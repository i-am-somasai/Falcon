# Static Analysis & Coverage Justifications

Date: 2026-12-20
Compiler: `gcc (GCC) 16.2.0`
CPU: `AMD Ryzen 5 5500U with Radeon Graphics`

## Strict Warning Build

Command (run across every `src/*.c`):

```sh
gcc -std=c99 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wcast-align \
    -Wstrict-prototypes -Wmissing-prototypes -Wundef -ffp-contract=off -O2 \
    -Iinclude -Isrc -c src/*.c
```

Result: **0 warnings, 0 errors** across all 14 source files.

## `gcc -fanalyzer`

Command (run across every `src/*.c`):

```sh
gcc -std=c99 -fanalyzer -O2 -Iinclude -Isrc -c src/*.c
```

Result: **0 findings** across all 14 source files.

## Unavailable Optional Tools

| Tool | Status on this machine |
|---|---|
| `cppcheck` | Not installed |
| `clang` / `clang-tidy` | Not installed |
| `afl-fuzz` / `afl-cc` | Not installed |
| `valgrind` | Installed — results saved in [stage_a_valgrind.txt](evidence/stage_a_valgrind.txt) |

## Remaining Uncovered Lines in `src/`

`src/aes256_ctr_drbg.c`, `src/codec.c`, `src/ffldl.c`, `src/fft.c`, `src/gauss.c`, `src/prng.c`, `src/rns.c`, `src/shake256.c`, `src/verify.c`, and `src/zq.c` are all at **100.00%** line coverage (the 6 unreachable `acc_len > 0` partial-byte blocks and 3 redundant inner length checks in `src/codec.c` were removed in Stage A).

Only 12 defensive/symmetry lines remain uncovered across 4 files (`2372/2384 = 99.50%`):

### `src/bigint.c` (318/319 = 99.69%)
- Line `243`: `bz++;` — skips trailing zero limbs in operand `b` of `falcon_bi_mul` (symmetry guard; shifted Babai factors are always passed as operand `a`).

### `src/falcon.c` (224/226 = 99.12%)
- Line `198`: `falcon_memzero(esk, sizeof(*esk));` — defensive wipe if `falcon_ffldl_expand_sk` fails after `falcon_sk_decode` has already succeeded and verified `f` is invertible mod `q`.
- Line `400`: `return rc;` — defensive error return if `falcon_sign_dyn` fails after `falcon_sk_decode` succeeded (cannot occur for valid secret keys).

### `src/keygen.c` (351/358 = 98.04%)
- Line `272`: `return FALCON_ERR_SIZE;` — RNS limb capacity guard inside `ntrusolve_rec` lift; unreachable under `CAPS[11]` sizing unless a degenerate huge intermediate occurs.
- Line `408`: `return FALCON_ERR_SIZE;` — caller-scratch check for `F` descriptor allocation in `ntrusolve_rec`; guarded by `FALCON_KEYGEN_SCRATCH_SIZE(logn)`.
- Line `411`: `return FALCON_ERR_SIZE;` — caller-scratch check for `G` descriptor allocation in `ntrusolve_rec`; guarded by `FALCON_KEYGEN_SCRATCH_SIZE(logn)`.
- Line `436`: `return FALCON_ERR_SIZE;` — scratch bound check before recursive `ntrusolve_rec` subcall; guarded by `FALCON_KEYGEN_SCRATCH_SIZE(logn)`.
- Line `448`: `return FALCON_ERR_SIZE;` — scratch bound check before final base-case/lift write; guarded by `FALCON_KEYGEN_SCRATCH_SIZE(logn)`.
- Line `505`: `return FALCON_ERR_INTERNAL;` — defensive failure if `falcon_keygen_complete_G` fails on a freshly solved key (already checked by `f*G - g*F = q`).
- Line `611`: `return FALCON_ERR_SIZE;` — propagates `FALCON_ERR_SIZE` from `ntrusolve_rec` out of `falcon_keygen_ntrugen`; guarded by `FALCON_KEYGEN_SCRATCH_SIZE(logn)`.

### `src/sign.c` (127/129 = 98.45%)
- Lines `205–206`: `ok = 0; break;` — defensive narrowing guard rejecting candidate `s_0`/`s_1` with `|s_i| > 2047` before narrowing to `int16_t`. (For Gaussian signatures with `σ ≈ 166`, `P(|s_i| > 2047) < 2^{-100}`, so it does not trigger naturally in unit tests.)
