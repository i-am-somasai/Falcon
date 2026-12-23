# Static Analysis & Coverage Justifications

Date: 2026-12-21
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
| `valgrind` | Installed — results saved in [clean_clone/11_valgrind.txt](evidence/clean_clone/11_valgrind.txt) |

## Remaining Uncovered Lines in `src/`

`src/aes256_ctr_drbg.c`, `src/bigint.c`, `src/codec.c`, `src/ffldl.c`, `src/fft.c`, `src/gauss.c`, `src/prng.c`, `src/rns.c`, `src/shake256.c`, `src/sign.c`, `src/verify.c`, and `src/zq.c` are all at **100.00%** line coverage (**12/14 files**).

Only **8 defensive lines** remain uncovered across **2 files** (`2381/2389 = 99.67%` on `0e850e1`; `2383/2391 = 99.67%` on `8ba4105`, [audit_8ba4105.txt](evidence/audit_8ba4105.txt)):

### `src/falcon.c` (224/226 = 99.12% on `0e850e1`; 226/228 = 99.12% on `8ba4105`)
- Line `201`: `falcon_memzero(esk, sizeof(*esk));` — defensive wipe if `falcon_ffldl_expand_sk` fails after `falcon_sk_decode` has already succeeded and verified `f` is invertible mod `q` (mathematically unreachable for valid secret keys; retained as defense-in-depth).
- Line `404`: `return rc;` — defensive error return if `falcon_sign_dyn` fails after `falcon_sk_decode` succeeded (mathematically unreachable for valid secret keys; retained as defense-in-depth).

### `src/keygen.c` (354/360 = 98.33%)
- Line `272`: `return FALCON_ERR_SIZE;` — RNS limb capacity guard inside `falcon_keygen_reduce`; unreachable under `CAPS[11]` sizing unless a degenerate huge intermediate occurs.
- Lines `409, 412, 440, 452`: `return FALCON_ERR_SIZE;` — internal `ntrusolve_rec` field-norm and lift RNS scratch checks. Across the `logn = 3..6` scratch sweep (`test_scratch_size_sweep`, returning only `FALCON_ERR_SIZE` or `FALCON_OK`), undersized buffers are caught earlier by `ntrusolve_rec`'s entry check (`bs_cap < need`), and for small-coefficient inputs the RNS `field_norm` and lift products fit inside the `2 * n * F[0].cap` space already reserved by `need`. These four checks remain defense-in-depth guards if an extreme intermediate ever exceeds the reserved arena.
- Line `512`: `return FALCON_ERR_INTERNAL;` — defensive failure if `bF[i]`/`bG[i]` exceed 1 limb after `Reduce`.
