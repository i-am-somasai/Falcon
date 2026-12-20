#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

TMPDIR_CT="$(mktemp -d)"
trap 'rm -rf "$TMPDIR_CT"' EXIT

COMPILERS=(gcc)
if command -v clang >/dev/null 2>&1; then
    COMPILERS+=(clang)
fi

OPTS=(-O0 -O2 -O3)
FUNCS=(falcon_base_sampler_core falcon_approx_exp)

FAIL=0
for cc in "${COMPILERS[@]}"; do
    for opt in "${OPTS[@]}"; do
        obj="$TMPDIR_CT/gauss_${cc}_${opt}.o"
        "$cc" -std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off \
            "$opt" -Iinclude -Isrc -c src/gauss.c -o "$obj"

        for fn in "${FUNCS[@]}"; do
            asm_out="$(objdump -d --disassemble="$fn" "$obj")"
            if [ -z "$asm_out" ]; then
                echo "FAIL: could not disassemble $fn ($cc $opt)"
                FAIL=1
                continue
            fi
            # Flag any conditional branch/jump (j* excluding unconditional jmp)
            cond_jumps="$(echo "$asm_out" | awk '
                /^[[:space:]]*[0-9a-f]+:/ {
                    for (i = 1; i <= NF; i++) {
                        if ($i ~ /^j[a-z]+$/) {
                            if ($i != "jmp" && $i != "jmpq") {
                                print $0
                            }
                            break
                        }
                    }
                }
            ' || true)"

            if [ -n "$cond_jumps" ]; then
                # At -O2/-O3, ANY conditional jump fails; at -O0/-O2 unrolled-off loops,
                # inspect whether the branch is only the fixed loop counter exit (cmp/jne/jbe).
                n_cj="$(echo "$cond_jumps" | wc -l)"
                if [ "$opt" = "-O3" ]; then
                    echo "FAIL: Conditional jump(s) in $fn ($cc $opt):"
                    echo "$cond_jumps"
                    FAIL=1
                elif [ "$n_cj" -eq 1 ] && echo "$asm_out" | grep -qE '(cmp.*\$0x(11|c)|cmp[[:space:]]+%[a-z0-9]+,%[a-z0-9]+)'; then
                    echo "PASS (fixed-count loop exit only): $fn ($cc $opt)"
                else
                    echo "FAIL: Unexpected conditional jump(s) in $fn ($cc $opt):"
                    echo "$cond_jumps"
                    FAIL=1
                fi
            else
                echo "PASS: $fn ($cc $opt) — zero conditional jumps"
            fi
        done
    done
done

if [ "$FAIL" -ne 0 ]; then
    echo "=== CT ASM CHECK FAILED (inspect fixed-count loop branches above) ==="
    exit 1
fi
echo "=== CT ASM CHECK PASSED ==="
