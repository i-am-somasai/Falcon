#!/usr/bin/env python3
"""
Offline documentation validation (no matplotlib required):
  1. All relative Markdown links and image paths resolve.
  2. Key headline numbers in README.md and docs/RESULTS.md match docs/data/results.json.
  3. No stale headline numbers outside historical PROGRESS.md entries.
  4. No forbidden placeholder tokens (TODO/FIXME/XXX/TBD/coming soon/lorem ipsum).
  5. Mermaid fenced code blocks are balanced.
  6. No absolute /home/ or /Users/ paths in tracked Markdown files.
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES_PATH = os.path.join(ROOT, "docs", "data", "results.json")

LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)]+)\)")
PLACEHOLDER_RE = re.compile(r"\b(TODO|FIXME|XXX|TBD|coming soon|lorem ipsum)\b", re.I)
ABS_PATH_RE = re.compile(r"(/home/[A-Za-z0-9_.-]+|/Users/[A-Za-z0-9_.-]+)")
STALE_RE = re.compile(r"(2,707|2372/2384|2378/2387|129/129)")


def collect_md_files():
    out = []
    for base in (ROOT, os.path.join(ROOT, "docs")):
        for fn in sorted(os.listdir(base)):
            if fn.endswith(".md"):
                out.append(os.path.join(base, fn))
    return out


def main():
    errors = []
    with open(RES_PATH, "r", encoding="utf-8") as f:
        res = json.load(f)

    md_files = collect_md_files()
    for p in md_files:
        rel = os.path.relpath(p, ROOT)
        txt = open(p, "r", encoding="utf-8").read()
        pdir = os.path.dirname(p)

        # 1. Links and images
        for m in LINK_RE.finditer(txt):
            target = m.group(1).strip()
            if target.startswith(("http://", "https://", "mailto:", "#")):
                continue
            path_part = target.split("#", 1)[0]
            if not path_part:
                continue
            resolved = os.path.normpath(os.path.join(pdir, path_part))
            if not os.path.exists(resolved):
                errors.append(f"BROKEN LINK in {rel}: {target} -> {os.path.relpath(resolved, ROOT)}")

        # 3. Stale headline numbers (skip chronological PROGRESS.md and SPEC_NOTES.md)
        if rel not in ("docs/PROGRESS.md", "docs/SPEC_NOTES.md", "docs/FINAL_REPORT.md"):
            sm = STALE_RE.search(txt)
            if sm:
                errors.append(f"STALE NUMBER in {rel}: {sm.group(1)}")

        # 4. Forbidden placeholder tokens (skip rule-definition docs that quote the banned words)
        if rel not in ("CONTRIBUTING.md", "docs/IMPLEMENTATION_PLAN.md"):
            pm = PLACEHOLDER_RE.search(txt)
            if pm:
                errors.append(f"PLACEHOLDER TOKEN in {rel}: {pm.group(1)}")

        # 5. Balanced Mermaid fences
        lines = txt.splitlines()
        in_fence = False
        in_mermaid = False
        for idx, line in enumerate(lines, 1):
            s = line.strip()
            if s.startswith("```"):
                if not in_fence:
                    in_fence = True
                    in_mermaid = s.startswith("```mermaid")
                else:
                    in_fence = False
                    in_mermaid = False
        if in_fence:
            kind = "mermaid" if in_mermaid else "code"
            errors.append(f"UNCLOSED FENCE ({kind}) in {rel}")

        # 6. Absolute home paths
        am = ABS_PATH_RE.search(txt)
        if am:
            errors.append(f"ABSOLUTE PATH in {rel}: {am.group(1)}")

    # 2. Cross-check headline numbers from results.json in README.md and docs/RESULTS.md
    tp = f"{res['tests']['total_passed']:,}"
    cov_line = f"{res['audit']['covered_lines']:,}"
    cov_tot = f"{res['audit']['total_lines']:,}"
    cov_pct = f"{res['audit']['overall_pct']:.2f}%"
    fuzz_tot = f"{res['fuzz']['total_execs']:,}"
    for doc_rel in ("README.md", "docs/RESULTS.md"):
        dtxt = open(os.path.join(ROOT, doc_rel), "r", encoding="utf-8").read()
        for label, needle in (
            ("total_passed", tp),
            ("covered_lines", cov_line),
            ("total_lines", cov_tot),
            ("overall_pct", cov_pct),
            ("fuzz_total", fuzz_tot),
        ):
            if needle not in dtxt:
                errors.append(f"MISMATCH in {doc_rel}: missing {label}='{needle}' from results.json")

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        sys.exit(1)
    print(f"PASS: check_docs verified {len(md_files)} markdown files (links, numbers, stale check, tokens, fences, paths).")


if __name__ == "__main__":
    main()
