#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REFS_DIR="$ROOT/refs"
mkdir -p "$REFS_DIR"

# Expected SHA-256 checksums of official Falcon artifacts fetched from https://falcon-sign.info/
PDF_URL="https://falcon-sign.info/falcon.pdf"
PDF_SHA256="f887f3f9f367c664fb36639a830bf24390f19b3505abeac2e2c076fd1ad6c6f3"

ROUND3_URL="https://falcon-sign.info/falcon-round3.zip"
ROUND3_SHA256="d625407dbda9e5835f610aaeba1147e029988a6610e0107dfd292033138e1d47"

IMPL_URL="https://falcon-sign.info/Falcon-impl-20211101.zip"
IMPL_SHA256="d9f982bd825b9903b57b686d6d26018dac173a1dff09f224cc39302f9d85a595"

FALCON_PY_REPO="https://github.com/tprest/falcon.py.git"
FALCON_PY_COMMIT="5145a818c9512b4a443507d3375e75dae3076af6"

download_and_verify() {
    local url="$1"
    local dest="$2"
    local expected_sha="$3"

    if [ ! -f "$dest" ]; then
        echo "Downloading $url -> $dest"
        curl -fsSL -o "$dest" "$url"
    else
        echo "Already present: $dest"
    fi

    local actual_sha
    actual_sha="$(sha256sum "$dest" | awk '{print $1}')"
    if [ "$actual_sha" != "$expected_sha" ]; then
        echo "FAIL: SHA-256 mismatch for $dest"
        echo "  expected: $expected_sha"
        echo "  actual:   $actual_sha"
        exit 1
    fi
    echo "Verified SHA-256: $dest"
}

download_and_verify "$PDF_URL" "$REFS_DIR/falcon.pdf" "$PDF_SHA256"
download_and_verify "$ROUND3_URL" "$REFS_DIR/falcon-round3.zip" "$ROUND3_SHA256"
download_and_verify "$IMPL_URL" "$REFS_DIR/Falcon-impl-20211101.zip" "$IMPL_SHA256"

if [ ! -d "$REFS_DIR/falcon-round3" ]; then
    echo "Extracting falcon-round3.zip"
    unzip -q -o "$REFS_DIR/falcon-round3.zip" -d "$REFS_DIR/falcon-round3"
fi

if [ ! -d "$REFS_DIR/falcon-impl" ]; then
    echo "Extracting Falcon-impl-20211101.zip"
    unzip -q -o "$REFS_DIR/Falcon-impl-20211101.zip" -d "$REFS_DIR/falcon-impl"
fi

if [ ! -d "$REFS_DIR/falcon.py/.git" ]; then
    echo "Cloning $FALCON_PY_REPO -> $REFS_DIR/falcon.py"
    git clone -q "$FALCON_PY_REPO" "$REFS_DIR/falcon.py"
    git -C "$REFS_DIR/falcon.py" checkout -q "$FALCON_PY_COMMIT"
fi

actual_commit="$(git -C "$REFS_DIR/falcon.py" rev-parse HEAD)"
if [ "$actual_commit" != "$FALCON_PY_COMMIT" ]; then
    echo "WARNING: refs/falcon.py is at $actual_commit (expected pinned commit $FALCON_PY_COMMIT)"
else
    echo "Verified falcon.py commit: $actual_commit"
fi

if command -v pdftotext >/dev/null 2>&1; then
    if [ ! -f "$ROOT/docs/falcon.txt" ]; then
        echo "Extracting refs/falcon.pdf -> docs/falcon.txt"
        pdftotext "$REFS_DIR/falcon.pdf" "$ROOT/docs/falcon.txt"
    else
        echo "Already present: docs/falcon.txt"
    fi
else
    echo "NOTE: pdftotext not found; skipping optional extraction of refs/falcon.pdf -> docs/falcon.txt"
fi

echo "All Falcon reference sources are ready in $REFS_DIR"
