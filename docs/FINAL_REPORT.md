# Falcon C99 — Final Verification Report

Date: 2026-12-20
Base commit verified on clean clone: `322565b` (`git diff --stat 322565b..c96f3a2` touched **docs and evidence files only** — 14 files, 0 source/test changes; final clean-clone re-run updated after polish pass below).
Compiler: `gcc (GCC) 16.2.0` (`-std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off`)
CPU: `AMD Ryzen 5 5500U with Radeon Graphics` (governor: `performance`)

> **Disclaimer:** Educational, from-specification C99 implementation built with AI assistance and human review. Not audited for production use. Do **not** deploy in security-critical systems.

## Stage-by-Stage Results

| Stage | Commit | Status | Evidence |
|---|---|---|---|
| Phases 1–9 (core modules, tests, codecs, API, KATs, interop) | `061d096`..`74d06e4` | **PASS** | [PROGRESS.md](PROGRESS.md) |
| **A: Cleanup, static hygiene, reproducibility matrix, CT asm, Valgrind** | `c721a88` | **PASS** | [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md), [stage_a_ct_asm.txt](evidence/stage_a_ct_asm.txt), [stage_a_repro_matrix.txt](evidence/stage_a_repro_matrix.txt), [stage_a_valgrind.txt](evidence/stage_a_valgrind.txt), [stage_a_gates.txt](evidence/stage_a_gates.txt) |
| **B: Benchmarks & bounded optimizations (Opt 1 `bi_mul`, Opt 2 `prng`, Opt 3 `approx_exp`)** | `781f9d4`, `5aced02`, `5cfb08b` | **PASS** | [BENCHMARKS.md](BENCHMARKS.md), [stage_b_bench_baseline.txt](evidence/stage_b_bench_baseline.txt), [stage_b_opt1_bench.txt](evidence/stage_b_opt1_bench.txt), [stage_b_opt2_bench.txt](evidence/stage_b_opt2_bench.txt), [stage_b_opt3_bench.txt](evidence/stage_b_opt3_bench.txt), [stage_b_opt3_ct_asm.txt](evidence/stage_b_opt3_ct_asm.txt) |
| **C: Constant-time measurement (`dudect`, fixed `trim_i8_decode` leak) + full audit** | `5a309f1` | **PASS** | [stage_c_dudect.txt](evidence/dudect/stage_c_dudect.txt), [stage_c_dudect_after_fix.txt](evidence/dudect/stage_c_dudect_after_fix.txt), [stage_c_gates.txt](evidence/stage_c_gates.txt), [stage_c_audit_full.txt](evidence/stage_c_audit_full.txt) |
| **D: Fuzzing (`80M` execs ASan+UBSan) & differential verify (`400k` vs ref)** | `f8be0c5` | **PASS** | [FUZZING.md](FUZZING.md), [stage_d_fuzz_10m.txt](evidence/stage_d_fuzz_10m.txt), [stage_d_diff_verify.txt](evidence/stage_d_diff_verify.txt), [stage_d_gates.txt](evidence/stage_d_gates.txt) |
| **E: Documentation (`README.md`, `SECURITY.md`, `TRACEABILITY.md` 38/38) + full audit** | `322565b` | **PASS** | [TRACEABILITY.md](TRACEABILITY.md), [SECURITY.md](SECURITY.md), [stage_e_gates.txt](evidence/stage_e_gates.txt), [stage_e_audit_full.txt](evidence/stage_e_audit_full.txt) |
| **F: Clean-clone full Definition of Done & Final Report** | this commit | **PASS** | [clean_clone/](evidence/clean_clone/) (`00_fetch_refs.txt` .. `09_dudect.txt`) |

## Key Verified Metrics (Clean Clone `322565b`)

- **`make test` / `make san`:** all 9 fast test suites pass cleanly with `-O2` and ASan+UBSan; Valgrind memcheck reports **0 errors, 0 bytes leaked** across all 9 binaries (`stage_a_valgrind.txt`).
- **`make test-params`:** `logn = 3..8` public API round-trips pass under `-O2` and ASan+UBSan (`05_test_params.txt`).
- **`make interop`:**
  - `falcon512-KAT.rsp`: **100/100 verified**, `nonce_exact = 100/100`, **`sm_byte_exact = 100/100`**
  - `falcon1024-KAT.rsp`: **100/100 verified**, `nonce_exact = 100/100`, **`sm_byte_exact = 100/100`**
  - Bidirectional interop with `refs/falcon-impl`: **400/400** KAT-key signatures verified (1-bit tamper rejected) + cross-keygen interop at 512 and 1024 (`06_interop.txt`).
- **`make audit` (full):**
  - `[1/6]` Forbidden tokens: **PASS**
  - `[2/6]` Skipped/disabled tests: **PASS**
  - `[3/6]` Undefined symbol & declared-function check: **PASS (`129/129` defined)**
  - `[4/6]` Strict caller check (`AUDIT_STRICT_CALLERS=1`): **PASS (0 pending callers, 7 justified hooks)**
  - `[5/6]` `gcov` line coverage: **`2372/2384 (99.50%)`** — 10/14 files at `100.00%`, zero 0% functions (`07_audit_full.txt`)
  - `[6/6]` Spec traceability (`tools/trace_check.py`): **PASS (`38/38` spec items)**
- **Reproducibility matrix:** `gcc 16.2.0` `-O0`, `-O1`, `-O2`, `-O3` all produce **200/200 byte-exact KAT signed messages** (`stage_a_repro_matrix.txt`).
- **`make diff-verify`:** **200,000/200,000** agree (Falcon-512) and **200,000/200,000** agree (Falcon-1024), **0 disagreements** vs `refs/falcon-impl` (`stage_d_diff_verify.txt`).
- **`make fuzz`:** **80,000,000 total executions** (`10,000,000 × 8` targets under ASan+UBSan), **0 crashes, 0 property failures** (`stage_d_fuzz_10m.txt`).
- **`make dudect` (clean clone, pinned to core 0, `N = 1,000,000 × 3`):**
  - Positive control (`leaky_cmp`): flagged (`|t| > 10`).
  - Negative control (`BaseSampler` rand vs rand), `base_sampler_zero_vs_rand`, `base_sampler_ones_vs_rand`, `approx_exp_fixed_vs_rand`, `sk_encode_512_success`, `sk_decode_512_success`: **all PASS `max|t| < 4.5`** (`09_dudect.txt`).
  - Informational `sampler_z_info`: `0.885–1.304`.
- **CT assembly check (`tools/check_ct_asm.sh`):** `falcon_base_sampler_core` has zero conditional jumps at `-O2`/`-O3`; `falcon_approx_exp` has zero conditional jumps at `-O0`/`-O2`/`-O3` (`stage_b_opt3_ct_asm.txt`).

## Unresolved Issues, Unavailable Tools & Honest Deviations

1. **Unavailable optional tools on this machine:** `clang`, `clang-tidy`, `cppcheck`, `libFuzzer`, and `AFL++` are not installed. Substitutes used: `gcc -fanalyzer` + strict warning flags (0 warnings, 0 findings), `valgrind` memcheck (0 errors/leaks), and a seeded deterministic mutational fuzzer under ASan+UBSan (`80M` execs).
2. **Byte-exact keygen:** Intentionally out of scope per approved decision (`refs/falcon-impl/keygen.c` uses `gauss_1024_12289[]` CDF table rather than spec eq. (3.29)).
3. **Keygen scratch & speed vs reference:** Caller scratch macro `FALCON_KEYGEN_TMP_SIZE(logn)` is **`1,048,576 B`** (512, **66.0×** `FALCON_TMPSIZE_KEYGEN(9) = 15,879 B`; measured HWM `451,620 B` = **28.4×**) and **`1,572,864 B`** (1024, **49.5×** `FALCON_TMPSIZE_KEYGEN(10) = 31,751 B`; measured HWM `791,916 B` = **24.9×**). (`falcon-sign.info` lists `14,336 B` / `28,672 B` excluding `(3 << logn) + 7`.) Median keygen time is `97.6 ms` (512, `18.2×` ref) and `170.3 ms` (1024, `10.7×` ref). See [BENCHMARKS.md](BENCHMARKS.md).
4. **Remaining 12 uncovered defensive lines (out of 2,384):** All justified line-by-line in [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md) (`falcon.c` 2 lines, `keygen.c` 7 lines, `sign.c` 2 lines, `bigint.c` 1 line after Opt 1 zero-limb skip).
5. **Spec discrepancies observed:** 10 documented items in [DESIGN.md](DESIGN.md) (including §4.4.3 depth-10 `6307.52` vs measured `6275.60`, `BaseSampler` BE Table 3.2 vs LE wire format, and `refs/falcon-impl/rng.c:369`).
6. **Non-constant-time components:** `HashToPoint`, `BerExp`, `SamplerZ`, `keygen`, `verify`, public decoders, and hardware FP latency are explicitly documented as **not** constant-time in [SECURITY.md](SECURITY.md) and [DESIGN.md](DESIGN.md).
7. **Uncompressed `cc=10` signatures:** Decode-only in the public API (`falcon_verify`); `falcon_sign` always emits compressed `cc=01` signatures.

## CI Coverage Check (`.github/workflows/ci.yml`)

Configured jobs verify:
- `build-test-audit`: `tools/fetch_refs.sh`, `make test`, `make test-long`, `make san`, `make interop`, `make audit-fast` (includes `tools/trace_check.py`)
- `test-params`: `make test-params` (`logn = 3..8`, `-DFALCON_TEST_PARAMS`, `-O2` + ASan/UBSan)
- `fuzz-short`: `make fuzz-fast` (`100,000 × 8 = 800,000` execs under ASan+UBSan)

## Reproduction Commands

```bash
./tools/fetch_refs.sh
make test && make test-long && make san && make san-long
make test-params && make interop && make audit
make bench && make dudect && make diff-verify && make fuzz
./tools/check_ct_asm.sh
```
