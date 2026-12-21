#!/usr/bin/env python3
"""Unit tests for tools/collect_results.py parsers (including loud failure on missing values)."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collect_results as cr


class TestCollectResults(unittest.TestCase):
    def test_parse_tests_ok(self):
        txt = "test_a: 10 passed, 0 failed\ntest_b: 5 passed, 0 failed\n"
        out = cr.parse_tests(txt)
        self.assertEqual(out["total_passed"], 15)
        self.assertEqual(out["total_failed"], 0)
        self.assertEqual(len(out["suites"]), 2)

    def test_parse_tests_missing_fails(self):
        with self.assertRaises(ValueError):
            cr.parse_tests("no test output here\n")

    def test_parse_audit_missing_fails(self):
        with self.assertRaises(ValueError):
            cr.parse_audit("incomplete audit output\n")

    def test_parse_fuzz_wrong_count_fails(self):
        with self.assertRaises(ValueError):
            cr.parse_fuzz("seed=0x1\n")

    def test_parse_dudect_wrong_count_fails(self):
        with self.assertRaises(ValueError):
            cr.parse_dudect("dudect: empty\n")

    def test_parse_header_missing_fails(self):
        with self.assertRaises(ValueError):
            cr.parse_header("commit: abc123\n", "hdr")

    def test_real_clean_clone_collect(self):
        res = cr.collect()
        self.assertEqual(res["provenance"]["commit"][:7], "0e850e1")
        self.assertEqual(res["tests"]["total_passed"], 2743)
        self.assertEqual(res["audit"]["covered_lines"], 2381)
        self.assertEqual(res["audit"]["total_lines"], 2389)
        self.assertEqual(res["audit"]["defined_functions"], 130)
        self.assertEqual(res["fuzz"]["total_execs"], 80000000)


if __name__ == "__main__":
    unittest.main()
