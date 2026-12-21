# Spec-to-Code-to-Test Traceability Matrix

Generated and body-verified by `tools/trace_check.py` (wired into `make audit`).

| Spec Item | Section / Page | Implementation (`file:line`) | Test (`file:line`) | Call Link |
|---|---|---|---|---|
| Algorithm 1: splitfft | §3.6, p. 29 | `falcon_fft_split` ([fft.c:85](../src/fft.c#L85)) | `test_fft_split_merge` ([test_fft.c:251](../tests/test_fft.c#L251)) | direct |
| Algorithm 2: mergefft | §3.6, p. 29 | `falcon_fft_merge` ([fft.c:113](../src/fft.c#L113)) | `test_fft_split_merge` ([test_fft.c:251](../tests/test_fft.c#L251)) | direct |
| Algorithm 3: HashToPoint | §3.7, p. 31 | `falcon_hash_to_point` ([sign.c:10](../src/sign.c#L10)) | `test_hash_to_point_oracle` ([test_sign.c:49](../tests/test_sign.c#L49)) | direct |
| Algorithm 4: Keygen | §3.8.1, p. 33 | `falcon_keygen` ([falcon.c:93](../src/falcon.c#L93)) | `test_public_api_end_to_end` ([test_codec_api.c:341](../tests/test_codec_api.c#L341)) | direct |
| Algorithm 5: NTRUGen | §3.8.2, p. 34 | `falcon_keygen_ntrugen` ([keygen.c:583](../src/keygen.c#L583)) | `test_alg5_ntrugen_only` ([test_bigint_keygen.c:886](../tests/test_bigint_keygen.c#L886)) | direct |
| Algorithm 6: NTRUSolve | §3.8.2, p. 35 | `falcon_keygen_ntrusolve` ([keygen.c:465](../src/keygen.c#L465)) | `test_alg6_ntrusolve_only` ([test_bigint_keygen.c:905](../tests/test_bigint_keygen.c#L905)) | direct |
| Algorithm 7: Reduce (Babai) | §3.8.2, p. 35 | `falcon_keygen_reduce` ([keygen.c:190](../src/keygen.c#L190)) | `test_intermediate_vectors` ([test_bigint_keygen.c:563](../tests/test_bigint_keygen.c#L563)) | direct |
| Algorithm 8: LDL* | §3.8.3, p. 37 | `falcon_fft_ldl_mv` ([fft.c:255](../src/fft.c#L255)) | `test_fft_ldl_helpers` ([test_fft.c:468](../tests/test_fft.c#L468)) | direct |
| Algorithm 9: ffLDL* | §3.8.3, p. 37 | `falcon_ffldl_build` ([ffldl.c:58](../src/ffldl.c#L58)) | `test_falcon_py_oracles` ([test_ffldl.c:262](../tests/test_ffldl.c#L262)) | direct |
| Algorithm 10: Sign | §3.9.1, p. 39 | `falcon_sign_dyn` ([sign.c:240](../src/sign.c#L240)) | `test_sign_verify_all_degrees` ([test_sign.c:123](../tests/test_sign.c#L123)) | direct |
| Algorithm 11: ffSampling | §3.9.2, p. 40 | `falcon_ffsampling` ([sign.c:49](../src/sign.c#L49)) | `test_ffsampling_oracles` ([test_sign.c:110](../tests/test_sign.c#L110)) | direct |
| Algorithm 12: BaseSampler | §3.9.3, p. 41 | `falcon_base_sampler_core` ([gauss.c:83](../src/gauss.c#L83)) | `test_alg12_base_sampler_only` ([test_gauss.c:448](../tests/test_gauss.c#L448)) | direct |
| Algorithm 13: ApproxExp | §3.9.3, p. 42 | `falcon_approx_exp` ([gauss.c:156](../src/gauss.c#L156)) | `test_approx_exp_and_ber_exp_edges` ([test_gauss.c:259](../tests/test_gauss.c#L259)) | direct |
| Algorithm 14: BerExp | §3.9.3, p. 43 | `falcon_ber_exp` ([gauss.c:213](../src/gauss.c#L213)) | `test_distributions_deterministic` ([test_gauss.c:315](../tests/test_gauss.c#L315)) | direct |
| Algorithm 15: SamplerZ | §3.9.3, p. 43 | `falcon_sampler_z` ([gauss.c:272](../src/gauss.c#L272)) | `test_distributions_deterministic` ([test_gauss.c:315](../tests/test_gauss.c#L315)) | direct |
| Algorithm 16: Verify | §3.10.2, p. 45 | `falcon_verify_raw` ([verify.c:10](../src/verify.c#L10)) | `test_alg16_verify_raw_only` ([test_codec_api.c:634](../tests/test_codec_api.c#L634)) | direct |
| Algorithm 17: Compress | §3.11.2, p. 47 | `falcon_comp_encode` ([codec.c:182](../src/codec.c#L182)) | `test_alg17_compress_only` ([test_codec_api.c:602](../tests/test_codec_api.c#L602)) | direct |
| Algorithm 18: Decompress | §3.11.3, p. 48 | `falcon_comp_decode` ([codec.c:246](../src/codec.c#L246)) | `test_alg18_decompress_only` ([test_codec_api.c:616](../tests/test_codec_api.c#L616)) | direct |
| Table 3.1: RCDT (2^72) | §3.9.3, p. 41 | `FALCON_RCDT` ([gauss.c:18](../src/gauss.c#L18)) | `test_table31_and_boundaries` ([test_gauss.c:104](../tests/test_gauss.c#L104)) | via falcon_base_sampler_from_bytes -> falcon_base_sampler_core |
| Table 3.2: Sampler vectors | §3.9.3, p. 44 | `falcon_base_sampler_from_bytes` ([gauss.c:113](../src/gauss.c#L113)) | `test_samplerz_table32` ([test_gauss.c:139](../tests/test_gauss.c#L139)) | via falcon_sampler_z_with_fn |
| Table 3.3: Parameters (512/1024) | §3.13, p. 51 | `falcon_get_params` ([falcon.c:23](../src/falcon.c#L23)) | `test_sizes_and_params` ([test_codec_api.c:47](../tests/test_codec_api.c#L47)) | direct |
| Aux: SHAKE256 / Keccak-f[1600] | §3.7, p. 30 | `falcon_shake256_oneshot` ([shake256.c:174](../src/shake256.c#L174)) | `test_shake256_kat` ([test_shake_prng_drbg.c:125](../tests/test_shake_prng_drbg.c#L125)) | direct |
| Aux: ChaCha20 PRNG | §3.9.3 / rng.c | `falcon_prng_refill` ([prng.c:33](../src/prng.c#L33)) | `test_prng_refill_interleave` ([test_shake_prng_drbg.c:246](../tests/test_shake_prng_drbg.c#L246)) | direct |
| Aux: AES-256 CTR_DRBG (KAT) | NIST rng.c | `falcon_drbg_generate` ([aes256_ctr_drbg.c:192](../src/aes256_ctr_drbg.c#L192)) | `test_drbg_kat` ([test_shake_prng_drbg.c:422](../tests/test_shake_prng_drbg.c#L422)) | direct |
| Aux: Z_q NTT / iNTT (q=12289) | §4.2, p. 55 | `falcon_zq_ntt` ([zq.c:68](../src/zq.c#L68)) | `test_zq_ntt_roundtrip` ([test_zq.c:179](../tests/test_zq.c#L179)) | direct |
| Aux: FFT / iFFT (half-spectrum) | §3.6, p. 28 | `falcon_fft` ([fft.c:5](../src/fft.c#L5)) | `test_fft_roundtrip` ([test_fft.c:197](../tests/test_fft.c#L197)) | direct |
| Aux: Bigint + binary GCD | §4.4.3, p. 58 | `falcon_bi_binary_gcd` ([bigint.c:365](../src/bigint.c#L365)) | `test_bi_binary_gcd_and_to_double` ([test_bigint_keygen.c:284](../tests/test_bigint_keygen.c#L284)) | direct |
| Aux: RNS/NTT bigint poly mul | §4.4.3, p. 59 | `falcon_rns_bipoly_mul_mod_phi` ([rns.c:296](../src/rns.c#L296)) | `test_rns_vs_schoolbook_oracle` ([test_rns.c:345](../tests/test_rns.c#L345)) | direct |
| Aux: Gram matrix | §3.8.1, p. 33 | `falcon_ffldl_gram` ([ffldl.c:21](../src/ffldl.c#L21)) | `test_falcon_py_oracles` ([test_ffldl.c:262](../tests/test_ffldl.c#L262)) | direct |
| Aux: Tree normalization | §3.8.1, p. 33 | `falcon_ffldl_normalize` ([ffldl.c:97](../src/ffldl.c#L97)) | `test_treesize_and_edge_cases` ([test_ffldl.c:166](../tests/test_ffldl.c#L166)) | direct |
| Aux: Expand secret key / G | §3.8.1, p. 33 | `falcon_ffldl_expand_sk` ([ffldl.c:122](../src/ffldl.c#L122)) | `test_real_keys_512_1024` ([test_ffldl.c:279](../tests/test_ffldl.c#L279)) | direct |
| Aux: Complete G / pk from sk | §3.8.2, p. 35 | `falcon_keygen_complete_G` ([keygen.c:549](../src/keygen.c#L549)) | `test_aux_complete_G_and_pk_only` ([test_bigint_keygen.c:929](../tests/test_bigint_keygen.c#L929)) | direct |
| Aux: Public API verify | §3.10, p. 45 | `falcon_verify` ([falcon.c:313](../src/falcon.c#L313)) | `test_public_api_end_to_end` ([test_codec_api.c:341](../tests/test_codec_api.c#L341)) | direct |
| Encoding: Public key (0x00+logn) | §3.11.4, p. 49 | `falcon_pk_decode` ([codec.c:123](../src/codec.c#L123)) | `test_codec_roundtrip_and_malformed` ([test_codec_api.c:75](../tests/test_codec_api.c#L75)) | direct |
| Encoding: Secret key (0x50+logn) | §3.11.5, p. 49 | `falcon_sk_decode` ([codec.c:155](../src/codec.c#L155)) | `test_codec_roundtrip_and_malformed` ([test_codec_api.c:75](../tests/test_codec_api.c#L75)) | direct |
| Encoding: Sig compressed (0x30+logn) | §3.11.3, p. 47 | `falcon_sig_decode` ([codec.c:411](../src/codec.c#L411)) | `test_codec_roundtrip_and_malformed` ([test_codec_api.c:75](../tests/test_codec_api.c#L75)) | direct |
| Encoding: Sig uncompressed (cc=10) | §3.11.3, p. 47 | `falcon_uncomp_decode` ([codec.c:343](../src/codec.c#L343)) | `test_codec_roundtrip_and_malformed` ([test_codec_api.c:75](../tests/test_codec_api.c#L75)) | direct |
| Encoding: NIST signed message | §3.11.6, p. 50 | `falcon_nist_unpack` ([codec.c:476](../src/codec.c#L476)) | `test_round3_kats` ([test_codec_api.c:596](../tests/test_codec_api.c#L596)) | via falcon_nist_open |
