# Changelog

All notable changes to this project are documented in this file following [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [0.1.0] - 2026-12-21

### Added
- Complete portable C99 implementation of **Falcon v1.2 (Round 3)** (`falcon.pdf`, 2020-10-01) with zero heap allocation and zero external cryptographic dependencies.
- Modules: `shake256`, `prng` (ChaCha20), `aes256_ctr_drbg` (KAT only), `zq`/NTT, half-spectrum `fft`/iFFT, `gauss` (`BaseSampler`, `ApproxExp`, `BerExp`, `SamplerZ`), base-`2^31` `bigint` + binary GCD, 384-prime RNS/NTT, `keygen`, `ffldl`, `sign`, `verify`, `codec`, and public API (`include/falcon.h`).
- Full verification suite: `2,743/2,743` fast test assertions, `72/72` reduced-degree (`FALCON_TEST_PARAMS`) tests, ASan/UBSan + Valgrind (`0` errors / `0` leaks), `200/200` byte-exact Round-3 KAT signed messages across `gcc -O0..-O3`, `400/400` bidirectional reference interop, `400,000/400,000` differential verify agreement, `80,000,000` mutational fuzz executions (`0` crashes), `dudect` timing checks with positive/negative/sensitivity controls, and body-verified `38/38` spec traceability.
- Single-source-of-truth `docs/data/results.json` collector, pure-stdlib SVG/PNG figure generator, and full documentation set under `docs/`.
- Example program (`examples/falcon_example.c`) and educational documentation/community files.

### Fixed
- Eliminated secret-sign-dependent branch in `trim_i8_decode` caught by `dudect` (`max|t|` `143–207` → `1.38–1.84`).
- Made `trim_i8_encode` range check branchless and eliminated `.bss` cache-set aliasing artifact in `tests/dudect.c`.
- Propagated `FALCON_ERR_SIZE` cleanly through `ntrusolve_rec` and `falcon_keygen_ntrusolve`.
- Fixed `Makefile` `CC` default using `ifeq ($(origin CC),default)`.
- Untracked copyrighted extracted `docs/falcon.txt` and moved optional extraction to `tools/fetch_refs.sh`.
