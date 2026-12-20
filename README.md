# Falcon in Portable C99

An educational, from-specification implementation of the [Falcon](https://falcon-sign.info/) post-quantum signature scheme (v1.2) in portable C99 with zero external cryptographic dependencies.

> **Security Warning:** This implementation is strictly for **educational and research purposes**. It is **not** production cryptography and is **not** hardened against side-channel or fault-injection attacks. Do not use it to protect real keys or data.

This project is being built with AI assistance and human review, following the official Falcon specification (`falcon.pdf`) step by step, with tests written before implementation code.

## Project Documentation

- [docs/SPEC_NOTES.md](docs/SPEC_NOTES.md) — Detailed notes on all numbered algorithms, tables, encodings, formulas, and observed spec discrepancies.
- [docs/IMPLEMENTATION_PLAN.md](docs/IMPLEMENTATION_PLAN.md) — Architecture, data representations, function inventory, spec traceability matrix, and error analysis.
- [docs/PROGRESS.md](docs/PROGRESS.md) — Phase-by-phase status, approved design decisions, and audit results.
- [docs/DESIGN.md](docs/DESIGN.md) — Design notes, measured limits (keygen scratch & timing), and spec observations.

## Known Limits (Key Generation)

- Caller-provided scratch buffer (`FALCON_KEYGEN_SCRATCH_SIZE(logn)`, zero heap): **1.0 MiB** for Falcon-512 (measured HWM ~43.1%) and **1.5 MiB** for Falcon-1024 (measured HWM ~50.3%).
- Portable eq. (3.29) keygen speed (`-O2`): **~135 ms/key** for Falcon-512 and **~373 ms/key** for Falcon-1024 (see [docs/DESIGN.md](docs/DESIGN.md) for breakdown vs reference C).

## Prerequisites

- C99 compiler (`gcc`) with `-lm`
- `make`, `bash`, `python3`, `gcov`
- `curl`, `unzip`, `git` (for fetching official reference sources)

## Fetching Reference Sources

Download the official Falcon specification, Round 3 KAT/submission package, updated reference C implementation (`Falcon-impl-20211101`), and Python oracle (`falcon.py`) into `refs/` with SHA-256 verification:

```bash
chmod +x tools/fetch_refs.sh
./tools/fetch_refs.sh
```

The `refs/` directory is excluded from version control via `.gitignore`.

## Building, Testing, and Auditing

Run the fast unit test suite (`-std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O2`):

```bash
make test
```

Run the extended keygen tests (including Falcon-512/1024 statistics and filter pass rates):

```bash
make test-long
```

Run the test suite under AddressSanitizer and UndefinedBehaviorSanitizer:

```bash
make san
```

Run the full repository audit (forbidden-token scan, disabled-test scan, undefined-symbol check with `-Wl,--no-undefined`, declared-function and caller checks, and `gcov` line coverage >= 95% with zero uncovered functions):

```bash
make audit
```

## License

Released under the [MIT License](LICENSE).
