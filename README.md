# Falcon in Portable C99

[![CI](https://github.com/i-am-somasai/Falcon/actions/workflows/ci.yml/badge.svg)](https://github.com/i-am-somasai/Falcon/actions/workflows/ci.yml)

A complete, from-specification implementation of the [Falcon](https://falcon-sign.info/) post-quantum digital signature scheme (v1.2) in portable **C99**, using only the C standard library and `-lm` (zero heap allocation, zero external cryptographic dependencies, zero `__int128`).

> **Security Warning:** This implementation is strictly for **educational and research purposes**. It has **not** undergone an independent cryptographic audit and must **not** be used in production systems to protect real keys or data. See [docs/SECURITY.md](docs/SECURITY.md) for the exact threat model and constant-time scope.

Built with AI assistance and human review, following `falcon.pdf` (v1.2) phase by phase with tests written first.

---

## What Falcon Is

Falcon (Fast-Fourier Lattice-based Compact Signatures over NTRU) is a post-quantum signature scheme selected by NIST for standardization (to be published as FN-DSA / FIPS 206; not yet published as of December 2026).

This implementation follows **Falcon v1.2 (Round 3)** (`falcon.pdf`, 2020-10-01) and is **NOT FN-DSA / FIPS 206 compliant**.
- **NTRU lattices:** Key generation finds short integer polynomials `(f, g, F, G)` in `Z[x]/(x^n + 1)` satisfying `f*G - g*F = q = 12289`, with public key `h = g/f mod q`.
- **GPV hash-and-sign:** Signing hashes `nonce || message` to a point `c` mod `q` (`HashToPoint`) and finds a short lattice vector `(s1, s2)` with `s1 + s2*h ≡ c (mod q)`.
- **Fast Fourier sampling (`ffSampling`):** Uses an `ffLDL*` tree built from the Gram matrix `G = B*B^*` to sample `(s1, s2)` in `O(n log n)` time with tight Gaussian standard deviation `σ ≈ 166`.
- **Compact signatures:** Golomb-Rice compression (`Compress`/`Decompress`, Alg. 17/18) encodes `s2` into fixed detached sizes of **666 bytes** (Falcon-512) and **1,280 bytes** (Falcon-1024).

---

## Module Walkthrough

Every module maps directly to algorithms in `docs/SPEC_NOTES.md` (verified automatically by `tools/trace_check.py` → [docs/TRACEABILITY.md](docs/TRACEABILITY.md)):

| Module | Spec Reference | Purpose |
|---|---|---|
| `src/shake256.c` | FIPS 202 / §3.7 | Keccak-`f[1600]`, SHAKE256, non-optimizable `falcon_memzero` |
| `src/prng.c` | §3.9.3 / `rng.c` | ChaCha20 8-way interleaved sampling PRNG (`get_bytes`, `get_u8`, `get_u64`) |
| `src/aes256_ctr_drbg.c` | NIST `rng.c` | AES-256 CTR_DRBG (KAT harness only; test hook) |
| `src/zq.c`, `src/zq_tables.h` | §4.2 | `Z_q` (`q = 12289`) arithmetic, Montgomery mul, addition-chain inverse, NTT/iNTT |
| `src/fft.c`, `src/fft_tables.h` | §3.6, §3.8.3 | Half-spectrum `double` FFT/iFFT, Alg. 1/2 `splitfft`/`mergefft`, Alg. 8 `LDL*` |
| `src/gauss.c` | §3.9.3, Tables 3.1–3.2 | Alg. 12 `BaseSampler`, Alg. 13 `ApproxExp`, Alg. 14 `BerExp`, Alg. 15 `SamplerZ` |
| `src/bigint.c` | §4.4.3 | Fixed-capacity sign-magnitude base-`2^31` bigint + binary GCD |
| `src/rns.c`, `src/rns_tables.h` | §4.4.3 | 384-prime RNS/NTT polynomial multiplication & field norm (pure `uint64_t`) |
| `src/keygen.c` | Algs. 5–7, eq. (3.29) | `NTRUGen`, `NTRUSolve`, Babai `Reduce`, `complete_G`, `pk_from_sk` |
| `src/ffldl.c` | Algs. 4, 9 | Gram matrix, `ffLDL*` tree build, leaf normalization, `expand_sk` |
| `src/sign.c` | Algs. 3, 10–11 | `HashToPoint`, `ffSampling`, `sign_expanded`, `sign_dyn` |
| `src/verify.c` | Alg. 16 | NTT-based `falcon_verify_raw` |
| `src/codec.c` | Algs. 17–18, §3.11 | Public key, secret key (branchless `trim_i8_decode`), compressed/uncompressed sigs, NIST `sm` |
| `src/falcon.c`, `include/falcon.h` | Public API | Zero-heap API with 8-byte scratch alignment enforcement (`FALCON_TEST_PARAMS` optional) |

---

## Results Summary

- **Unit & sanitizer tests:** `2,743/2,743` fast test assertions pass across 9 binaries (`make test`, `make san` ASan+UBSan, `valgrind` 0 errors / 0 leaks; see [01_test.txt](docs/evidence/clean_clone/01_test.txt)); `72/72` reduced-degree tests (`make test-params`, `logn = 3..8`).

| Test Binary | Passed | Failed |
|---|---:|---:|
| `test_bigint_keygen` | `166` | `0` |
| `test_codec_api` | `148` | `0` |
| `test_ffldl` | `91` | `0` |
| `test_fft` | `50` | `0` |
| `test_gauss` | `52` | `0` |
| `test_rns` | `56` | `0` |
| `test_shake_prng_drbg` | `52` | `0` |
| `test_sign` | `2,088` | `0` |
| `test_zq` | `40` | `0` |
| **Total (`make test`)** | **`2,743`** | **`0`** |
- **Round-3 KATs (`make interop`):**
  - `falcon512-KAT.rsp`: **100/100 verified** (`pk` recomputed, `G` recomputed, exact `f*G - g*F = q` & ranges), **100/100 byte-exact `sm`**
  - `falcon1024-KAT.rsp`: **100/100 verified**, **100/100 byte-exact `sm`**
  - Bidirectional interop with `refs/falcon-impl`: **400/400** KAT-key signatures verified (1-bit tamper rejected) + cross-keygen interop at 512 and 1024.
- **Reproducibility:** `200/200` byte-exact KAT `sm` across `gcc 16.2.0` at `-O0`, `-O1`, `-O2`, `-O3`.
- **Differential verification (`make diff-verify`):** **400,000 / 400,000 exact verdicts** (`0` disagreements) vs `refs/falcon-impl`.
- **Fuzzing (`make fuzz`, ASan+UBSan):** **80,000,000 total executions** (`10,000,000` × 8 targets) using a **seeded, non-coverage-guided mutational fuzzer**, `0` crashes, `0` sanitizer errors, `0` property failures.
- **Constant-time (`tools/check_ct_asm.sh`, `make dudect`):** `falcon_base_sampler_core` & `falcon_approx_exp` have zero conditional jumps in **x86-64 disassembly with `gcc 16.2.0`** at `-O2`/`-O3`; all strict `dudect` targets (`BaseSampler`, `ApproxExp`, `sk_encode`, `sk_decode` after branchless `trim_i8_decode` fix) pass `max|t| < 4.5` (`1M × 3` runs pinned to core 0).
- **Audit (`make audit`):** `2381/2389` (**99.67%** `src/` line coverage, 12/14 files at 100.00%, zero 0% functions, zero forbidden tokens, `AUDIT_STRICT_CALLERS=1`, 38/38 body-verified spec traceability items).

### Benchmarks (AMD Ryzen 5 5500U, `gcc 16.2.0 -O2 -ffp-contract=off`)

Full methodology, baseline-to-Opt3 progression, and `falcon-sign.info` comparison are in [docs/BENCHMARKS.md](docs/BENCHMARKS.md).

| Operation | `n=512` Ours | `n=512` Ref | Ratio | `n=1024` Ours | `n=1024` Ref | Ratio |
|---|---:|---:|---:|---:|---:|---:|
| `keygen` | `97.616 ms` | `5.364 ms` | `18.2×` | `170.256 ms` | `15.951 ms` | `10.7×` |
| `expand_sk` | `0.175 ms` | `0.087 ms` | `2.01×` | `0.370 ms` | `0.182 ms` | `2.03×` |
| `sign_dyn` | `0.437 ms` | `0.262 ms` | `1.67×` | `0.893 ms` | `0.533 ms` | `1.68×` |
| `sign_expanded` | `0.250 ms` | `0.155 ms` | `1.61×` | `0.495 ms` | `0.308 ms` | `1.61×` |
| `verify` | `0.037 ms` | `0.029 ms` | `1.28×` | `0.078 ms` | `0.063 ms` | `1.24×` |

---

## Building, Testing & Verification

```bash
./tools/fetch_refs.sh   # fetch falcon.pdf, Round-3 KATs, Falcon-impl-20211101, falcon.py
make test               # fast unit tests (-std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O2)
make test-long          # extended Falcon-512/1024 keygen stats & filter breakdown
make test-params        # reduced degrees logn=3..8 (-DFALCON_TEST_PARAMS, -O2 + ASan/UBSan)
make san                # ASan + UBSan suite
make interop            # Round-3 KATs (200/200 byte-exact) + bidirectional ref interop
make bench              # same-machine benchmarks vs refs/falcon-impl
make dudect             # Welch's t-test timing checks pinned to core 0 (1M x 3 runs/target)
make diff-verify        # 400,000 mutated signatures vs refs/falcon-impl
make fuzz-fast          # 800,000 execs under ASan+UBSan (CI)
make fuzz               # 80,000,000 execs under ASan+UBSan (local parallel)
make audit-fast         # fast CI audit (forbidden tokens, symbols, strict callers, gcov, traceability)
make audit              # full audit using full long tests
```

## Security Limitations

- Educational implementation, **not** audited for production use.
- **Constant-time scope:** Only `falcon_base_sampler_core`, `falcon_approx_exp`, and the success paths of `sk_encode`/`sk_decode` were tested for timing invariance via `dudect`. `HashToPoint`, `BerExp`, `SamplerZ`, `keygen`, `verify`, and public decoders are **variable-time**, and IEEE-754 `double` operations in `ffSampling`/`FFT` are not guaranteed constant-time on all hardware. See [docs/SECURITY.md](docs/SECURITY.md).
- **Keygen scratch & speed:** `FALCON_KEYGEN_TMP_SIZE(logn)` requires **`1,048,576 B` (1.0 MiB)** for Falcon-512 (**66.0×** reference `FALCON_TMPSIZE_KEYGEN(9) = 15,879 B`; measured HWM `451,620 B` = **28.4×**) and **`1,572,864 B` (1.5 MiB)** for Falcon-1024 (**49.5×** reference `FALCON_TMPSIZE_KEYGEN(10) = 31,751 B`; measured HWM `791,916 B` = **24.9×**). (The `falcon-sign.info` summary table lists `14,336 B` / `28,672 B` excluding the `(3 << logn) + 7` header scratch.)

## Documentation

- [docs/SPEC_NOTES.md](docs/SPEC_NOTES.md) — Spec notes for Algs. 1–18, Tables 3.1–3.3, encodings, discrepancies
- [docs/DESIGN.md](docs/DESIGN.md) — Data layouts, error analysis, scratch sizes, CT scope, spec discrepancies
- [docs/SECURITY.md](docs/SECURITY.md) — Threat model and non-goals
- [docs/TRACEABILITY.md](docs/TRACEABILITY.md) — Auto-generated spec → code → test matrix (`tools/trace_check.py`)
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md) — Benchmark methodology, optimization log, reference comparisons
- [docs/FUZZING.md](docs/FUZZING.md) — 80M-exec fuzzing & 400k differential verification report
- [docs/STATIC_ANALYSIS.md](docs/STATIC_ANALYSIS.md) — Strict warning build, `-fanalyzer`, coverage justifications
- [docs/FINAL_REPORT.md](docs/FINAL_REPORT.md) — Final stage-by-stage verification report
- [docs/PROGRESS.md](docs/PROGRESS.md) — Phase-by-phase development log

## Acknowledgments and Licenses

This project is released under the [MIT License](LICENSE). Reference sources downloaded by `tools/fetch_refs.sh` (not redistributed in git) are authored and licensed by:

- **The Falcon Team** — [Falcon specification (v1.2)](https://falcon-sign.info/) and NIST Round-3 submission package.
- **Thomas Pornin** — [`Falcon-impl-20211101`](https://falcon-sign.info/) C reference implementation (MIT License, Copyright (c) 2017–2019 Falcon Project; used strictly for cross-checking and interoperability testing).
- **Thomas Prest** — [`falcon.py`](https://github.com/tprest/falcon.py) Python reference implementation (MIT License, Copyright (c) 2018 Thomas Prest; used strictly as an intermediate-value oracle).
