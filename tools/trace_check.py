#!/usr/bin/env python3
"""
Verify spec-to-code-to-test traceability for every algorithm, table,
auxiliary procedure, and encoding in docs/SPEC_NOTES.md, and generate
docs/TRACEABILITY.md. Exits non-zero if any function or test name is missing.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (Spec Item, Section/Page, src file, function/symbol name, test file, test function name)
ENTRIES = [
    ("Algorithm 1: splitfft", "§3.6, p. 29", "src/fft.c", "falcon_fft_split", "tests/test_fft.c", "test_fft_split_merge"),
    ("Algorithm 2: mergefft", "§3.6, p. 29", "src/fft.c", "falcon_fft_merge", "tests/test_fft.c", "test_fft_split_merge"),
    ("Algorithm 3: HashToPoint", "§3.7, p. 31", "src/sign.c", "falcon_hash_to_point", "tests/test_sign.c", "test_hash_to_point_oracle"),
    ("Algorithm 4: Keygen", "§3.8.1, p. 33", "src/falcon.c", "falcon_keygen", "tests/test_codec_api.c", "test_public_api_end_to_end"),
    ("Algorithm 5: NTRUGen", "§3.8.2, p. 34", "src/keygen.c", "falcon_keygen_ntrugen", "tests/test_bigint_keygen.c", "test_ntrugen_fast_and_restarts"),
    ("Algorithm 6: NTRUSolve", "§3.8.2, p. 35", "src/keygen.c", "falcon_keygen_ntrusolve", "tests/test_bigint_keygen.c", "test_ntrugen_fast_and_restarts"),
    ("Algorithm 7: Reduce (Babai)", "§3.8.2, p. 35", "src/keygen.c", "falcon_keygen_reduce", "tests/test_bigint_keygen.c", "test_intermediate_vectors"),
    ("Algorithm 8: LDL*", "§3.8.3, p. 37", "src/fft.c", "falcon_fft_ldl_mv", "tests/test_fft.c", "test_fft_ldl_helpers"),
    ("Algorithm 9: ffLDL*", "§3.8.3, p. 37", "src/ffldl.c", "falcon_ffldl_build", "tests/test_ffldl.c", "test_falcon_py_oracles"),
    ("Algorithm 10: Sign", "§3.9.1, p. 39", "src/sign.c", "falcon_sign_dyn", "tests/test_sign.c", "test_sign_verify_all_degrees"),
    ("Algorithm 11: ffSampling", "§3.9.2, p. 40", "src/sign.c", "falcon_ffsampling", "tests/test_sign.c", "test_ffsampling_oracles"),
    ("Algorithm 12: BaseSampler", "§3.9.3, p. 41", "src/gauss.c", "falcon_base_sampler_core", "tests/test_gauss.c", "test_samplerz_table32"),
    ("Algorithm 13: ApproxExp", "§3.9.3, p. 42", "src/gauss.c", "falcon_approx_exp", "tests/test_gauss.c", "test_approx_exp_and_ber_exp_edges"),
    ("Algorithm 14: BerExp", "§3.9.3, p. 43", "src/gauss.c", "falcon_ber_exp", "tests/test_gauss.c", "test_distributions_deterministic"),
    ("Algorithm 15: SamplerZ", "§3.9.3, p. 43", "src/gauss.c", "falcon_sampler_z", "tests/test_gauss.c", "test_distributions_deterministic"),
    ("Algorithm 16: Verify", "§3.10.2, p. 45", "src/verify.c", "falcon_verify_raw", "tests/test_codec_api.c", "test_round3_kats"),
    ("Algorithm 17: Compress", "§3.11.2, p. 47", "src/codec.c", "falcon_comp_encode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed"),
    ("Algorithm 18: Decompress", "§3.11.3, p. 48", "src/codec.c", "falcon_comp_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed"),
    ("Table 3.1: RCDT (2^72)", "§3.9.3, p. 41", "src/gauss.c", "FALCON_RCDT", "tests/test_gauss.c", "test_table31_and_boundaries"),
    ("Table 3.2: Sampler vectors", "§3.9.3, p. 44", "src/gauss.c", "falcon_base_sampler_from_bytes", "tests/test_gauss.c", "test_samplerz_table32"),
    ("Table 3.3: Parameters (512/1024)", "§3.13, p. 51", "src/falcon.c", "falcon_get_params", "tests/test_codec_api.c", "test_sizes_and_params"),
    ("Aux: SHAKE256 / Keccak-f[1600]", "§3.7, p. 30", "src/shake256.c", "falcon_shake256_oneshot", "tests/test_shake_prng_drbg.c", "test_shake256_kat"),
    ("Aux: ChaCha20 PRNG", "§3.9.3 / rng.c", "src/prng.c", "falcon_prng_refill", "tests/test_shake_prng_drbg.c", "test_prng_refill_interleave"),
    ("Aux: AES-256 CTR_DRBG (KAT)", "NIST rng.c", "src/aes256_ctr_drbg.c", "falcon_drbg_generate", "tests/test_shake_prng_drbg.c", "test_drbg_kat"),
    ("Aux: Z_q NTT / iNTT (q=12289)", "§4.2, p. 55", "src/zq.c", "falcon_zq_ntt", "tests/test_zq.c", "test_zq_ntt_roundtrip"),
    ("Aux: FFT / iFFT (half-spectrum)", "§3.6, p. 28", "src/fft.c", "falcon_fft", "tests/test_fft.c", "test_fft_roundtrip"),
    ("Aux: Bigint + binary GCD", "§4.4.3, p. 58", "src/bigint.c", "falcon_bi_binary_gcd", "tests/test_bigint_keygen.c", "test_bi_binary_gcd_and_to_double"),
    ("Aux: RNS/NTT bigint poly mul", "§4.4.3, p. 59", "src/rns.c", "falcon_rns_bipoly_mul_mod_phi", "tests/test_rns.c", "test_rns_vs_schoolbook_oracle"),
    ("Aux: Gram matrix", "§3.8.1, p. 33", "src/ffldl.c", "falcon_ffldl_gram", "tests/test_ffldl.c", "test_falcon_py_oracles"),
    ("Aux: Tree normalization", "§3.8.1, p. 33", "src/ffldl.c", "falcon_ffldl_normalize", "tests/test_ffldl.c", "test_treesize_and_edge_cases"),
    ("Aux: Expand secret key / G", "§3.8.1, p. 33", "src/ffldl.c", "falcon_ffldl_expand_sk", "tests/test_ffldl.c", "test_real_keys_512_1024"),
    ("Aux: Complete G / pk from sk", "§3.8.2, p. 35", "src/keygen.c", "falcon_keygen_complete_G", "tests/test_bigint_keygen.c", "test_ntrugen_fast_and_restarts"),
    ("Aux: Public API verify", "§3.10, p. 45", "src/falcon.c", "falcon_verify", "tests/test_codec_api.c", "test_public_api_end_to_end"),
    ("Encoding: Public key (0x00+logn)", "§3.11.4, p. 49", "src/codec.c", "falcon_pk_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed"),
    ("Encoding: Secret key (0x50+logn)", "§3.11.5, p. 49", "src/codec.c", "falcon_sk_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed"),
    ("Encoding: Sig compressed (0x30+logn)", "§3.11.3, p. 47", "src/codec.c", "falcon_sig_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed"),
    ("Encoding: Sig uncompressed (cc=10)", "§3.11.3, p. 47", "src/codec.c", "falcon_uncomp_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed"),
    ("Encoding: NIST signed message", "§3.11.6, p. 50", "src/codec.c", "falcon_nist_unpack", "tests/test_codec_api.c", "test_round3_kats"),
]


def find_def_line(rel_path, sym):
    path = os.path.join(ROOT, rel_path)
    if not os.path.exists(path):
        return None
    pat = re.compile(r"\b" + re.escape(sym) + r"\b")
    with open(path, "r", encoding="utf-8") as f:
        lines = f.readlines()
    # Prefer non-comment definition lines
    for idx, line in enumerate(lines, 1):
        s = line.strip()
        if s.startswith("/*") or s.startswith("*") or s.startswith("//"):
            continue
        if pat.search(line) and ("(" in line or "[" in line or "=" in line):
            return idx
    for idx, line in enumerate(lines, 1):
        if pat.search(line):
            return idx
    return None


def main():
    errors = []
    rows = []
    for spec_item, sec, sfile, sym, tfile, tfn in ENTRIES:
        sline = find_def_line(sfile, sym)
        tline = find_def_line(tfile, tfn)
        if sline is None:
            errors.append(f"MISSING SYMBOL: {sym} in {sfile} (for {spec_item})")
        if tline is None:
            errors.append(f"MISSING TEST:   {tfn} in {tfile} (for {spec_item})")
        rows.append((spec_item, sec, sfile, sline, sym, tfile, tline, tfn))

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        sys.exit(1)

    out_path = os.path.join(ROOT, "docs", "TRACEABILITY.md")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("# Spec-to-Code-to-Test Traceability Matrix\n\n")
        f.write("Generated automatically by `tools/trace_check.py` (wired into `make audit`).\n\n")
        f.write("| Spec Item | Section / Page | Implementation (`file:line`) | Test (`file:line`) |\n")
        f.write("|---|---|---|---|\n")
        for spec_item, sec, sfile, sline, sym, tfile, tline, tfn in rows:
            f.write(
                f"| {spec_item} | {sec} | `{sym}` ([{os.path.basename(sfile)}:{sline}](../{sfile}#L{sline})) "
                f"| `{tfn}` ([{os.path.basename(tfile)}:{tline}](../{tfile}#L{tline})) |\n"
            )
    print(f"PASS: Traceability verified for {len(rows)}/{len(rows)} spec items -> docs/TRACEABILITY.md")


if __name__ == "__main__":
    main()
