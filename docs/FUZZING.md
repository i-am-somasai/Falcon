# Fuzzing & Differential Verification

Date: 2026-12-20
Compiler: `gcc (GCC) 16.2.0` (`-O2 -g -fsanitize=address,undefined -fno-omit-frame-pointer`)
CPU: `AMD Ryzen 5 5500U with Radeon Graphics`
Seed: `0xd1b54a32d192ed03`
Raw evidence: [stage_d_fuzz_10m.txt](evidence/stage_d_fuzz_10m.txt), [stage_d_diff_verify.txt](evidence/stage_d_diff_verify.txt)

## Fuzzer Design

Because neither `libFuzzer` (`clang`) nor `AFL++` is installed in this environment, [tools/fuzz_falcon.c](../tools/fuzz_falcon.c) implements a deterministic mutational fuzzer compiled under **ASan + UBSan** using seeded `xorshift64` with:
- Single-bit flips, random byte replacements, insertions, deletions, splices, and dictionary overwrites of Falcon header/boundary bytes ([fuzz_corpus/falcon.dict](../fuzz_corpus/falcon.dict)).
- Corpus seeded with valid Falcon-512 and Falcon-1024 keys, compressed (`0x30+logn`), uncompressed (`0x50+logn`), minimal Golomb-Rice bodies, and NIST signed messages.
- Inline property assertions on **every accepted input**:
  - Canonical decoders (`pk_decode`, `sk_decode`, `comp_decode` minimal, `uncomp_decode`, `nist_unpack`) satisfy `encode(decode(x)) == x` byte-for-byte.
  - `sig_decode` never accepts two distinct encodings of the same `(nonce, s2)`.
  - `verify` and `nist_open` never accept a mutated signature/signed message of a valid `(pk, msg)` unless byte-identical to the original.

## Full Local Run (`make fuzz` — 80,000,000 total executions)

| # | Target | Executions | Accepted | Elapsed (s) | Property Check | Result |
|---:|---|---:|---:|---:|---|---|
| 1 | `pk_decode` | `10,000,000` | `1,999,489` | `20.00` | `encode(decode(x)) == x` | **PASS (0 crashes)** |
| 2 | `sk_decode` | `10,000,000` | `18,407` | `564.17` | `encode(decode(x)) == x` | **PASS (0 crashes)** |
| 3 | `comp_decode` (minimal) | `10,000,000` | `4,217,205` | `80.01` | `encode(decode(x)) == x` | **PASS (0 crashes)** |
| 4 | `uncomp_decode` | `10,000,000` | `4,530,192` | `34.25` | `encode(decode(x)) == x` | **PASS (0 crashes)** |
| 5 | `sig_decode` | `10,000,000` | `2,992,578` | `36.47` | Canonical + unique encoding | **PASS (0 crashes)** |
| 6 | `nist_unpack` | `10,000,000` | `2,970,166` | `48.75` | `pack(unpack(x)) == x` | **PASS (0 crashes)** |
| 7 | `verify` | `10,000,000` | `9,017` | `311.02` | Reject mutated valid sig | **PASS (0 crashes)** |
| 8 | `nist_open` | `10,000,000` | `2,601` | `561.59` | Reject mutated valid sm | **PASS (0 crashes)** |

**Total:** **`80,000,000` executions, `0` crashes, `0` ASan/UBSan reports, `0` hangs, `0` property failures.**

## Differential Verification vs `refs/falcon-impl` (`make diff-verify`)

400,000 mutated detached signatures (bit flips, truncations, trailing bytes, tail padding mutations, header mutations including `0x20/0x30/0x40/0x50`, plus 1% unmodified originals) evaluated by both our `falcon_verify` and `refs/falcon-impl`'s `falcon_verify(..., FALCON_SIG_PADDED, ...)`:

| Degree | Total | Agree | Disagree | Ours Accepted | Ref Accepted |
|---:|---:|---:|---:|---:|---:|
| Falcon-512 (`logn=9`) | `200,000` | **`200,000`** | **`0`** | `11,931` | `11,931` |
| Falcon-1024 (`logn=10`) | `200,000` | **`200,000`** | **`0`** | `9,471` | `9,471` |

## CI Configuration

`.github/workflows/ci.yml` includes the `fuzz-short` job running `make fuzz-fast` (`100,000` executions × 8 targets = `800,000` total executions under ASan+UBSan, ~21 s).
