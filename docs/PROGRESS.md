# Falcon Implementation Progress

Last updated: 2026-12-21 (Release fix pass complete — verified in clean clone)

## Phase Status

| Phase | Description | Status | Audit | Notes |
|---|---|---|---|---|
| 0 | Download spec, extract text, `SPEC_NOTES.md`, `IMPLEMENTATION_PLAN.md`, `PROGRESS.md` | **DONE (approved)** | N/A (no C code yet) | Revised per Q1–Q5 & empirical `BaseSampler`/keygen checks |
| 1 | `shake256` + `prng` + `aes256_ctr_drbg` + `tools/audit.sh` | **DONE (approved + addendum)** | **PASS (100.00% cov)** | Ref C PRNG refill/tail-drop vectors added; 52/52 tests pass |
| 2 | `zq` + NTT | **DONE (approved)** | **PASS (100.00% cov)** | 40/40 tests; `falcon_mq_pow` moved into `tests/test_zq.c` |
| 3 | `fft` | **DONE (approved + addendum)** | **PASS (100.00% cov)** | 50/50 tests; Decimal-rounded twiddles; `n=16,64,512` oracle |
| 4 | `gauss` samplers (`BaseSampler`, `ApproxExp`, `BerExp`, `SamplerZ`) | **DONE (approved + addendum)** | **PASS (100.00% cov)** | 47/47 tests; 3,072/3,072 traces; CT asm check passes |
| 5a | `bigint` (base-`2^31`, binary GCD) + Stage-1 schoolbook `keygen` (`n=8..64`) | **DONE (approved + cleanup `1a1acdc`)** | **PASS (99.65% cov)** | 136/136 tests; bit-exact `to_double`; 340 exact keys (`n=8..64`) |
| 5b | RNS/NTT bigint poly mul & field norm, cross-checked vs Stage-1 oracle | **DONE (approved + addendum `3d777d7`)** | **PASS (99.27% cov)** | `logn=7..10` oracle, `sample_fg` stats, `test-long` split |
| 5c | `n=512` & `n=1024` keygen with scratch canaries & §4.4.3 stats | **DONE (approved + cleanup `ff2dabb`)** | **PASS (99.58% cov at that commit)** | 60×512 & 30×1024 exact; 40k filter breakdown; `rns.c` 100.00% |
| 6 | `ffldl` tree | **DONE (approved + addendum `5717752`)** | **PASS (99.60% cov at that commit)** | Independent schoolbook Gram oracle; `audit-fast` 22.1 s vs 427 s |
| 7 | `ffsampling` + `sign` + `verify_raw` | **DONE (approved + cleanup `14384c2`)** | **PASS (99.51% cov at that commit)** | 220/220 `falcon.py` sigs; cross-key reject; 5 unused removed |
| 8 | `verify` + `codec` + public API | **DONE (approved + cleanup `cad283b`)** | **PASS (99.16% cov at that commit, strict)** | 200/200 KATs NTRU eq; scratch align; `test-params` CI |
| 9 | KAT harness + reference interop | **DONE (approved `74d06e4`)** | **PASS (99.16% cov at that commit, strict)** | **200/200 byte-exact KAT `sm`**; 400/400 bidir + cross-keygen |
| 10 (A–D) | Cleanup, benchmarks, `dudect`, fuzzing (`80M`), diff-verify (`400k`) | **DONE (`c721a88`..`f8be0c5`)** | **PASS (99.50% cov at that commit, strict)** | Fixed `trim_i8_decode` leak; 0 crashes; 0 diff disagree |
| 11 (E–F) | Docs, `trace_check.py`, clean-clone DoD, `FINAL_REPORT.md` | **DONE (`322565b`, `c96f3a2`)** | **PASS (99.67% cov, 38/38 trace)** | Polish A–E + release fix pass verified in clean clone |

## Approved Decisions

- **Q1:** Reduced degrees (`n = 8..256`) gated by compile-time `FALCON_TEST_PARAMS` (off by default).
- **Q2:** `ffLDL` leaves store `σ / √d` per Algorithm 4; conversion isolated inside `falcon_sampler_z`.
- **Q3:** Single `falcon_base_sampler_core(uint64_t lo, uint8_t hi)` + LE PRNG wrapper `falcon_base_sampler` + BE test hook `falcon_base_sampler_from_bytes`. Empirically verified against `refs/falcon.py/samplerz.py` and Table 3.2: all 8 tested vectors (including 2-byte `BerExp` vector 9) pass 100% BE (`0x0FC5442FF043D66E91` → `z_0 = 3` BE vs `1` LE) and fail 6/8 LE.
- **Q4:** Single bigint design (fixed-cap sign-magnitude base-`2^31` `falcon_bi`, per-depth buffers, no heap). Two stages: Stage 1 schoolbook oracle (kept inside `tests/`, removed from `src/` in Phase 5b), Stage 2 RNS/NTT cross-checked against Stage 1. Spec's binary GCD for base case (`bi_divmod` dropped).
- **Q5:** `dudect` threshold `|t| < 4.5`, `≥ 1M` traces, pinned core, repeated runs, outside `make audit`. Strict on `BaseSampler`/`ApproxExp`; `SamplerZ` informational.
- **Inventory & Audit Rule 2:** Dropped `drbg_reseed`, `sign_dyn_raw`, and `bi_divmod`. `tools/test_hooks.txt` contains **7 justified entries** (`falcon_drbg_init`, `falcon_drbg_generate`, `falcon_base_sampler_from_bytes`, `falcon_ber_exp_with_fn`, `falcon_sampler_z_with_fn`, `falcon_uncomp_encode`, `falcon_sig_encode_uncomp`).
- **Keygen & Sign guards:** Added cheap integer check `‖(g, -f)‖^2 ≤ 16822` before FFT GS norm check; reject (resample) candidate `s_1`/`s_2` with `|s_i| > 2047` before narrowing to `int16_t`.
- **Phase 9 scope:** `refs/falcon-impl/keygen.c` samples `f, g` using `gauss_1024_12289[]` (27-entry 63-bit CDF table, `poly_small_mkgauss`) rather than eq. (3.29), so byte-exact keygen is out of scope. Required: verify all KAT signatures, recompute `pk` and `G` from every KAT `sk`, bidirectional interop with `refs/falcon-impl`. Byte-exact signing is best-effort.

## Spec Discrepancies & Issues Tracked

1. `ApproxExp` (Alg. 13, p. 42): typos `1 = 1..12` and `C[u]` mean `i = 1..12` and `C[i]`.
2. `BerExp` (Alg. 14, p. 43): comment says `x = 2^s · r`; actual decomposition is `x = s · ln(2) + r`.
3. `Decompress` (Alg. 18, p. 48): `Require:` / `Ensure:` headers swapped.
4. `NTRUSolve` (Alg. 6, p. 35): line 10 omits explicit `⊥` propagation from recursive call.
5. `mq_montymul` (§4.2.2, p. 56): prose writes `1/q mod 2^16`, code formula requires `-q^{-1} mod 2^16 = 12287`.
6. eq. (2.6) writes `0.262 · B`, while `parameters.py` and Table 3.3 use `0.265 · B`.
7. `BaseSampler` byte order: Table 3.2 prints 9-byte `u` big-endian; `refs/falcon-impl/sign.c` draws LE.
8. `refs/falcon-impl/keygen.c` samples `f, g` via `gauss_1024_12289[]` CDF table rather than eq. (3.29).
9. `refs/falcon-impl/rng.c:369` omits `+ p->ptr` in `prng_get_bytes` (unused by ref signer); our implementation indexes properly.

## Audit Enforcement Milestones
- `AUDIT_STRICT_CALLERS=1` **enabled and passing** at the end of **Phase 8** (129/129 declared functions defined at that commit, zero pending callers, 7 justified entries in `tools/test_hooks.txt`). Current clean-clone totals (`0e850e1`): `130/130` defined, `2381/2389 (99.67%)` line coverage.

## Next Step

All phases (0–11 / Stages A–F) are complete and verified on a clean clone (`docs/evidence/clean_clone/`). Ready for user inspection and push. See [docs/FINAL_REPORT.md](FINAL_REPORT.md).

## Polish Pass Logs (Groups A–E) & Release Fix Pass

- **Group A (`89e82fa`):** FN-DSA/FIPS 206 status wording, unified `FALCON_KEYGEN_TMP_SIZE`, exact ref `FALCON_TMPSIZE_KEYGEN` scratch figures (`15,879 B` / `31,751 B`, ratios `66.0×` / `49.5×`), seeded non-coverage-guided fuzzer & x86-64 `gcc 16.2.0` CT asm scope, Acknowledgments & Licenses in `README.md`.
- **Group B (`6b51b60`):** Body/wrapper-verified `tools/trace_check.py` (38/38 spec items) + dedicated Alg. 5/6/12/16/17/18 tests.
- **Group C (`8fbed55`):** `FALCON_ERR_SIZE` propagation in `ntrusolve_rec`/`falcon_keygen_ntrusolve`, ASan scratch sweep (`logn = 3`), extracted `falcon_sign_check_and_norm` (`sign.c` **100.00%**).
- **Group D (`92da403`):** CI jobs `clang-x86-64`, `arm64`, `libfuzzer` (`tools/fuzz_libfuzzer.c`), `static-analysis` (`cppcheck`, `clang-tidy`) — **PASS** on `e5c9189` ([run #13 / `51268136471`](https://github.com/i-am-somasai/Falcon/actions/runs/51268136471); all 7 jobs green).
- **Group E (`8ddc88d`, `fae18c4`):** Branchless `trim_i8_encode` range check; fixed-address `tests/dudect.c` buffers eliminating `.bss` cache-set aliasing (`sk_encode_512_success`: `0.919–1.918`).
- **Release Fix Pass:** `Makefile` `ifeq ($(origin CC),default)`, x86-64 guard in `tests/dudect.c`, `Table 3.2` mapped to 16-vector `test_samplerz_table32`, `Complete G` mapped to `test_aux_complete_G_and_pk_only`, `logn = 3..6` scratch sweep + `bz++` test (`bigint.c` **100.00%**, overall **`2381/2389 = 99.67%`**, **12/14 files at 100.00%**), `dudect` sensitivity tests (reintroduced branchy `trim_i8_decode` & early-exit `trim_i8_encode`, logged, reverted), full clean-clone re-run of ALL targets with provenance headers + `docs/EVIDENCE_MANIFEST.md`.

## Stage A–F Logs

- **Stage A (`c721a88`):** Removed unreachable `acc_len > 0` blocks & redundant length guards in `src/codec.c` (`100.00%`); 0 warnings under extra strict flags; 0 `gcc -fanalyzer` findings; Valgrind 0 errors/0 leaks across all 9 fast test suites; `gcc -O0/-O1/-O2/-O3` reproducibility matrix all 200/200 byte-exact KAT `sm`; `tools/check_ct_asm.sh` PASS.
- **Stage B (`781f9d4`, `5aced02`, `5cfb08b`):** Benchmarked vs `refs/falcon-impl` (`tests/bench.c` vs `tools/ref_bench.c`). Applied Opt 1 (`falcon_bi_mul` zero-limb skip), Opt 2 (scalar-register ChaCha20 refill), Opt 3 (unrolled `falcon_approx_exp` — zero jumps at `-O0`/`-O2`/`-O3`). Documented in `docs/BENCHMARKS.md`.
- **Stage C (`5a309f1`):** `tests/dudect.c` caught a secret-sign-dependent branch in `trim_i8_decode` (`max|t| = 143.3–206.9`). Fixed branchlessly; re-run passed all strict targets (`max|t| ≤ 2.491`). Full `make audit` PASS.
- **Stage D (`f8be0c5`):** `make fuzz` (seeded, non-coverage-guided mutational fuzzer under ASan+UBSan): `80,000,000` execs (`10M × 8` targets), 0 crashes/failures. `make diff-verify`: `400,000/400,000` exact verdicts (`0` disagreements) vs `refs/falcon-impl`. Added `interop` and `fuzz-short` CI jobs.
- **Stage E (`322565b`):** Updated `README.md`, added `docs/SECURITY.md` and `tools/trace_check.py` → `docs/TRACEABILITY.md` (`38/38`, wired into `tools/audit.sh` as `[6/6]`). Full `make audit` PASS.
- **Stage F (`c96f3a2`):** Clean-clone verification of `322565b` passed all 10 targets (`docs/evidence/clean_clone/`); wrote `docs/FINAL_REPORT.md`.

## Phase 9 Log
- Added standalone reference interop binary `tools/ref_tool.c` (linked ONLY against `refs/falcon-impl/Falcon-impl-20211101`) and our driver `tools/kat_interop.c` (linked ONLY against `src/`), orchestrated via `tools/run_interop.sh` and `make interop`.
- **Full Round-3 KAT check & byte-exact signing (`nist.c` draw order: discard 48 B keygen seed, draw 40 B nonce, draw 48 B sign seed → SHAKE256 → PRNG):**
  - `falcon512-KAT.rsp`: **100/100 verified**, `nonce_exact = 100/100`, `sm_valid = 100/100`, **`sm_byte_exact = 100/100`**.
  - `falcon1024-KAT.rsp`: **100/100 verified**, `nonce_exact = 100/100`, `sm_valid = 100/100`, **`sm_byte_exact = 100/100`**.
- **Bidirectional KAT-key interop (tamper rejected on every signature):**
  - Ours signs → ref verifies: **100/100** (Falcon-512) + **100/100** (Falcon-1024).
  - Ref signs → ours verifies: **100/100** (Falcon-512) + **100/100** (Falcon-1024).
- **Cross-keygen interop:** `our keygen → ref sign → both verify` and `ref keygen → our sign → both verify` both pass at **Falcon-512** and **Falcon-1024**.
- Byte-exact keygen remains out of scope per approved Q/Phase-9 decision (`refs/falcon-impl/keygen.c` uses `gauss_1024_12289[]` CDF table).

## Phase 8 Cleanup Log (`cad283b`)
- Verified `14384c2` items (5 helpers removed, `falcon_memzero` merged, `falcon_verify_raw` in `src/verify.c`, cross-key rejection, 220/220 `falcon.py` sigs, signing times in `docs/DESIGN.md`).
- Verified exact `f*G - g*F = q` and coefficient ranges on all 200/200 KAT secret keys (`test_codec_api`: 139/139).
- Documented 8-byte `scratch` alignment and decode-only `cc=10` format in `include/falcon.h`; all 8 `src/falcon.c` entry points reject offsets `1..7` with `FALCON_ERR_BADARG` under UBSan.
- Added `tests/params_api_test.c` (`logn=3..8`, `-DFALCON_TEST_PARAMS`, 72/72 `-O2` + ASan/UBSan) wired to `make test-params` and a separate CI job in `.github/workflows/ci.yml`.
- Defaulted `AUDIT_STRICT_CALLERS` to `1` in `tools/audit.sh` (`make audit-fast`: 2363/2383 = 99.16% at that commit).

## Phase 8 Log
- Implemented `src/codec.c`: public key (`0x00+logn`, 14-bit BE `h_i < q`, `897/1793 B`), secret key (`0x50+logn`, trimmed `f,g` + 8-bit `F`, forbids `-2^(b-1)` and `-128`, recomputes `G` and checks `f` invertible, `1281/2305 B`), Alg. 17/18 compressed signatures (`0x30+logn`, `666/1280 B`), optional `cc=10` uncompressed 12-bit signed signatures (`0x50+logn`, forbids `-2048`, `809/1577 B`), and NIST signed-message framing (`esig_len` BE + 40 B nonce + `msg` + `0x20+logn` + minimal Golomb-Rice `s2`).
- Implemented `src/falcon.c` & updated `include/falcon.h`: `falcon_get_params` (`FALCON_TEST_PARAMS` off by default; verified clean build with `-DFALCON_TEST_PARAMS`), `falcon_keygen`, `falcon_pk_from_sk`, `falcon_expand_sk`, `falcon_sign`, `falcon_sign_expanded_api`, `falcon_verify`, `falcon_nist_sign`, `falcon_nist_open` (zero heap allocation, caller-provided scratch buffers, `falcon_memzero` on secret buffers).
- Updated `tools/test_hooks.txt` (7 entries total, each with one-line justification; added `falcon_uncomp_encode` and `falcon_sig_encode_uncomp`).
- Wrote `tests/test_codec_api.c` (138/138 passed): size/param checks, pk/sk/comp/uncomp/NIST round-trips, named malformed-input suite (wrong header, wrong logn, truncation, trailing bytes, nonzero padding byte, true partial-byte padding bit, negative zero, unary run past end, `|s_i| > 2047`, uncompressed `-2048`, `h_i >= q`, forbidden sk minima `-32` in `f`/`g` and `-128` in `F`, non-invertible `f`, bad `esig_len`/header/body, NULL/bad-header/tiny-scratch API errors), end-to-end public API at 512/1024, and full Round-3 KAT verification (**100/100** `falcon512-KAT.rsp` + **100/100** `falcon1024-KAT.rsp` — pk recomputed from sk, G recomputed, sm opened, 1-bit tamper rejected).
- `make test` & `make san` (ASan+UBSan): **2,706/2,706 passed (at that commit)**.
- `AUDIT_STRICT_CALLERS=1 make audit-fast`: **PASS** — **2356/2376 (99.16% at that commit)** (`codec.c` 97.14%, `falcon.c` 99.09%, 10/14 files at 100.00%, zero 0% functions), 129/129 defined (at that commit), 0 forbidden tokens, 0 skipped tests, 0 pending callers.

## Phase 7 Log
- Added `tools/gen_sign_oracle.py` generating `tests/sign_oracle_vectors.h` (`HashToPoint` for `n=8,16,64,512,1024`; `ffSampling` exact `z0,z1` at `n=8,16,64` driven by identical SHAKE256→ChaCha20 byte stream) and `tools/verify_with_falcon_py.py`.
- Added `falcon_secure_wipe` (`volatile uint8_t *`) in `src/falcon_internal.h`.
- Implemented `src/sign.c`: `falcon_hash_to_point`, `falcon_ffsampling`, `falcon_sig_compress_bytes`, `falcon_sign_expanded`, `falcon_sign_dyn`, `falcon_verify_raw` (zero heap, `|s_i| > 2047` narrowing guard, overflow-safe `uint64_t` norm check, Alg. 17 Golomb-Rice length resample).
- `tests/test_sign.c`: **2,082/2,082 passed** — exact `HashToPoint` & `ffSampling` vs `falcon.py`, valid/tampered sign/verify across `n=8..1024`, distinct nonces on repeat sign, resample triggers (`norm_resamples=2`, `comp_resamples=23`), 1,000-sig Falcon-512 stats (`mean ||s||^2 = 28,131,765` vs `28,127,873`; `std(s2) = 165.7599` vs `165.7366`).
- Independent `falcon.py` verification: **5/5** C signatures (`n=8, 16, 64, 512, 1024`) verified including `encoding.compress` fit.
- `make test` & `make san`: **2,558/2,558 passed (at that commit)**.
- `make audit-fast`: **PASS** — **1872/1881 (99.52%)** (`sign.c` 98.67%, 9/11 files at 100.00%), 112/112 defined, 11 pending callers (6 Phase 8 + 5 helpers to clean up before `AUDIT_STRICT_CALLERS=1`).

## Phase 6 Addendum Log (`5717752`)
- Added independent schoolbook integer Gram matrix oracle `schoolbook_gram_i8` in `tests/test_ffldl.c` (zero shared code with `ffldl_gram` / `ffldl_build` / `fft_ldl_mv`).
- Added `make audit-fast` (`AUDIT_FAST=1`, `-DFALCON_LONG_FAST` scaled long tests) for CI: **22.1 s** vs **427 s** full `make audit` (~19× faster, identical **99.60%** coverage at that commit).
- Updated `AUDIT_STRICT_CALLERS=1` milestone to end of **Phase 8**.

## Phase 6 Log
- Added `tools/gen_ffldl_oracle.py` generating `tests/ffldl_oracle_vectors.h` from `refs/falcon.py` (`fft`, `ffsampling`, `ntrugen`) at `n = 8, 16, 64` using the Gray-code layout map.
- Wrote `tests/test_ffldl.c` first: `treesize == (logn+1)*2^logn` (`logn=0..10`), Gram determinant `G00*G11 - |G01|^2 == q^2`, `falcon.py` oracle cross-checks at `n=8, 16, 64` with tolerances tightened to ~17–40× observed max error, `normalize` edge/error checks (`0`, `-1`, `NaN`), `expand_sk` non-invertible rejection and bit-exact match vs full-basis build, and real Falcon-512 / Falcon-1024 keys verifying `G = B*B^*` tree reconstruction (`recon_rel <= 7.88e-16`) and every leaf `sigma` inside `[sigma_min, sigma_max]`.
- Implemented `src/ffldl.c` (`falcon_ffldl_treesize`, `falcon_ffldl_gram`, `falcon_ffldl_build`, `falcon_ffldl_normalize`, `falcon_ffldl_expand_sk`; leaf stores `sigma / sqrt(d)` per Q2).
- `make test` & `make san`: `test_ffldl` **91/91 passed**; all fast tests pass cleanly.
- `make audit`: **PASS** — **1724/1731 (99.60% at that commit)** (9/10 files at **100.00%**, including `ffldl.c` 69/69 lines & 14/14 branches; `keygen.c` 98.04%), 106/106 declared functions defined (at that commit), 18 pending callers (down from 21), 0 forbidden tokens, 0 skipped tests.

## Phase 5 Cleanup Log (`ff2dabb`)
- Added `FALCON_REDUCE_MAX_ITERS = 512` returning `FALCON_ERR_INTERNAL` (tested with `n=2, F=2^17360, f=3`) and equal-bitlen step test (`eq_bitlen_steps`: 1 in 60 Falcon-512 keys, 3 in 30 Falcon-1024 keys).
- Added 20,000-attempt filter-only breakdown (`n=512`: **2.41%**, `n=1024`: **1.54%**) and `sample_fg` 4-SE checks at `n=512, 1024`.
- Expanded `long_keygen_5c.c` to **60 keys at `n=512`** and **30 keys at `n=1024`** with per-depth mean ± std (depth-10 `max f,g = 6275.60 ± 19.32` vs `2 * 3137.87 = 6275.74`; noted spec's `6307.52` discrepancy in `docs/DESIGN.md`).
- Removed 5 provably unreachable internal `mcap = k + 2` guards from `src/rns.c` (documented invariant); `rns.c` now **100.00%**.
- Created `docs/DESIGN.md` and updated `README.md` with keygen scratch/timing limits.
- `make audit`: **PASS** — **1655/1662 (99.58% at that commit)**.

## Phase 5c Log
- Generalized `src/keygen.c` to `logn = 0..10` with zero heap allocation: added `FALCON_KEYGEN_SCRATCH_SIZE(logn)` (`512 KiB + n * 1024`), §4.4.3 `depth_limb_cap` table (`CAPS[11]`), scratch-allocated `falcon_bi` descriptor arena and `ftmp`/`eqtmp`/`ztmp` (< 256 B stack/frame), and tightened `Reduce` break guard to `new_max > max_FG` (per 5b addendum mutation finding).
- Added `tests/long_keygen_5c.c`: 20 Falcon-512 keys (3.13% accept, HWM 451,648 / 1,048,576 B = 43.1%, mean 110.32 ms/key) and 5 Falcon-1024 keys (0.85% accept, HWM 791,860 / 1,572,864 B = 50.3%, mean 462.54 ms/key), 0 canary errors, exact `fG - gF = q`, ranges, `complete_G`, `pk_from_sk`, and §4.4.3 bit-length stats matching spec table across all depths `0..10` within ~0.5%.
- Caught & fixed a `limb_pool` overflow inside `profile_ntrusolve` in `tests/long_keygen_5c.c` (verified clean under `make san-long`).
- `make test`, `make test-long`, `make san-long`: all passed; `make audit`: **PASS** — **1653/1665 (99.28%)** (`keygen.c` 98.03%, `rns.c` 97.95%, `bigint.c` 100.00%).

## Phase 5b Addendum Log (`3d777d7`)
- Added `logn = 7..10` RNS vs schoolbook oracle cross-checks (including extreme max-pos & alternating neg values) and undersized `dst` `ERR_SIZE` tests in `tests/test_rns.c` (56/56 pass).
- Fixed `falcon_keygen_ntrugen` to propagate `FALCON_ERR_SIZE` instead of looping forever; extracted `falcon_keygen_check_fg_limit` (tested with crafted `f[0] = ±64` at `n=64`).
- Added `sample_fg` empirical std/mean test at `n=8..64` vs `sigma_fg` (fixed seeds, explicit thresholds).
- Split `make test` (fast, 14.3 s) and `make test-long` (slow keygen loops, 13.7 s, with separate restart-cause breakdown); CI runs both, `audit.sh` runs full suite for coverage (99.27%).
- Documented `falcon_rns_ntt`/`intt` stack usage (4,096 B) and `ntrusolve_rec` recursion depth (`logn + 1`, max 11).
- Mutation-tested `Reduce` break guard: `>= → <` killed (timed out >5 s); `>= → >` survived (motivated Phase 5c switch to `>`).

## Phase 5b Log
- Added `tools/gen_rns_primes.py` generating `src/rns_tables.h` (384 descending primes `p < 2^31`, `p ≡ 1 mod 2048`, `min = 2139033601`, `max = 2147473409`, with `p0i = -p^{-1} mod 2^32`, `r2 = 2^64 mod p`, `g_mont`, `ig_mont`).
- Wrote `tests/test_rns.c` first: deterministic Miller-Rabin primality re-verification of all 384 primes in C (pure `uint64_t`), Montgomery/root checks, NTT/iNTT round-trips (`logn=1..10`) and schoolbook products (`logn=1..7`), `needed_primes` overflow guard, Garner CRT signed checks (including Python 10,000-bit positive & negative vectors), and full cross-check of `bipoly_mul_mod_phi` & `bipoly_field_norm` vs Stage-1 schoolbook oracle (`logn=0..6`, random + extreme coefficients + error paths).
- Implemented `src/rns.c` (pure `uint64_t`, zero `__int128`, zero heap, dynamic prime count `bits_a + bits_b + logn + 34` over floor 30 bits/prime, Garner mixed-radix CRT centered into `(-M/2, M/2]` using scratch `x` then copying to `dst`).
- Replaced `sb_bipoly_mul_mod_phi` in `src/keygen.c` with `falcon_rns_bipoly_mul_mod_phi` and `falcon_rns_bipoly_field_norm`; removed dead schoolbook helper from `src/`.
- `make test` & `make san`: **371/371 passed** (`test_rns` 46, `test_bigint_keygen` 136, `test_fft` 50, `test_gauss` 47, `test_shake_prng_drbg` 52, `test_zq` 40).
- `make audit`: **PASS** — **1616/1631 (99.08%)** (`rns.c` 97.13%, `keygen.c` 97.52%, `bigint.c` 100.00%, all others 100.00%), 100/100 declared functions defined, 0 forbidden tokens, 0 skipped tests, 0 uncovered functions.

## Phase 5a Cleanup Log (`1a1acdc`)
- Added sticky-bit IEEE 754 round-to-nearest-even to `falcon_bi_to_double` in `src/bigint.c`; merged duplicate `new_max >= max_FG` break in `src/keygen.c`.
- Extended `tools/gen_bigint_vectors.py` / `tests/bigint_vectors.h` with 21 exact `to_double` vectors (63/64/65/86/100/1000/10000 bits, powers of 2, `2^k-1`, negatives, rounding ties) and exact Python intermediates (`N(f)`, lift `F'(x^2)g(-x)`, `Reduce`) for `n=2, 4, 8, 16`.
- Expanded `tests/test_bigint_keygen.c`: all 21 `to_double` exact, all 4 intermediate sets exact, all failure/capacity-exhaustion tests, and increased key counts (`n=8`: 200 keys / 4.96% accept; `n=16`: 100 / 5.28%; `n=32`: 30 / 4.70%; `n=64`: 10 / 4.50%).
- `make test` & `make san`: 325/325 passed; `make audit`: **PASS** — 1416/1421 (99.65%), `bigint.c` 100.00%, `keygen.c` 98.60%.

## Phase 5a Log
- Added `tools/gen_bigint_vectors.py` generating `tests/bigint_vectors.h` (Python arbitrary-precision 10,000-bit add/sub/mul, limb-boundary carries, shifts by 0/31/62/47, 1,024-bit odd coprime GCD pair).
- Wrote `tests/test_bigint_keygen.c` first: bigint arithmetic/comparison/shift/sign/zero checks vs Python vectors; binary GCD Bézout tests (`u*f - v*h = g`, including 1,024-bit pair and failure cases); `falcon_bi_to_double` (zero, negative, 10,000-bit normalized exponent); schoolbook oracle `N(f)(x^2) == f(x)*f(-x)`; keygen filters & failure paths (even resultant, `‖(g,-f)‖² > 16822`, high GS norm, non-invertible `f`, `gcd != 1`, `-128` / `n=512` `max_fg_bits` bounds, bad `fG - gF`); Stage-1 `NTRUGen` across `n=8` (15 keys), `n=16` (8), `n=32` (4), `n=64` (2) verifying exact `fG - gF = q`, `complete_G`, and `pk_from_sk`.
- Implemented `src/bigint.c` (fixed-capacity sign-magnitude base-`2^31`, zero heap, binary GCD per §4.4.3, `falcon_bi_to_double`) and `src/keygen.c` (Stage-1 schoolbook `NTRUSolve`, Babai `Reduce`, eq. (3.29) `sample_fg`, filters, `check_ntru_eq`, `compute_h`, `complete_G`, `pk_from_sk`).
- Removed `falcon_bipoly_schoolbook_*` entries from `tools/test_hooks.txt` (oracle lives in `tests/test_bigint_keygen.c`).
- Bugs caught & fixed during Phase 5a verification:
  1. `src/keygen.c` (`falcon_keygen_check_fg_range`): `-Werror=type-limits` on `F[i] >= 128` / `G[i] >= 128` for `int8_t` → simplified to `F[i] == -128 || G[i] == -128`.
  2. `src/bigint.c` (`falcon_bi_to_double`): mantissa accumulation loop could reach `got > 63` (causing `1ULL << got` UB and corrupting Babai reduction for `n >= 16`) → capped cleanly at 63 bits with `ldexp((double)mant, -got)` and normalization `res >= 1.0 → (0.5, bits+1)`. Added `#include <math.h>`.
  3. `src/bigint.c` (`bi_sub_abs`): UBSan caught signed overflow on `(int32_t)FALCON_BI_BASE` (`-2147483648`) → replaced with branchless unsigned borrow (`diff = al - bl - borrow; borrow = diff >> 31u; dst = diff & FALCON_BI_MASK`).
  4. `tests/test_bigint_keygen.c`: ASan caught `logn=9` `fg_range` test reading past 64-byte stack arrays → switched to dedicated 512-byte arrays and added `F=-128` / `G=-128` assertions.
- `make test`: `test_bigint_keygen` 108/108, `test_fft` 50/50, `test_gauss` 47/47, `test_shake_prng_drbg` 52/52, `test_zq` 40/40 (**297/297 passed**).
- `make san` (ASan + UBSan): **297/297 passed**.
- `make audit`: **PASS** — 1384/1412 lines (**98.02%**; `bigint.c` 96.12%, `keygen.c` 95.53%, all others 100.00%), 90/90 declared functions defined, 0 forbidden tokens, 0 skipped tests, 0 uncovered functions.

## Phase 4 Log
- Wrote `tests/test_gauss.c` first: Table 3.1 sums and exact `RCDT[i]` / `RCDT[i]-1` boundaries; all 16 Table 3.2 vectors; all 1,024 `test-vector-sampler-falcon512.txt` and 2,048 `test-vector-sampler-falcon1024.txt` traces (exact `z` and exact byte count); `ApproxExp` 10,005-point grid vs `exp(-x)` (`max_abs_err = 4.441e-16`, `max_rel_err = 6.274e-16`); `BerExp` edge cases (`x = 0, ccs = 1`, negative clamp, `s >= 64` saturation); deterministic fixed-seed distribution tests for `BaseSampler` (chi2 `3.767` / df=9, `N=200k`), `BerExp` (3 rates within 4σ, `N=50k` each), and `SamplerZ` (2 parameter pairs, mean/var/chi2, `N=100k` each).
- Implemented `src/gauss.c` with single constant-time `falcon_base_sampler_core(lo, hi)`, LE PRNG wrapper `falcon_base_sampler`, BE 9-byte test hook `falcon_base_sampler_from_bytes`, portable `64×64→128` `mul64_shr63` (no `__int128`), branchless `min(s, 63)`, exact IEEE `binary64` `ln(2)` and `1/ln(2)`, negative-`x` clamp, and isolated `sigma -> (1/sigma, dss, ccs)` conversion in `sampler_z_core`.
- `make test`: `test_gauss` 29/29, `test_fft` 50/50, `test_shake_prng_drbg` 52/52, `test_zq` 40/40 (171/171 passed).
- `make san` (ASan + UBSan): 171/171 passed.
- `make audit`: PASS — 735/736 lines (99.86%), 61/61 declared functions defined, 0 forbidden tokens, 0 skipped tests, 0 uncovered functions. (Single uncovered line in `gauss.c` is the defensive `if (r < 0.0) r = 0.0;` rounding guard.)
- Note: `falcon_ber_exp` is currently called only from tests because `sampler_z_core` calls `falcon_ber_exp_with_fn` directly via adapter; will revisit before Phase 7's `AUDIT_STRICT_CALLERS=1` gate (either call `falcon_ber_exp` from `falcon_sampler_z` or drop the redundant wrapper).

## Phase 3 Log
- Extended `tools/gen_tables.py` to generate `src/fft_tables.h` (1024 IEEE 754 binary64 hex-literal twiddles for `exp(i*pi*bitrev10(k)/1024)` with unit-modulus self-checks).
- Wrote `tests/test_fft.c` first with written IEEE 754 forward error analysis justifying every tolerance (`TOL_RT = 1e-10`, `TOL_ALG = 1e-9`, `TOL_DIV = 1e-9`, `TOL_ORACLE = 1e-11`) and layout converter `convert_falcon_py_n8_to_sc` (`py_idx = {0, 1, 3, 2}`).
- Implemented all 20 functions in `src/fft.c` (`falcon_fft`, `ifft`, `split`, `merge`, `add`, `sub`, `neg`, `adj`, `mul`, `mul_adj`, `mul_selfadj`, `mul_const`, `div`, `invnorm2`, `add_mul_adj_self`, `ldl_mv`, `from_i8`, `from_u16`, `round_to_i64`, `round_to_i16`).
- `make test`: `test_fft` 36/36, `test_shake_prng_drbg` 52/52, `test_zq` 40/40 passed.
- `make san` (ASan + UBSan): all 128 assertions passed.
- `make audit`: PASS — 648/648 lines (100.00%), 54/54 declared functions defined, 0 forbidden tokens, 0 skipped tests, 0 uncovered functions.
- **Finding on `falcon_mq_pow`:** no production caller exists in Falcon (`falcon_mq_inv` uses the fixed 18-multiplication addition chain for `q - 2 = 12287`). Recommend moving `falcon_mq_pow` into `tests/test_zq.c` (removing it from `src/zq.c` and `src/falcon_internal.h`) before Phase 7's `AUDIT_STRICT_CALLERS=1` gate.

## Phase 1 Addendum & Phase 2 Log
- Compiled `tools/gen_ref_prng_vectors.c` against `refs/falcon-impl/Falcon-impl-20211101/{shake.c,rng.c}` and added 8 cross-check assertions (`ptr = 502, 503, 510, 511, 512`, plus 70 interleaved `get_u64`/`get_u8` draws) to `tests/test_shake_prng_drbg.c`.
- Added one-line justifications to every entry in `tools/test_hooks.txt`.
- Created `tools/gen_tables.py` generating `src/zq_tables.h` (`q = 12289`, `g = 7`, `Q0I = 12287`, `R = 4091`, `R2 = 10952`, `GMb[1024]`, `iGMb[1024]`, `INV_N_MONT[11]`), self-verified in Python for `logn = 1..10`.
- Wrote `tests/test_zq.c` first (exhaustive `mq_inv` & `mq_center` over all 12,289 values, exhaustive `mq_pow(7, e)` over `e in [0, q-1]`, dense/edge sweep of `mq_add`/`sub`/`mul`/`montymul`, NTT/iNTT roundtrip & schoolbook negacyclic mul for `logn = 1..10`, `refs/falcon.py/ntt.py` product & quotient cross-check, non-invertible zero-in-NTT checks).
- Implemented `src/zq.c` and updated `src/falcon_internal.h`.
- `make test`: `test_shake_prng_drbg` 52/52 passed; `test_zq` 40/40 passed.
- `make san` (ASan + UBSan): `test_shake_prng_drbg` 52/52 passed; `test_zq` 40/40 passed.
- `make audit`: PASS — 428/428 lines (100.00%), 34/34 declared functions defined, 0 forbidden tokens, 0 skipped tests, 0 uncovered functions.

## Phase 1 Log
- Implemented `include/falcon.h`, `src/falcon_internal.h`, `src/shake256.c`, `src/prng.c`, `src/aes256_ctr_drbg.c`, `Makefile`, `tools/audit.sh`, `.gitignore`.
- Wrote `tests/test_shake_prng_drbg.c` first using authoritative vectors from Python `hashlib.shake_256` (FIPS 202), `refs/falcon.py/rng.py`, FIPS 197 Appendix C.3, and `refs/falcon-round3/KAT/falcon512-KAT.rsp`.
- `make test`: 44 passed, 0 failed.
- `make san` (ASan + UBSan): 44 passed, 0 failed.
- `make audit`: PASS — 279/279 lines (100.00%), 0 uncovered functions, 18/18 declared functions defined, 0 forbidden tokens, 0 skipped tests.
- Pending higher-layer `src/` callers (currently called in `tests/`): `falcon_prng_seed`, `falcon_prng_get_bytes`, `falcon_prng_get_u8`, `falcon_prng_get_u64`, `falcon_prng_wipe` (will be called by Phases 4–7).
