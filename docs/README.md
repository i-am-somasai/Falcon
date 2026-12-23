# Documentation Index

This repository implements **Falcon v1.2 (Round 3)** (`falcon.pdf`, 2020-10-01) in portable C99 for educational and research purposes. It is **not** FN-DSA / FIPS 206 compliant and is **not** audited for production use.

## Public Documentation

| Document | Contents |
|---|---|
| [../README.md](../README.md) | Project overview, quick start, results summary, pipelines, troubleshooting |
| [BACKGROUND.md](BACKGROUND.md) | Plain-English introduction to Falcon, formulas, and glossary |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Module dependencies, data layouts, memory model, API flows |
| [DESIGN.md](DESIGN.md) | Implementation choices, measured limits, constant-time notes, and spec discrepancies |
| [API.md](API.md) | Complete reference for `include/falcon.h` (functions, macros, error codes) |
| [RESULTS.md](RESULTS.md) | Full verification tables and figures generated from [data/results.json](data/results.json) |
| [REPRODUCE.md](REPRODUCE.md) | Step-by-step replication across Linux, macOS, and Windows (WSL2) |
| [DEVELOPMENT_JOURNEY.md](DEVELOPMENT_JOURNEY.md) | Bugs hit, fixes, lessons learned, AI-assisted engineering workflow |
| [SECURITY.md](SECURITY.md) | Threat model, measured constant-time scope, explicit non-goals |
| [BENCHMARKS.md](BENCHMARKS.md) | Benchmark method, Opt 1–3 progression, reference comparison |
| [FUZZING.md](FUZZING.md) | 80M-exec mutational fuzzing and 400k differential verification |
| [STATIC_ANALYSIS.md](STATIC_ANALYSIS.md) | Strict warnings, `-fanalyzer`, and the 8 remaining uncovered lines |
| [TRACEABILITY.md](TRACEABILITY.md) | Auto-generated, body-verified spec → code → test matrix |
| [EVIDENCE_MANIFEST.md](EVIDENCE_MANIFEST.md) | Claim → raw log → commit provenance table |
| [FINAL_REPORT.md](FINAL_REPORT.md) | Release verification summary and unresolved items |

## Internal Working Notes

| Document | Contents |
|---|---|
| [SPEC_NOTES.md](SPEC_NOTES.md) | Section-by-section notes on `falcon.pdf` (Algs. 1–18, Tables 3.1–3.3) |
| [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md) | Original Phase 0 design plan and function inventory |
| [PROGRESS.md](PROGRESS.md) | Chronological phase-by-phase development log (historical numbers labelled) |
