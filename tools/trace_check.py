#!/usr/bin/env python3
"""
Verify spec-to-code-to-test traceability for every algorithm, table,
auxiliary procedure, and encoding in docs/SPEC_NOTES.md, and generate
docs/TRACEABILITY.md.

Checks enforced (exits non-zero on ANY failure):
  1. The implementing symbol exists in the specified src/ file.
  2. The named test function exists in the specified tests/ file.
  3. The named test function's body (or a same-file static helper it directly
     calls, or a declared direct src/ wrapper whose own body references the
     symbol) actually calls/references the implementing symbol.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (Spec Item, Section/Page, src file, symbol, test file, test fn, optional direct src wrapper)
ENTRIES = [
    ("Algorithm 1: splitfft", "§3.6, p. 29", "src/fft.c", "falcon_fft_split", "tests/test_fft.c", "test_fft_split_merge", None),
    ("Algorithm 2: mergefft", "§3.6, p. 29", "src/fft.c", "falcon_fft_merge", "tests/test_fft.c", "test_fft_split_merge", None),
    ("Algorithm 3: HashToPoint", "§3.7, p. 31", "src/sign.c", "falcon_hash_to_point", "tests/test_sign.c", "test_hash_to_point_oracle", None),
    ("Algorithm 4: Keygen", "§3.8.1, p. 33", "src/falcon.c", "falcon_keygen", "tests/test_codec_api.c", "test_public_api_end_to_end", None),
    ("Algorithm 5: NTRUGen", "§3.8.2, p. 34", "src/keygen.c", "falcon_keygen_ntrugen", "tests/test_bigint_keygen.c", "test_alg5_ntrugen_only", None),
    ("Algorithm 6: NTRUSolve", "§3.8.2, p. 35", "src/keygen.c", "falcon_keygen_ntrusolve", "tests/test_bigint_keygen.c", "test_alg6_ntrusolve_only", None),
    ("Algorithm 7: Reduce (Babai)", "§3.8.2, p. 35", "src/keygen.c", "falcon_keygen_reduce", "tests/test_bigint_keygen.c", "test_intermediate_vectors", None),
    ("Algorithm 8: LDL*", "§3.8.3, p. 37", "src/fft.c", "falcon_fft_ldl_mv", "tests/test_fft.c", "test_fft_ldl_helpers", None),
    ("Algorithm 9: ffLDL*", "§3.8.3, p. 37", "src/ffldl.c", "falcon_ffldl_build", "tests/test_ffldl.c", "test_falcon_py_oracles", None),
    ("Algorithm 10: Sign", "§3.9.1, p. 39", "src/sign.c", "falcon_sign_dyn", "tests/test_sign.c", "test_sign_verify_all_degrees", None),
    ("Algorithm 11: ffSampling", "§3.9.2, p. 40", "src/sign.c", "falcon_ffsampling", "tests/test_sign.c", "test_ffsampling_oracles", None),
    ("Algorithm 12: BaseSampler", "§3.9.3, p. 41", "src/gauss.c", "falcon_base_sampler_core", "tests/test_gauss.c", "test_alg12_base_sampler_only", None),
    ("Algorithm 13: ApproxExp", "§3.9.3, p. 42", "src/gauss.c", "falcon_approx_exp", "tests/test_gauss.c", "test_approx_exp_and_ber_exp_edges", None),
    ("Algorithm 14: BerExp", "§3.9.3, p. 43", "src/gauss.c", "falcon_ber_exp", "tests/test_gauss.c", "test_distributions_deterministic", None),
    ("Algorithm 15: SamplerZ", "§3.9.3, p. 43", "src/gauss.c", "falcon_sampler_z", "tests/test_gauss.c", "test_distributions_deterministic", None),
    ("Algorithm 16: Verify", "§3.10.2, p. 45", "src/verify.c", "falcon_verify_raw", "tests/test_codec_api.c", "test_alg16_verify_raw_only", None),
    ("Algorithm 17: Compress", "§3.11.2, p. 47", "src/codec.c", "falcon_comp_encode", "tests/test_codec_api.c", "test_alg17_compress_only", None),
    ("Algorithm 18: Decompress", "§3.11.3, p. 48", "src/codec.c", "falcon_comp_decode", "tests/test_codec_api.c", "test_alg18_decompress_only", None),
    ("Table 3.1: RCDT (2^72)", "§3.9.3, p. 41", "src/gauss.c", "FALCON_RCDT", "tests/test_gauss.c", "test_table31_and_boundaries", "falcon_base_sampler_from_bytes"),
    ("Table 3.2: Sampler vectors", "§3.9.3, p. 44", "src/gauss.c", "falcon_base_sampler_from_bytes", "tests/test_gauss.c", "test_samplerz_table32", "falcon_sampler_z_with_fn"),
    ("Table 3.3: Parameters (512/1024)", "§3.13, p. 51", "src/falcon.c", "falcon_get_params", "tests/test_codec_api.c", "test_sizes_and_params", None),
    ("Aux: SHAKE256 / Keccak-f[1600]", "§3.7, p. 30", "src/shake256.c", "falcon_shake256_oneshot", "tests/test_shake_prng_drbg.c", "test_shake256_kat", None),
    ("Aux: ChaCha20 PRNG", "§3.9.3 / rng.c", "src/prng.c", "falcon_prng_refill", "tests/test_shake_prng_drbg.c", "test_prng_refill_interleave", None),
    ("Aux: AES-256 CTR_DRBG (KAT)", "NIST rng.c", "src/aes256_ctr_drbg.c", "falcon_drbg_generate", "tests/test_shake_prng_drbg.c", "test_drbg_kat", None),
    ("Aux: Z_q NTT / iNTT (q=12289)", "§4.2, p. 55", "src/zq.c", "falcon_zq_ntt", "tests/test_zq.c", "test_zq_ntt_roundtrip", None),
    ("Aux: FFT / iFFT (half-spectrum)", "§3.6, p. 28", "src/fft.c", "falcon_fft", "tests/test_fft.c", "test_fft_roundtrip", None),
    ("Aux: Bigint + binary GCD", "§4.4.3, p. 58", "src/bigint.c", "falcon_bi_binary_gcd", "tests/test_bigint_keygen.c", "test_bi_binary_gcd_and_to_double", None),
    ("Aux: RNS/NTT bigint poly mul", "§4.4.3, p. 59", "src/rns.c", "falcon_rns_bipoly_mul_mod_phi", "tests/test_rns.c", "test_rns_vs_schoolbook_oracle", None),
    ("Aux: Gram matrix", "§3.8.1, p. 33", "src/ffldl.c", "falcon_ffldl_gram", "tests/test_ffldl.c", "test_falcon_py_oracles", None),
    ("Aux: Tree normalization", "§3.8.1, p. 33", "src/ffldl.c", "falcon_ffldl_normalize", "tests/test_ffldl.c", "test_treesize_and_edge_cases", None),
    ("Aux: Expand secret key / G", "§3.8.1, p. 33", "src/ffldl.c", "falcon_ffldl_expand_sk", "tests/test_ffldl.c", "test_real_keys_512_1024", None),
    ("Aux: Complete G / pk from sk", "§3.8.2, p. 35", "src/keygen.c", "falcon_keygen_complete_G", "tests/test_bigint_keygen.c", "test_aux_complete_G_and_pk_only", None),
    ("Aux: Public API verify", "§3.10, p. 45", "src/falcon.c", "falcon_verify", "tests/test_codec_api.c", "test_public_api_end_to_end", None),
    ("Encoding: Public key (0x00+logn)", "§3.11.4, p. 49", "src/codec.c", "falcon_pk_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed", None),
    ("Encoding: Secret key (0x50+logn)", "§3.11.5, p. 49", "src/codec.c", "falcon_sk_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed", None),
    ("Encoding: Sig compressed (0x30+logn)", "§3.11.3, p. 47", "src/codec.c", "falcon_sig_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed", None),
    ("Encoding: Sig uncompressed (cc=10)", "§3.11.3, p. 47", "src/codec.c", "falcon_uncomp_decode", "tests/test_codec_api.c", "test_codec_roundtrip_and_malformed", None),
    ("Encoding: NIST signed message", "§3.11.6, p. 50", "src/codec.c", "falcon_nist_unpack", "tests/test_codec_api.c", "test_round3_kats", "falcon_nist_open"),
]


def extract_c_body(txt, fn_name):
    m = re.search(r"\b" + re.escape(fn_name) + r"\s*\([^;{}]*\)\s*\{", txt)
    if not m:
        return None
    i = m.end() - 1
    depth = 0
    while i < len(txt):
        ch = txt[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return txt[m.start():i + 1]
        i += 1
    return None


def find_def_line(rel_path, sym):
    path = os.path.join(ROOT, rel_path)
    if not os.path.exists(path):
        return None
    pat = re.compile(r"\b" + re.escape(sym) + r"\b")
    with open(path, "r", encoding="utf-8") as f:
        lines = f.readlines()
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


def body_references_sym(rel_test, test_fn, sym, wrapper, all_src_txt):
    tpath = os.path.join(ROOT, rel_test)
    ttxt = open(tpath, "r", encoding="utf-8").read()
    body = extract_c_body(ttxt, test_fn)
    if body is None:
        return False, "test function body not found"

    # Gather test body + bodies of any same-file static helper functions it directly calls.
    combined = body
    called = set(re.findall(r"\b([a-zA-Z_][a-zA-Z0-9_]*)\s*\(", body))
    for hname in sorted(called):
        if hname == test_fn:
            continue
        hm = re.search(r"\bstatic\s+[A-Za-z0-9_\s\*]+\b" + re.escape(hname) + r"\s*\([^;{}]*\)\s*\{", ttxt)
        if hm:
            hb = extract_c_body(ttxt[hm.start():], hname)
            if hb:
                combined += "\n" + hb

    if re.search(r"\b" + re.escape(sym) + r"\b", combined):
        return True, "direct"

    if wrapper:
        if not re.search(r"\b" + re.escape(wrapper) + r"\b", combined):
            return False, f"test does not call wrapper '{wrapper}'"
        # Verify the wrapper itself references sym directly or via 1 hop in src/.
        wbody = extract_c_body(all_src_txt, wrapper)
        if wbody is None:
            return False, f"wrapper '{wrapper}' body not found in src/"
        if re.search(r"\b" + re.escape(sym) + r"\b", wbody):
            return True, f"via {wrapper}"
        for sub in set(re.findall(r"\b(falcon_[a-zA-Z0-9_]+)\s*\(", wbody)):
            sbody = extract_c_body(all_src_txt, sub)
            if sbody and re.search(r"\b" + re.escape(sym) + r"\b", sbody):
                return True, f"via {wrapper} -> {sub}"
        return False, f"wrapper '{wrapper}' does not reference '{sym}'"

    return False, f"test body does not reference '{sym}'"


def main():
    all_src_parts = []
    src_dir = os.path.join(ROOT, "src")
    for fn in sorted(os.listdir(src_dir)):
        if fn.endswith(".c"):
            all_src_parts.append(open(os.path.join(src_dir, fn), "r", encoding="utf-8").read())
    all_src_txt = "\n".join(all_src_parts)

    errors = []
    rows = []
    for spec_item, sec, sfile, sym, tfile, tfn, wrapper in ENTRIES:
        sline = find_def_line(sfile, sym)
        tline = find_def_line(tfile, tfn)
        if sline is None:
            errors.append(f"MISSING SYMBOL: {sym} in {sfile} (for {spec_item})")
        if tline is None:
            errors.append(f"MISSING TEST:   {tfn} in {tfile} (for {spec_item})")
        if sline is not None and tline is not None:
            ok, how = body_references_sym(tfile, tfn, sym, wrapper, all_src_txt)
            if not ok:
                errors.append(f"UNVERIFIED CALL: {tfile}:{tfn} -> {sym} ({how})")
        else:
            how = "missing"
        rows.append((spec_item, sec, sfile, sline, sym, tfile, tline, tfn, how))

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        sys.exit(1)

    out_path = os.path.join(ROOT, "docs", "TRACEABILITY.md")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("# Spec-to-Code-to-Test Traceability Matrix\n\n")
        f.write("Generated and body-verified by `tools/trace_check.py` (wired into `make audit`).\n\n")
        f.write("| Spec Item | Section / Page | Implementation (`file:line`) | Test (`file:line`) | Call Link |\n")
        f.write("|---|---|---|---|---|\n")
        for spec_item, sec, sfile, sline, sym, tfile, tline, tfn, how in rows:
            f.write(
                f"| {spec_item} | {sec} | `{sym}` ([{os.path.basename(sfile)}:{sline}](../{sfile}#L{sline})) "
                f"| `{tfn}` ([{os.path.basename(tfile)}:{tline}](../{tfile}#L{tline})) | {how} |\n"
            )
    print(f"PASS: Traceability (with body/wrapper call verification) passed for {len(rows)}/{len(rows)} spec items -> docs/TRACEABILITY.md")


if __name__ == "__main__":
    main()
