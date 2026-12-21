# Architecture & Data Layouts

All library code lives in `src/` (14 C99 files, zero heap allocation) with a single public header [include/falcon.h](../include/falcon.h) and internal header `src/falcon_internal.h`.

> Note: Mermaid diagrams below are rendered natively on GitHub. `mermaid-cli` (`mmdc`) is not installed on the build host, so visual rendering was not locally verified.

## Module Dependency Diagram

```mermaid
flowchart TD
    API["falcon.c / include/falcon.h"] --> CODEC["codec.c (Algs. 17-18, pk/sk/sig/NIST)"]
    API --> KEYGEN["keygen.c (Algs. 5-7, complete_G)"]
    API --> FFLDL["ffldl.c (Algs. 4, 9, expand_sk)"]
    API --> SIGN["sign.c (Algs. 3, 10-11)"]
    API --> VERIFY["verify.c (Alg. 16)"]
    KEYGEN --> BIGINT["bigint.c (base-2^31 + binary GCD)"]
    KEYGEN --> RNS["rns.c (384-prime RNS/NTT)"]
    KEYGEN --> ZQ["zq.c (mod 12289 + NTT)"]
    KEYGEN --> GAUSS["gauss.c (Algs. 12-15)"]
    KEYGEN --> FFT["fft.c (Algs. 1-2, 8)"]
    FFLDL --> FFT
    FFLDL --> KEYGEN
    SIGN --> FFLDL
    SIGN --> FFT
    SIGN --> GAUSS
    SIGN --> SHAKE["shake256.c (FIPS 202 + memzero)"]
    SIGN --> PRNG["prng.c (ChaCha20)"]
    VERIFY --> ZQ
    CODEC --> KEYGEN
    PRNG --> SHAKE
    GAUSS --> PRNG
    DRBG["aes256_ctr_drbg.c (KAT only)"] --> SHAKE
```

## Memory Model & Alignment Contract

- **Zero dynamic allocation:** No function in `src/` calls `malloc`, `calloc`, `realloc`, or `free`.
- **Caller-provided scratch buffers:** Every operation accepts `(void *scratch, size_t sc_len)` sized via the `FALCON_*_TMP_SIZE(logn)` macros in `include/falcon.h`.
- **Strict 8-byte alignment:** All 8 public API entry points in `src/falcon.c` check `(((uintptr_t)scratch) & 7u) == 0u` and return `FALCON_ERR_BADARG` on misaligned pointers (tested for offsets `1..7` under UBSan).
- **Non-optimizable wiping:** Secret stack/context buffers are wiped with `falcon_memzero` (`volatile uint8_t *`).
- **Stack bounds:** `falcon_rns_ntt` / `falcon_rns_intt` use `4,096 B` stack each (non-recursive). `ntrusolve_rec` recurses to depth `logn + 1` (max 11 frames for Falcon-1024, `< 256 B` per frame).

## Data Layouts

### FFT Half-Spectrum (`double[n]`)

![FFT half-spectrum memory layout showing real parts in the first half and imaginary parts in the second half](images/fft_layout.svg)

### Normalized `ffLDL*` Tree (`double[(logn + 1) * 2^logn]`)

![ffLDL tree layout storing internal L10 polynomials and normalized sigma over sqrt(d) leaves](images/ffldl_tree_layout.svg)

### Other Representations

- **`Z_q` polynomials (`q = 12289`):** `uint16_t[n]` in `[0, 12288]`.
- **Bigint (`falcon_bi`):** sign-magnitude base-`2^31` limbs (`uint32_t *`) backed by caller scratch arenas.
- **RNS primes (`src/rns_tables.h`):** 384 primes `< 2^31`, `p ≡ 1 (mod 2048)`, pure `uint64_t` arithmetic (zero `__int128`).
- **Wire encodings (`src/codec.c`):**
  - Public key (`0x00 + logn`): 14-bit BE `h_i < 12289` (`897 B` / `1,793 B`).
  - Secret key (`0x50 + logn`): trimmed `f, g` (`6`/`5` bits) + 8-bit `F`, forbidding `-2^(b-1)` and `-128` (`1,281 B` / `2,305 B`); `G` recomputed on decode.
  - Detached compressed signature (`0x30 + logn`): 40 B nonce + zero-padded Golomb-Rice `s2` (`666 B` / `1,280 B`).
  - Detached uncompressed signature (`0x50 + logn`, decode-only in public API): 40 B nonce + 12-bit signed BE `s2` forbidding `-2048` (`809 B` / `1,577 B`).
  - NIST signed message: 2 B BE `esig_len` + 40 B nonce + `msg` + `0x20 + logn` + minimal Golomb-Rice `s2`.

## Algorithm-to-File Map

See [TRACEABILITY.md](TRACEABILITY.md) for the auto-generated, body-verified map covering all 18 numbered algorithms, Tables 3.1–3.3, auxiliary procedures, and encodings.
