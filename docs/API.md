# Public API Reference (`include/falcon.h`)

All declarations live in [include/falcon.h](../include/falcon.h). The library allocates **zero heap memory**; callers pass explicit scratch buffers aligned to **8 bytes** (misaligned pointers return `FALCON_ERR_BADARG`).

## Error Codes

| Macro | Value | Meaning |
|---|---:|---|
| `FALCON_OK` | `0` | Success |
| `FALCON_ERR_RANDOM` | `-1` | Randomness failure |
| `FALCON_ERR_SIZE` | `-2` | Output or scratch buffer too small |
| `FALCON_ERR_FORMAT` | `-3` | Malformed encoding / bad header / non-canonical input |
| `FALCON_ERR_BADSIG` | `-4` | Valid encoding, but signature verification failed |
| `FALCON_ERR_BADARG` | `-5` | Invalid argument (`NULL`, bad `logn`, misaligned `scratch`, invalid key) |
| `FALCON_ERR_INTERNAL` | `-6` | Internal convergence/limit error (e.g. `Reduce` cap) |

## Size & Scratch Macros

| Macro | Falcon-512 (`logn=9`) | Falcon-1024 (`logn=10`) |
|---|---:|---:|
| `FALCON_PK_SIZE(logn)` | `897 B` | `1,793 B` |
| `FALCON_SK_SIZE(logn)` | `1,281 B` | `2,305 B` |
| `FALCON_SIG_CT_SIZE(logn)` | `809 B` | `1,577 B` |
| `FALCON_512_SIG_SIZE` / `FALCON_1024_SIG_SIZE` | `666 B` | `1,280 B` |
| `FALCON_512_NIST_BYTES` / `FALCON_1024_NIST_BYTES` | `690 B` | `1,330 B` |
| `FALCON_KEYGEN_TMP_SIZE(logn)` | `1,048,576 B` | `1,572,864 B` |
| `FALCON_SIGN_TMP_SIZE(logn)` | `78,848 B` | `157,696 B` |
| `FALCON_EXPAND_TMP_SIZE(logn)` | `33,792 B` | `67,584 B` |
| `FALCON_PK_FROM_SK_TMP_SIZE(logn)` | `5,120 B` | `10,240 B` |
| `FALCON_VERIFY_TMP_SIZE(logn)` | `4,096 B` | `8,192 B` |

Note: `falcon_sign` and `falcon_nist_sign` require `falcon_ffldl_treesize(logn) * sizeof(double) + FALCON_SIGN_TMP_SIZE(logn)` bytes (`5,120 * 8 + 78,848 = 119,808 B` for 512; `11,264 * 8 + 157,696 = 247,808 B` for 1024) — callers allocating `FALCON_KEYGEN_TMP_SIZE(logn)` have ample room for every operation.

## Functions

- `int falcon_get_params(unsigned logn, falcon_params *out)` — Populates sizes, `sigma`, `sigma_min`, `sqnorm_bound`, `max_fg_bits`. Only `logn = 9, 10` are accepted unless compiled with `-DFALCON_TEST_PARAMS` (which enables test-only `logn = 3..8`; **no cryptographic security**).
- `int falcon_keygen(unsigned logn, uint8_t *pk, size_t pk_len, uint8_t *sk, size_t sk_len, const uint8_t *seed, size_t seed_len, void *scratch, size_t sc_len)` — Generates `(pk, sk)` deterministically from `seed` via SHAKE256 → ChaCha20 PRNG.
- `int falcon_pk_from_sk(uint8_t *pk, size_t pk_len, const uint8_t *sk, size_t sk_len, void *scratch, size_t sc_len)` — Decodes `sk`, recomputes `G`, checks `f` invertible, encodes `h = g/f mod q`.
- `int falcon_expand_sk(falcon_expanded_sk *esk, const uint8_t *sk, size_t sk_len, void *scratch, size_t sc_len)` — Precomputes `G` and the normalized `ffLDL*` tree for repeated signing. Wipe `esk` with `falcon_memzero` when done.
- `int falcon_sign(uint8_t *sig, size_t *sig_len, const uint8_t *msg, size_t msg_len, const uint8_t *sk, size_t sk_len, const uint8_t *seed, size_t seed_len, void *scratch, size_t sc_len)` — Emits a fixed-size compressed (`cc=01`) detached signature.
- `int falcon_sign_expanded_api(uint8_t *sig, size_t *sig_len, const uint8_t *msg, size_t msg_len, const falcon_expanded_sk *esk, const uint8_t *seed, size_t seed_len, void *scratch, size_t sc_len)` — Faster repeated signing using `esk`.
- `int falcon_verify(const uint8_t *sig, size_t sig_len, const uint8_t *msg, size_t msg_len, const uint8_t *pk, size_t pk_len, void *scratch, size_t sc_len)` — Accepts canonical compressed (`0x30+logn`) and uncompressed (`0x50+logn`, decode-only) detached signatures.
- `int falcon_nist_sign(...)` / `int falcon_nist_open(...)` — Round-3 NIST signed-message framing (`esig_len || nonce || msg || 0x20+logn || minimal_s2`).
- `void falcon_memzero(void *ptr, size_t len)` — Non-optimizable secret buffer wipe (`volatile uint8_t *`).
- `falcon_shake256_{init,inject,flip,extract,oneshot,wipe}` — Public SHAKE256 streaming/one-shot interface.

## RNG & Thread-Safety Requirements

- **Unique seed per signature:** Callers must supply fresh cryptographically secure entropy (`>= 32` bytes recommended) on every signing call. Reusing `(sk, msg, seed)` leaks nonce/randomness reuse.
- **Thread safety:** All functions are pure and reentrant with respect to global state (no mutable globals in `src/`). Concurrent calls are safe provided each thread uses distinct output, `scratch`, and `esk` (read-only sharing of `pk` and `esk` is safe).
- **Signature format note:** `falcon_sign` and `falcon_sign_expanded_api` always emit compressed (`cc=01`) signatures. Uncompressed 12-bit (`cc=10`) signatures are **decode-only** in the public API.
