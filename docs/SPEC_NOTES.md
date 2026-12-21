# Falcon Specification Notes

Source of truth: **Falcon v1.2 — 01/10/2020** (`refs/falcon.pdf`, 67 pages; fetched via `tools/fetch_refs.sh`, optionally extracted to gitignored `docs/falcon.txt` with `pdftotext`).
Supplementary official sources from `https://falcon-sign.info/`:
- `refs/falcon-round3/` (NIST Round 3 package: `KAT/`, `Reference_Implementation/`, `Supporting_Documentation/additional/parameters.py`, `test-vector-sampler-falcon{512,1024}.txt`)
- `refs/falcon-impl/Falcon-impl-20211101/` (updated reference C implementation with the 2021-11-01 `shake256_init_prng_*` fix)
- `refs/falcon.py/` (Python oracle)

---

## 1. Mathematical Setting & Parameter Formulas

### 1.1 Algebraic Setting (§2.3, §3.1–§3.4, pp. 12–27)
- Cyclotomic polynomial: `ϕ(x) = x^n + 1`, where `n = 2^κ` (`1 ≤ κ ≤ 10`).
- Prime modulus: `q = 12289 = 12 · 1024 + 1` (eq. (2.10), p. 18), satisfying `q ≡ 1 (mod 2n)` for all `n ≤ 2048`. `φ(q) = q - 1 = 3 · 2^12`.
- Working rings:
  - `Z[x]/(ϕ)` for unbounded integer polynomials (and `R[x]/(ϕ)` / `Q[x]/(ϕ)` for FFT/real polynomials).
  - `Z_q[x]/(ϕ)` for public key `h` and hashed message `c`.
- Hermitian adjoint (eq. (3.6), p. 23): for `a = ∑_{i=0}^{n-1} a_i x^i`, `a⋆ = a_0 - ∑_{i=1}^{n-1} a_i x^{n-i}`. On complex roots `ζ` of `ϕ`, `a⋆(ζ) = conj(a(ζ))`. For matrices, `(B⋆)_{i,j} = (B_{j,i})⋆` (eq. (3.7)).
- Inner product & norm (eq. (3.8)–(3.10), p. 24):
  - `⟨a, b⟩ = (1/n) ∑_{ϕ(ζ)=0} a(ζ) conj(b(ζ)) = ∑_{i=0}^{n-1} a_i b_i`, `‖a‖ = √⟨a, a⟩`.
- NTRU equation (eq. (2.1), (3.3), (3.15)): `fG - gF = q mod ϕ` (over `Z[x]/(ϕ)`, exact integers, **not** mod `q`).
- Public key relation (eq. (3.17)): `h = g · f^{-1} mod (ϕ, q)`.
- Secret basis (eq. (2.2), (3.2), (3.27)): `B = [[g, -f], [G, -F]]`, orthogonal to public basis `A = [1, h⋆]` (or `[-h, I_n; q I_n, 0]` depending on sign convention; note `g - f·h ≡ 0 (mod q)` and `G - F·h ≡ q·f^{-1} - ...`).
  - Check row-vector orthogonality with `A_pub = [1, h]` in eq. (2.2)/(3.2): `B · [1, h⋆]⋆ = [g - f·h, G - F·h] = [0, q·f^{-1}] ≡ 0 (mod q)`.
  - Inverse basis in FFT domain: since `det(B) = -gF + fG = q`, `B^{-1} = (1/q) [[-F, f], [-G, g]]`. Thus `(c, 0) · B^{-1} = (-(c/q)·F, (c/q)·f)`, matching Algorithm 10 line 3.
- Gram matrix: `G = B B⋆ = [[gg⋆ + ff⋆, gG⋆ + fF⋆], [Gg⋆ + Ff⋆, GG⋆ + FF⋆]]` (self-adjoint; diagonal elements satisfy `d⋆ = d`, so their FFT representations are purely real).
- Gram-Schmidt norm (eq. (3.13), (3.28)):
  `γ = max( ‖(g, -f)‖, ‖(q f⋆ / (ff⋆ + gg⋆), q g⋆ / (ff⋆ + gg⋆))‖ )`.
- Field norm `N_{L/K}` from `L = Q[x]/(x^n + 1)` to `K = Q[x]/(x^{n/2} + 1)` (eq. (3.25)–(3.26), p. 30):
  - Coefficient form: `N(f) = f_0^2 - x f_1^2`, where `(f_0, f_1) = split(f)`.
  - Multiplicative / NTT form: `N(f)(x^2) = f(x) · f(-x)`, i.e., `f'(ω^2) = f(ω) f(-ω)`.

### 1.2 General Parameter Formulas for Any Degree `n = 2^κ` (§2.6, pp. 17–19; `parameters.py`)
Given ring degree `n = 2^κ`, max signing queries `Q_s = 2^64`, and target security `λ = max(2, n/4)` (giving `λ = 128` for `n = 512`, `λ = 256` for `n = 1024`):
- `q = 12289` (eq. (2.10))
- `‖B‖_GS ≤ 1.17 √q` (eq. (2.11))
- `σ_{f,g} = 1.17 √(q / (2n))` (eq. (2.12))
- Keygen sub-Gaussian sampling (eq. (3.29), p. 34): `z = ∑_{i=1}^{4096/n} z_i`, `z_i ← SamplerZ(0, σ*)` with `σ* = 1.17 √(q / 8192) ≈ 1.4330098052877311 ≤ σ_max`.
- `ε = 1 / √(Q_s · λ)` (§2.6, p. 19)
- Smoothing parameter (normalized): `η_ε(Z^{2n}) = (1/π) √(ln(4n(1 + 1/ε)) / 2)`
- Signature standard deviation (eq. (2.13)): `σ = η_ε(Z^{2n}) · 1.17 √q`
- Minimum integer sampler std dev (`parameters.py`): `σ_min = σ / (1.17 √q) = η_ε(Z^{2n})`
- Maximum integer sampler std dev (Table 3.3, `parameters.py`): `σ_max = 1.8205`
  - Safety check: `σ_min · 1.17^2 ≤ σ_max` (for `n=512`: `1.7492 ≤ 1.8205`; for `n=1024`: `1.7772 ≤ 1.8205`).
- Tailcut rate & max signature norm (eq. (2.14)): `β = τ_sig · σ · √(2n)` with `τ_sig = 1.1`. Acceptance condition: `‖(s_1, s_2)‖^2 ≤ ⌊β^2⌋`.
- Rejection rate upper bound (eq. (2.15)): `P[‖(s_1, s_2)‖^2 > ⌊β^2⌋] ≤ τ_sig^{2n} · exp(n · (1 - τ_sig^2))`.

### 1.3 Parameter Table — Table 3.3 (§3.13, p. 51) + Reduced Test-Only Degrees

| Parameter | Falcon-512 (Std) | Falcon-1024 (Std) | Notes |
|---|---|---|---|
| Target NIST Level | I (`λ = 128`) | V (`λ = 256`) | §2.6 |
| Ring degree `n` | `512` (`κ = 9`) | `1024` (`κ = 10`) | eq. (2.8)–(2.9) |
| Modulus `q` | `12289` | `12289` | eq. (2.10) |
| `σ` | `165.736617183` | `168.388571447` | eq. (2.13) |
| `σ_min` | `1.277833697` | `1.298280334` | Table 3.3 |
| `σ_max` | `1.8205` | `1.8205` | Table 3.3 |
| `⌊β^2⌋` | `34 034 726` | `70 265 242` | eq. (2.14) |
| Public key bytelength | `897` | `1 793` | `1 + ⌈14n/8⌉` |
| Private key bytelength (NIST) | `1 281` | `2 305` | `1 + (2·fg_bits + 8)·n/8` |
| Signature bytelength `sbytelen` | `666` | `1 280` | header + 40B salt + compressed `s_2` |
| NIST `CRYPTO_BYTES` | `690` | `1 330` | `api.h` (max unpadded sm overhead) |
| Key-recovery BKZ `B` / Core-SVP (C/Q) | `458` / `133` / `121` | `936` / `273` / `248` | Table 3.3, eq. (2.3) |
| Forgery BKZ `B` / Core-SVP (C/Q) | `411` / `120` / `108` | `952` / `277` / `252` | Table 3.3, eq. (2.4) |

Test-only reduced degrees (computed by the exact formulas above, verified against `parameters.py` & `refs/falcon.py/falcon.py`):

| `n` (test-only) | `λ` | `σ_{f,g}` | `σ` | `σ_min` | `⌊β^2⌋` | `sbytelen` |
|---:|---:|---:|---:|---:|---:|---:|
| 8 | 2 | 32.425310426 | 148.835875931 | 1.147528535 | 428865 | 52 |
| 16 | 4 | 22.928156885 | 151.783407138 | 1.170254079 | 892039 | 63 |
| 32 | 8 | 16.212655213 | 154.674779460 | 1.192546636 | 1852696 | 82 |
| 64 | 16 | 11.464078442 | 157.513085550 | 1.214430051 | 3842630 | 122 |
| 128 | 32 | 8.106327607 | 160.301144220 | 1.235926057 | 7959734 | 200 |
| 256 | 64 | 5.732039221 | 163.041533226 | 1.257054528 | 16468416 | 356 |

*Note on eq. (2.6) vs Table 3.3 / `parameters.py`:* eq. (2.6) (p. 15) prints `⌊0.262 · B⌋`, while `parameters.py` uses `0.265` and produces the exact Table 3.3 numbers (`⌊0.265·411⌋ = 108`, `⌊0.265·458⌋ = 121`, `⌊0.265·936⌋ = 248`, `⌊0.265·952⌋ = 252`).

---

## 2. Numbered Algorithms (1–18)

### Algorithm 1 — `splitfft(FFT(f))` (§3.6, p. 29)
- **Inputs:** `FFT(f) = (f(ζ))_ζ` for `f ∈ Q[x]/(x^n + 1)` (FFT representation).
- **Outputs:** `(FFT(f_0), FFT(f_1))` where `f_0, f_1 ∈ Q[x]/(x^{n/2} + 1)` satisfy `f(x) = f_0(x^2) + x f_1(x^2)`.
- **Steps:** For each root `ζ` of `x^n + 1` with `Im(ζ) > 0` (`ζ = exp(i(2k+1)π/n)`, `0 ≤ k < n/2`):
  1. `ζ' = ζ^2` (a root of `x^{n/2} + 1`).
  2. `f_0(ζ') = (1/2) [f(ζ) + f(-ζ)]`.
  3. `f_1(ζ') = (1/(2ζ)) [f(ζ) - f(-ζ)] = (1/2) conj(ζ) [f(ζ) - f(-ζ)]` (since `|ζ| = 1`).
- **Constants:** `1/2`, primitive roots `ζ_k = exp(i(2k+1)π/n)`.
- **Edge cases:** Root ordering must be consistent across `FFT`, `invFFT`, `splitfft`, `mergefft`. For real polynomials stored in half-spectrum form (`n/2` complex values), `f(-ζ) = f(ζ)` pairs sit at adjacent bit-reversed indices; specifically, with bit-reversed order, each butterfly pairs `(f[2k], f[2k+1])` with twiddle `conj(s)`. Note also: when splitting a self-adjoint polynomial `d` (`d⋆ = d`), `d_0` is self-adjoint (purely real in FFT), while `d_1` is general complex (its half-spectrum occupies the imaginary half of the input array).

### Algorithm 2 — `mergefft(f_0, f_1)` (§3.6, p. 29)
- **Inputs:** `FFT(f_0), FFT(f_1)` over `Q[x]/(x^{n/2} + 1)` (FFT representation).
- **Outputs:** `FFT(f)` over `Q[x]/(x^n + 1)` where `f(x) = f_0(x^2) + x f_1(x^2)`.
- **Steps:** For each root `ζ` of `x^n + 1`:
  1. `ζ' = ζ^2`.
  2. `f(ζ) = f_0(ζ') + ζ f_1(ζ')`, and symmetrically `f(-ζ) = f_0(ζ') - ζ f_1(ζ')`.
- **Constants:** Roots `ζ_k = exp(i(2k+1)π/n)`.
- **Edge cases:** Exact inverse of `splitfft`. In half-spectrum bit-reversed layout, operates on adjacent pairs `(f_0[k], f_1[k])` to produce `(f[2k], f[2k+1])`.

### Algorithm 3 — `HashToPoint(str, q, n)` (§3.7, p. 31)
- **Inputs:** Byte string `str` (typically `r ‖ m`), modulus `q ≤ 2^16` (`12289`), degree `n`.
- **Outputs:** Polynomial `c = ∑_{i=0}^{n-1} c_i x^i ∈ Z_q[x]`.
- **Steps:**
  1. `k = ⌊2^16 / q⌋` (for `q = 12289`: `k = 5`, `k · q = 61445`).
  2. `ctx = SHAKE-256-Init()`.
  3. `SHAKE-256-Inject(ctx, str)`; flip to extract mode.
  4. `i = 0`; while `i < n`:
     - Extract 16 bits `t` interpreted **big-endian** (first byte high: `t = (b0 << 8) | b1`).
     - If `t < k·q` (`t < 61445`): set `c_i = t mod q` and `i ← i + 1`.
  5. Return `c`.
- **Constants:** `q = 12289`, `k = 5`, `k·q = 61445`, rejection rate `(65536 - 61445)/65536 ≈ 6.24%`.
- **Edge cases:** Variable-time rejection loop; spec notes a non-interoperable constant-time 64-bit variant (we **must** implement Algorithm 3 for interoperability and KATs; note clearly that `HashToPoint` leaks only the public/rejection count, or if signing secret messages one should be aware of this).

### Algorithm 4 — `Keygen(ϕ, q)` (§3.8.1, p. 33)
- **Inputs:** `ϕ = x^n + 1`, modulus `q = 12289`.
- **Outputs:** Secret key `sk = (B̂, T)` (and compact `(f, g, F, G)`), public key `pk = h`.
- **Steps:**
  1. `(f, g, F, G) ← NTRUGen(ϕ, q)`.
  2. `B ← [[g, -f], [G, -F]]`.
  3. `B̂ ← FFT(B)` (component-wise).
  4. `G ← B̂ × B̂⋆` (Gram matrix in FFT domain).
  5. `T ← ffLDL⋆(G)`.
  6. For each leaf `leaf` of `T`: `leaf.value ← σ / √(leaf.value)`.
  7. `sk ← (B̂, T)`.
  8. `h ← g · f^{-1} mod (ϕ, q)`.
  9. `pk ← h`. Return `(sk, pk)`.
- **Constants:** `σ` from Table 3.3 (or eq. (2.13) for reduced degrees).
- **Edge cases:** In the reference C implementation, leaves store `√(leaf.value) / σ` (the reciprocal) to avoid divisions in `SamplerZ`; we may store `σ / √(leaf.value)` as in the spec (or document the reciprocal if used for performance — we will keep `σ_leaf = σ / √d` in `ffldl` API or match spec and verify exact behavior). Also validate `f, g, F, G` fit encoding bit widths!

### Algorithm 5 — `NTRUGen(ϕ, q)` (§3.8.2, p. 34)
- **Inputs:** `ϕ = x^n + 1` of degree `n`, modulus `q = 12289`.
- **Outputs:** Polynomials `f, g, F, G ∈ Z[x]/(ϕ)` with `fG - gF = q mod ϕ`.
- **Steps:**
  1. `σ_{f,g} ← 1.17 √(q / (2n))`.
  2. For `i = 0 .. n-1`: sample `f_i, g_i ← D_{Z, σ_{f,g}, 0}`. Two methods appear in the official sources:
     - **Spec eq. (3.29) (p. 34):** sum `4096/n` calls to `SamplerZ(0, σ*)` with `σ* = 1.17 √(q/8192) ≈ 1.4330098052877311 ≤ σ_max`.
     - **Reference C (`refs/falcon-impl/Falcon-impl-20211101/keygen.c`, lines 2266–2345, 4094–4130):** precomputed 27-entry 63-bit CDF table `gauss_1024_12289[]` for `σ = 1.17 √(q/2048)` (`n = 1024`), summing `2^{10 - logn}` sub-samples per coefficient (`2` for Falcon-512, `1` for Falcon-1024). Each sub-sample draws two 64-bit LE words from SHAKE-256 (first word selects sign `neg` and `P(x=0)`; second word scans `gauss_1024_12289[1..26]` in constant time). `poly_small_mkgauss` rejects coefficients outside `[-127, 127]` and rejects the final coefficient if the coefficient sum modulo 2 is 0 (ensuring odd resultant). Because of this difference from eq. (3.29), byte-exact keygen reproduction of NIST KATs is out of scope; our implementation uses eq. (3.29) and documents the reference sampling method here.
  3. Check `f, g` fit within `max_fg_bits` (strictly excluding `-2^{b-1}`). If not, restart.
  4. Check `NTT(f)` contains no `0` (so `f` is invertible mod `(ϕ, q)`). If it does, restart.
  5. Check exact integer squared norm `‖(g, -f)‖^2 ≤ ⌊1.17^2 · q⌋` (`≤ 16822` for `q = 12289`, since `1.17^2 · 12289 = 16822.4121`) before running the FFT Gram-Schmidt check. If `> 16822`, restart.
  6. Compute `γ = max( ‖(g, -f)‖, ‖(q f⋆ / (ff⋆ + gg⋆), q g⋆ / (ff⋆ + gg⋆))‖ )` via FFT. If `γ > 1.17 √q`, restart.
  7. Check `Res(f, ϕ)` and `Res(g, ϕ)` are both odd (sum of coefficients mod 2 == 1, §4.4.2 p. 57). If not, restart.
  8. `(F, G) ← NTRUSolve_{n,q}(f, g)`. If `(F, G) = ⊥`, restart.
  9. Return `(f, g, F, G)`.
- **Constants:** `1.17`, `1.17 √q ≈ 129.6960755`, `1.17^2 · q = 16822.4121`, `σ* = 1.17 √(q/8192) ≈ 1.4330098052877311`.
- **Edge cases:** Verify `f, g, F, G` fit in the secret-key trimmed bit ranges (strictly excluding `-2^{b-1}`), and explicitly verify `fG - gF = q` in exact integer arithmetic (restarting on any out-of-range `F, G` or mismatch).

### Algorithm 6 — `NTRUSolve_{n,q}(f, g)` (§3.8.2, p. 35)
- **Inputs:** `f, g ∈ Z[x]/(x^n + 1)` with `n = 2^κ`, modulus `q`.
- **Outputs:** `(F, G) ∈ Z[x]/(x^n + 1)^2` satisfying `fG - gF = q mod (x^n + 1)`, or `⊥`.
- **Steps:**
  1. **Base case `n = 1`:** Compute `u, v ∈ Z` such that `u f - v g = gcd(f, g)` (extended GCD / binary GCD, §4.4.3 pp. 59–60). If `gcd(f, g) ≠ 1`, return `⊥`. Otherwise return `(vq, uq)`.
  2. **Recursive case `n > 1`:**
     - `f' ← N(f)`, `g' ← N(g)` in `Z[x]/(x^{n/2} + 1)`.
     - `(F', G') ← NTRUSolve_{n/2, q}(f', g')`. (If `⊥`, propagate `⊥` immediately — note the PDF pseudocode omits this check on line 10.)
     - Lift: `F(x) ← F'(x^2) · g(-x)`, `G(x) ← G'(x^2) · f(-x)` in `Z[x]/(x^n + 1)`.
     - Check identity mathematically: `fG - gF = f(x)f(-x)G'(x^2) - g(x)g(-x)F'(x^2) = f'(x^2)G'(x^2) - g'(x^2)F'(x^2) = q`.
     - Call `Reduce(f, g, F, G)`.
     - Return `(F, G)`.
- **Constants:** None beyond `q = 12289` and recursion bounds (see §4.4.3 coefficient-size table, p. 59).
- **Edge cases:**
  - Coefficients grow exponentially with depth up to ~9403 bits at depth 9 (`F, G` before reduction for `n = 1024`) and ~6320 bits at depth 10 (`f, g, F, G`). Arbitrary-precision integers (`bigint`) are mandatory.
  - Base case `gcd(f, g) = q` is also rejected (returning `⊥`).
  - Handle negative `f, g` cleanly in extended GCD.
  - Propagate `⊥` from recursive call (spec typo on line 10).

### Algorithm 7 — `Reduce(f, g, F, G)` (§3.8.2, p. 35; Babai's reduction §4.4.3, pp. 60–61)
- **Inputs:** Polynomials `f, g, F, G ∈ Z[x]/(ϕ)` (potentially bigint coefficients).
- **Outputs:** Reduced `(F, G)` with respect to `(f, g)` preserving `fG - gF = q`.
- **Steps:** Loop:
  1. Compute floating-point scaled copies `ḟ, ġ, Ḟ, Ġ` such that max coeff fits IEEE 754 `double` exponent range with common scale factor (scaling `F, G` down by `2^s` relative to `f, g`, keeping track of exponent difference `e_FG - e_fg`!).
  2. In FFT domain, compute `k_real = (Ḟ ḟ⋆ + Ġ ġ⋆) / (ḟ ḟ⋆ + ġ ġ⋆)`.
  3. Transform back to coefficient domain and round to integer polynomial `k = ⌊k_real⌉` (scaling back by `2^Δ`, or shifting `k` by `Δ` bits when `e_FG - e_fg > 0` so each iteration reduces `F, G` by ~30 bits!).
  4. Perform **exact** bigint subtraction: `F ← F - (k << shift) · f`, `G ← G - (k << shift) · g`.
  5. Repeat while `k ≠ 0` and max coefficient size strictly shrinks.
- **Constants:** Scaling step ~30 bits/iter (§4.4.3, p. 61; `double` has 53-bit significand so leaving ~23 bits margin for FFT error).
- **Edge cases:** At high degree (`n = 512, 1024`) coefficients fit in 1–2 limbs; at low degree (`n = 2..64`), `F, G` can be up to ~9500 bits so naive `double` conversion overflows without exponent tracking! Return failure if size fails to converge within iteration limit.

### Algorithm 8 — `LDL⋆(G)` (§3.8.3, p. 37)
- **Inputs:** Full-rank self-adjoint `2×2` matrix `G ∈ FFT(Q[x]/(ϕ))^{2×2}`.
- **Outputs:** `L = [[1, 0], [L_{10}, 1]]`, `D = [[D_{00}, 0], [0, D_{11}]]` in FFT domain such that `G = L D L⋆`.
- **Steps:**
  1. `D_{00} ← G_{00}`.
  2. `L_{10} ← G_{10} / G_{00}` (pointwise complex division; note `G_{00}` is purely real and strictly positive).
  3. `D_{11} ← G_{11} - L_{10} ⊙ L_{10}⋆ ⊙ G_{00}` (equivalently `G_{11} - G_{10} ⊙ G_{10}⋆ / G_{00}`; purely real).
  4. Return `(L, D)`.
- **Edge cases:** For self-adjoint input `G = [[g00, g01], [g01⋆, g11]]`, note `G_{10} = g01⋆ = conj(g01)` so `L_{10} = G_{10} / G_{00}` is the conjugate of `g01 / g00`. Be careful about sign/conjugation convention between `G_{10}` and `G_{01}`!

### Algorithm 9 — `ffLDL⋆(G)` (§3.8.3, p. 37)
- **Inputs:** Full-rank Gram matrix `G ∈ FFT(Q[x]/(x^n + 1))^{2×2}`.
- **Outputs:** Binary tree `T` of height `κ = log_2(n)`.
- **Steps:**
  1. `(L, D) ← LDL⋆(G)`.
  2. `T.value ← L_{10}`.
  3. If `n = 2`: `T.leftchild ← D_{00}`, `T.rightchild ← D_{11}` (each a real scalar, since `D_{00}, D_{11}` are self-adjoint of degree 2 ⇒ constant real value in FFT); return `T`.
     - *(Equivalently, in uniform recursive layout of size `(logn + 1) · 2^{logn}`, base case `n = 1` writes single scalar `T[0] = G_{00}[0]`.)*
  4. Else (`n > 2`):
     - `(d_{00}, d_{01}) ← splitfft(D_{00})`.
     - `(d_{10}, d_{11}) ← splitfft(D_{11})`.
     - `G_0 ← [[d_{00}, d_{01}], [d_{01}⋆, d_{00}]]`, `G_1 ← [[d_{10}, d_{11}], [d_{11}⋆, d_{10}]]` (by eq. (3.30)).
     - `T.leftchild ← ffLDL⋆(G_0)`.
     - `T.rightchild ← ffLDL⋆(G_1)`.
     - Return `T`.
- **Edge cases:** Total tree element count `s(logn) = (logn + 1) · 2^{logn}` doubles (`s(0) = 1`, `s(κ) = 2^κ + 2 s(κ-1)`). For `n = 512` (`κ = 9`): `5120` doubles (`40960` B); for `n = 1024` (`κ = 10`): `11264` doubles (`90112` B). Matches §4.3 (p. 57: "~90 kB for n = 1024").

### Algorithm 10 — `Sign(m, sk, ⌊β²⌋)` (§3.9.1, p. 39)
- **Inputs:** Message `m`, secret key `sk = (B̂, T)`, squared norm bound `⌊β²⌋`.
- **Outputs:** Signature `sig = (r, s)` of fixed byte length `sbytelen` (or NIST unpadded format).
- **Steps:**
  1. Generate random salt `r ← {0, 1}^{320}` (40 bytes) uniformly.
  2. `c ← HashToPoint(r ‖ m, q, n)`.
  3. Compute target vector `t = (-(1/q) FFT(c) ⊙ FFT(F), (1/q) FFT(c) ⊙ FFT(f))` = `(FFT(c), 0) · B̂^{-1}`.
  4. Outer loop (`do ... while s = ⊥`):
     - Inner loop (`do ... while ‖s‖^2 > ⌊β²⌋`):
       - `z ← ffSampling_n(t, T)`.
       - `s ← (t - z) B̂` (in FFT domain).
     - `(s_1, s_2) ← invFFT(s)` (round coefficients to integers; note `s_1 = c - (z_0 g + z_1 G)` and `s_2 = z_0 f + z_1 F`, so `s_1 + s_2 h ≡ c (mod ϕ, q)`).
     - `s ← Compress(s_2, 8 · sbytelen - 328)` (`328 = 8 × (1 header byte + 40 salt bytes)`).
  5. Return `sig = (r, s)` (with header byte `0x30 + logn`).
- **Constants:** `SALT_LEN = 40` bytes (`320` bits), `q = 12289`, `⌊β²⌋` from Table 3.3.
- **Edge cases:**
  - Squared norm check for `(s_1, s_2)` uses overflow-safe unsigned arithmetic (`uint32_t` with saturation/carry detection or `uint64_t`) so large `s_i` cannot wrap mod `2^32`.
  - Before narrowing floating-point candidate coefficients of `s_1` and `s_2` to `int16_t`, reject (resample) any candidate with `|s_{1,i}| > 2047` or `|s_{2,i}| > 2047` (`2047 / σ > 12.1`, probability `< 10^{-32}` per coefficient for valid Gaussian samples).
  - Computing `(s_1, s_2) = (c - rint(t0_out), -rint(t1_out))` where `(t0_out, t1_out) = invFFT(z · B̂)` is algebraically equivalent to `invFFT((t - z) B̂)` and preserves exact integer `s_1` precision.
  - For NIST API signing (`nist.c`), the nonce is sampled first, then a 48-byte seed initializes SHAKE-256 → ChaCha20 PRNG for signing.

### Algorithm 11 — `ffSampling_n(t, T)` (§3.9.2, p. 40)
- **Inputs:** `t = (t_0, t_1) ∈ FFT(Q[x]/(x^n + 1))^2`, Falcon tree `T`.
- **Outputs:** `z = (z_0, z_1) ∈ FFT(Z[x]/(x^n + 1))^2`.
- **Steps:**
  1. **Base case `n = 1`:** `σ' ← T.value`; `z_0 ← SamplerZ(t_0, σ')`; `z_1 ← SamplerZ(t_1, σ')`; return `(z_0, z_1)`.
     - Confirmed against `refs/falcon.py/ffsampling.py` (lines 208–210) and `refs/falcon-impl/sign.c` (lines 715–725): at `n = 2`, `ffSampling_2` splits `t_1` into two degree-1 scalars and passes leaf `T_1 = D_{11}` (`σ_1`) to `ffSampling_1`, and splits `t'_0` into two degree-1 scalars and passes leaf `T_0 = D_{00}` (`σ_0`) to `ffSampling_1`. Both coefficients inside a single `n = 1` call therefore share that leaf's `σ'`.
  2. **Recursive case `n > 1`:**
     - `(ℓ, T_0, T_1) ← (T.value, T.leftchild, T.rightchild)`.
     - `t_1 ← splitfft(t_1)`.
     - `z_1 ← ffSampling_{n/2}(t_1, T_1)`.
     - `z_1 ← mergefft(z_1)`.
     - `t'_0 ← t_0 + (t_1 - z_1) ⊙ ℓ`.
     - `t_0 ← splitfft(t'_0)`.
     - `z_0 ← ffSampling_{n/2}(t_0, T_0)`.
     - `z_0 ← mergefft(z_0)`.
     - Return `z = (z_0, z_1)`.
- **Edge cases:** `z_1` must be computed **before** `t'_0` and `z_0` (sequential dependency). All leaf `σ'` values satisfy `σ' ∈ [σ_min, σ_max]` (for valid keys).

### Algorithm 12 — `BaseSampler()` (§3.9.3, p. 41)
- **Inputs:** None (draws 72 bits from PRNG).
- **Outputs:** Integer `z_0 ∈ {0, ..., 18}` distributed according to `χ` with `χ(i) = 2^{-72} · pdt[i]`, satisfying `R_{513}(χ ‖ D_{Z+, σ_max}) ≤ 1 + 2^{-78}`.
- **Steps:**
  1. `u ← UniformBits(72)` (9 random bytes).
  2. `z_0 ← 0`.
  3. For `i = 0, ..., 17`: `z_0 ← z_0 + ⟦u < RCDT[i]⟧` (**constant-time** comparison, **always** scans all 18 entries, uses `RCDT`, **not** `pdt` or `cdt`).
  4. Return `z_0`.
- **Edge cases:** Must be constant-time (no early exit, no branch, no secret-indexed lookup). **Empirically verified byte order:** running Table 3.2 vectors through `refs/falcon.py/samplerz.py` confirmed that Table 3.2 and `test-vector-sampler-falcon*.txt` print the 9-byte integer `u` in **big-endian** hex (for vector 1: `0x0FC5442FF043D66E91` gives `z_0 = 3` BE vs `1` LE; all 8 tested vectors including the 2-byte `BerExp` vector 9 pass 100% BE and fail 6/8 LE). In contrast, `refs/falcon-impl/sign.c` constructs `u` from `prng_get_u64` (8 bytes LE) followed by `prng_get_u8` (byte 8 as MSB). Design decision: implement one constant-time core `falcon_base_sampler_core(uint64_t lo, uint8_t hi)`, an LE PRNG wrapper `falcon_base_sampler`, and a BE byte-array test hook `falcon_base_sampler_from_bytes`.

### Table 3.1 — `pdt`, `cdt`, `RCDT` Scaled by `2^72` (§3.9.3, p. 41)
Verified `∑_{i=0}^{18} pdt[i] = 4722366482869645213696 = 2^{72}` exactly.

| `i` | `pdt[i]` | `cdt[i]` | `RCDT[i]` |
|---:|---:|---:|---:|
| 0 | `1697680241746640300030` | `1697680241746640300030` | `3024686241123004913666` |
| 1 | `1459943456642912959616` | `3157623698389553259646` | `1564742784480091954050` |
| 2 | `928488355018011056515` | `4086112053407564316161` | `636254429462080897535` |
| 3 | `436693944817054414619` | `4522805998224618730780` | `199560484645026482916` |
| 4 | `151893140790369201013` | `4674699139014987931793` | `47667343854657281903` |
| 5 | `39071441848292237840` | `4713770580863280169633` | `8595902006365044063` |
| 6 | `7432604049020375675` | `4721203184912300545308` | `1163297957344668388` |
| 7 | `1045641569992574730` | `4722248826482293120038` | `117656387352093658` |
| 8 | `108788995549429682` | `4722357615477842549720` | `8867391802663976` |
| 9 | `8370422445201343` | `4722365985900287751063` | `496969357462633` |
| 10 | `476288472308334` | `4722366462188760059397` | `20680885154299` |
| 11 | `20042553305308` | `4722366482231313364705` | `638331848991` |
| 12 | `623729532807` | `4722366482855042897512` | `14602316184` |
| 13 | `14354889437` | `4722366482869397786949` | `247426747` |
| 14 | `244322621` | `4722366482869642109570` | `3104126` |
| 15 | `3075302` | `4722366482869645184872` | `28824` |
| 16 | `28626` | `4722366482869645213498` | `198` |
| 17 | `197` | `4722366482869645213695` | `1` |
| 18 | `1` | `4722366482869645213696` | `0` |

### Algorithm 13 — `ApproxExp(x, ccs)` (§3.9.3, p. 42)
- **Inputs:** Floating-point `x ∈ [0, ln(2)]`, `ccs ∈ [0, 1]`.
- **Outputs:** `uint64_t` integer approximation of `2^{63} · ccs · exp(-x)`.
- **Constants** (degree-12 minimax polynomial `f(x) = 2^{-63} ∑_{i=0}^{12} C[i] x^{12-i}` from [ZSS20]):
  ```
  C[0]  = 0x00000004741183A3
  C[1]  = 0x00000036548CFC06
  C[2]  = 0x0000024FDCBF140A
  C[3]  = 0x0000171D939DE045
  C[4]  = 0x0000D00CF58F6F84
  C[5]  = 0x000680681CF796E3
  C[6]  = 0x002D82D8305B0FEA
  C[7]  = 0x011111110E066FD0
  C[8]  = 0x0555555555070F00
  C[9]  = 0x155555555581FF00
  C[10] = 0x400000000002B400
  C[11] = 0x7FFFFFFFFFFF4800
  C[12] = 0x8000000000000000
  ```
- **Steps:** (correcting PDF typos `1 = 1` → `i = 1` and `C[u]` → `C[i]`)
  1. `y ← C[0]`.
  2. `z ← ⌊2^{63} · x⌋` (as `uint64_t`).
  3. For `i = 1 .. 12`: `y ← C[i] - ((z · y) >> 63)` (using portable 64×64→128 high-product; **never** relying on non-C99 `__int128`).
  4. `z ← ⌊2^{63} · ccs⌋`.
  5. `y ← (z · y) >> 63`.
  6. Return `y`.
- **Edge cases:** When `x = 0`, after the loop `y = C[12] = 2^{63}` (fits in `uint64_t`). When `ccs = 1` and `x = 0`, `(z · y) >> 63` reaches `2^{63}`; in `BerExp`, `((y << 1) - 1)` wraps cleanly in unsigned `uint64_t` modular arithmetic to `2^{64} - 1`, which is the exact saturated ceiling. Unit tests explicitly verify `(x = 0.0, ccs = 1.0)`.

### Algorithm 14 — `BerExp(x, ccs)` (§3.9.3, p. 43)
- **Inputs:** Floating-point `x ≥ 0`, `ccs ∈ [0, 1]`.
- **Outputs:** Single bit `1` with probability `≈ ccs · exp(-x)`, else `0`.
- **Steps:**
  1. `s ← ⌊x / ln(2)⌋` (correcting the PDF comment typo `x = 2^s · r`; the decomposition is `x = s · ln(2) + r`).
  2. `r ← x - s · ln(2)` (so `r ∈ [0, ln(2))`).
  3. `s ← min(s, 63)` (branchless select: `sw ^= (sw ^ 63) & -((63u - sw) >> 31)`).
  4. `z ← ((ApproxExp(r, ccs) << 1) - 1) >> s`.
  5. `i ← 64`; `do { i -= 8; w = UniformBits(8) - ((z >> i) & 0xFF); } while (w == 0 && i > 0);` (the spec explicitly permits this loop to be variable-time; we preserve its exact PRNG draw sequence and document why).
  6. Return `⟦w < 0⟧` (constant-time sign bit: `(uint32_t)w >> 31`).
- **Constants:** Full IEEE 754 doubles `ln(2) = 0x1.62e42fefa39efp-1` (`0.6931471805599453`) and `1/ln(2) = 0x1.71547652b82fep+0` (`1.4426950408889634`), matching `refs/falcon-impl`. (`refs/falcon.py/samplerz.py` uses rounded literals `0.69314718056` and `1.44269504089`; Phase 4 tests validate full IEEE doubles against all vectors in `test-vector-sampler-falcon{512,1024}.txt`.)
- **Edge cases:** `s ≥ 64` saturated to `63`. `r = 0, ccs = 1` edge case noted above. `w` is signed/unsigned 32-bit comparison where `0 - 255 = -255` has bit 31 = 1.

### Algorithm 15 — `SamplerZ(µ, σ')` (§3.9.3, p. 43)
- **Inputs:** Floating-point `µ ∈ R`, `σ' ∈ [σ_min, σ_max]` (or reciprocal `1/σ'`).
- **Outputs:** Integer `z ∈ Z` sampled from a distribution negligibly close to `D_{Z, σ', µ}`.
- **Steps:**
  1. `s ← ⌊µ⌋`, `r ← µ - s` (`r ∈ [0, 1)`).
  2. `ccs ← σ_min / σ'`.
  3. Loop forever:
     - `z_0 ← BaseSampler()` (9 random bytes).
     - `b ← UniformBits(8) & 1` (1 random byte).
     - `z ← b + (2b - 1) · z_0` (maps `z_0 ∈ {0..18}` to `z ∈ {-18..19}`, `b=0 → -z_0`, `b=1 → z_0 + 1`).
     - `x ← (z - r)^2 / (2 σ'^2) - z_0^2 / (2 σ_max^2)`.
     - If `BerExp(x, ccs) == 1`: return `z + s`.
- **Constants:** `σ_max = 1.8205`, `1 / (2 σ_max^2) = 0.15086492721911092...`, `σ_min` from Table 3.3 (or parameter formula).
- **Edge cases:** Mathematically `x ≥ 0` holds for all `r ∈ [0, 1)` and `σ' ∈ [σ_min, σ_max]`: for `z_0 = 0, b = 0`, `x = r^2 / (2σ'^2) ≥ 0`; for `b = 1`, `z - r = z_0 + (1 - r) > z_0 ≥ 0`; for `b = 0`, `|z - r| = z_0 + r ≥ z_0`. Because IEEE 754 rounding can theoretically produce `-0.0` or a sub-ULP negative value near `x = 0`, clamp `if (x < 0.0) x = 0.0` before calling `BerExp`.
- **Table 3.2 (p. 44):** 16 test vectors for `σ_min = 1.277833697` (Falcon-512), including iteration 9 which exercises the rare 2-byte `BerExp` draw (`3d5ddd46958e97630410587c`). Additional exhaustive vectors in `refs/falcon-round3/falcon-round3/Supporting_Documentation/additional/test-vector-sampler-falcon{512,1024}.txt`.

### Algorithm 16 — `Verify(m, sig, pk, ⌊β²⌋)` (§3.10.2, p. 45)
- **Inputs:** Message `m`, signature `sig = (r, s)`, public key `pk = h ∈ Z_q[x]/(ϕ)`, bound `⌊β²⌋`.
- **Outputs:** Accept (`0` / `true`) or Reject (error code / `false`).
- **Steps:**
  1. `c ← HashToPoint(r ‖ m, q, n)`.
  2. `s_2 ← Decompress(s, 8 · sbytelen - 328)` (reject if `⊥`).
  3. `s_1 ← c - s_2 · h mod (ϕ, q)` (via NTT mod `q = 12289`).
  4. Center-reduce `s_1` into `[⌈-q/2⌉, ⌊q/2⌋] = [-6144, +6144]`.
  5. Compute `‖(s_1, s_2)‖^2 = ∑ s_{1,i}^2 + ∑ s_{2,i}^2` using overflow-safe integers.
  6. Accept iff `‖(s_1, s_2)‖^2 ≤ ⌊β²⌋`.
- **Edge cases:** Reject invalid header byte, wrong length, negative zero (`-0`), nonzero padding/trailing bits, partial padding, out-of-range `s_2` coefficients (`|s_{2,i}| > 2047`), squared norm overflow, and out-of-range `h_i ≥ q`. `Verify` uses only integer arithmetic mod `q` (no floating-point).

### Algorithm 17 — `Compress(s, slen)` (§3.11.2, p. 47)
- **Inputs:** Polynomial `s = ∑_{i=0}^{n-1} s_i x^i ∈ Z[x]`, target bit length `slen`.
- **Outputs:** Bit string `str` of length `slen` bits, or `⊥` if compressed representation exceeds `slen` bits.
- **Steps:**
  1. Initialize empty bit string `str`.
  2. For `i = 0 .. n-1`:
     - Sign bit: `b = 1` if `s_i < 0`, else `0`.
     - Low 7 bits of `|s_i|`: `b_6 b_5 ... b_0` (MSB first).
     - High bits of `|s_i|`: `k = |s_i| >> 7`, encoded in unary as `0^k 1`.
     - Append `b ‖ b_6...b_0 ‖ 0^k 1` to `str`.
  3. If `|str| > slen`, return `⊥`.
  4. Pad `str` with `slen - |str|` trailing zero bits and return.
- **Edge cases:** Coefficient range check: Falcon compressed encoding forbids `|s_i| > 2047` (so `s_i ∈ [-2047, +2047]`). Coefficient `0` is encoded as `000000001` (sign bit `0`, never `1`).

### Algorithm 18 — `Decompress(str, slen)` (§3.11.3, p. 48)
- **Inputs:** Bit string `str` of length `slen` bits. (PDF Algorithm 18 swaps the `Require:`/`Ensure:` labels.)
- **Outputs:** Polynomial `s = ∑_{i=0}^{n-1} s_i x^i ∈ Z[x]`, or `⊥`.
- **Steps:**
  1. If `|str| ≠ slen`, return `⊥`.
  2. For `i = 0 .. n-1`:
     - Verify at least 9 bits remain (and no out-of-bounds read during unary scan).
     - Read sign bit `sign = str[pos]`.
     - Read low 7 bits `s'_i = ∑_{j=0}^{6} 2^{6-j} str[pos + 1 + j]`.
     - Scan unary prefix: `k = 0`; while `str[pos + 8 + k] == 0`, `k++` (must stop before end of `str`!).
     - Reconstruct `s_i = (-1)^{sign} · (s'_i + 2^7 · k)`.
     - **Canonical check:** if `s_i == 0 && sign == 1`, return `⊥` (reject negative zero `100000001`).
     - Range check: reject if `|s_i| > 2047`.
     - Advance `pos += 9 + k`.
  3. **Canonical check:** verify all remaining bits `str[pos .. slen-1]` are `0`.
  4. Return `s`.
- **Edge cases:**
  - Strict fixed-length padded signature format (`slen = 8 · sbytelen - 328`).
  - Also support unpadded variable-length compressed format for NIST API (`nist.c`) where trailing zero bits are **only** up to byte alignment (`0..7` bits, all zero) and no extra zero bytes remain.

---

## 3. Auxiliary Procedures (Unnumbered in Spec)

1. **SHAKE-256 (§3.7, p. 31; FIPS 202):**
   - Rate `r = 136` bytes (1088 bits), capacity `c = 512` bits, domain separation byte `0x1F`, padding end bit `0x80`.
   - Permutation: Keccak-`f[1600]` (24 rounds, 5×5 matrix of 64-bit lanes).
   - Operations: `init`, `inject` (absorb), `flip` (apply domain pad, switch to squeeze), `extract` (squeeze), `one-shot`, `wipe`.
2. **ChaCha20 Sampling PRNG (cross-checked with `refs/falcon.py/rng.py` & `refs/falcon-impl/rng.c`):**
   - Seeded by extracting 56 bytes from SHAKE-256 (14 little-endian `uint32_t` words `s[0..13]`).
   - Words `s[0..7]` = key (32 bytes); `s[8..11]` = nonce/IV (16 bytes); `s[12..13]` = 64-bit counter `ctr`.
   - Constants: `CW = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574}` ("expand 32-byte k").
   - State: `[CW[0..3], s[0..9], s[10] ^ ctr_lo, s[11] ^ ctr_hi]`.
   - Standard 20 rounds (10 double-rounds of column + diagonal quarter-rounds), feedforward add.
   - Refill generates 8 consecutive blocks (`ctr, ctr+1, ..., ctr+7`) into a 512-byte buffer interleaved by 32-bit word: `buf[u + 8*v] = block_u[v]` (matching AVX2 8-way layout), then increments `ctr += 8`.
   - `get_u64` refills if fewer than 9 bytes remain (drops tail bytes for parity with ref), reads 8 bytes LE.
   - `get_u8` reads 1 byte and refills if buffer hits 512.
   - `get_bytes` reads sequential bytes cleanly (fixing the missing `+ p->ptr` offset present in `refs/falcon-impl/rng.c:369`).
3. **AES-256 CTR DRBG (NIST KAT `rng.c` only, `refs/falcon-round3/KAT/generator/katrng.c`):**
   - Key (32B) + V (16B) initialized to 0; `AES256_CTR_DRBG_Update(seed_material, Key, V)` where `seed_material = entropy_input[48] ^ personalization[48]`.
   - Generate increments 128-bit big-endian `V` per block, encrypts with AES-256-ECB, updates with `provided_data = NULL`.
   - Pure portable C99 AES-256 (no OpenSSL dependency). Used exclusively for KAT harness.
4. **Secret-key completion (§3.11.5, eq. (3.35), p. 50):**
   - `G = (q + gF) / f mod (ϕ, q)`, center-reduced to `[-q/2, q/2]`, check all coefficients fit in signed 8-bit `[-127, +127]` (excluding `-128`) and verify `fG - gF = q` over `Z[x]/(ϕ)` (or mod `q` plus range check — we should verify exact `fG - gF = q` in integer/NTT check!).
5. **Modular arithmetic mod `q = 12289` (§4.2.2, pp. 55–56):**
   - `mq_add`, `mq_sub`, `mq_montymul` with `R = 2^16 mod q = 4091` and `q0i = -q^{-1} mod 2^{16} = 12287` (`12289 · 12287 ≡ -1 (mod 2^{16})`). The PDF prose on p. 56 writes `1/q mod 2^16`, omitting the minus sign required by `w = ((z * q0i) & 0xFFFF) * q; (z + w) >> 16`.
   - `mq_inv(x) = x^{q-2} mod q` (addition chain, 18 Montgomery multiplications).
   - `NTT` / `iNTT` mod `q = 12289` using primitive `2048`-th root of unity `g = 7` (`7^{2048} ≡ 1 (mod 12289)`).
6. **Binary GCD (§4.4.3, pp. 59–60):**
   - Base case `n = 1` of `NTRUSolve`. Maintains `a = f u_0 - g v_0` and `b = f u_1 - g v_1` with `u_i` reduced mod `g` and `v_i` reduced mod `f`, returning `(F, G) = (q v_0, q u_0)` when `a = b = 1` (and rejecting `gcd(f, g) ≠ 1`, including `gcd = q`). Implemented directly over base-`2^31` signed bigints (no general bigint division required).

---

## 4. Encoding Formats (§3.11, pp. 46–50)

### 4.1 Bit/Byte Ordering (§3.11.1, p. 46)
Within a byte, bits are ordered MSB-first (left-to-right, weight `128, 64, ..., 1`). Sequences not a multiple of 8 bits are padded on the right with `0` bits (MUST be zero on decode).

### 4.2 Public Key (§3.11.4, p. 49)
- Header byte: `0000nnnn` (`0x00 + logn`, `1 ≤ logn ≤ 10`).
- Body: `n` coefficients of `h` in `[0, q-1]`, each packed as **14-bit unsigned** big-endian bitstring (`14n` bits, `⌈14n/8⌉` bytes).
- Total bytes: `897` (Falcon-512), `1793` (Falcon-1024).
- Canonical decode rejects: wrong header, wrong length, any `h_i ≥ q`, nonzero padding bits (for `n < 4` where `14n` isn't byte-aligned).

### 4.3 Private Key (§3.11.5, p. 49)
- Header byte: `0101nnnn` (`0x50 + logn`, `1 ≤ logn ≤ 10`).
- Body: `f`, `g`, `F` in order (`G` is omitted and recomputed via eq. (3.35)).
- Bit width per coefficient (two's complement, **forbidding** minimum value `-2^{b-1}`):
  - `f, g`: `8` bits (`n = 2..32`, range `[-127, 127]`), `7` bits (`n = 64, 128`, range `[-63, 63]`), `6` bits (`n = 256, 512`, range `[-31, 31]`), `5` bits (`n = 1024`, range `[-15, 15]`).
  - `F`: `8` bits for all `n` (range `[-127, 127]`).
- Total bytes: `1281` (Falcon-512: `1 + 384 + 384 + 512`), `2305` (Falcon-1024: `1 + 640 + 640 + 1024`).
- Canonical decode rejects: wrong header, wrong length, forbidden `-2^{b-1}`, nonzero trailing bits, non-invertible `f` mod `q`, invalid recomputed `G` (outside `[-127, 127]`).

### 4.4 Signature (§3.11.3, pp. 47–48)
- Header byte: `0cc1nnnn`:
  - `cc = 01` → `0x30 + logn`: compressed format (`Compress`/`Decompress`, Alg. 17/18).
  - `cc = 10` → `0x50 + logn`: alternate uncompressed 12-bit signed two's complement big-endian (`[-2047, +2047]`, `-2048` forbidden; `1 + 40 + ⌈12n/8⌉` bytes = `809` for 512, `1577` for 1024).
  - `nnnn` = `logn ∈ [1, 10]`.
- Next 40 bytes: salt/nonce `r`.
- Remainder: encoded `s_2`, padded with zero bytes to fixed length `sbytelen` (`666` for 512, `1280` for 1024).
- Verifier rejects: wrong header, partial padding (either exact `sbytelen` with all-zero padding bits/bytes, or strictly unpadded if unpadded API is used), negative zero (`100000001`), nonzero trailing padding bits, `|s_{2,i}| > 2047`.

### 4.5 NIST API Signed-Message Format (§3.11.6, p. 50; verified in `nist.c`)
- `[0..1]`: 2-byte big-endian `sig_len` (includes 1-byte header + compressed `s_2`; **excludes** 40-byte nonce).
- `[2..41]`: 40-byte nonce `r`.
- `[42..42+mlen-1]`: message `m`.
- `[42+mlen .. 42+mlen+sig_len-1]`: header byte `0010nnnn` (`0x20 + logn`) + unpadded compressed `s_2` (padded only with `0..7` zero bits to byte boundary).
- Total `smlen = 2 + 40 + mlen + sig_len`.
- Maximum `sig_len` allowed by `api.h`: `CRYPTO_BYTES - 42` (`648` for Falcon-512, `1288` for Falcon-1024).

---

## 5. Spec Typos, Ambiguities & Cross-Check Notes

1. **Algorithm 13 (`ApproxExp`, p. 42):** Line 4 prints `for 1 = 1, ..., 12` and line 5 prints `C[u]`. Obviously means `for i = 1, ..., 12` and `C[i]`.
2. **Algorithm 14 (`BerExp`, p. 43):** Line 1 comment prints `x = 2^s · r`; actual decomposition is `x = s · ln(2) + r` (matches line 2).
3. **Algorithm 18 (`Decompress`, p. 48):** `Ensure:` and `Require:` labels are swapped.
4. **Algorithm 6 (`NTRUSolve`, p. 35):** Line 10 omits explicit `if (F', G') = ⊥ then return ⊥`.
5. **§4.2.2 (`mq_montymul`, p. 56):** Text says `q0i` contains `1/q mod 2^16`, whereas the formula `w = ((z * q0i) & 0xFFFF) * q; z = ((z + w) >> 16) - q` requires `q0i = -q^{-1} mod 2^16 = 12287`.
6. **eq. (2.6) vs Table 3.3 / `parameters.py`:** eq. (2.6) says `0.262 · B`, while `parameters.py` uses `0.265 · B`, producing Table 3.3.
7. **`BaseSampler` byte order (empirically verified):** Table 3.2 and `test-vector-sampler-falcon*.txt` print the 9-byte integer `u` in big-endian hex (`0x0FC5442FF043D66E91` → `z_0 = 3`; reading the same bytes LE gives `1`). `refs/falcon-impl/sign.c` constructs `u` from `prng_get_u64` (8B LE) + `prng_get_u8` (MSB). Our implementation uses one core taking `(uint64_t lo, uint8_t hi)`, an LE PRNG wrapper for production, and a BE byte-array test hook for Table 3.2 / sampler test vectors.
8. **`NTRUGen` `f, g` sampling (`refs/falcon-impl/keygen.c` vs eq. (3.29)):** The reference C implementation samples `f, g` from a 27-entry 63-bit CDF table `gauss_1024_12289[]` (`σ = 1.17 √(q/2048)`) summing `2^{10-logn}` draws per coefficient with parity enforcement in `poly_small_mkgauss`, whereas spec eq. (3.29) sums `4096/n` calls to `SamplerZ(0, σ*)`. Byte-exact keygen reproduction of NIST KATs is therefore out of scope.
9. **`ln(2)` and `1/ln(2)` precision:** `falcon.py` uses truncated `0.69314718056` / `1.44269504089`; we use full IEEE 754 doubles matching `refs/falcon-impl`, validated against `test-vector-sampler-falcon{512,1024}.txt`.
10. **Signature header `cc=10` collides numerically with private key header:** Both use `0101nnnn` (`0x50 + logn`). Safe because keys and signatures are always typed separately in APIs.
11. **`refs/falcon-impl/rng.c:369`:** omits `+ p->ptr` inside `prng_get_bytes` (unused by ref signer). Our `prng_get_bytes` handles buffer offsets properly.
