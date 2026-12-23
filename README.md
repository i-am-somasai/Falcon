# Falcon v1.2 in Portable C99

[![CI](https://github.com/i-am-somasai/Falcon/actions/workflows/ci.yml/badge.svg)](https://github.com/i-am-somasai/Falcon/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Standard: C99](https://img.shields.io/badge/C-99-555555.svg)](Makefile)
[![KATs: 200/200 byte-exact](https://img.shields.io/badge/KATs-200%2F200%20byte--exact-16a34a.svg)](docs/evidence/clean_clone/06_interop.txt)
[![Coverage: 99.67%](https://img.shields.io/badge/coverage-99.67%25-16a34a.svg)](docs/evidence/clean_clone/07_audit_full.txt)

A complete, from-specification implementation of **Falcon v1.2 (Round 3)** (`falcon.pdf`, 2020-10-01) in portable **C99**, using only the C standard library and `-lm` — zero heap allocation, zero external cryptographic dependencies, zero `__int128`, and zero AVX2 intrinsics. Every public function, algorithm, and encoding is verified against the official specification, `falcon.py` intermediate oracles, NIST Round-3 KATs, and Thomas Pornin's `Falcon-impl-20211101` reference implementation.

> **Security Warning:** This implementation is strictly for **educational and research purposes**. It implements **Falcon v1.2 (Round 3)** and is **NOT FN-DSA / FIPS 206 compliant**. It has **not** undergone an independent cryptographic audit and must **not** be used in production systems. See [docs/SECURITY.md](docs/SECURITY.md) for the threat model and measured constant-time scope.

### Results at a Glance (Clean Clone of `0e850e1`)

| Check | Result | Evidence |
|---|---|---|
| Fast unit tests (`make test`) | **`2,743 / 2,743` assertions passed** (9 binaries) | [01_test.txt](docs/evidence/clean_clone/01_test.txt) |
| Round-3 KAT signed messages | **`200 / 200` byte-exact** (512 & 1024, `-O0..-O3`) | [06_interop.txt](docs/evidence/clean_clone/06_interop.txt), [10_repro_matrix.txt](docs/evidence/clean_clone/10_repro_matrix.txt) |
| Bidirectional ref interop | **`400 / 400`** verified + cross-keygen (512 & 1024) | [06_interop.txt](docs/evidence/clean_clone/06_interop.txt) |
| Differential verification | **`400,000 / 400,000` agree, `0` disagreements** | [12_diff_verify.txt](docs/evidence/clean_clone/12_diff_verify.txt) |
| Mutational fuzzing (ASan+UBSan) | **`80,000,000` executions, `0` crashes / failures** | [13_fuzz_full.txt](docs/evidence/clean_clone/13_fuzz_full.txt) |
| `gcov` line coverage (`make audit`) | **`2,381 / 2,389` (`99.67%`)**, 12/14 files at `100.00%` (`8ba4105`: **`2,383 / 2,391`**, `99.67%`) | [07_audit_full.txt](docs/evidence/clean_clone/07_audit_full.txt), [audit_8ba4105.txt](docs/evidence/audit_8ba4105.txt) |
| Spec traceability (`trace_check.py`) | **`38 / 38`** body/wrapper-verified spec items | [docs/TRACEABILITY.md](docs/TRACEABILITY.md) |
| Memory safety (ASan/UBSan + Valgrind) | **`0` errors, `0` bytes leaked** | [03_san.txt](docs/evidence/clean_clone/03_san.txt), [11_valgrind.txt](docs/evidence/clean_clone/11_valgrind.txt) |
| `dudect` timing (x86-64, core 0) | **All strict targets `< 4.5`** (`N = 1M × 3`) | [09_dudect.txt](docs/evidence/clean_clone/09_dudect.txt) |

---

## Table of Contents

1. [What Falcon Is](#what-falcon-is)
2. [The Idea, Goals, and Workflow](#the-idea-goals-and-workflow)
3. [Scope](#scope)
4. [Architecture](#architecture)
5. [Pipelines](#pipelines)
6. [Getting Started](#getting-started)
7. [Results](#results)
8. [Verify Our Claims Yourself](#verify-our-claims-yourself)
9. [Problems We Hit and How We Solved Them](#problems-we-hit-and-how-we-solved-them)
10. [Spec Discrepancies](#spec-discrepancies)
11. [Limitations and Security Notes](#limitations-and-security-notes)
12. [Comparison with the Reference Implementation & FN-DSA](#comparison-with-the-reference-implementation--fn-dsa)
13. [Repository Layout](#repository-layout)
14. [Using the Library](#using-the-library)
15. [Project Statistics & FAQ](#project-statistics--faq)
16. [Future Work, Contributing, License & Citation](#future-work-contributing-license--citation)

See also: [Documentation Index](docs/README.md)

---

## What Falcon Is

Falcon (Fast-Fourier Lattice-based Compact Signatures over NTRU) is a post-quantum digital signature scheme selected by NIST for standardization (to be published as **FN-DSA / FIPS 206**; not yet published as of December 2026). This repository implements **Falcon v1.2 (Round 3)** (`falcon.pdf`, 2020-10-01) and is **NOT FN-DSA / FIPS 206 compliant**.

It combines four ideas:
- **NTRU lattices over `Z[x]/(x^n + 1)`** (`q = 12289`): keygen finds short polynomials `(f, g, F, G)` satisfying `f*G - g*F = q` with public key `h = g/f mod q`.
- **GPV hash-and-sign:** signing hashes `nonce || message` to `c mod q` and produces a short vector `(s1, s2)` with `s1 + s2*h ≡ c (mod q)`.
- **Fast Fourier sampling (`ffSampling`):** samples `(s1, s2)` in `O(n log n)` time using a normalized `ffLDL*` tree so signatures do not leak the secret basis.
- **Golomb-Rice compression:** compresses `s2` into fixed detached sizes of **666 bytes** (Falcon-512) and **1,280 bytes** (Falcon-1024).

See [docs/BACKGROUND.md](docs/BACKGROUND.md) for a newcomer-friendly walkthrough and glossary.

---

## The Idea, Goals, and Workflow

We rebuilt Falcon from `falcon.pdf` to understand every mathematical step, encoding rule, and numerical subtlety directly in portable C99 without borrowing code from the reference C implementation.

```mermaid
flowchart LR
    S["Spec (falcon.pdf)"] --> P["Plan & Inventory"]
    P --> R1["Human Review"]
    R1 --> T["Tests First"]
    T --> I["C99 Implementation"]
    I --> A["Audit Gate"]
    A --> E["Raw Evidence Logs"]
    E --> R2["Approval & Commit"]
```

**AI-assistance disclosure:** This repository was built with AI assistance and human review across every phase, following strict automated guardrails (`tools/audit.sh`, `tools/trace_check.py`, ASan/UBSan, Valgrind, independent `falcon.py` and `refs/falcon-impl` cross-checks, and clean-clone verification).

---

## Scope

| Feature | Status |
|---|---|
| Falcon-512 & Falcon-1024 (v1.2 Round 3) | Implemented & verified |
| Reduced test-only degrees (`logn = 3..8`) | Gated behind `-DFALCON_TEST_PARAMS` (off by default) |
| Detached compressed (`0x30+logn`) & NIST `sm` (`0x20+logn`) | Encode + decode + verify |
| Detached uncompressed `cc=10` (`0x50+logn`) | **Decode-only** in public API (encoder kept as test hook) |
| Byte-exact KAT signing | **200/200** exact across `gcc -O0..-O3` |
| Byte-exact keygen vs `refs/falcon-impl` | **Out of scope** (ref uses `gauss_1024_12289[]` CDF table) |
| AVX2 / platform intrinsics | **Out of scope** (portable C99 only) |
| FN-DSA / FIPS 206 compliance | **Out of scope** (implements Falcon v1.2 Round 3) |

---

## Architecture

```mermaid
flowchart TD
    API["falcon.c / include/falcon.h"] --> CODEC["codec.c"]
    API --> KEYGEN["keygen.c"]
    API --> FFLDL["ffldl.c"]
    API --> SIGN["sign.c"]
    API --> VERIFY["verify.c"]
    KEYGEN --> BIGINT["bigint.c"]
    KEYGEN --> RNS["rns.c"]
    KEYGEN --> ZQ["zq.c"]
    KEYGEN --> GAUSS["gauss.c"]
    KEYGEN --> FFT["fft.c"]
    FFLDL --> FFT
    SIGN --> FFLDL
    SIGN --> FFT
    SIGN --> GAUSS
    SIGN --> PRNG["prng.c"]
    SIGN --> SHAKE["shake256.c"]
    VERIFY --> ZQ
    CODEC --> KEYGEN
    GAUSS --> PRNG
    PRNG --> SHAKE
```

- **Memory model:** zero heap allocation; callers supply 8-byte-aligned scratch buffers sized via `FALCON_*_TMP_SIZE(logn)` (misaligned pointers return `FALCON_ERR_BADARG`).
- **FFT half-spectrum (`double[n]`):** ![FFT half-spectrum layout](docs/images/fft_layout.svg)
- **`ffLDL*` tree (`double[(logn+1)*2^logn]`):** ![ffLDL tree layout](docs/images/ffldl_tree_layout.svg)
- **Full API reference:** [docs/API.md](docs/API.md) · **Full architecture notes:** [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)

| Parameter | Falcon-512 (`logn=9`) | Falcon-1024 (`logn=10`) |
|---|---:|---:|
| Public key (`FALCON_PK_SIZE`) | `897 B` | `1,793 B` |
| Secret key (`FALCON_SK_SIZE`) | `1,281 B` | `2,305 B` |
| Detached compressed sig | `666 B` | `1,280 B` |
| Detached uncompressed sig (`cc=10`) | `809 B` | `1,577 B` |
| NIST `CRYPTO_BYTES` ceiling | `690 B` | `1,330 B` |
| `FALCON_KEYGEN_TMP_SIZE` | `1,048,576 B` (HWM `451,620 B`) | `1,572,864 B` (HWM `791,916 B`) |
| `FALCON_SIGN_TMP_SIZE` | `78,848 B` | `157,696 B` |
| `FALCON_VERIFY_TMP_SIZE` | `4,096 B` | `8,192 B` |

---

## Pipelines

> Note: Mermaid diagrams render natively on GitHub (`mmdc` is not installed on the build host).

### Key Generation (`NTRUGen`, measured pre-NTRUSolve rates over 20,000 attempts)

```mermaid
flowchart TD
    A["sample_fg (eq. 3.29)"] --> B{"fg_limit\n512: 100% | 1024: 99.98%"}
    B -->|fail| A
    B --> C{"res_odd\n512: 25.11% | 1024: 24.70%"}
    C -->|fail| A
    C --> D{"f invertible mod q\n512: 96.00% | 1024: 92.20%"}
    D -->|fail| A
    D --> E{"fg_sqnorm <= 16822\n512: 50.23% | 1024: 50.99%"}
    E -->|fail| A
    E --> F{"GS norm\n512: 19.91% | 1024: 13.31%"}
    F -->|fail| A
    F --> G["NTRUSolve + Reduce (RNS/NTT)"]
    G -->|BADARG/INTERNAL| A
    G -->|ERR_SIZE| ERR["Return FALCON_ERR_SIZE"]
    G --> H{"range + fG-gF=q + compute_h"}
    H -->|fail| A
    H --> OK["Encode pk & sk"]
```

### Signing (`falcon_sign_expanded` / `falcon_sign_dyn`)

```mermaid
flowchart LR
    M["nonce || msg"] --> H["HashToPoint (Alg. 3)"]
    H --> T["Target t = (c,0) B^-1"]
    T --> FF["ffSampling (Alg. 11)"]
    FF --> S["s = (t - z) B, round"]
    S --> N{"|s_i| <= 2047 &\n||s||^2 <= bound?"}
    N -->|no| FF
    N --> C{"Compress <= sbytelen?\n(Alg. 17)"}
    C -->|no| FF
    C -->|yes| OUT["Header + nonce + s2"]
```

### Verification (`falcon_verify`)

```mermaid
flowchart LR
    IN["pk, sig, msg"] --> D["Decode pk & canonical sig\n(reject bad header/pad/-0)"]
    D --> H["HashToPoint(nonce, msg)"]
    H --> NTT["s1 = c - s2*h mod q (NTT)"]
    NTT --> CHK{"|s1|,|s2| <= 2047 &\n||s1||^2 + ||s2||^2 <= bound?"}
    CHK -->|yes| OK["FALCON_OK"]
    CHK -->|no| BAD["FALCON_ERR_BADSIG"]
```

---

## Getting Started

### 30-Second Quick Start

```bash
git clone https://github.com/i-am-somasai/Falcon.git && cd Falcon
./tools/fetch_refs.sh
make test
```

`./tools/fetch_refs.sh` requires `curl`, `unzip`, `sha256sum`, `git`, and network access.

Full cross-platform setup (Ubuntu/Debian, Fedora, macOS, Windows WSL2) and troubleshooting are in [docs/REPRODUCE.md](docs/REPRODUCE.md).

### Minimal API Example

```c
static uint64_t scratch[FALCON_KEYGEN_TMP_SIZE(FALCON_512_LOGN) / 8u];
uint8_t pk[FALCON_512_PK_SIZE], sk[FALCON_512_SK_SIZE], sig[FALCON_512_SIG_SIZE];
/* Fixed demonstration seeds; real callers MUST use fresh CSPRNG entropy. */
static const uint8_t keygen_seed[32] = "falcon-example-keygen-seed-0001";
static const uint8_t sign_seed[32] = "falcon-example-signing-seed-001";
static const uint8_t msg[] = "Hello, Falcon-512 in portable C99!";
size_t msg_len = sizeof(msg) - 1u, sig_len = sizeof(sig);

int rc = falcon_keygen(FALCON_512_LOGN, pk, sizeof(pk), sk, sizeof(sk),
                       keygen_seed, sizeof(keygen_seed), scratch, sizeof(scratch));
if (rc != FALCON_OK) return 1;

rc = falcon_sign(sig, &sig_len, msg, msg_len, sk, sizeof(sk),
                 sign_seed, sizeof(sign_seed), scratch, sizeof(scratch));
if (rc != FALCON_OK) { falcon_memzero(sk, sizeof(sk)); return 1; }

rc = falcon_verify(sig, sig_len, msg, msg_len, pk, sizeof(pk),
                   scratch, FALCON_VERIFY_TMP_SIZE(FALCON_512_LOGN));
printf("verify: %s\n", (rc == FALCON_OK) ? "PASS" : "FAIL");
falcon_memzero(sk, sizeof(sk));
falcon_memzero(scratch, sizeof(scratch));
```

See [examples/falcon_example.c](examples/falcon_example.c) for the full standalone demo (including tampered-signature rejection with `FALCON_ERR_BADSIG`) and run it with `make example`.

### `make` Targets & Measured Clean-Clone Runtimes

| Target | Purpose | Runtime (`0e850e1`) |
|---|---|---:|
| `make test` | 9 fast unit test suites (`-O2 -ffp-contract=off`) | `28 s` |
| `make test-long` | Extended Falcon-512/1024 keygen stats & filter breakdown | `91 s` |
| `make san` | ASan + UBSan fast suite | `50 s` |
| `make san-long` | ASan + UBSan extended keygen suite | `198 s` |
| `make test-params` | Reduced degrees `logn=3..8` (`-DFALCON_TEST_PARAMS`) | `6 s` |
| `make interop` | 200/200 byte-exact KATs + 400/400 bidir ref interop | `11 s` |
| `make audit` | Full audit (`no stubs`, symbols, strict callers, `gcov`, trace) | `323 s` |
| `make audit-fast` | Fast CI audit (scaled long tests under coverage) | ~`25 s` |
| `make bench` | Same-machine benchmarks vs `refs/falcon-impl` | `22 s` |
| `make dudect` | Welch's t-test timing checks (x86-64, pinned core 0) | `255 s` |
| `make diff-verify` | 400,000 mutated signatures vs `refs/falcon-impl` | `21 s` |
| `make fuzz` | 80M-exec ASan+UBSan mutational fuzzer (parallel) | `595 s` |
| `make docs` | Regenerate `results.json` and SVG/PNG figures | `< 1 s` |
| `make docs-check` | Validate links, numbers, fences, tokens, paths | `< 1 s` |

---

## Results

Full tables, raw numbers, and methodology are in [docs/RESULTS.md](docs/RESULTS.md).

![Assertion counts per test binary](docs/images/tests_per_module.svg)

<details>
<summary><strong>Per-binary fast test counts (2,743/2,743 passed)</strong></summary>

| Binary | Passed | Failed |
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
| **Total** | **`2,743`** | **`0`** |

</details>

![gcov line coverage per file](docs/images/coverage.svg)

![dudect timing results](docs/images/dudect.svg)

![Benchmarks ours vs reference](docs/images/benchmarks.svg)

![Keygen pre-NTRUSolve filter funnel](docs/images/keygen_funnel.svg)

![Falcon-1024 bit-lengths by depth](docs/images/bitlen_depth.svg)

### Constant-Time Scope

| Component | Status | Evidence |
|---|---|---|
| `falcon_base_sampler_core` | Branchless (`-O2`/`-O3` x86-64 `gcc 16.2.0`); `dudect` `0.402–2.046` | [09_dudect.txt](docs/evidence/clean_clone/09_dudect.txt), [16_ct_asm.txt](docs/evidence/clean_clone/16_ct_asm.txt) |
| `falcon_approx_exp` | Branchless (`-O0`/`-O2`/`-O3` x86-64 `gcc 16.2.0`); `dudect` `0.472–0.717` | [09_dudect.txt](docs/evidence/clean_clone/09_dudect.txt), [16_ct_asm.txt](docs/evidence/clean_clone/16_ct_asm.txt) |
| `falcon_sk_encode` / `falcon_sk_decode` success path | Branchless range/sign checks; `dudect` `0.733–2.549` / `1.375–1.842` | [09_dudect.txt](docs/evidence/clean_clone/09_dudect.txt) |
| `HashToPoint`, `BerExp`, `SamplerZ` | **Variable-time** rejection/byte loops | [docs/SECURITY.md](docs/SECURITY.md) |
| `keygen`, `verify`, public decoders | **Variable-time** | [docs/SECURITY.md](docs/SECURITY.md) |
| FP (`double`) in `ffSampling` / `FFT` | **Not guaranteed CT** on all hardware | [docs/SECURITY.md](docs/SECURITY.md) |

### Published Reference Numbers (`https://falcon-sign.info/`)

Measured by the Falcon team on **Intel Core i5-8259U at 2.3 GHz (TurboBoost disabled)** (context only; different CPU from our Ryzen 5 5500U runs):

| Variant | Keygen Time | Keygen RAM (`falcon-sign.info`) | Signing | Verification |
|---|---:|---:|---:|---:|
| Falcon-512 | `8.64 ms` | `14,336 B` | `5,948.1 sign/s` | `27,933.0 verif/s` |
| Falcon-1024 | `27.45 ms` | `28,672 B` | `2,913.0 sign/s` | `13,650.0 verif/s` |

---

## Verify Our Claims Yourself

Every claim maps to a provenance-stamped raw log in [docs/EVIDENCE_MANIFEST.md](docs/EVIDENCE_MANIFEST.md) (all 17 logs from clean clone of **`0e850e1`**; `src/` and `include/` match `0e850e1` except commit `8ba4105`, which changed 3 files in `src/`: `aes256_ctr_drbg.c`, `falcon.c`, `keygen.c` — cppcheck cleanups; `make test`, `make san`, `make test-long` and `make interop` pass on it). Fuzzing uses a **seeded, non-coverage-guided mutational fuzzer** under ASan+UBSan (`make fuzz`). CT disassembly checks cover **x86-64 with `gcc 16.2.0`** (`tools/check_ct_asm.sh`).

---

## Problems We Hit and How We Solved Them

Full table of 19 problems (symptom → root cause → fix → evidence) is in [docs/DEVELOPMENT_JOURNEY.md](docs/DEVELOPMENT_JOURNEY.md). Highlights:
- Caught a real secret-sign-dependent branch in `trim_i8_decode` via `dudect` (`|t| = 143–207` → `1.38–1.84`).
- Caught a `.bss` cache-set aliasing artifact in `tests/dudect.c` (`|t| = 4.53–14.87` → `0.73–2.55` with single fixed-address input buffer).
- Caught `to_double` shift UB and `bi_sub_abs` signed overflow via UBSan.
- Fixed `ntrugen` swallowing `FALCON_ERR_SIZE` into a retry loop.
- Fixed GNU Make `CC ?=` defaulting to `cc` instead of `gcc` (`ifeq ($(origin CC),default)`).

---

## Spec Discrepancies

Ten discrepancies/observations found in `falcon.pdf` and the reference code are documented in [docs/DESIGN.md](docs/DESIGN.md) (including `ApproxExp` typos, `BerExp` comment, swapped `Decompress` labels, missing `⊥` propagation in `NTRUSolve`, `mq_montymul` sign, `0.262` vs `0.265`, `BaseSampler` BE Table 3.2 vs LE wire format, depth-10 `6307.52` vs measured `6275.60`, `refs/falcon-impl/rng.c:369`, and `gauss_1024_12289[]` keygen table).

---

## Limitations and Security Notes

- **Educational software only** — not audited, not hardened for production use.
- **Not FN-DSA / FIPS 206 compliant** — implements Falcon v1.2 (Round 3).
- **Keygen scratch & speed:** `FALCON_KEYGEN_TMP_SIZE(logn)` is `1,048,576 B` (512, **66.0×** `FALCON_TMPSIZE_KEYGEN(9) = 15,879 B`; HWM `451,620 B` = **28.4×**) and `1,572,864 B` (1024, **49.5×** `FALCON_TMPSIZE_KEYGEN(10) = 31,751 B`; HWM `791,916 B` = **24.9×**). Median keygen is `98.7 ms` (**17.90×** ref) and `171.9 ms` (**10.78×** ref).
- **CI platforms:** `build-test-audit`, `test-params`, `fuzz-short`, `clang-x86-64`, `arm64`, `libfuzzer`, and `static-analysis` (`cppcheck`, `clang-tidy`) passed on `e5c9189` ([run #13](https://github.com/i-am-somasai/Falcon/actions/runs/51268136471)); check the CI badge for live status.

---

## Comparison with the Reference Implementation & FN-DSA

- **Matches reference on:** KAT signed messages (`200/200` byte-exact), signature verification (`400,000/400,000` differential verdicts), key/signature wire formats (`897/1,281/666`, `1,793/2,305/1,280`).
- **Differs from reference on:** eq. (3.29) keygen sampler (vs `gauss_1024_12289[]`), unaliased RNS arenas (larger scratch), portable `double` FFT without `fpr.c` or AVX2, and decode-only `cc=10` signatures.
- **FN-DSA note:** NIST selected Falcon for standardization as FN-DSA (FIPS 206), which has not been published as of December 2026; expect domain-separation and format changes relative to Round 3.

---

## Repository Layout

```text
include/falcon.h         Public API, size/scratch macros, error codes
src/                     14 portable C99 modules + 3 generated table headers
tests/                   9 fast suites, 2 long suites, params API, bench, dudect
tools/                   Table/vector generators, interop, fuzzers, audit, docs
examples/                Minimal standalone public-API demo (falcon_example.c)
fuzz_corpus/             Header/boundary byte dictionary for mutational fuzzing
docs/                    Public docs, data/results.json, SVG/PNG figures, evidence/
.github/workflows/ci.yml CI matrix (GCC, Clang, ARM64, libFuzzer, static analysis)
```

---

## Using the Library

Compile and run [examples/falcon_example.c](examples/falcon_example.c):

```bash
gcc -std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O2 \
    -Iinclude examples/falcon_example.c src/*.c -lm -o build/falcon_example
./build/falcon_example
```

---

## Project Statistics & FAQ

- **Source lines (`results.json`):** `include/` 179 lines (1 file) · `src/` 5,794 lines (18 files) · `tests/` 9,006 lines (18 files) · `tools/` 4,263 lines (22 files).
- **Can I use this in production?** No. Use audited libraries instead.
- **Why is `clang` / `ARM64` not in the headline table?** Those tools/hosts are not installed locally; see the CI badge for automated runs.
- **Why is `docs/falcon.txt` gitignored?** It is extracted from copyrighted `falcon.pdf`; `tools/fetch_refs.sh` fetches the PDF and optionally extracts it locally with `pdftotext`.

---

## Future Work, Contributing, License & Citation

- **Future work:** compact single-prime-at-a-time RNS keygen scratch, optional FIPS 206 (FN-DSA) update once published, optional `cc=10` signing API.
- **Contributing:** see [CONTRIBUTING.md](CONTRIBUTING.md) and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
- **License & Acknowledgments:** MIT License ([LICENSE](LICENSE)). Third-party notices and exact upstream MIT license texts for Thomas Pornin's `Falcon-impl-20211101` and Thomas Prest's `falcon.py` are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- **Citation:** see [CITATION.cff](CITATION.cff).
