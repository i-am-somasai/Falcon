#!/usr/bin/env python3
"""
Independently verify C-produced Falcon signatures using refs/falcon.py
(hash_to_point, ntt/sub_zq/mul_zq, centered lift, range & sqnorm checks,
and Golomb-Rice compressed byte length).

Reads records from stdin (one line per field: N, BOUND, SBYTELEN, H, NONCE, MSG, S2).
"""

import hashlib
import sys
import os

Q = 12289

def hash_to_point(nonce, msg, n):
    stream = hashlib.shake_256(nonce + msg).digest(n * 4 + 256)
    out = []
    pos = 0
    while len(out) < n:
        t = (stream[pos] << 8) | stream[pos + 1]
        pos += 2
        if t < 61445:
            out.append(t % Q)
    return out

def main():
    repo_root = os.path.join(os.path.dirname(__file__), "..")
    sys.path.insert(0, os.path.join(repo_root, "refs", "falcon.py"))
    from ntt import mul_zq, sub_zq
    from encoding import compress

    data = [line.strip() for line in sys.stdin if line.strip()]
    idx = 0
    verified = 0
    while idx < len(data):
        assert data[idx] == "SIG", f"Expected SIG marker, got {data[idx]!r}"
        n = int(data[idx + 1])
        bound = int(data[idx + 2])
        sbytelen = int(data[idx + 3])
        h = [int(x) for x in data[idx + 4].split()]
        nonce = bytes.fromhex(data[idx + 5])
        msg = bytes.fromhex(data[idx + 6])
        s2 = [int(x) for x in data[idx + 7].split()]
        idx += 8

        assert len(h) == n and len(s2) == n and len(nonce) == 40
        assert all(-2047 <= x <= 2047 for x in s2), "s2 out of [-2047, 2047]"

        c = hash_to_point(nonce, msg, n)
        s2_q = [x % Q for x in s2]
        s1_q = sub_zq(c, mul_zq(s2_q, h))
        s1 = [x - Q if x > Q // 2 else x for x in s1_q]
        assert all(-2047 <= x <= 2047 for x in s1), "s1 out of [-2047, 2047]"
        sqn = sum(x * x for x in s1) + sum(x * x for x in s2)
        assert sqn <= bound, f"sqnorm {sqn} > bound {bound}"

        # Also verify falcon.py's Golomb-Rice encoder compresses s2 within sbytelen - 41
        enc = compress(s2, sbytelen - 41)
        assert enc is not False, f"falcon.py compress failed for n={n}, sbytelen={sbytelen}"

        verified += 1
        print(f"  falcon.py verified n={n:4d}: sqnorm={sqn} <= {bound}, compress=OK ({len(enc)}/{sbytelen-41} B)")

    assert verified > 0, "No signatures received"
    print(f"verify_with_falcon_py: {verified}/{verified} signatures verified by falcon.py")

if __name__ == "__main__":
    main()
