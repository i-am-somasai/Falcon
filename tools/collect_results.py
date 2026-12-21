#!/usr/bin/env python3
"""
Parse raw verification logs in docs/evidence/clean_clone/ and write the single
source of truth docs/data/results.json. Fails loudly if any expected field or
value is missing.
"""
import datetime
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EVID_DIR = os.path.join(ROOT, "docs", "evidence", "clean_clone")
OUT_JSON = os.path.join(ROOT, "docs", "data", "results.json")

# Official spec Table §4.4.3 (falcon.pdf p. 59) expected bit-length means for comparison
SPEC_DEPTH_MEANS = {
    "512": {
        "max_fg": [4.08, 11.02, 24.63, 50.70, 101.68, 201.72, 399.37, 790.27, 1570.12, 3140.07],
        "max_FG": [19.30, 38.58, 76.77, 152.17, 301.40, 596.10, 1182.35, 2350.25, 4706.18, 3152.33],
    },
    "1024": {
        "max_fg": [4.00, 11.00, 24.03, 50.60, 101.83, 202.10, 400.73, 793.40, 1576.30, 3138.35, 6307.52],
        "max_FG": [19.70, 38.87, 77.30, 152.83, 302.77, 598.77, 1187.73, 2361.30, 4703.27, 9403.29, 6319.66],
    },
}


def require_match(pattern, text, label, flags=0):
    m = re.search(pattern, text, flags)
    if not m:
        raise ValueError(f"Missing expected value for '{label}' (pattern: {pattern})")
    return m


def read_log(name, evid_dir=EVID_DIR):
    p = os.path.join(evid_dir, name)
    if not os.path.isfile(p):
        raise FileNotFoundError(f"Missing evidence log: {p}")
    with open(p, "r", encoding="utf-8") as f:
        return f.read()


def parse_header(text, label):
    return {
        "commit": require_match(r"^commit:\s*(\S+)", text, f"{label}.commit", re.M).group(1),
        "status": require_match(r"^status:\s*(.*)$", text, f"{label}.status", re.M).group(1).strip(),
        "compiler": require_match(r"^compiler:\s*(.+)$", text, f"{label}.compiler", re.M).group(1).strip(),
        "cpu": require_match(r"^cpu:\s*(.+)$", text, f"{label}.cpu", re.M).group(1).strip(),
        "governor": require_match(r"^governor:\s*(.+)$", text, f"{label}.governor", re.M).group(1).strip(),
        "date": require_match(r"^date:\s*(\S+)", text, f"{label}.date", re.M).group(1),
    }


def parse_tests(text):
    rows = []
    for m in re.finditer(r"^(test_[a-zA-Z0-9_]+):\s*(\d+)\s+passed,\s*(\d+)\s+failed", text, re.M):
        rows.append({"binary": m.group(1), "passed": int(m.group(2)), "failed": int(m.group(3))})
    if not rows:
        raise ValueError("Missing test suite pass lines in 01_test.txt")
    return {
        "suites": rows,
        "total_passed": sum(r["passed"] for r in rows),
        "total_failed": sum(r["failed"] for r in rows),
    }


def parse_audit(text):
    files = []
    for m in re.finditer(r"^\s+([a-z0-9_]+\.c):\s*([0-9.]+)%\s+of\s+(\d+)\s+lines", text, re.M):
        files.append({"file": m.group(1), "pct": float(m.group(2)), "lines": int(m.group(3))})
    if not files:
        raise ValueError("Missing per-file gcov coverage lines in 07_audit_full.txt")
    ov = require_match(r"Overall src/ line coverage:\s*(\d+)/(\d+)\s*\(([0-9.]+)%\)", text, "overall_coverage")
    syms = require_match(r"All declared functions \((\d+)\) are defined", text, "defined_symbols")
    tr = require_match(r"passed for (\d+)/(\d+) spec items", text, "traceability")
    return {
        "files": files,
        "covered_lines": int(ov.group(1)),
        "total_lines": int(ov.group(2)),
        "overall_pct": float(ov.group(3)),
        "files_at_100": sum(1 for x in files if x["pct"] == 100.0),
        "total_files": len(files),
        "defined_functions": int(syms.group(1)),
        "trace_verified": int(tr.group(1)),
        "trace_total": int(tr.group(2)),
    }


def parse_interop(text):
    k512 = require_match(r"falcon512-KAT\.rsp:\s*(\d+)/(\d+)\s+verified\s*\|\s*nonce_exact=(\d+)/(\d+)\s*\|\s*sm_valid=(\d+)/(\d+)\s*\|\s*sm_byte_exact=(\d+)/(\d+)", text, "kat512")
    k1024 = require_match(r"falcon1024-KAT\.rsp:\s*(\d+)/(\d+)\s+verified\s*\|\s*nonce_exact=(\d+)/(\d+)\s*\|\s*sm_valid=(\d+)/(\d+)\s*\|\s*sm_byte_exact=(\d+)/(\d+)", text, "kat1024")
    bidir_ref_v = re.findall(r"ref batch-verify \(logn=(\d+)\):\s*(\d+)/(\d+)", text)
    bidir_our_v = re.findall(r"our verify-bundle \(logn=(\d+)\):\s*(\d+)/(\d+)", text)
    if len(bidir_ref_v) != 2 or len(bidir_our_v) != 2:
        raise ValueError("Missing bidirectional interop counts in 06_interop.txt")
    return {
        "kat_512": {"verified": int(k512.group(1)), "total": int(k512.group(2)), "nonce_exact": int(k512.group(3)), "sm_byte_exact": int(k512.group(7))},
        "kat_1024": {"verified": int(k1024.group(1)), "total": int(k1024.group(2)), "nonce_exact": int(k1024.group(3)), "sm_byte_exact": int(k1024.group(7))},
        "our_sig_ref_verify": [{"logn": int(a), "ok": int(b), "total": int(c)} for a, b, c in bidir_ref_v],
        "ref_sig_our_verify": [{"logn": int(a), "ok": int(b), "total": int(c)} for a, b, c in bidir_our_v],
    }


def parse_diff_verify(text):
    rows = re.findall(
        r"diff_verify compare:\s*total=(\d+)/(\d+)\s+agree=(\d+)\s+disagree=(\d+)\s+\(ours_acc=(\d+)\s+ref_acc=(\d+)",
        text,
    )
    if len(rows) != 2:
        raise ValueError("Expected 2 diff_verify compare lines (512 and 1024)")
    return [
        {"n": 512 if i == 0 else 1024, "total": int(r[0]), "agree": int(r[2]), "disagree": int(r[3]), "ours_acc": int(r[4]), "ref_acc": int(r[5])}
        for i, r in enumerate(rows)
    ]


def parse_fuzz(text):
    seed = require_match(r"seed=(0x[0-9a-fA-F]+)", text, "fuzz.seed").group(1)
    entries = re.findall(
        r"\[\d+/8\]\s+([a-z_]+):\s+(\d+)\s+execs,\s+(\d+)\s+accepted[^\n]*\nfuzz_falcon:\s+PASSED\s+\(target=\d+,\s+execs=\d+,\s+elapsed=([0-9.]+)s",
        text,
    )
    if len(entries) != 8:
        raise ValueError(f"Expected 8 fuzz target results, found {len(entries)}")
    targets = [
        {"target": t, "execs": int(e), "accepted": int(a), "elapsed_s": float(el)}
        for t, e, a, el in entries
    ]
    return {"seed": seed, "total_execs": sum(t["execs"] for t in targets), "targets": targets}


def parse_dudect(text):
    runs = re.findall(
        r"^\s{2}([a-z0-9_]+)\s+run\s+(\d+)\s+\(N=(\d+)\):\s+max\|t\|\s*=\s*([0-9.]+)\s+\[(PASS|FAIL|INFO)\]",
        text,
        re.M,
    )
    if len(runs) != 24:
        raise ValueError(f"Expected 24 dudect run lines (8 targets x 3 runs), found {len(runs)}")
    by_tgt = {}
    for name, rnum, nmeas, mt, status in runs:
        by_tgt.setdefault(name, {"target": name, "n": int(nmeas), "status": status, "runs": []})
        by_tgt[name]["runs"].append(float(mt))
    out = []
    for v in by_tgt.values():
        v["min_t"] = min(v["runs"])
        v["max_t"] = max(v["runs"])
        out.append(v)
    return out


def parse_bench(text):
    our_sec = require_match(r"=== Our Implementation.*?===\n(.*?)=== Reference Implementation", text, "bench.ours", re.S).group(1)
    ref_sec = require_match(r"=== Reference Implementation.*?===\n(.*)$", text, "bench.ref", re.S).group(1)
    row_re = re.compile(
        r"^\|\s*([a-z_]+)\s*\|\s*(\d+)\s*\|\s*([0-9.]+)\s*ms\s*\|\s*([0-9.]+)\s*\|\s*([0-9.]+)\s*\|\s*([0-9.]+)\s*\|\s*([0-9.]+)\s*\|\s*([0-9]+)\s*\|",
        re.M,
    )
    def grab(sec):
        res = []
        for m in row_re.finditer(sec):
            res.append({
                "op": m.group(1), "n": int(m.group(2)),
                "median_ms": float(m.group(3)), "min_ms": float(m.group(4)),
                "max_ms": float(m.group(5)), "std_ms": float(m.group(6)),
                "ops_s": float(m.group(7)), "cycles": int(m.group(8)),
            })
        return res
    ours = grab(our_sec)
    ref = grab(ref_sec)
    if len(ours) < 10 or len(ref) < 10:
        raise ValueError("Missing benchmark rows in 08_bench.txt")
    return {"ours": ours, "ref": ref}


def parse_long_keygen(text):
    out = {"filters": {}, "keys": {}, "depths": {}}
    for n in ("512", "1024"):
        fsec = require_match(rf"=== Filter-only pass rates: Falcon-{n} \((\d+) attempts.*?\n(.*?)(?=\n\n)", text, f"filters.{n}", re.S)
        rows = []
        for label in ("fg_limit", "res_odd", "invertible", "fg_sqnorm", "gs_norm", "combined pass"):
            rm = require_match(rf"{label}\s*:\s*(\d+)\s*/\s*(\d+)\s*\(([0-9.]+)%", fsec.group(2), f"filters.{n}.{label}")
            rows.append({"stage": label, "pass": int(rm.group(1)), "of": int(rm.group(2)), "pct": float(rm.group(3))})
        out["filters"][n] = {"attempts": int(fsec.group(1)), "stages": rows}

        ksec = require_match(rf"=== Phase 5c: Falcon-{n} \((\d+) keys, scratch=(\d+) bytes\)\s*===\n(.*?)(?=\n\n|\Z)", text, f"keys.{n}", re.S)
        ktxt = ksec.group(3)
        acc = require_match(r"keys:\s*(\d+)/(\d+),\s*attempts:\s*(\d+)\s*\(([0-9.]+)%\s*accept\),\s*canary_err:\s*(\d+)", ktxt, f"keys.{n}.acc")
        hwm = require_match(r"high-water mark:\s*(\d+)\s*/\s*(\d+)\s*bytes\s*\(([0-9.]+)%\)", ktxt, f"keys.{n}.hwm")
        tk = require_match(r"time/key:\s*mean=([0-9.]+)\s*ms,\s*min=([0-9.]+)\s*ms,\s*max=([0-9.]+)\s*ms", ktxt, f"keys.{n}.time")
        out["keys"][n] = {
            "count": int(acc.group(1)), "attempts": int(acc.group(3)), "accept_pct": float(acc.group(4)),
            "canary_err": int(acc.group(5)),
            "hwm_bytes": int(hwm.group(1)), "scratch_bytes": int(hwm.group(2)), "hwm_pct": float(hwm.group(3)),
            "mean_ms": float(tk.group(1)), "min_ms": float(tk.group(2)), "max_ms": float(tk.group(3)),
        }
        depths = []
        for dm in re.finditer(r"^\s+(\d+)\s+([0-9.]+)\s+\+/-\s+([0-9.]+)\s+\(\s*(\d+)\)\s+([0-9.]+)\s+\+/-\s+([0-9.]+)\s+\(\s*(\d+)\)", ktxt, re.M):
            depths.append({
                "depth": int(dm.group(1)),
                "max_fg_mean": float(dm.group(2)), "max_fg_std": float(dm.group(3)), "max_fg_max": int(dm.group(4)),
                "max_FG_mean": float(dm.group(5)), "max_FG_std": float(dm.group(6)), "max_FG_max": int(dm.group(7)),
            })
        out["depths"][n] = {"measured": depths, "spec_mean": SPEC_DEPTH_MEANS[n]}
    return out


def compute_runtimes(evid_dir=EVID_DIR):
    ordered = [
        "00_fetch_refs.txt", "01_test.txt", "02_test_long.txt", "03_san.txt",
        "04_san_long.txt", "05_test_params.txt", "06_interop.txt", "07_audit_full.txt",
        "08_bench.txt", "09_dudect.txt", "10_repro_matrix.txt", "11_valgrind.txt",
        "12_diff_verify.txt", "13_fuzz_full.txt", "14_strict_warnings.txt",
        "15_fanalyzer.txt", "16_ct_asm.txt",
    ]
    stamps = []
    for name in ordered:
        txt = read_log(name, evid_dir)
        d = parse_header(txt, name)["date"]
        stamps.append((name, datetime.datetime.fromisoformat(d)))
    runtimes = {}
    for i in range(len(stamps) - 1):
        runtimes[stamps[i][0]] = round((stamps[i + 1][1] - stamps[i][1]).total_seconds(), 1)
    return runtimes


def count_loc():
    dirs = {}
    for d in ("include", "src", "tests", "tools"):
        dp = os.path.join(ROOT, d)
        if not os.path.isdir(dp):
            continue
        lines = 0
        files = 0
        for fn in sorted(os.listdir(dp)):
            if fn.endswith((".c", ".h", ".py", ".sh")):
                files += 1
                with open(os.path.join(dp, fn), "r", encoding="utf-8", errors="ignore") as f:
                    lines += sum(1 for _ in f)
        dirs[d] = {"files": files, "lines": lines}
    return dirs


def collect(evid_dir=EVID_DIR):
    t_test = read_log("01_test.txt", evid_dir)
    t_long = read_log("02_test_long.txt", evid_dir)
    t_inter = read_log("06_interop.txt", evid_dir)
    t_audit = read_log("07_audit_full.txt", evid_dir)
    t_bench = read_log("08_bench.txt", evid_dir)
    t_dud = read_log("09_dudect.txt", evid_dir)
    t_repro = read_log("10_repro_matrix.txt", evid_dir)
    t_vg = read_log("11_valgrind.txt", evid_dir)
    t_diff = read_log("12_diff_verify.txt", evid_dir)
    t_fuzz = read_log("13_fuzz_full.txt", evid_dir)
    t_sw = read_log("14_strict_warnings.txt", evid_dir)
    t_fa = read_log("15_fanalyzer.txt", evid_dir)
    t_ct = read_log("16_ct_asm.txt", evid_dir)

    hdr = parse_header(t_test, "01_test.txt")
    repro_opts = re.findall(r"--- gcc (-O\d) ---", t_repro)
    vg_errs = sum(int(x) for x in re.findall(r"ERROR SUMMARY:\s*(\d+)\s+errors", t_vg))
    vg_leaks = sum(int(x) for x in re.findall(r"in use at exit:\s*(\d+)\s+bytes", t_vg))
    commits = int(subprocess.check_output(["git", "rev-list", "--count", "HEAD"], cwd=ROOT, text=True).strip())

    return {
        "provenance": hdr,
        "repo": {"commit_count": commits, "loc_by_dir": count_loc()},
        "tests": parse_tests(t_test),
        "audit": parse_audit(t_audit),
        "interop": parse_interop(t_inter),
        "diff_verify": parse_diff_verify(t_diff),
        "fuzz": parse_fuzz(t_fuzz),
        "dudect": parse_dudect(t_dud),
        "bench": parse_bench(t_bench),
        "keygen_stats": parse_long_keygen(t_long),
        "repro_matrix_opts": repro_opts,
        "valgrind": {"errors": vg_errs, "leaked_bytes": vg_leaks, "suites": len(re.findall(r"ERROR SUMMARY:", t_vg))},
        "strict_warnings_ok": "PASS: 0 warnings" in t_sw,
        "fanalyzer_ok": "PASS: 0 -fanalyzer findings" in t_fa,
        "ct_asm_ok": "=== CT ASM CHECK PASSED ===" in t_ct,
        "runtimes_s": compute_runtimes(evid_dir),
    }


def main():
    res = collect(EVID_DIR)
    os.makedirs(os.path.dirname(OUT_JSON), exist_ok=True)
    with open(OUT_JSON, "w", encoding="utf-8") as f:
        json.dump(res, f, indent=2, sort_keys=True)
        f.write("\n")
    print(f"Wrote {OUT_JSON}: {res['tests']['total_passed']} tests, "
          f"{res['audit']['covered_lines']}/{res['audit']['total_lines']} ({res['audit']['overall_pct']:.2f}%), "
          f"{res['fuzz']['total_execs']} fuzz execs")


if __name__ == "__main__":
    main()
