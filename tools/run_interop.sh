#!/usr/bin/env bash
set -euo pipefail

KAT512="refs/falcon-round3/falcon-round3/KAT/falcon512-KAT.rsp"
KAT1024="refs/falcon-round3/falcon-round3/KAT/falcon1024-KAT.rsp"
TMPDIR="build/interop_tmp"
rm -rf "$TMPDIR" && mkdir -p "$TMPDIR"
trap 'rm -rf "$TMPDIR"' EXIT

echo "=== [1/3] Full Round-3 KAT check & byte-exact signing ==="
./build/kat_interop kat-check 9 "$KAT512"
./build/kat_interop kat-check 10 "$KAT1024"

echo "=== [2/3] Bidirectional KAT-key signing/verification (100 msgs x 2 degrees x 2 directions) ==="
./build/kat_interop dump-kat-oursign 9 "$KAT512" "$TMPDIR/our512.bin"
./build/ref_tool batch-verify 9 "$TMPDIR/our512.bin"
./build/kat_interop dump-kat-oursign 10 "$KAT1024" "$TMPDIR/our1024.bin"
./build/ref_tool batch-verify 10 "$TMPDIR/our1024.bin"

./build/ref_tool batch-sign-kat 9 "$KAT512" "$TMPDIR/ref512.bin"
./build/kat_interop verify-bundle 9 "$TMPDIR/ref512.bin"
./build/ref_tool batch-sign-kat 10 "$KAT1024" "$TMPDIR/ref1024.bin"
./build/kat_interop verify-bundle 10 "$TMPDIR/ref1024.bin"

echo "=== [3/3] Cross-keygen interop (512 & 1024) ==="
printf 'Cross-keygen interop test message for Falcon!' > "$TMPDIR/msg.bin"
for L in 9 10; do
    ./build/kat_interop keygen "$L" 0102030405060708 "$TMPDIR/our_pk_$L" "$TMPDIR/our_sk_$L"
    ./build/ref_tool sign "$L" 1112131415161718 "$TMPDIR/our_sk_$L" "$TMPDIR/msg.bin" "$TMPDIR/rsig_$L"
    ./build/kat_interop verify "$L" "$TMPDIR/our_pk_$L" "$TMPDIR/msg.bin" "$TMPDIR/rsig_$L"
    ./build/ref_tool verify "$L" "$TMPDIR/our_pk_$L" "$TMPDIR/msg.bin" "$TMPDIR/rsig_$L"
    echo "  logn=$L: our keygen -> ref sign -> both verify OK"

    ./build/ref_tool keygen "$L" 2122232425262728 "$TMPDIR/ref_pk_$L" "$TMPDIR/ref_sk_$L"
    ./build/kat_interop sign "$L" 3132333435363738 "$TMPDIR/ref_sk_$L" "$TMPDIR/msg.bin" "$TMPDIR/osig_$L"
    ./build/ref_tool verify "$L" "$TMPDIR/ref_pk_$L" "$TMPDIR/msg.bin" "$TMPDIR/osig_$L"
    ./build/kat_interop verify "$L" "$TMPDIR/ref_pk_$L" "$TMPDIR/msg.bin" "$TMPDIR/osig_$L"
    echo "  logn=$L: ref keygen -> our sign -> both verify OK"
done
echo "INTEROP PASSED"
