"""Unit and negative validation tests for Nemo Graphics V2 P5-A Performance Studio."""

from __future__ import annotations

import json
import shutil
import tempfile
import unittest
from pathlib import Path

from deskbot_assets.p5_studio import (
    BATCH_MAP,
    export_p5_inventory,
    render_p5a_preview_sheets,
    validate_p5_studio,
)

REPO_ROOT = Path(__file__).resolve().parents[3]
GRAPHICS_ROOT = REPO_ROOT / "assets" / "graphics" / "v2"


class P5StudioTests(unittest.TestCase):
    def test_p5a_studio_full_validation_passes(self) -> None:
        res = validate_p5_studio(GRAPHICS_ROOT)
        self.assertTrue(res["ok"], f"P5-A validation errors: {res['errors']}")
        self.assertEqual(res["counts"]["props_total"], 100)
        self.assertEqual(res["counts"]["props_approved"], 4)
        self.assertEqual(res["counts"]["props_planned"], 96)
        self.assertEqual(res["approved_props"], ["p001", "p044", "p045", "p089"])
        self.assertEqual(res["counts"]["animations_active"], 40)
        self.assertEqual(res["counts"]["animations_reserved"], 1)
        self.assertEqual(res["counts"]["signature_timelines"], 6)
        self.assertEqual(res["batch_counts"], {"P5-B": 20, "P5-C": 30, "P5-D": 30, "P5-E": 20})
        self.assertEqual(len(BATCH_MAP), 100)

    def test_p5a_negative_cases_rejected(self) -> None:
        with tempfile.TemporaryDirectory(prefix="nemo_p5a_neg_") as tmp_str:
            tmp = Path(tmp_str) / "v2"
            shutil.copytree(GRAPHICS_ROOT, tmp)

            # 1. Duplicate prop card ID
            c_path = tmp / "props" / "p002" / "card.json"
            orig_card = c_path.read_text(encoding="utf-8")
            bad = json.loads(orig_card)
            bad["id"] = "p001"
            c_path.write_text(json.dumps(bad), encoding="utf-8")
            res = validate_p5_studio(tmp)
            self.assertFalse(res["ok"])
            self.assertTrue(any("Duplicate prop card id" in e or "mismatched id" in e for e in res["errors"]))
            c_path.write_text(orig_card, encoding="utf-8")

            # 2. Rig counted as prop
            r_path = tmp / "rigs" / "rig_registry.json"
            orig_rig = r_path.read_text(encoding="utf-8")
            r_bad = json.loads(orig_rig)
            r_bad["rigs"][0]["counted_as_prop"] = True
            r_path.write_text(json.dumps(r_bad), encoding="utf-8")
            res = validate_p5_studio(tmp)
            self.assertFalse(res["ok"])
            self.assertTrue(any("counted_as_prop" in e for e in res["errors"]))
            r_path.write_text(orig_rig, encoding="utf-8")

            # 3. Active/reserved animation collision (s16_focus_timer)
            a_path = tmp / "animation_catalog.json"
            orig_anim = a_path.read_text(encoding="utf-8")
            a_bad = json.loads(orig_anim)
            a_bad["reserved_animations"][0]["id"] = "s17_workout"
            a_path.write_text(json.dumps(a_bad), encoding="utf-8")
            res = validate_p5_studio(tmp)
            self.assertFalse(res["ok"])
            self.assertTrue(any("collision" in e for e in res["errors"]))
            a_path.write_text(orig_anim, encoding="utf-8")

            # 4. Non-monotonic timestamp, missing Foley ref, wrong interrupt policy
            t_path = tmp / "scenes" / "s03_coding" / "timeline.json"
            orig_tl = t_path.read_text(encoding="utf-8")
            t_bad = json.loads(orig_tl)
            t_bad["interrupt_policy"] = "ignore_voice"
            t_bad["tracks"]["foley"][1]["at_ms"] = 100
            t_bad["tracks"]["foley"][1]["clip"] = "fx_nonexistent_sound"
            t_path.write_text(json.dumps(t_bad), encoding="utf-8")
            res = validate_p5_studio(tmp)
            self.assertFalse(res["ok"])
            self.assertTrue(any("interrupt_policy" in e for e in res["errors"]))
            self.assertTrue(any("non-monotonic" in e for e in res["errors"]))
            self.assertTrue(any("unknown audio clip" in e for e in res["errors"]))
            t_path.write_text(orig_tl, encoding="utf-8")

    def test_inventory_export_and_preview_sheets(self) -> None:
        with tempfile.TemporaryDirectory(prefix="nemo_p5a_out_") as tmp_str:
            out = Path(tmp_str)
            manifest = export_p5_inventory(GRAPHICS_ROOT, out, baseline_commit="0302c31")
            self.assertEqual(manifest["counts"]["props_total"], 100)
            self.assertEqual(manifest["runtime_gates"]["gate_12fps"], "FAIL")
            self.assertEqual(manifest["runtime_gates"]["v2_default"], "OFF")
            self.assertTrue((out / "manifests" / "p5a_inventory_manifest.json").is_file())
            self.assertTrue((out / "manifests" / "p5a_props.csv").is_file())
            self.assertTrue((out / "manifests" / "p5a_animations.csv").is_file())

            previews = render_p5a_preview_sheets(GRAPHICS_ROOT, out)
            self.assertEqual(len(previews), 3)
            for p in previews:
                self.assertTrue(Path(p).is_file())
                self.assertGreater(Path(p).stat().st_size, 10000)


if __name__ == "__main__":
    unittest.main()
