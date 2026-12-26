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
        self.assertEqual(res["counts"]["animations_active"], 40)
        self.assertEqual(res["counts"]["animations_reserved"], 1)
        self.assertEqual(res["counts"]["signature_timelines"], 16)
        self.assertEqual(res["batch_counts"], {"P5-B": 20, "P5-C": 30, "P5-D": 30, "P5-E": 20})
        self.assertEqual(len(BATCH_MAP), 100)

        # Verify P5-E review state split: 20 approved (P5-B/B.1), 80 review_required (P5-C+D+E), 0 planned
        states: dict[str, int] = {}
        for i in range(1, 101):
            c = json.loads((GRAPHICS_ROOT / "props" / f"p{i:03d}" / "card.json").read_text(encoding="utf-8"))
            st = c["review_state"]
            states[st] = states.get(st, 0) + 1
            self.assertIn("base_target_max_px", c["dimensions"], f"Missing base_target_max_px on {c['id']}")
        self.assertEqual(states.get("approved"), 20)
        self.assertEqual(states.get("review_required"), 80)
        self.assertEqual(states.get("planned", 0), 0)
        self.assertEqual(res["counts"]["props_approved"], 20)
        self.assertEqual(res["counts"]["props_review_required"], 80)
        self.assertEqual(res["counts"]["props_planned"], 0)
        self.assertEqual(res["counts"]["timelines_total"], 40)
        self.assertEqual(res["counts"]["timelines_mini_scene"], 16)
        self.assertEqual(res["counts"]["timelines_micro"], 12)
        self.assertEqual(res["counts"]["timelines_eye"], 12)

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


class P5BCanaryTests(unittest.TestCase):
    def test_p5b_five_svgs_sanitize_cleanly(self) -> None:
        from deskbot_assets.vector_renderer import sanitize_svg

        for pid in ("p014", "p021", "p035", "p063", "p080"):
            svg_p = GRAPHICS_ROOT / "props" / pid / "source.svg"
            self.assertTrue(svg_p.is_file(), f"Missing SVG source {svg_p}")
            txt = svg_p.read_text(encoding="utf-8")
            sanitize_svg(txt, source_name=f"{pid}.svg")
            self.assertNotIn("<text", txt.lower())
            self.assertNotIn("<script", txt.lower())

    def test_p5b_twenty_prop_cards_have_real_sources_and_even_dims(self) -> None:
        from deskbot_assets.p5_studio import BATCH_P5_B

        for pid in BATCH_P5_B:
            card = json.loads((GRAPHICS_ROOT / "props" / pid / "card.json").read_text(encoding="utf-8"))
            self.assertIn(card["review_state"], ("approved", "review_required"))
            self.assertFalse(card["source"]["path"].startswith("planned:"))
            self.assertTrue((REPO_ROOT / card["source"]["path"]).is_file(), card["source"]["path"])
            self.assertEqual(card["dimensions"]["native_w_px"] % 2, 0)
            self.assertEqual(card["dimensions"]["native_h_px"] % 2, 0)

    def test_p5b_foley_wav_quality_and_scene_cues(self) -> None:
        import wave
        from deskbot_assets.p5b_foley import build_p5b_foley_library, mix_scene_stems

        with tempfile.TemporaryDirectory(prefix="nemo_p5b_foley_") as tmp_str:
            out = Path(tmp_str)
            lib = build_p5b_foley_library(out, graphics_root=None)
            self.assertEqual(len(lib), 33)
            self.assertIn("fx_glass_lift", lib)
            self.assertIn("fx_glass_set", lib)
            for cid, info in lib.items():
                v1 = info["variations"][0]
                wp = Path(v1["master_wav"])
                with wave.open(str(wp), "rb") as wf:
                    self.assertEqual(wf.getframerate(), 48000, cid)
                    self.assertEqual(wf.getsampwidth(), 3, cid)
                    self.assertEqual(wf.getnchannels(), 1, cid)
                self.assertLessEqual(v1["peak_dbfs"], -1.0, cid)
                self.assertLess(v1["dc_offset"], 1e-4, cid)
                # RFC 7845 Opus Ogg headers always report 48000 Hz granule clock even for 24 kHz encodes
                self.assertIn(info["runtime_sr"], (24000, 48000), cid)
                self.assertEqual(info["runtime_codec"], "opus", cid)

            tl = json.loads((GRAPHICS_ROOT / "scenes" / "s03_coding" / "timeline.json").read_text(encoding="utf-8"))
            cs = mix_scene_stems(tl, lib, out / "s03_coding")
            self.assertEqual(cs["interrupt_policy"], "voice_preempts_scene")
            self.assertLessEqual(cs["mix"]["peak_dbfs"], -1.0)
            ats = [c["at_ms"] for c in cs["cues"]]
            self.assertEqual(ats, sorted(ats))
            self.assertTrue(len(cs["cues"]) >= 15)

    def test_p5b1_bed_excluded_from_scene_and_check_has_no_circle(self) -> None:
        tl_bed = json.loads((GRAPHICS_ROOT / "scenes" / "s08_bedtime" / "timeline.json").read_text(encoding="utf-8"))
        for excl in ("p081", "p082", "p083"):
            self.assertNotIn(excl, tl_bed["prop_refs"])
            ce = json.loads((GRAPHICS_ROOT / "props" / excl / "card.json").read_text(encoding="utf-8"))
            self.assertEqual(ce["scene_refs"], [])
        self.assertEqual(tl_bed["prop_refs"], ["p080"])
        chk_svg = (GRAPHICS_ROOT / "props" / "p035" / "source.svg").read_text(encoding="utf-8")
        self.assertNotIn("<circle", chk_svg.lower())


class P5CDailyCompanionTests(unittest.TestCase):
    def test_p5c_ten_svgs_sanitize_cleanly(self) -> None:
        from deskbot_assets.vector_renderer import sanitize_svg

        for pid in ("p016", "p022", "p023", "p024", "p025", "p026", "p027", "p028", "p029", "p030"):
            svg_p = GRAPHICS_ROOT / "props" / pid / "source.svg"
            self.assertTrue(svg_p.is_file(), f"Missing SVG {svg_p}")
            txt = svg_p.read_text(encoding="utf-8")
            sanitize_svg(txt, source_name=f"{pid}.svg")
            self.assertNotIn("<text", txt.lower())
            self.assertNotIn("<script", txt.lower())

    def test_p5c_thirty_prop_cards_real_sources_and_even_dims(self) -> None:
        from deskbot_assets.p5_studio import BATCH_P5_C

        self.assertEqual(len(BATCH_P5_C), 30)
        for pid in BATCH_P5_C:
            card = json.loads((GRAPHICS_ROOT / "props" / pid / "card.json").read_text(encoding="utf-8"))
            self.assertEqual(card["review_state"], "review_required")
            self.assertFalse(card["source"]["path"].startswith("planned:"))
            self.assertTrue((REPO_ROOT / card["source"]["path"]).is_file(), card["source"]["path"])
            self.assertEqual(card["dimensions"]["native_w_px"] % 2, 0)
            self.assertEqual(card["dimensions"]["native_h_px"] % 2, 0)

    def test_p5c_foley_58_clips_quality_and_silence_rules(self) -> None:
        import wave
        from deskbot_assets.p5c_foley import build_p5c_foley_library

        with tempfile.TemporaryDirectory(prefix="nemo_p5c_foley_") as tmp_str:
            lib = build_p5c_foley_library(Path(tmp_str), graphics_root=None)
            self.assertEqual(len(lib), 58)
            self.assertIn("fx_nemo_idea", lib)
            for cid, info in lib.items():
                v1 = info["variations"][0]
                with wave.open(v1["master_wav"], "rb") as wf:
                    self.assertEqual(wf.getframerate(), 48000, cid)
                    self.assertEqual(wf.getsampwidth(), 3, cid)
                    self.assertEqual(wf.getnchannels(), 1, cid)
                self.assertLessEqual(v1["peak_dbfs"], -1.0, cid)
                self.assertLess(v1["dc_offset"], 1e-4, cid)
                self.assertIn(info["runtime_sr"], (24000, 48000), cid)
                self.assertEqual(info["runtime_codec"], "opus", cid)

        # Listening and speaking eye animations must stay strictly silent
        for silent_id in ("e01_idle_breathe", "e10_thinking", "e11_listening", "e12_speaking"):
            tl = json.loads((GRAPHICS_ROOT / "scenes" / silent_id / "timeline.json").read_text(encoding="utf-8"))
            self.assertEqual(tl["tracks"]["foley"], [], silent_id)
            self.assertEqual(tl["tracks"]["character_sfx"], [], silent_id)
            self.assertEqual(tl["tracks"]["prop"], [], silent_id)

    def test_coding_bug_in_l2_and_sketch_10s_five_acts(self) -> None:
        tl_cod = json.loads((GRAPHICS_ROOT / "scenes" / "s03_coding" / "timeline.json").read_text(encoding="utf-8"))
        l3_refs = [p["ref"] for p in tl_cod["tracks"]["prop"] if p["layer"] == "L3"]
        self.assertEqual(l3_refs, ["p035"])
        tl_sk = json.loads((GRAPHICS_ROOT / "scenes" / "s06_sketch" / "timeline.json").read_text(encoding="utf-8"))
        self.assertEqual(tl_sk["duration_ms"], 10000)
        brush_strokes = [f for f in tl_sk["tracks"]["foley"] if f["clip"] == "fx_brush_stroke"]
        self.assertEqual(len(brush_strokes), 5)
        char_clips = {c["clip"] for c in tl_sk["tracks"]["character_sfx"]}
        self.assertIn("fx_nemo_idea", char_clips)
        self.assertIn("fx_nemo_curious", char_clips)


        # Verify s03_coding and s06_sketch finalized & approved
        for app_id in ("s03_coding", "s06_sketch"):
            tl_a = json.loads((GRAPHICS_ROOT / "scenes" / app_id / "timeline.json").read_text(encoding="utf-8"))
            self.assertEqual(tl_a["status"], "approved", app_id)

        # Verify P5-C single vs double blink distinctions
        tl_e3 = json.loads((GRAPHICS_ROOT / "scenes" / "e03_blink_soft" / "timeline.json").read_text(encoding="utf-8"))
        tl_e4 = json.loads((GRAPHICS_ROOT / "scenes" / "e04_double_blink" / "timeline.json").read_text(encoding="utf-8"))
        self.assertEqual(sum(1 for e in tl_e3["tracks"]["eye"] if e["blink"] == 1), 1)
        self.assertEqual(sum(1 for e in tl_e4["tracks"]["eye"] if e["blink"] == 1), 2)


class P5DPlayfulNemoTests(unittest.TestCase):
    def test_p5d_two_svgs_sanitize_cleanly(self) -> None:
        from deskbot_assets.vector_renderer import sanitize_svg

        for pid in ("p049", "p069"):
            svg_p = GRAPHICS_ROOT / "props" / pid / "source.svg"
            self.assertTrue(svg_p.is_file(), f"Missing SVG {svg_p}")
            txt = svg_p.read_text(encoding="utf-8")
            sanitize_svg(txt, source_name=f"{pid}.svg")
            self.assertNotIn("<text", txt.lower())
            self.assertNotIn("<script", txt.lower())

    def test_p5d_thirty_prop_cards_complete(self) -> None:
        from deskbot_assets.p5_studio import BATCH_P5_D

        self.assertEqual(len(BATCH_P5_D), 30)
        for pid in BATCH_P5_D:
            card = json.loads((GRAPHICS_ROOT / "props" / pid / "card.json").read_text(encoding="utf-8"))
            self.assertEqual(card["review_state"], "review_required")
            self.assertFalse(card["source"]["path"].startswith("planned:"))
            self.assertTrue((REPO_ROOT / card["source"]["path"]).is_file(), card["source"]["path"])
            self.assertEqual(card["dimensions"]["native_w_px"] % 2, 0)
            self.assertEqual(card["dimensions"]["native_h_px"] % 2, 0)
            self.assertIn("base_target_max_px", card["dimensions"])

    def test_p5d_foley_76_clips_quality(self) -> None:
        import wave
        from deskbot_assets.p5d_foley import build_p5d_foley_library

        with tempfile.TemporaryDirectory(prefix="nemo_p5d_foley_") as tmp_str:
            lib = build_p5d_foley_library(Path(tmp_str), graphics_root=None)
            self.assertEqual(len(lib), 76)
            for cid, info in lib.items():
                v1 = info["variations"][0]
                with wave.open(v1["master_wav"], "rb") as wf:
                    self.assertEqual(wf.getframerate(), 48000, cid)
                    self.assertEqual(wf.getsampwidth(), 3, cid)
                    self.assertEqual(wf.getnchannels(), 1, cid)
                self.assertLessEqual(v1["peak_dbfs"], -1.0, cid)
                self.assertLess(v1["dc_offset"], 1e-4, cid)
                self.assertIn(info["runtime_sr"], (24000, 48000), cid)
                self.assertEqual(info["runtime_codec"], "opus", cid)


class P5ECatalogCompletionTests(unittest.TestCase):
    def test_p5e_twenty_prop_cards_and_zero_planned(self) -> None:
        from deskbot_assets.p5_studio import BATCH_P5_E

        self.assertEqual(len(BATCH_P5_E), 20)
        for pid in BATCH_P5_E:
            card = json.loads((GRAPHICS_ROOT / "props" / pid / "card.json").read_text(encoding="utf-8"))
            self.assertEqual(card["review_state"], "review_required")
            self.assertFalse(card["source"]["path"].startswith("planned:"))
            self.assertTrue((REPO_ROOT / card["source"]["path"]).is_file(), card["source"]["path"])
            self.assertEqual(card["dimensions"]["native_w_px"] % 2, 0)
            self.assertEqual(card["dimensions"]["native_h_px"] % 2, 0)
            self.assertIn("base_target_max_px", card["dimensions"])

        # Final m11_low_battery timeline & storyboard
        tl_m11 = json.loads((GRAPHICS_ROOT / "scenes" / "m11_low_battery" / "timeline.json").read_text(encoding="utf-8"))
        self.assertEqual(tl_m11["status"], "review_required")
        self.assertEqual(tl_m11["prop_refs"], ["p071"])
        self.assertTrue((GRAPHICS_ROOT / "scenes" / "m11_low_battery" / "storyboard.md").is_file())

    def test_p5e_foley_80_clips_quality(self) -> None:
        import wave
        from deskbot_assets.p5e_foley import build_p5e_foley_library

        with tempfile.TemporaryDirectory(prefix="nemo_p5e_foley_") as tmp_str:
            lib = build_p5e_foley_library(Path(tmp_str), graphics_root=None)
            self.assertEqual(len(lib), 80)
            for cid, info in lib.items():
                v1 = info["variations"][0]
                with wave.open(v1["master_wav"], "rb") as wf:
                    self.assertEqual(wf.getframerate(), 48000, cid)
                    self.assertEqual(wf.getsampwidth(), 3, cid)
                    self.assertEqual(wf.getnchannels(), 1, cid)
                self.assertLessEqual(v1["peak_dbfs"], -1.0, cid)
                self.assertLess(v1["dc_offset"], 1e-4, cid)
                self.assertIn(info["runtime_sr"], (24000, 48000), cid)
                self.assertEqual(info["runtime_codec"], "opus", cid)

    def test_s05_read_book_psram_admission_under_art_studio(self) -> None:
        d = json.loads((REPO_ROOT / "scenarios/dist/nemo_p5_d/p5d_report_metrics.json").read_text(encoding="utf-8"))
        s05 = next(s for s in d["scenes"] if s["scene_id"] == "s05_read_book")
        self.assertLessEqual(s05["psram_ring2_kib"], 229.6)
        self.assertEqual(s05["audit_30fps"]["frames_outside_r200"], 0)
        self.assertEqual(s05["l3"]["frame_count"], 1)


class P5FFinalQATests(unittest.TestCase):
    def test_p5f_audit_and_candidate_bundle_integrity(self) -> None:
        m_path = REPO_ROOT / "scenarios/dist/nemo_p5_f/p5f_audit_metrics.json"
        self.assertTrue(m_path.is_file(), "Run nemo-assets p5f-audit first")
        rep = json.loads(m_path.read_text(encoding="utf-8"))
        self.assertTrue(rep["ok"], f"P5-F audit errors: {rep['errors']}")
        self.assertEqual(rep["admission_violations"], [])
        self.assertEqual(rep["counts"]["props_verified"], 100)
        self.assertEqual(rep["counts"]["ngp1_packs_verified"], 28)
        self.assertEqual(rep["counts"]["timelines_verified"], 40)
        self.assertEqual(rep["counts"]["master_wavs_verified"], 80)
        self.assertEqual(rep["counts"]["mix_wavs_verified"], 40)
        self.assertEqual(rep["gates"]["human_art_audio_acceptance"], "NOT_RUN")
        self.assertEqual(rep["gates"]["rev12_2_gate_12fps"], "FAIL")
        self.assertEqual(rep["gates"]["p6_offline_integration"], "CONDITIONAL_GO")
        self.assertEqual(rep["gates"]["production_db001_release"], "NO_GO")
        bdir = REPO_ROOT / "scenarios/dist/nemo_p5_f/candidate_bundle_v1.0"
        for fn in ("catalog_manifest.json", "capability_matrix_p6.json", "rollback_manifest.json", "SHA256SUMS"):
            self.assertTrue((bdir / fn).is_file(), fn)


if __name__ == "__main__":
    unittest.main()
