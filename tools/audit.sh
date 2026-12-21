#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

FAIL=0
HOOKS_FILE="tools/test_hooks.txt"

echo "=== [1/5] Forbidden tokens check ==="
PATTERN='(TODO|FIXME|XXX|\bstub\b|\bplaceholder\b|not implemented|\bsimplified\b|for brevity|\bomitted\b|left as an exercise|#if[[:space:]]+0)'
TARGETS=()
for d in include src tests tools; do
    if [ -d "$d" ]; then
        TARGETS+=("$d")
    fi
done

if [ ${#TARGETS[@]} -gt 0 ]; then
    MATCHES=$(grep -rniE --exclude="audit.sh" --exclude="check_docs.py" "$PATTERN" "${TARGETS[@]}" || true)
    if [ -n "$MATCHES" ]; then
        echo "FAIL: Forbidden token(s) found:"
        echo "$MATCHES"
        FAIL=1
    else
        echo "PASS: No forbidden tokens found."
    fi
fi

# Check for ellipsis used in place of code inside C/header files
ELLIPSIS=$(grep -rnE '^[[:space:]]*\.\.\.[[:space:]]*$' include src tests 2>/dev/null || true)
if [ -n "$ELLIPSIS" ]; then
    echo "FAIL: Ellipsis placeholder line found:"
    echo "$ELLIPSIS"
    FAIL=1
fi

echo "=== [2/5] Skipped / disabled tests check ==="
if [ -d tests ]; then
    SKIPPED=$(grep -rniE '(\bskip\b|DISABLED|xfail)' tests/ || true)
    if [ -n "$SKIPPED" ]; then
        echo "FAIL: Skipped/disabled test marker(s) found:"
        echo "$SKIPPED"
        FAIL=1
    else
        echo "PASS: No skipped or disabled tests found."
    fi
fi

echo "=== [3/5] Undefined symbol & declared-function check ==="
LIB_SO="build/libfalcon_audit.so"
mkdir -p build
SRC_FILES=$(find src -name '*.c' | sort)
gcc -std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off \
    -fPIC -shared -Wl,--no-undefined -Iinclude -Isrc \
    $SRC_FILES -lm -o "$LIB_SO"

DECLS=$(python3 - <<'PY'
import glob, re
decls = set()
pat = re.compile(r'^(?:extern\s+)?(?:const\s+)?(?:unsigned\s+|signed\s+)?[A-Za-z_][A-Za-z0-9_*\s]*?\b(falcon_[a-zA-Z0-9_]+)\s*\(', re.MULTILINE)
for path in sorted(glob.glob('include/*.h') + glob.glob('src/*.h')):
    txt = open(path, 'r', encoding='utf-8').read()
    # Skip static inline helpers
    txt = re.sub(r'static\s+inline\s+[^{]+\{[^}]*\}', '', txt, flags=re.DOTALL)
    for m in pat.finditer(txt):
        decls.add(m.group(1))
for d in sorted(decls):
    print(d)
PY
)

DEFINED=$(nm -g --defined-only "$LIB_SO" | awk '$2 ~ /^[Tt]$/ { print $3 }')
MISSING=0
for fn in $DECLS; do
    if ! grep -qx "$fn" <<< "$DEFINED"; then
        echo "FAIL: Declared function '$fn' lacks a defined text symbol in $LIB_SO"
        MISSING=1
        FAIL=1
    fi
done
if [ "$MISSING" -eq 0 ]; then
    echo "PASS: All declared functions ($(echo "$DECLS" | wc -w)) are defined."
fi

echo "=== [4/5] Caller check (production callers vs test hooks / pending higher layers) ==="
UNREF_MODE="${AUDIT_STRICT_CALLERS:-1}"
python3 - "$UNREF_MODE" <<'PY'
import glob, re, sys

strict = (sys.argv[1] == '1')
hooks = set()
for line in open('tools/test_hooks.txt', encoding='utf-8'):
    s = line.split('#', 1)[0].strip()
    if s:
        hooks.add(s)

pub_pat = re.compile(r'^(?:extern\s+)?(?:const\s+)?(?:unsigned\s+|signed\s+)?[A-Za-z_][A-Za-z0-9_*\s]*?\b(falcon_[a-zA-Z0-9_]+)\s*\(', re.MULTILINE)
pub_api = set()
for path in sorted(glob.glob('include/*.h')):
    txt = open(path, 'r', encoding='utf-8').read()
    for m in pub_pat.finditer(txt):
        pub_api.add(m.group(1))

internal_decls = set()
for path in sorted(glob.glob('src/*.h')):
    txt = open(path, 'r', encoding='utf-8').read()
    txt = re.sub(r'static\s+inline\s+[^{]+\{[^}]*\}', '', txt, flags=re.DOTALL)
    for m in pub_pat.finditer(txt):
        internal_decls.add(m.group(1))

src_texts = [open(p, 'r', encoding='utf-8').read() for p in sorted(glob.glob('src/*.c'))]
test_texts = [open(p, 'r', encoding='utf-8').read() for p in sorted(glob.glob('tests/*.c'))]

uncalled_anywhere = []
test_only = []
for fn in sorted(internal_decls):
    if fn in hooks or fn in pub_api:
        continue
    pat = re.compile(r'\b' + re.escape(fn) + r'\s*\(')
    src_hits = sum(len(pat.findall(t)) for t in src_texts)
    test_hits = sum(len(pat.findall(t)) for t in test_texts)
    # Definition contributes 1 hit in src/
    if src_hits < 2 and test_hits == 0:
        uncalled_anywhere.append(fn)
    elif src_hits < 2:
        test_only.append(fn)

if uncalled_anywhere:
    print("FAIL: Internal function(s) have zero callers in src/ or tests/:")
    for u in uncalled_anywhere:
        print("  " + u)
    sys.exit(1)

if test_only:
    label = "FAIL" if strict else "INFO"
    print(f"{label}: Internal function(s) awaiting higher-layer src/ callers (currently called in tests/):")
    for u in test_only:
        print("  " + u)
    if strict:
        sys.exit(1)
else:
    print("PASS: All internal functions have production callers or are allow-listed test hooks.")
PY
if [ $? -ne 0 ]; then
    FAIL=1
fi

echo "=== [5/5] gcov coverage check (>= 95% line coverage, zero 0% functions) ==="
COV_DIR="build/cov"
rm -rf "$COV_DIR"
mkdir -p "$COV_DIR"
if [ "${AUDIT_FAST:-0}" = "1" ]; then
    echo "INFO: AUDIT_FAST=1 (scaled-down long tests for CI coverage)"
    make -s cov-run-fast > "$COV_DIR/test_output.txt"
else
    make -s cov-run > "$COV_DIR/test_output.txt"
fi

python3 - "$COV_DIR" <<'PY'
import glob, os, re, subprocess, sys

cov_dir = sys.argv[1]
gcda_files = sorted(glob.glob(os.path.join(cov_dir, '*.gcda')))
if not gcda_files:
    print("FAIL: No .gcda files generated in", cov_dir)
    sys.exit(1)

total_lines = 0
covered_lines = 0
zero_funcs = []
failed = False

for gcda in gcda_files:
    base = os.path.basename(gcda)
    # Match cov-run naming: foo.c.o -> foo.c.gcda or foo.c-foo.gcda
    m = re.match(r'^([A-Za-z0-9_]+\.c)', base)
    if not m:
        continue
    src_name = m.group(1)
    src_path = os.path.join('src', src_name)
    if not os.path.exists(src_path):
        continue
    gcno = gcda[:-5] + '.gcno'
    if not os.path.exists(gcno):
        continue
    out = subprocess.check_output(
        ['gcov', '-f', '-b', gcda],
        stderr=subprocess.DEVNULL, text=True
    )
    for g in glob.glob('*.gcov'):
        os.remove(g)
    cur_func = None
    in_this_file = False
    for line in out.splitlines():
        mf_file = re.match(r"^File '([^']+)'", line)
        if mf_file:
            in_this_file = mf_file.group(1).endswith(src_name)
            cur_func = None
            continue
        mf = re.match(r"^Function '([^']+)'", line)
        if mf:
            cur_func = mf.group(1)
            continue
        ml = re.match(r"^Lines executed:([0-9.]+)% of ([0-9]+)", line)
        if ml:
            pct = float(ml.group(1))
            count = int(ml.group(2))
            if cur_func is not None:
                if pct == 0.0 and count > 0:
                    zero_funcs.append((src_name, cur_func))
                cur_func = None
            elif in_this_file:
                print(f"  {src_name}: {pct:.2f}% of {count} lines")
                total_lines += count
                covered_lines += round(pct * count / 100.0)
                in_this_file = False

overall = (100.0 * covered_lines / total_lines) if total_lines > 0 else 0.0
print(f"Overall src/ line coverage: {covered_lines}/{total_lines} ({overall:.2f}%)")

if zero_funcs:
    print("FAIL: Function(s) with 0% gcov coverage:")
    for s, f in zero_funcs:
        print(f"  {s}: {f}")
    failed = True

if overall < 95.0:
    print(f"FAIL: Line coverage {overall:.2f}% is below 95.00% threshold.")
    failed = True

if failed:
    sys.exit(1)
print("PASS: Coverage meets >= 95% threshold with zero uncovered functions.")
PY
if [ $? -ne 0 ]; then
    FAIL=1
fi

echo "=== [6/6] Spec traceability check ==="
if ! python3 tools/trace_check.py; then
    FAIL=1
fi

rm -f "$LIB_SO"

if [ "$FAIL" -ne 0 ]; then
    echo "=== AUDIT FAILED ==="
    exit 1
fi
echo "=== AUDIT PASSED ==="
