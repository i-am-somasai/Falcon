# Falcon C99 — Final Verification Report

Date: 2026-12-21
Final clean-clone source commit: **`0e850e18002120420cfe0713d8ed572ce7b9c57f`** (`status:` empty on all 17 clean-clone logs; `src/` and `include/` match `0e850e1` except commit `8ba4105`, which changed 3 files in `src/`: `aes256_ctr_drbg.c`, `falcon.c`, `keygen.c` — cppcheck cleanups).
Compiler: `gcc (GCC) 16.2.0` (`-std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off`)
CPU: `AMD Ryzen 5 5500U with Radeon Graphics` (governor: `performance`)
Full manifest: **[EVIDENCE_MANIFEST.md](EVIDENCE_MANIFEST.md)**

> **Disclaimer:** Educational, from-specification C99 implementation of **Falcon v1.2 (Round 3)** (`falcon.pdf`, 2020-10-01), built with AI assistance and human review. It is **NOT FN-DSA / FIPS 206 compliant** and has **not** been audited for production use.

## Stage-by-Stage & Polish Pass Results

| Stage / Group | Commit | Status | Evidence |
|---|---|---|---|
| Phases 1–9 (core modules, tests, codecs, API, KATs, interop) | `061d096`..`74d06e4` | **PASS** | [PROGRESS.md](PROGRESS.md) |
| **A: Cleanup, static hygiene, repro matrix, CT asm, Valgrind** | `c721a88` | **PASS** | Re-verified in [clean_clone/](evidence/clean_clone/) (`10`–`11`, `14`–`16`) |
| **B: Benchmarks & bounded opts (Opt 1 `bi_mul`, Opt 2 `prng`, Opt 3 `approx_exp`)** | `781f9d4`, `5aced02`, `5cfb08b` | **PASS** | [BENCHMARKS.md](BENCHMARKS.md), [08_bench.txt](evidence/clean_clone/08_bench.txt) |
| **C: Constant-time measurement (`dudect`, fixed `trim_i8_decode` leak)** | `5a309f1` | **PASS** | [stage_c_dudect.txt](evidence/dudect/stage_c_dudect.txt), [09_dudect.txt](evidence/clean_clone/09_dudect.txt) |
| **D: Fuzzing (`80M` execs ASan+UBSan) & differential verify (`400k` vs ref)** | `f8be0c5` | **PASS** | [FUZZING.md](FUZZING.md), [12_diff_verify.txt](evidence/clean_clone/12_diff_verify.txt), [13_fuzz_full.txt](evidence/clean_clone/13_fuzz_full.txt) |
| **E: Documentation (`README.md`, `SECURITY.md`, `TRACEABILITY.md`)** | `322565b` | **PASS** | [TRACEABILITY.md](TRACEABILITY.md), [SECURITY.md](SECURITY.md) |
| **Polish Group A: FN-DSA wording, unified `FALCON_KEYGEN_TMP_SIZE`, ref scratch ratios, licenses** | `89e82fa` | **PASS** | [polish_a_gates.txt](evidence/polish_a_gates.txt) |
| **Polish Group B: Body-verified `trace_check.py` (38/38) + dedicated Alg 5/6/12/16/17/18 tests** | `6b51b60` | **PASS** | [TRACEABILITY.md](TRACEABILITY.md), [polish_b_gates.txt](evidence/polish_b_gates.txt) |
| **Polish Group C: `FALCON_ERR_SIZE` propagation, ASan scratch sweep, `sign.c` narrowing guard** | `8fbed55` | **PASS** | [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md), [polish_c_gates.txt](evidence/polish_c_gates.txt) |
| **Polish Group D: CI `clang-x86-64`, `arm64`, `libfuzzer` (`tools/fuzz_libfuzzer.c`), `cppcheck` & `clang-tidy`** | `92da403` | **PASS (`e5c9189`, run #13)** | [.github/workflows/ci.yml](../.github/workflows/ci.yml), [polish_d_gates.txt](evidence/polish_d_gates.txt), [Actions #51268136471](https://github.com/i-am-somasai/Falcon/actions/runs/51268136471) |
| **Polish Group E: Branchless `trim_i8_encode` & fixed-address `dudect` buffers** | `8ddc88d`, `fae18c4` | **PASS** | [polish_e_sk_encode_spike.txt](evidence/dudect/polish_e_sk_encode_spike.txt), [polish_e_sk_encode_bss_alias.txt](evidence/dudect/polish_e_sk_encode_bss_alias.txt) |
| **Release Fix Pass: `CC` default, x86-64 `dudect` guard, sensitivity logs, `logn=3..6` sweep, `bigint.c` 100%, full 17-log clean clone** | `0e850e1` | **PASS** | [EVIDENCE_MANIFEST.md](EVIDENCE_MANIFEST.md), [clean_clone/](evidence/clean_clone/) (`00`..`16`) |

## Key Verified Metrics (Clean Clone of `0e850e1`)

- **Tests & memory safety:**
  - `make test`, `make test-long`, `make san`, `make san-long`, `make test-params`: **PASS** ([01_test.txt](evidence/clean_clone/01_test.txt) .. [05_test_params.txt](evidence/clean_clone/05_test_params.txt)).
  - Valgrind memcheck (9 fast test binaries): **0 errors, 0 bytes leaked** ([11_valgrind.txt](evidence/clean_clone/11_valgrind.txt)).
  - Strict warning build (`-Wconversion -Wshadow -Wcast-align -Wstrict-prototypes -Wmissing-prototypes -Wundef -Werror`): **0 warnings** ([14_strict_warnings.txt](evidence/clean_clone/14_strict_warnings.txt)).
  - `gcc -fanalyzer -Werror`: **0 findings** ([15_fanalyzer.txt](evidence/clean_clone/15_fanalyzer.txt)).
- **KATs, interop & reproducibility:**
  - `make interop`: **100/100** Falcon-512 + **100/100** Falcon-1024 byte-exact KAT `sm`, **400/400** bidirectional ref interop (tamper rejected), cross-keygen interop at 512 and 1024 ([06_interop.txt](evidence/clean_clone/06_interop.txt)).
  - Reproducibility matrix (`gcc 16.2.0` `-O0`, `-O1`, `-O2`, `-O3`): **200/200 byte-exact KAT `sm`** at every level ([10_repro_matrix.txt](evidence/clean_clone/10_repro_matrix.txt)).
- **Full audit (`make audit`, [07_audit_full.txt](evidence/clean_clone/07_audit_full.txt)):**
  - `[1/6]` Forbidden tokens: **PASS**
  - `[2/6]` Skipped/disabled tests: **PASS**
  - `[3/6]` Undefined symbol & declared-function check: **PASS (`130/130` defined)**
  - `[4/6]` Strict caller check (`AUDIT_STRICT_CALLERS=1`): **PASS (0 pending callers, 7 justified hooks)**
  - `[5/6]` `gcov` line coverage: **`2381/2389 (99.67%)`** — **12/14 files at `100.00%`**, **only 8 defensive lines across 2 files (`falcon.c` 2, `keygen.c` 6)**, zero 0% functions (re-run on `8ba4105`: **`2383/2391 (99.67%)`**, `falcon.c` `226/228` lines, `130/130` defined, `38/38` trace; see [audit_8ba4105.txt](evidence/audit_8ba4105.txt))
  - `[6/6]` Body/wrapper-verified spec traceability (`tools/trace_check.py`): **PASS (`38/38` spec items)**
- **Fuzzing & differential verification:**
  - `make diff-verify`: **200,000/200,000** agree (512) and **200,000/200,000** agree (1024), **0 disagreements** vs `refs/falcon-impl` ([12_diff_verify.txt](evidence/clean_clone/12_diff_verify.txt)).
  - `make fuzz`: **80,000,000 total executions** (`10,000,000 × 8` targets under ASan+UBSan, seeded non-coverage-guided mutational fuzzer), **0 crashes, 0 property failures** ([13_fuzz_full.txt](evidence/clean_clone/13_fuzz_full.txt)).
- **Constant-time (`dudect` & CT asm):**
  - `make dudect` (pinned to core 0, `N = 1,000,000 × 3`, [09_dudect.txt](evidence/clean_clone/09_dudect.txt)):
    - `pos_ctrl_leaky_cmp`: `107,676–164,157` [PASS]
    - `neg_ctrl_bs_rand_vs_rand`: `0.987–1.845` [PASS]
    - `base_sampler_zero_vs_rand`: `0.402–1.233` [PASS]
    - `base_sampler_ones_vs_rand`: `0.839–2.046` [PASS]
    - `approx_exp_fixed_vs_rand`: `0.472–0.717` [PASS]
    - `sk_encode_512_success`: `0.733–2.549` [PASS]
    - `sk_decode_512_success`: `1.375–1.842` [PASS]
    - `sampler_z_info`: `1.405–1.637` [INFO]
  - Sensitivity controls (temporary mutations, reverted cleanly):
    - Reintroduced branchy `trim_i8_decode`: `max|t| = 109.726–126.050` **[FLAGGED]** ([sensitivity_branchy_decode.txt](evidence/dudect/sensitivity_branchy_decode.txt))
    - Reintroduced early-exit `trim_i8_encode` (class 0 out-of-range at coeff 0): `max|t| = 392,004.840–432,812.643` **[FLAGGED]** ([sensitivity_early_exit_encode.txt](evidence/dudect/sensitivity_early_exit_encode.txt))
  - `tools/check_ct_asm.sh` (x86-64 `gcc 16.2.0`): `falcon_base_sampler_core` zero conditional jumps at `-O2`/`-O3`; `falcon_approx_exp` zero conditional jumps at `-O0`/`-O2`/`-O3` ([16_ct_asm.txt](evidence/clean_clone/16_ct_asm.txt)).

## Unresolved Issues, CI & Honest Limits

1. **CI jobs (not available locally):** Passed on GitHub Actions for merge commit `e5c9189` ([run #13 / `51268136471`](https://github.com/i-am-somasai/Falcon/actions/runs/51268136471)): `clang-x86-64` (`1m 29s`), `arm64` (`ubuntu-24.04-arm`, `5m 09s`), `libfuzzer` (`50s`), and `static-analysis` (`cppcheck`, `clang-tidy`, `40s`) — plus `build-test-audit` (`3m 40s`), `test-params` (`20s`), and `fuzz-short` (`28s`). None of the four extra jobs run `gcov`/`audit`.
2. **Byte-exact keygen:** Out of scope (`refs/falcon-impl/keygen.c` uses `gauss_1024_12289[]` CDF table rather than spec eq. (3.29)).
3. **Keygen scratch & speed vs reference:** Caller scratch macro `FALCON_KEYGEN_TMP_SIZE(logn)` is **`1,048,576 B`** (512, **66.0×** `FALCON_TMPSIZE_KEYGEN(9) = 15,879 B`; measured HWM `451,620 B` = **28.4×**) and **`1,572,864 B`** (1024, **49.5×** `FALCON_TMPSIZE_KEYGEN(10) = 31,751 B`; measured HWM `791,916 B` = **24.9×**). (`falcon-sign.info` lists `14,336 B` / `28,672 B` excluding `(3 << logn) + 7`.) Median keygen time is `97.6 ms` (512, `18.2×` ref) and `170.3 ms` (1024, `10.7×` ref). See [BENCHMARKS.md](BENCHMARKS.md).
4. **Remaining 8 uncovered defensive lines (out of 2,389 on `0e850e1`; 2,391 on `8ba4105`):** Justified line-by-line in [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md) (`falcon.c` 2, `keygen.c` 6).
5. **Spec discrepancies observed:** 10 documented items in [DESIGN.md](DESIGN.md).
6. **Non-constant-time components:** `HashToPoint`, `BerExp`, `SamplerZ`, `keygen`, `verify`, public decoders, and hardware FP latency are explicitly documented as **not** constant-time in [SECURITY.md](SECURITY.md) and [DESIGN.md](DESIGN.md).
7. **Uncompressed `cc=10` signatures:** Decode-only in the public API (`falcon_verify`); `falcon_sign` always emits compressed `cc=01` signatures.

## Reproduction Commands

```bash
./tools/fetch_refs.sh
make test && make test-long && make san && make san-long
make test-params && make interop && make audit
make bench && make dudect && make diff-verify && make fuzz
./tools/check_ct_asm.sh
```
