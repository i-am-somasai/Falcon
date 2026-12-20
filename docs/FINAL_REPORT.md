# Falcon C99 — Final Verification Report

Date: 2026-12-21
Final clean-clone source commit: **`8ddc88d`** (zero `src/` changes after `8ddc88d`; `HEAD` adds only the `tests/dudect.c` fixed-address buffer cleanup, this report, and raw evidence logs under `docs/evidence/`)
Compiler: `gcc (GCC) 16.2.0` (`-std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off`)
CPU: `AMD Ryzen 5 5500U with Radeon Graphics` (governor: `performance`)

> **Disclaimer:** Educational, from-specification C99 implementation of **Falcon v1.2 (Round 3)** (`falcon.pdf`, 2020-10-01), built with AI assistance and human review. It is **NOT FN-DSA / FIPS 206 compliant** and has **not** been audited for production use.

## Stage-by-Stage & Polish Pass Results

| Stage / Group | Commit | Status | Evidence |
|---|---|---|---|
| Phases 1–9 (core modules, tests, codecs, API, KATs, interop) | `061d096`..`74d06e4` | **PASS** | [PROGRESS.md](PROGRESS.md) |
| **A: Cleanup, static hygiene, reproducibility matrix, CT asm, Valgrind** | `c721a88` | **PASS** | [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md), [stage_a_ct_asm.txt](evidence/stage_a_ct_asm.txt), [stage_a_repro_matrix.txt](evidence/stage_a_repro_matrix.txt), [stage_a_valgrind.txt](evidence/stage_a_valgrind.txt), [stage_a_gates.txt](evidence/stage_a_gates.txt) |
| **B: Benchmarks & bounded optimizations (Opt 1 `bi_mul`, Opt 2 `prng`, Opt 3 `approx_exp`)** | `781f9d4`, `5aced02`, `5cfb08b` | **PASS** | [BENCHMARKS.md](BENCHMARKS.md), [stage_b_bench_baseline.txt](evidence/stage_b_bench_baseline.txt), [stage_b_opt1_bench.txt](evidence/stage_b_opt1_bench.txt), [stage_b_opt2_bench.txt](evidence/stage_b_opt2_bench.txt), [stage_b_opt3_bench.txt](evidence/stage_b_opt3_bench.txt), [stage_b_opt3_ct_asm.txt](evidence/stage_b_opt3_ct_asm.txt) |
| **C: Constant-time measurement (`dudect`, fixed `trim_i8_decode` leak) + full audit** | `5a309f1` | **PASS** | [stage_c_dudect.txt](evidence/dudect/stage_c_dudect.txt), [stage_c_dudect_after_fix.txt](evidence/dudect/stage_c_dudect_after_fix.txt), [stage_c_gates.txt](evidence/stage_c_gates.txt), [stage_c_audit_full.txt](evidence/stage_c_audit_full.txt) |
| **D: Fuzzing (`80M` execs ASan+UBSan) & differential verify (`400k` vs ref)** | `f8be0c5` | **PASS** | [FUZZING.md](FUZZING.md), [stage_d_fuzz_10m.txt](evidence/stage_d_fuzz_10m.txt), [stage_d_diff_verify.txt](evidence/stage_d_diff_verify.txt), [stage_d_gates.txt](evidence/stage_d_gates.txt) |
| **E: Documentation (`README.md`, `SECURITY.md`, `TRACEABILITY.md`) + full audit** | `322565b` | **PASS** | [TRACEABILITY.md](TRACEABILITY.md), [SECURITY.md](SECURITY.md), [stage_e_gates.txt](evidence/stage_e_gates.txt), [stage_e_audit_full.txt](evidence/stage_e_audit_full.txt) |
| **F: Initial clean-clone verification (`322565b`)** | `c96f3a2` | **PASS** | Replaced below by final clean-clone verification of `8ddc88d` |
| **Polish Group A: FN-DSA wording, unified `FALCON_KEYGEN_TMP_SIZE`, exact ref scratch ratios, licenses** | `89e82fa` | **PASS** | [polish_a_gates.txt](evidence/polish_a_gates.txt) |
| **Polish Group B: Body-verified `trace_check.py` (38/38) + dedicated Alg 5/6/12/16/17/18 tests** | `6b51b60` | **PASS** | [TRACEABILITY.md](TRACEABILITY.md), [polish_b_gates.txt](evidence/polish_b_gates.txt) |
| **Polish Group C: `FALCON_ERR_SIZE` propagation, ASan scratch sweep, `sign.c` narrowing guard (`100.00%`)** | `8fbed55` | **PASS** | [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md), [polish_c_gates.txt](evidence/polish_c_gates.txt) |
| **Polish Group D: CI `clang-x86-64`, `arm64`, `libfuzzer` (`tools/fuzz_libfuzzer.c`), `cppcheck` & `clang-tidy`** | `92da403` | **PASS** | [.github/workflows/ci.yml](../.github/workflows/ci.yml), [polish_d_gates.txt](evidence/polish_d_gates.txt) |
| **Polish Group E: Branchless `trim_i8_encode`, fixed-address `dudect`, final clean-clone (`8ddc88d`)** | `8ddc88d` + HEAD | **PASS** | [polish_e_encode_fix_gates.txt](evidence/polish_e_encode_fix_gates.txt), [polish_e_sk_encode_spike.txt](evidence/dudect/polish_e_sk_encode_spike.txt), [polish_e_sk_encode_bss_alias.txt](evidence/dudect/polish_e_sk_encode_bss_alias.txt), [clean_clone/](evidence/clean_clone/) |

## Key Verified Metrics (Final Clean Clone of `8ddc88d`)

- **`make test`, `make test-long`, `make san`, `make san-long`, `make test-params`:** all **PASS** ([01_test.txt](evidence/clean_clone/01_test.txt) .. [05_test_params.txt](evidence/clean_clone/05_test_params.txt)); Valgrind memcheck **0 errors, 0 bytes leaked** across all 9 fast test binaries ([stage_a_valgrind.txt](evidence/stage_a_valgrind.txt)).
- **`make interop`:**
  - `falcon512-KAT.rsp`: **100/100 verified**, `nonce_exact = 100/100`, **`sm_byte_exact = 100/100`**
  - `falcon1024-KAT.rsp`: **100/100 verified**, `nonce_exact = 100/100`, **`sm_byte_exact = 100/100`**
  - Bidirectional interop with `refs/falcon-impl`: **400/400** KAT-key signatures verified (1-bit tamper rejected) + cross-keygen interop at 512 and 1024 ([06_interop.txt](evidence/clean_clone/06_interop.txt)).
- **`make audit` (full, [07_audit_full.txt](evidence/clean_clone/07_audit_full.txt)):**
  - `[1/6]` Forbidden tokens: **PASS**
  - `[2/6]` Skipped/disabled tests: **PASS**
  - `[3/6]` Undefined symbol & declared-function check: **PASS (`130/130` defined)**
  - `[4/6]` Strict caller check (`AUDIT_STRICT_CALLERS=1`): **PASS (0 pending callers, 7 justified hooks)**
  - `[5/6]` `gcov` line coverage: **`2380/2389 (99.62%)`** — **11/14 files at `100.00%`** (including `codec.c` and `sign.c`), zero 0% functions
  - `[6/6]` Spec traceability (`tools/trace_check.py`, body/wrapper verified): **PASS (`38/38` spec items)**
- **Reproducibility matrix:** `gcc 16.2.0` `-O0`, `-O1`, `-O2`, `-O3` all produce **200/200 byte-exact KAT `sm`** ([stage_a_repro_matrix.txt](evidence/stage_a_repro_matrix.txt)).
- **`make diff-verify`:** **200,000/200,000** agree (Falcon-512) and **200,000/200,000** agree (Falcon-1024), **0 disagreements** vs `refs/falcon-impl` ([stage_d_diff_verify.txt](evidence/stage_d_diff_verify.txt)).
- **`make fuzz`:** **80,000,000 total executions** (`10,000,000 × 8` targets under ASan+UBSan, seeded non-coverage-guided mutational fuzzer), **0 crashes, 0 property failures** ([stage_d_fuzz_10m.txt](evidence/stage_d_fuzz_10m.txt)).
- **`make dudect` (pinned to core 0, `N = 1,000,000 × 3`, [09_dudect.txt](evidence/clean_clone/09_dudect.txt)):**
  - During Polish Group E clean-clone runs, `sk_encode_512_success` transiently exceeded `4.5`: first `5.864 / 6.896` ([polish_e_sk_encode_spike.txt](evidence/dudect/polish_e_sk_encode_spike.txt), which prompted making `trim_i8_encode`'s range check branchless in `8ddc88d`), then `4.533 / 14.866 / 8.772` ([polish_e_sk_encode_bss_alias.txt](evidence/dudect/polish_e_sk_encode_bss_alias.txt)). Diagnostics proved the remaining signal was a `.bss` cache-set/aliasing offset between `f_pool[0]` and `f_pool[1]` (at a single fixed buffer address: `diff = -0.21..+0.32` cycles out of `4,920`). With single fixed-address input buffers in `tests/dudect.c`, **all strict targets PASS**:
    - `pos_ctrl_leaky_cmp`: `110,089–166,297` [PASS]
    - `neg_ctrl_bs_rand_vs_rand`: `0.391–0.940` [PASS]
    - `base_sampler_zero_vs_rand`: `0.508–1.455` [PASS]
    - `base_sampler_ones_vs_rand`: `0.463–2.227` [PASS]
    - `approx_exp_fixed_vs_rand`: `0.606–0.983` [PASS]
    - `sk_encode_512_success`: `0.919–1.918` [PASS]
    - `sk_decode_512_success`: `1.339–2.008` [PASS]
    - `sampler_z_info`: `0.962–1.269` [INFO]
- **CT assembly check (`tools/check_ct_asm.sh`, x86-64 `gcc 16.2.0`):** `falcon_base_sampler_core` zero conditional jumps at `-O2`/`-O3`; `falcon_approx_exp` zero conditional jumps at `-O0`/`-O2`/`-O3` ([stage_b_opt3_ct_asm.txt](evidence/stage_b_opt3_ct_asm.txt)).

## Unresolved Issues, Unavailable Tools & Honest Deviations

1. **Unavailable optional tools locally:** `clang`, `clang-tidy`, `cppcheck`, `libFuzzer`, `AFL++`, and ARM64 hardware are not installed on this host. CI jobs (`clang-x86-64`, `arm64`, `libfuzzer`, `static-analysis`) are configured in [.github/workflows/ci.yml](../.github/workflows/ci.yml) and will run upon push.
2. **Byte-exact keygen:** Out of scope (`refs/falcon-impl/keygen.c` uses `gauss_1024_12289[]` CDF table rather than spec eq. (3.29)).
3. **Keygen scratch & speed vs reference:** Caller scratch macro `FALCON_KEYGEN_TMP_SIZE(logn)` is **`1,048,576 B`** (512, **66.0×** `FALCON_TMPSIZE_KEYGEN(9) = 15,879 B`; measured HWM `451,620 B` = **28.4×**) and **`1,572,864 B`** (1024, **49.5×** `FALCON_TMPSIZE_KEYGEN(10) = 31,751 B`; measured HWM `791,916 B` = **24.9×**). (`falcon-sign.info` lists `14,336 B` / `28,672 B` excluding `(3 << logn) + 7`.) Median keygen time is `97.6 ms` (512, `18.2×` ref) and `170.3 ms` (1024, `10.7×` ref). See [BENCHMARKS.md](BENCHMARKS.md).
4. **Remaining 9 uncovered defensive/symmetry lines (out of 2,389):** Justified line-by-line in [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md) (`bigint.c` 1, `falcon.c` 2, `keygen.c` 6).
5. **Spec discrepancies observed:** 10 documented items in [DESIGN.md](DESIGN.md).
6. **Non-constant-time components:** `HashToPoint`, `BerExp`, `SamplerZ`, `keygen`, `verify`, public decoders, and hardware FP latency are explicitly documented as **not** constant-time in [SECURITY.md](SECURITY.md) and [DESIGN.md](DESIGN.md).
7. **Uncompressed `cc=10` signatures:** Decode-only in the public API (`falcon_verify`); `falcon_sign` always emits compressed `cc=01` signatures.

## CI Coverage (`.github/workflows/ci.yml`)

Configured jobs: `build-test-audit` (`test`, `test-long`, `san`, `interop`, `audit-fast`), `test-params` (`logn=3..8`), `fuzz-short` (`make fuzz-fast`), `clang-x86-64`, `arm64` (`ubuntu-24.04-arm`), `libfuzzer` (targets `0..7`), and `static-analysis` (`cppcheck`, `clang-tidy`).

## Reproduction Commands

```bash
./tools/fetch_refs.sh
make test && make test-long && make san && make san-long
make test-params && make interop && make audit
make bench && make dudect && make diff-verify && make fuzz
./tools/check_ct_asm.sh
```
