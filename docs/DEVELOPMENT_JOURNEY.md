# Development Journey & Lessons Learned

This project was built with AI assistance and human review under strict guardrails: **spec-first → plan-first → tests-first → audit-gated → independent oracles → human review at every phase**.

## Controlled AI-Assisted Workflow

```mermaid
flowchart LR
    S["Read Spec (falcon.pdf)"] --> P["Plan & Inventory"]
    P --> H1["Human Review"]
    H1 --> T["Write Tests First"]
    T --> I["Implement C99"]
    I --> A["Audit Gate (no stubs, gcov >= 95%, strict callers, trace)"]
    A --> E["Raw Evidence Logs"]
    E --> H2["Human Approval & Commit"]
```

## Key Problems Hit & How They Were Solved

| Problem / Symptom | Root Cause | Fix | Evidence / Commit |
|---|---|---|---|
| `ApproxExp` pseudocode typo | Alg. 13 prints `1 = 1..12` and `C[u]` | Implemented `i = 1..12` and `C[i]` | `src/gauss.c`, `docs/DESIGN.md` |
| `BerExp` comment mismatch | Alg. 14 comment says `x = 2^s · r` | Implemented `x = s · ln(2) + r` | `src/gauss.c`, `docs/DESIGN.md` |
| `Decompress` swapped labels | Alg. 18 swaps `Require:` / `Ensure:` | Matched actual decode behavior | `src/codec.c`, `docs/DESIGN.md` |
| `NTRUSolve` missing `⊥` check | Alg. 6 line 10 omits recursive `⊥` propagation | Propagate failure immediately | `src/keygen.c` |
| `mq_montymul` sign discrepancy | §4.2.2 prose writes `1/q mod 2^16` | Used `-q^{-1} mod 2^16 = 12287` | `src/zq.c` |
| `0.262` vs `0.265` constant | eq. (2.6) vs `parameters.py` / Table 3.3 | Used `0.265` matching Table 3.3 | `docs/SPEC_NOTES.md` |
| `BaseSampler` byte order | Table 3.2 prints BE hex integer; wire is LE | Single `core(lo, hi)`, LE wrapper, BE test hook | `src/gauss.c`, `PROGRESS.md` |
| Ref `rng.c:369` offset quirk | Missing `+ p->ptr` in ref `prng_get_bytes` | Proper offset indexing in `src/prng.c` | `docs/DESIGN.md` |
| Ref keygen sampler difference | Ref uses `gauss_1024_12289[]` CDF table | Followed eq. (3.29); byte-exact keygen out of scope | `docs/DESIGN.md` |
| Depth-10 bit-length row | Spec reports `6307.52` vs `2 × depth_9 = 6276.70` | Measured `6275.60 ± 19.32` across 30 real keys | `02_test_long.txt` |
| `to_double` shift UB | `got > 63` in `falcon_bi_to_double` | Sticky-bit exact IEEE-754 round-to-nearest-even | `1a1acdc` |
| `bi_sub_abs` signed overflow | UBSan caught `(int32_t)FALCON_BI_BASE` | Branchless unsigned borrow | `48b9436` |
| `ntrugen` `ERR_SIZE` loop | Swallowed `FALCON_ERR_SIZE` and retried forever | Propagated `FALCON_ERR_SIZE` immediately | `3d777d7`, `8fbed55` |
| `Reduce` surviving mutant | `>= → >` survived mutation testing | Changed guard to `new_max > max_FG` + cap 512 | `875a888`, `ff2dabb` |
| 7-minute coverage runs | Full `long_keygen_5c` under `-O0 --coverage` | Added `make audit-fast` (~25 s) for CI | `5717752` |
| `dudect` leak in `trim_i8_decode` | Secret-sign branch (`|t| = 143–207`) | Branchless sign extension & min check (`|t| ≤ 1.84`) | `5a309f1`, `09_dudect.txt` |
| `dudect` `.bss` cache aliasing | `f_pool[0]` vs `f_pool[1]` address offset (`|t| = 4.5–14.9`) | Single fixed-address copy outside timed loop (`|t| ≤ 2.55`) | `fae18c4`, `09_dudect.txt` |
| `Makefile` `CC ?=` pitfall | GNU Make sets `CC=cc` by default | Switched to `ifeq ($(origin CC),default)` | `0e850e1` |
| FP contraction determinism | Compiler FMA could shift rounding | Enforced `-ffp-contract=off` (200/200 byte-exact `-O0..-O3`) | `10_repro_matrix.txt` |

## Lessons Learned

1. **Always include positive, negative, and sensitivity controls in timing tests.** Our `dudect` harness caught a real branch in `trim_i8_decode`, and a `.bss` aliasing artifact taught us to isolate buffer addresses from secret data.
2. **Never swallow `ERR_SIZE` into a retryable error code.** It hides undersized-buffer bugs inside retry loops.
3. **Byte-exact KAT signing across `-O0..-O3` is a superpower.** With `-ffp-contract=off`, our C99 port matches all 200 official Round-3 signed messages byte-for-byte.
4. **Automate traceability with body checks.** Checking only that a function name exists in a file is weak; verifying the test body actually invokes it caught real gaps.
