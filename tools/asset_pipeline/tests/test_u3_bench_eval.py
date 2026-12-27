#!/usr/bin/env python3
"""Unit tests preventing false PASS and false FAIL in U3/U3.1 benchmark evaluation."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from u3_bench_eval import (  # noqa: E402
    eval_functional_scene,
    eval_soak,
    eval_steady_scene,
)


def _good_func_scene() -> dict:
    return {
        "play_ok": True,
        "status_ok": True,
        "source": "sd_nga1",
        "paired_mode": True,
        "pack_revision": "u2-approved6-v2",
        "pack_slot": "approved6",
        "l2_displayed": 42,
        "mem_during": {"dma_min": 5447, "dma_largest": 9728, "psram_largest": 260000},
    }


def _good_steady_scene() -> dict:
    return {
        "valid": True,
        "source": "sd_nga1",
        "paired_mode": True,
        "pack_revision": "u2-approved6-v2",
        "pack_slot": "approved6",
        "l2_frames": 720,
        "eff_unique_fps": 12.0,
        "max_p95_ms": 88.0,
        "underruns": 0,
        "music_drops_delta": 0,
        "dma_min": 5447,
        "dma_largest": 9728,
        "psram_largest": 200000,
        "uptime_s_start": 100,
        "uptime_s_end": 160,
    }


def _good_soak() -> dict:
    return {
        "aborted": False,
        "duration_s": 1805.0,
        "transitions": 310,
        "ok_transitions": 310,
        "ngp1_live_ok": 310,
        "fallback_count": 0,
        "min_dma_seen_b": 5447,
        "min_dma_largest_seen_b": 9216,
        "min_psram_largest_seen_b": 172032,
        "music_drops_delta": 0,
        "uptime_start_s": 1000,
        "uptime_end_s": 2805,
    }


class TestU3BenchEval(unittest.TestCase):
    def test_functional_accepts_exact_live_ngp1(self) -> None:
        r = eval_functional_scene(_good_func_scene())
        self.assertTrue(r["ngp1_live_pass"])
        self.assertEqual(r["failure_reasons"], [])

    def test_functional_rejects_static_fallback_and_old_wrong_string(self) -> None:
        fb = _good_func_scene()
        fb["source"] = "sd_static_fallback"
        r = eval_functional_scene(fb)
        self.assertFalse(r["ngp1_live_pass"])
        self.assertIn("static_fallback_rejected", r["failure_reasons"])

        old = _good_func_scene()
        old["source"] = "sd_nga1_stream"
        r2 = eval_functional_scene(old)
        self.assertFalse(r2["ngp1_live_pass"])
        self.assertIn("unexpected_source:sd_nga1_stream", r2["failure_reasons"])

    def test_functional_rejects_wrong_pack_and_unpaired(self) -> None:
        rec = _good_func_scene()
        rec["paired_mode"] = False
        rec["pack_revision"] = "u2-approved6-v1"
        rec["pack_slot"] = "raw"
        r = eval_functional_scene(rec)
        self.assertFalse(r["ngp1_live_pass"])
        self.assertIn("paired_mode_false", r["failure_reasons"])
        self.assertIn("wrong_pack_revision:u2-approved6-v1", r["failure_reasons"])
        self.assertIn("wrong_pack_slot:raw", r["failure_reasons"])

    def test_steady_accepts_all_gates(self) -> None:
        r = eval_steady_scene(_good_steady_scene())
        self.assertTrue(r["functional_safety_pass"])
        self.assertTrue(r["perf_12fps_gate_pass"])
        self.assertEqual(r["failure_reasons"], [])

    def test_steady_separates_perf_miss_from_functional_safety(self) -> None:
        rec = _good_steady_scene()
        rec["max_p95_ms"] = 118.0
        rec["underruns"] = 0
        r = eval_steady_scene(rec)
        self.assertTrue(r["functional_safety_pass"])
        self.assertFalse(r["perf_12fps_gate_pass"])
        self.assertIn("p95_gt_95ms", r["perf_failure_reasons"])

    def test_steady_rejects_art_studio_psram_below_160kib_and_underrun(self) -> None:
        rec = _good_steady_scene()
        rec["psram_largest"] = 159744
        rec["underruns"] = 9
        rec["max_p95_ms"] = 116.0
        r = eval_steady_scene(rec)
        self.assertFalse(r["functional_safety_pass"])
        self.assertFalse(r["perf_12fps_gate_pass"])
        self.assertIn("psram_largest_lt_160kib", r["safety_failure_reasons"])
        self.assertIn("underruns_gt_0", r["perf_failure_reasons"])

    def test_steady_rejects_static_fallback_even_with_good_fps(self) -> None:
        rec = _good_steady_scene()
        rec["source"] = "sd_static_fallback"
        r = eval_steady_scene(rec)
        self.assertFalse(r["functional_safety_pass"])
        self.assertFalse(r["perf_12fps_gate_pass"])
        self.assertIn("static_fallback_rejected", r["safety_failure_reasons"])

    def test_soak_accepts_clean_30m(self) -> None:
        r = eval_soak(_good_soak(), min_duration_s=1800, min_transitions=300)
        self.assertTrue(r["clean_pass"])
        self.assertEqual(r["failure_reasons"], [])

    def test_soak_rejects_fallback_psram_dma_fft_reboot_abort_short(self) -> None:
        cases = [
            ("aborted", {"aborted": True, "abort_reason": "guard"}, "aborted:guard"),
            ("fallback", {"fallback_count": 1, "ngp1_live_ok": 309}, "static_fallback_seen"),
            ("psram", {"min_psram_largest_seen_b": 159744}, "psram_largest_lt_160kib"),
            ("dma", {"min_dma_seen_b": 3999}, "dma_min_lt_4kib"),
            ("fft", {"music_drops_delta": 1}, "fft_drops_nonzero"),
            ("reboot", {"uptime_end_s": 100}, "reboot_detected"),
            ("short_tr", {"ok_transitions": 299}, "transitions_short"),
        ]
        for name, patch, exp_reason in cases:
            with self.subTest(case=name):
                rec = _good_soak()
                rec.update(patch)
                r = eval_soak(rec, min_duration_s=1800, min_transitions=300)
                self.assertFalse(r["clean_pass"])
                self.assertIn(exp_reason, r["failure_reasons"])


if __name__ == "__main__":
    unittest.main()
