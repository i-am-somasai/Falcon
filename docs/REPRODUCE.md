# Reproducing Verification Results

## Prerequisites by Platform

- **Ubuntu / Debian:**
  ```bash
  sudo apt-get update
  sudo apt-get install -y gcc make python3 curl unzip git valgrind poppler-utils
  ```
- **Fedora:**
  ```bash
  sudo dnf install -y gcc make python3 curl unzip git valgrind poppler-utils
  ```
- **macOS (Homebrew + Command Line Tools):**
  ```bash
  xcode-select --install
  brew install gcc make python3 curl unzip
  ```
  (Note: `dudect` and `tools/check_ct_asm.sh` are x86-64 Linux tools; `tests/dudect.c` guards non-x86-64 hosts with a clear error message.)
- **Windows (WSL2 Ubuntu):** Follow the Ubuntu/Debian commands inside a WSL2 terminal.

## Step-by-Step Replication

```bash
git clone https://github.com/i-am-somasai/Falcon.git
cd Falcon
./tools/fetch_refs.sh
make test
make test-long
make san
make san-long
make test-params
make interop
make audit
make bench
make diff-verify
make fuzz-fast       # 800,000 execs (~21 s); use `make fuzz` for 80,000,000
taskset -c 0 make dudect   # x86-64 Linux only
```

`./tools/fetch_refs.sh` requires `curl`, `unzip`, `sha256sum`, `git`, and network access.

## Regenerating `results.json` and Figures

```bash
make docs
```

This runs `tools/test_collect_results.py`, `tools/collect_results.py`, and `tools/make_figures.py` using only the Python 3 standard library.

## Troubleshooting

| Symptom | Cause | Fix |
|---|---|---|
| `fetch_refs.sh` SHA-256 mismatch | Upstream file changed or partial download | Delete `refs/*.zip` / `refs/falcon.pdf` and re-run `./tools/fetch_refs.sh` |
| `dudect` prints `requires x86-64` | Non-x86-64 CPU (e.g. Apple Silicon, ARM64) | Expected; `dudect` uses `rdtsc`/`rdtscp`/`lfence` |
| `dudect` `|t|` slightly above `4.5` | CPU frequency scaling or background load | Set `performance` governor and run pinned with `taskset -c 0` on an idle core |
| `make audit` takes ~6 min | Full `long_keygen_5c` under `-O0 --coverage` | Use `make audit-fast` (~25 s) during iteration |
| `cc` used instead of `gcc` | Explicit `CC=cc` in environment | Unset `CC` or pass `CC=gcc` |
