# Security Notes & Threat Model

> **Warning:** This is an **educational, from-scratch C99 implementation** of Falcon v1.2 built with AI assistance and human review. It has **not** undergone a professional cryptographic security audit and must **not** be used in production systems.

## Threat Model

What this implementation **attempts** to address:
- **Mathematical correctness & canonicality:** Strict adherence to `falcon.pdf` v1.2, verified against `falcon.py`, NIST Round-3 KATs (`200/200` byte-exact signed messages), bidirectional interoperability with `refs/falcon-impl`, and canonical decoding of public keys, secret keys, compressed signatures, uncompressed signatures, and NIST signed messages.
- **Memory safety:** Zero heap allocation in cryptographic operations, caller-provided scratch buffers with documented sizes and 8-byte alignment enforcement, clean ASan/UBSan and Valgrind memcheck runs, and non-optimizable secret buffer wiping via `falcon_memzero`.
- **Selected branchless primitives:** `falcon_base_sampler_core` (RCDT scan) and `falcon_approx_exp` (Horner minimax polynomial) are implemented with branchless integer arithmetic and verified to contain zero data-dependent conditional jumps in **x86-64 disassembly with `gcc 16.2.0`** at `-O0`/`-O2`/`-O3` via `tools/check_ct_asm.sh`.
- **Fuzzing scope:** `tools/fuzz_falcon.c` is a **seeded, non-coverage-guided mutational fuzzer** run under ASan+UBSan (80M total executions). It does not replace coverage-guided fuzzing (`libFuzzer`/`AFL++`) across multiple compilers and architectures.

What this implementation **does NOT** protect against:
- **Full side-channel resistance:**
  - `HashToPoint` (Alg. 3) uses a variable-time rejection loop (accept `< 61445`), as specified for Round-3 interoperability.
  - `BerExp` (Alg. 14) uses a variable-length byte-reading loop over `s`.
  - `SamplerZ` (Alg. 15) uses a variable-time rejection loop over candidate samples.
  - `keygen` (`NTRUGen`, `NTRUSolve`, `Reduce`, `sample_fg`) is **not** constant-time and leaks retry counts and intermediate bit-lengths.
  - `verify` and decoders operating on public inputs (`pk_decode`, `sig_decode`, `comp_decode`, `uncomp_decode`, `nist_unpack`) are **not** constant-time.
  - Floating-point (`double`) operations inside `ffSampling`, `ffLDL`, `FFT`, and `iFFT` are **not** guaranteed constant-time on all hardware (subnormals, rounding latency, microarchitectural differences).
- **Fault injection / physical attacks:** No countermeasures against DPA, CPA, EM leakage, laser/clock/voltage fault injection, or Rowhammer.
- **Weak RNG / seed reuse:** Callers are solely responsible for supplying cryptographically secure entropy seeds to `falcon_keygen`, `falcon_sign`, `falcon_sign_expanded_api`, and `falcon_nist_sign`. Reusing a seed with the same message/key can leak signing randomness or enable related-nonce analysis; Falcon requires unique randomness per signature.
- **Reduced test-only degrees (`FALCON_TEST_PARAMS`):** Degrees `n = 8..256` provide **no cryptographic security** and must never be enabled outside unit testing.
- **Memory scraping / swap / core dumps:** `falcon_memzero` wipes stack/secret buffers before returning, but does not call `mlock` or disable OS core dumps.
- **Supply-chain / host compromise:** No sandbox or privilege separation is provided.
