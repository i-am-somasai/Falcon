# Evidence Manifest

Every release claim maps directly to a raw log file beginning with `git rev-parse HEAD`, `git status --porcelain`, compiler version, CPU model, governor, and timestamp.

Verified clean-clone source commit: **`0e850e18002120420cfe0713d8ed572ce7b9c57f`** (`status:` empty on all 17 clean-clone logs; compiler: `gcc (GCC) 16.2.0`; CPU: `AMD Ryzen 5 5500U with Radeon Graphics`). Library code in `src/` and `include/` matches `0e850e1` except commit `8ba4105`, which changed 3 files in `src/` (`aes256_ctr_drbg.c`, `falcon.c`, `keygen.c`: cppcheck cleanups; `make test`, `make san`, `make test-long` and `make interop` pass on it). `git diff --stat 0e850e1..HEAD -- src include`: `3 files changed, 11 insertions(+), 6 deletions(-)`.

| Claim | Raw Log File | Commit | Result |
|---|---|---|---|
| Official references fetched & SHA-256 verified | [clean_clone/00_fetch_refs.txt](evidence/clean_clone/00_fetch_refs.txt) | `0e850e1` | **PASS** |
| Fast unit test suite (`make test`, 9 suites) | [clean_clone/01_test.txt](evidence/clean_clone/01_test.txt) | `0e850e1` | **PASS** |
| Extended keygen suite (`make test-long`) | [clean_clone/02_test_long.txt](evidence/clean_clone/02_test_long.txt) | `0e850e1` | **PASS** |
| ASan + UBSan fast suite (`make san`) | [clean_clone/03_san.txt](evidence/clean_clone/03_san.txt) | `0e850e1` | **PASS** |
| ASan + UBSan long suite (`make san-long`) | [clean_clone/04_san_long.txt](evidence/clean_clone/04_san_long.txt) | `0e850e1` | **PASS** |
| Reduced-degree API (`logn=3..8`, `-DFALCON_TEST_PARAMS`) | [clean_clone/05_test_params.txt](evidence/clean_clone/05_test_params.txt) | `0e850e1` | **PASS** |
| Round-3 KATs (200/200 byte-exact `sm`) & bidir ref interop (400/400 + cross-keygen) | [clean_clone/06_interop.txt](evidence/clean_clone/06_interop.txt) | `0e850e1` | **PASS** |
| Full audit (`130/130` defined, strict callers, `2381/2389 = 99.67%`, 12/14 at 100%, 38/38 trace) | [clean_clone/07_audit_full.txt](evidence/clean_clone/07_audit_full.txt) | `0e850e1` | **PASS** |
| Re-run full audit after `8ba4105` (`130/130` defined, strict callers, `2383/2391 = 99.67%`, `falcon.c` 226/228, 12/14 at 100%, 38/38 trace) | [audit_8ba4105.txt](evidence/audit_8ba4105.txt) | `8ba4105` | **PASS** |
| Same-machine benchmarks vs `refs/falcon-impl` (`make bench`) | [clean_clone/08_bench.txt](evidence/clean_clone/08_bench.txt) | `0e850e1` | **PASS** |
| Constant-time `dudect` (core 0, `N = 1,000,000 × 3`, strict `|t| < 4.5`) | [clean_clone/09_dudect.txt](evidence/clean_clone/09_dudect.txt) | `0e850e1` | **PASS** |
| Reproducibility matrix (`gcc -O0/-O1/-O2/-O3`, 200/200 byte-exact `sm`) | [clean_clone/10_repro_matrix.txt](evidence/clean_clone/10_repro_matrix.txt) | `0e850e1` | **PASS** |
| Valgrind memcheck (9 fast test suites, 0 errors / 0 leaks) | [clean_clone/11_valgrind.txt](evidence/clean_clone/11_valgrind.txt) | `0e850e1` | **PASS** |
| Differential verifier vs `refs/falcon-impl` (`200k × 2`, 0 disagree) | [clean_clone/12_diff_verify.txt](evidence/clean_clone/12_diff_verify.txt) | `0e850e1` | **PASS** |
| ASan+UBSan mutational fuzzing (`10M × 8 = 80M` execs, 0 crashes/failures) | [clean_clone/13_fuzz_full.txt](evidence/clean_clone/13_fuzz_full.txt) | `0e850e1` | **PASS** |
| Strict warning build (`-Wconversion -Wshadow -Wcast-align -Wstrict-prototypes -Wmissing-prototypes -Wundef -Werror`) | [clean_clone/14_strict_warnings.txt](evidence/clean_clone/14_strict_warnings.txt) | `0e850e1` | **PASS (0 warnings)** |
| `gcc -fanalyzer -Werror` across all `src/*.c` | [clean_clone/15_fanalyzer.txt](evidence/clean_clone/15_fanalyzer.txt) | `0e850e1` | **PASS (0 findings)** |
| x86-64 CT disassembly check (`tools/check_ct_asm.sh`) | [clean_clone/16_ct_asm.txt](evidence/clean_clone/16_ct_asm.txt) | `0e850e1` | **PASS** |
| `dudect` sensitivity: reintroduced branchy `trim_i8_decode` flagged | [dudect/sensitivity_branchy_decode.txt](evidence/dudect/sensitivity_branchy_decode.txt) | `fae18c4` (temp mutation, reverted) | **FLAGGED (`109.7–126.1`)** |
| `dudect` sensitivity: reintroduced early-exit `trim_i8_encode` flagged | [dudect/sensitivity_early_exit_encode.txt](evidence/dudect/sensitivity_early_exit_encode.txt) | `fae18c4` (temp mutation, reverted) | **FLAGGED (`392k–433k`)** |
| Historical: `sk_encode` transient spike (motivated branchless `trim_i8_encode`) | [dudect/polish_e_sk_encode_spike.txt](evidence/dudect/polish_e_sk_encode_spike.txt) | `92da403` | Historical (`5.86 / 6.90`) |
| Historical: `.bss` cache-set aliasing spike (motivated fixed-address buffer) | [dudect/polish_e_sk_encode_bss_alias.txt](evidence/dudect/polish_e_sk_encode_bss_alias.txt) | `8ddc88d` | Historical (`4.53–14.87`) |
| Historical: initial `trim_i8_decode` leak caught in Stage C | [dudect/stage_c_dudect.txt](evidence/dudect/stage_c_dudect.txt) | `5cfb08b` | Historical (`143.3–206.9`) |

## Final Documentation & Repository Polish Verification

Docs/tooling commit **`46cbe3f82e0c74f23a84c171b47c81a57241b9a5`** (at `46cbe3f`, `src/` and `include/` matched `0e850e18002120420cfe0713d8ed572ce7b9c57f`; subsequent commit `8ba4105` changed 3 files in `src/`: `aes256_ctr_drbg.c`, `falcon.c`, `keygen.c` — cppcheck cleanups; `make test`, `make san`, `make test-long` and `make interop` pass on it; `git diff --stat 0e850e1..HEAD -- src include`: `3 files changed, 11 insertions(+), 6 deletions(-)`).

- Local full `make audit` on `46cbe3f`: **PASS** (`5m31s`; `130/130` defined, strict callers PASS, `2381/2389 = 99.67%`, `12/14` files at `100.00%`, `38/38` traceability).
- Fresh clean clone (`git clone --local --no-hardlinks --branch final-polish`, `gcc (GCC) 16.2.0`, `status:` empty) on `46cbe3f`:
  - `tools/fetch_refs.sh`: **PASS** (SHA-256 verified all downloads; `falcon.py` commit `5145a818c9512b4a443507d3375e75dae3076af6` verified)
  - `make test`: **PASS** (`28s`, all 9 unit test suites passed)
  - `make interop`: **PASS** (`11s`, `200/200` byte-exact KAT `sm`, `400/400` bidirectional ref interop, `4/4` cross-keygen)
  - `make audit-fast`: **PASS** (`30s`, `130/130` defined, `2381/2389 = 99.67%`, `38/38` traceability)
  - `make docs-check`: **PASS** (`0s`, `24` markdown files verified)
  - `make example`: **PASS** (`2s`, `sig_len=666 bytes`, tampered signature rejected `rc=-4`)
