# Background: How Falcon Works

Falcon (Fast-Fourier Lattice-based Compact Signatures over NTRU) is a post-quantum digital signature scheme selected by NIST for standardization (to be published as FN-DSA / FIPS 206; not yet published as of December 2026). This repository implements **Falcon v1.2 (Round 3)** (`falcon.pdf`, 2020-10-01) and is **not** FN-DSA / FIPS 206 compliant.

## The Four Building Blocks

1. **NTRU lattices over `Z[x]/(x^n + 1)`:**
   Working in the negacyclic ring modulo `ϕ(x) = x^n + 1` (`n = 512` or `1024`) and modulus `q = 12289`, key generation finds four short integer polynomials `(f, g, F, G)` satisfying the NTRU equation:
   $$f G - g F = q \pmod{x^n + 1}.$$
   The public key is the single polynomial $h = g f^{-1} \bmod (x^n + 1, q)$. Finding `(f, g, F, G)` from `h` is believed to be hard even for quantum computers.

2. **GPV hash-and-sign:**
   To sign a message `m` with a fresh 40-byte nonce `r`, the signer hashes `r || m` to a polynomial `c` mod `q` (`HashToPoint`, Alg. 3). A valid signature is a short pair `(s1, s2)` such that:
   $$s_1 + s_2 h \equiv c \pmod{q}, \qquad \|s_1\|^2 + \|s_2\|^2 \le \lfloor \beta^2 \rfloor.$$
   Only `r` and `s2` are transmitted; the verifier recomputes $s_1 = c - s_2 h \bmod q$, center-lifts `s1` into `(-q/2, q/2]`, and checks the norm bound.

3. **Fast Fourier sampling (`ffSampling`):**
   If the signer simply rounded `(c, 0)` onto the lattice, the error `(s1, s2)` would leak the geometry of the secret basis `B = [[g, -f], [G, -F]]`. Instead, Falcon computes an `ffLDL*` tree over the Gram matrix `G = B B^*` and recursively samples integer vectors from a discrete Gaussian centered at `t = (c, 0) B^{-1}` (Algs. 9, 11, 15). Because the resulting `(s1, s2)` follows a spherical Gaussian independent of `B`, signatures are statistically leak-free under the Falcon hardness model.

4. **Compact Golomb-Rice signatures:**
   Because `s2` has small Gaussian standard deviation (`σ ≈ 165.74` for Falcon-512, `168.39` for Falcon-1024), most coefficients fit in 1 sign bit + 7 low magnitude bits + a short unary quotient (`Compress` / `Decompress`, Algs. 17–18). This produces fixed detached signature sizes of **666 bytes** (Falcon-512) and **1,280 bytes** (Falcon-1024).

## Key Parameter Formulas (`falcon.pdf` §2.6, Table 3.3)

| Parameter | Falcon-512 (`logn = 9`) | Falcon-1024 (`logn = 10`) |
|---|---:|---:|
| Degree `n` | `512` | `1024` |
| Modulus `q` | `12289` | `12289` |
| Standard deviation `σ` | `165.7366171829776` | `168.38857144654395` |
| Minimum `σ_min` | `1.2778336969128337` | `1.298280334344292` |
| Squared norm bound `⌊β²⌋` | `34,034,726` | `70,265,242` |
| Public key bytes | `897` | `1,793` |
| Secret key bytes | `1,281` | `2,305` |
| Detached compressed sig bytes | `666` | `1,280` |
| Detached uncompressed sig bytes | `809` | `1,577` |
| NIST `CRYPTO_BYTES` ceiling | `690` | `1,330` |

## Glossary

- **Babai reduction (`Reduce`, Alg. 7):** Iterative size-reduction keeping intermediate `(F, G)` small during `NTRUSolve`.
- **`ffLDL*` tree:** Recursive FFT-domain `LDL*` decomposition of the secret Gram matrix `B B^*`.
- **GPV:** Gentry–Peikert–Vaikuntanathan trapdoor hash-and-sign framework.
- **KAT:** NIST Known Answer Test (`.rsp` file containing deterministic `seed`, `pk`, `sk`, `msg`, `sm`).
- **NTT:** Number-Theoretic Transform over `Z_{12289}[x]/(x^n + 1)` enabling `O(n log n)` modular multiplication.
- **RCDT:** Reverse Cumulative Distribution Table (Table 3.1, 18 entries scaled by `2^72`) used by `BaseSampler`.
- **RNS:** Residue Number System representing large integers via residues modulo 384 primes `< 2^31`.
- **`dudect`:** Statistical Welch's t-test timing harness checking whether two input classes execute in indistinguishable time.
