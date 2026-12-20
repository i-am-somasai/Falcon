#include "falcon_internal.h"

static int pack_bits_u16(uint8_t *dst, size_t dst_len,
                         const uint16_t *src, size_t n, unsigned bits_per)
{
    uint32_t acc = 0u;
    unsigned acc_len = 0u;
    size_t i, u = 0u;
    size_t need = (n * (size_t)bits_per + 7u) / 8u;

    if (dst_len < need) {
        return FALCON_ERR_SIZE;
    }
    for (i = 0u; i < n; i++) {
        uint32_t v = (uint32_t)src[i];
        if (v >= (uint32_t)FALCON_Q) {
            return FALCON_ERR_BADARG;
        }
        acc = (acc << bits_per) | v;
        acc_len += bits_per;
        while (acc_len >= 8u) {
            acc_len -= 8u;
            dst[u++] = (uint8_t)(acc >> acc_len);
        }
    }
    if (acc_len > 0u) {
        dst[u++] = (uint8_t)(acc << (8u - acc_len));
    }
    return FALCON_OK;
}

static int unpack_bits_u16(uint16_t *dst, size_t n, unsigned bits_per,
                           const uint8_t *src, size_t src_len)
{
    uint32_t acc = 0u;
    unsigned acc_len = 0u;
    uint32_t mask = (1u << bits_per) - 1u;
    size_t i, u = 0u;
    size_t need = (n * (size_t)bits_per + 7u) / 8u;

    if (src_len != need) {
        return FALCON_ERR_FORMAT;
    }
    for (i = 0u; i < n; i++) {
        uint32_t v;
        while (acc_len < bits_per) {
            acc = (acc << 8u) | (uint32_t)src[u++];
            acc_len += 8u;
        }
        acc_len -= bits_per;
        v = (acc >> acc_len) & mask;
        if (v >= (uint32_t)FALCON_Q) {
            return FALCON_ERR_FORMAT;
        }
        dst[i] = (uint16_t)v;
    }
    if (acc_len > 0u && ((acc & ((1u << acc_len) - 1u)) != 0u)) {
        return FALCON_ERR_FORMAT;
    }
    return FALCON_OK;
}

static size_t trim_i8_bytes(size_t n, unsigned b)
{
    return (n * (size_t)b + 7u) / 8u;
}

static int trim_i8_encode(uint8_t *dst, const int8_t *src, size_t n, unsigned b)
{
    uint32_t acc = 0u;
    unsigned acc_len = 0u;
    uint32_t mask = (1u << b) - 1u;
    int32_t lim = (int32_t)(1u << (b - 1u));
    size_t i, u = 0u;

    for (i = 0u; i < n; i++) {
        int32_t v = (int32_t)src[i];
        if (v <= -lim || v >= lim) {
            return FALCON_ERR_BADARG;
        }
        acc = (acc << b) | ((uint32_t)v & mask);
        acc_len += b;
        while (acc_len >= 8u) {
            acc_len -= 8u;
            dst[u++] = (uint8_t)(acc >> acc_len);
        }
    }
    if (acc_len > 0u) {
        dst[u++] = (uint8_t)(acc << (8u - acc_len));
    }
    return FALCON_OK;
}

static int trim_i8_decode(int8_t *dst, size_t n, unsigned b,
                          const uint8_t *src, size_t src_len)
{
    uint32_t acc = 0u;
    unsigned acc_len = 0u;
    uint32_t mask = (1u << b) - 1u;
    uint32_t sign_bit = 1u << (b - 1u);
    int32_t min_val = -(int32_t)sign_bit;
    size_t i, u = 0u;
    size_t need = trim_i8_bytes(n, b);

    if (src_len < need) {
        return FALCON_ERR_FORMAT;
    }
    for (i = 0u; i < n; i++) {
        uint32_t raw;
        int32_t v;
        while (acc_len < b) {
            acc = (acc << 8u) | (uint32_t)src[u++];
            acc_len += 8u;
        }
        acc_len -= b;
        raw = (acc >> acc_len) & mask;
        v = (raw & sign_bit) ? (int32_t)(raw | ~mask) : (int32_t)raw;
        if (v == min_val) {
            return FALCON_ERR_FORMAT;
        }
        dst[i] = (int8_t)v;
    }
    if (acc_len > 0u && ((acc & ((1u << acc_len) - 1u)) != 0u)) {
        return FALCON_ERR_FORMAT;
    }
    return FALCON_OK;
}

int falcon_pk_encode(uint8_t *dst, size_t dst_len, const uint16_t *h, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t need = FALCON_PK_SIZE(logn);

    if (dst_len < need) {
        return FALCON_ERR_SIZE;
    }
    dst[0] = (uint8_t)logn; /* header 0000nnnn */
    return pack_bits_u16(dst + 1, dst_len - 1u, h, n, 14u);
}

int falcon_pk_decode(uint16_t *h, unsigned logn, const uint8_t *src, size_t src_len)
{
    size_t n = (size_t)1u << logn;
    size_t need = FALCON_PK_SIZE(logn);

    if (src_len != need || src[0] != (uint8_t)logn) {
        return FALCON_ERR_FORMAT;
    }
    return unpack_bits_u16(h, n, 14u, src + 1, src_len - 1u);
}

int falcon_sk_encode(uint8_t *dst, size_t dst_len,
                     const int8_t *f, const int8_t *g, const int8_t *F,
                     unsigned logn)
{
    size_t n = (size_t)1u << logn;
    unsigned b = falcon_max_fg_bits(logn);
    size_t fg_len = trim_i8_bytes(n, b);
    size_t need = 1u + 2u * fg_len + n;
    int rc;

    if (dst_len < need) {
        return FALCON_ERR_SIZE;
    }
    dst[0] = (uint8_t)(0x50u + logn); /* header 0101nnnn */
    rc = trim_i8_encode(dst + 1, f, n, b);
    if (rc != FALCON_OK) return rc;
    rc = trim_i8_encode(dst + 1u + fg_len, g, n, b);
    if (rc != FALCON_OK) return rc;
    return trim_i8_encode(dst + 1u + 2u * fg_len, F, n, 8u);
}

int falcon_sk_decode(int8_t *f, int8_t *g, int8_t *F, int8_t *G,
                     unsigned logn, const uint8_t *src, size_t src_len,
                     uint16_t *ztmp)
{
    size_t n = (size_t)1u << logn;
    unsigned b = falcon_max_fg_bits(logn);
    size_t fg_len = trim_i8_bytes(n, b);
    size_t need = 1u + 2u * fg_len + n;
    int rc;

    if (src_len != need || src[0] != (uint8_t)(0x50u + logn)) {
        return FALCON_ERR_FORMAT;
    }
    rc = trim_i8_decode(f, n, b, src + 1, fg_len);
    if (rc != FALCON_OK) return rc;
    rc = trim_i8_decode(g, n, b, src + 1u + fg_len, fg_len);
    if (rc != FALCON_OK) return rc;
    rc = trim_i8_decode(F, n, 8u, src + 1u + 2u * fg_len, n);
    if (rc != FALCON_OK) return rc;
    return falcon_keygen_complete_G(G, f, g, F, logn, ztmp);
}

/*
 * Algorithm 17 (Compress, p. 47).
 * If pad_full is nonzero, zero-pads output to exactly dst_len bytes.
 * Returns number of bytes written on success, or 0 on error.
 */
size_t falcon_comp_encode(uint8_t *dst, size_t dst_len,
                          const int16_t *s, unsigned logn, int pad_full)
{
    size_t n = (size_t)1u << logn;
    uint32_t acc = 0u;
    unsigned acc_len = 0u;
    size_t i, u = 0u;

    for (i = 0u; i < n; i++) {
        int32_t v = (int32_t)s[i];
        uint32_t mag, k;
        if (v < -2047 || v > 2047) {
            return 0u;
        }
        acc = (acc << 1u) | (uint32_t)(v < 0 ? 1u : 0u);
        acc_len += 1u;
        mag = (uint32_t)(v < 0 ? -v : v);
        acc = (acc << 7u) | (mag & 0x7Fu);
        acc_len += 7u;
        while (acc_len >= 8u) {
            if (u >= dst_len) return 0u;
            acc_len -= 8u;
            dst[u++] = (uint8_t)(acc >> acc_len);
        }
        /* Unary high part: (mag >> 7) zeros followed by one 1 bit. */
        k = mag >> 7u;
        while (k > 0u) {
            acc <<= 1u;
            acc_len += 1u;
            k--;
            if (acc_len == 8u) {
                if (u >= dst_len) return 0u;
                dst[u++] = (uint8_t)acc;
                acc = 0u;
                acc_len = 0u;
            }
        }
        acc = (acc << 1u) | 1u;
        acc_len += 1u;
        if (acc_len == 8u) {
            if (u >= dst_len) return 0u;
            dst[u++] = (uint8_t)acc;
            acc = 0u;
            acc_len = 0u;
        }
    }
    if (acc_len > 0u) {
        if (u >= dst_len) return 0u;
        dst[u++] = (uint8_t)(acc << (8u - acc_len));
    }
    if (pad_full) {
        if (u < dst_len) {
            memset(dst + u, 0, dst_len - u);
        }
        return dst_len;
    }
    return u;
}

/*
 * Algorithm 18 (Decompress, p. 48) with strict canonicality checks:
 * rejects truncation, unary run past end, negative zero, |s_i| > 2047,
 * nonzero padding bits, and (if require_minimal) trailing zero bytes.
 */
int falcon_comp_decode(int16_t *s, unsigned logn,
                       const uint8_t *src, size_t src_len, int require_minimal)
{
    size_t n = (size_t)1u << logn;
    uint32_t acc = 0u;
    unsigned acc_len = 0u;
    size_t i, u = 0u;

    for (i = 0u; i < n; i++) {
        uint32_t byte_hdr, sign, low, k;
        int32_t mag;

        if (u >= src_len) {
            return FALCON_ERR_FORMAT;
        }
        acc = (acc << 8u) | (uint32_t)src[u++];
        byte_hdr = (acc >> acc_len) & 0xFFu;
        sign = byte_hdr >> 7u;
        low = byte_hdr & 0x7Fu;

        k = 0u;
        for (;;) {
            uint32_t bit;
            if (acc_len == 0u) {
                if (u >= src_len) {
                    return FALCON_ERR_FORMAT; /* unary run past end */
                }
                acc = (acc << 8u) | (uint32_t)src[u++];
                acc_len = 8u;
            }
            acc_len -= 1u;
            bit = (acc >> acc_len) & 1u;
            if (bit != 0u) {
                break;
            }
            k++;
            if (k > 15u) {
                return FALCON_ERR_FORMAT; /* magnitude >= 2048 */
            }
        }
        mag = (int32_t)(low + (k << 7u));
        if (mag > 2047 || (sign != 0u && mag == 0)) {
            return FALCON_ERR_FORMAT;
        }
        s[i] = (int16_t)(sign != 0u ? -mag : mag);
    }

    /* All remaining padding bits in current partial byte must be zero. */
    if (acc_len > 0u && ((acc & ((1u << acc_len) - 1u)) != 0u)) {
        return FALCON_ERR_FORMAT;
    }
    if (require_minimal) {
        if (u != src_len) {
            return FALCON_ERR_FORMAT;
        }
    } else {
        while (u < src_len) {
            if (src[u++] != 0u) {
                return FALCON_ERR_FORMAT;
            }
        }
    }
    return FALCON_OK;
}

/*
 * Uncompressed 12-bit signed two's-complement big-endian encoding (cc = 10).
 * Valid range: [-2047, +2047]; -2048 (0x800) is forbidden.
 */
int falcon_uncomp_encode(uint8_t *dst, size_t dst_len,
                         const int16_t *s, unsigned logn)
{
    size_t n = (size_t)1u << logn;
    size_t need = (12u * n + 7u) / 8u;
    uint32_t acc = 0u;
    unsigned acc_len = 0u;
    size_t i, u = 0u;

    if (dst_len < need) {
        return FALCON_ERR_SIZE;
    }
    for (i = 0u; i < n; i++) {
        int32_t v = (int32_t)s[i];
        if (v < -2047 || v > 2047) {
            return FALCON_ERR_BADARG;
        }
        acc = (acc << 12u) | ((uint32_t)v & 0xFFFu);
        acc_len += 12u;
        while (acc_len >= 8u) {
            acc_len -= 8u;
            dst[u++] = (uint8_t)(acc >> acc_len);
        }
    }
    if (acc_len > 0u) {
        dst[u++] = (uint8_t)(acc << (8u - acc_len));
    }
    return FALCON_OK;
}

int falcon_uncomp_decode(int16_t *s, unsigned logn,
                         const uint8_t *src, size_t src_len)
{
    size_t n = (size_t)1u << logn;
    size_t need = (12u * n + 7u) / 8u;
    uint32_t acc = 0u;
    unsigned acc_len = 0u;
    size_t i, u = 0u;

    if (src_len != need) {
        return FALCON_ERR_FORMAT;
    }
    for (i = 0u; i < n; i++) {
        uint32_t raw;
        int32_t v;
        while (acc_len < 12u) {
            acc = (acc << 8u) | (uint32_t)src[u++];
            acc_len += 8u;
        }
        acc_len -= 12u;
        raw = (acc >> acc_len) & 0xFFFu;
        v = (raw & 0x800u) ? (int32_t)(raw | 0xFFFFF000u) : (int32_t)raw;
        if (v == -2048) {
            return FALCON_ERR_FORMAT;
        }
        s[i] = (int16_t)v;
    }
    if (acc_len > 0u && ((acc & ((1u << acc_len) - 1u)) != 0u)) {
        return FALCON_ERR_FORMAT;
    }
    return FALCON_OK;
}

int falcon_sig_encode_comp(uint8_t *dst, size_t dst_len,
                           const uint8_t *nonce, const int16_t *s2, unsigned logn)
{
    size_t body_len, written;

    if (dst_len <= 1u + FALCON_NONCE_LEN) {
        return FALCON_ERR_SIZE;
    }
    body_len = dst_len - 1u - FALCON_NONCE_LEN;
    written = falcon_comp_encode(dst + 1u + FALCON_NONCE_LEN, body_len, s2, logn, 1);
    if (written != body_len) {
        return FALCON_ERR_BADARG;
    }
    dst[0] = (uint8_t)(0x30u + logn); /* 0 01 1 nnnn */
    memcpy(dst + 1u, nonce, FALCON_NONCE_LEN);
    return FALCON_OK;
}

int falcon_sig_encode_uncomp(uint8_t *dst, size_t dst_len,
                             const uint8_t *nonce, const int16_t *s2, unsigned logn)
{
    size_t need = FALCON_SIG_CT_SIZE(logn);
    int rc;

    if (dst_len < need) {
        return FALCON_ERR_SIZE;
    }
    rc = falcon_uncomp_encode(dst + 1u + FALCON_NONCE_LEN,
                              need - 1u - FALCON_NONCE_LEN, s2, logn);
    if (rc != FALCON_OK) {
        return rc;
    }
    dst[0] = (uint8_t)(0x50u + logn); /* 0 10 1 nnnn */
    memcpy(dst + 1u, nonce, FALCON_NONCE_LEN);
    return FALCON_OK;
}

int falcon_sig_decode(uint8_t *nonce, int16_t *s2, unsigned logn,
                      const uint8_t *src, size_t src_len, size_t fixed_sig_len)
{
    if (src_len < 1u + FALCON_NONCE_LEN) {
        return FALCON_ERR_FORMAT;
    }
    if (src[0] == (uint8_t)(0x30u + logn)) {
        if (src_len != fixed_sig_len) {
            return FALCON_ERR_FORMAT;
        }
        memcpy(nonce, src + 1u, FALCON_NONCE_LEN);
        return falcon_comp_decode(s2, logn, src + 1u + FALCON_NONCE_LEN,
                                  src_len - 1u - FALCON_NONCE_LEN, 0);
    }
    if (src[0] == (uint8_t)(0x50u + logn)) {
        if (src_len != FALCON_SIG_CT_SIZE(logn)) {
            return FALCON_ERR_FORMAT;
        }
        memcpy(nonce, src + 1u, FALCON_NONCE_LEN);
        return falcon_uncomp_decode(s2, logn, src + 1u + FALCON_NONCE_LEN,
                                    src_len - 1u - FALCON_NONCE_LEN);
    }
    return FALCON_ERR_FORMAT;
}

/*
 * NIST signed-message framing (Section 3.11.6, p. 50):
 *   [0..1]                BE esig_len (includes 0x20 + logn header byte)
 *   [2..41]               40-byte nonce
 *   [42..42+mlen-1]       message
 *   [42+mlen..smlen-1]    0x20 + logn || minimal Golomb-Rice s2
 */
int falcon_nist_pack(uint8_t *sm, size_t *sm_len,
                     const uint8_t *nonce, const uint8_t *msg, size_t msg_len,
                     const int16_t *s2, unsigned logn, size_t max_esig_len)
{
    uint8_t esig[1500];
    size_t body_len;

    if (max_esig_len < 2u || max_esig_len > sizeof(esig)) {
        return FALCON_ERR_SIZE;
    }
    esig[0] = (uint8_t)(0x20u + logn);
    body_len = falcon_comp_encode(esig + 1u, max_esig_len - 1u, s2, logn, 0);
    if (body_len == 0u) {
        return FALCON_ERR_BADARG;
    }
    {
        size_t esig_len = 1u + body_len;
        size_t total = 2u + FALCON_NONCE_LEN + msg_len + esig_len;
        if (*sm_len < total) {
            return FALCON_ERR_SIZE;
        }
        if (msg_len > 0u) {
            memmove(sm + 2u + FALCON_NONCE_LEN, msg, msg_len);
        }
        sm[0] = (uint8_t)(esig_len >> 8u);
        sm[1] = (uint8_t)(esig_len & 0xFFu);
        memcpy(sm + 2u, nonce, FALCON_NONCE_LEN);
        memcpy(sm + 2u + FALCON_NONCE_LEN + msg_len, esig, esig_len);
        *sm_len = total;
    }
    return FALCON_OK;
}

int falcon_nist_unpack(uint8_t *nonce, int16_t *s2,
                       const uint8_t **msg_out, size_t *msg_len_out,
                       const uint8_t *sm, size_t sm_len,
                       unsigned logn, size_t max_esig_len)
{
    size_t esig_len, msg_len;
    const uint8_t *esig;

    if (sm_len < 2u + FALCON_NONCE_LEN + 1u) {
        return FALCON_ERR_FORMAT;
    }
    esig_len = ((size_t)sm[0] << 8u) | (size_t)sm[1];
    if (esig_len < 1u || esig_len > max_esig_len ||
        esig_len > sm_len - 2u - FALCON_NONCE_LEN) {
        return FALCON_ERR_FORMAT;
    }
    msg_len = sm_len - 2u - FALCON_NONCE_LEN - esig_len;
    esig = sm + 2u + FALCON_NONCE_LEN + msg_len;
    if (esig[0] != (uint8_t)(0x20u + logn)) {
        return FALCON_ERR_FORMAT;
    }
    if (falcon_comp_decode(s2, logn, esig + 1u, esig_len - 1u, 1) != FALCON_OK) {
        return FALCON_ERR_FORMAT;
    }
    memcpy(nonce, sm + 2u, FALCON_NONCE_LEN);
    *msg_out = sm + 2u + FALCON_NONCE_LEN;
    *msg_len_out = msg_len;
    return FALCON_OK;
}
