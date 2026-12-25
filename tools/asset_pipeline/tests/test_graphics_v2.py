"""Unit, sanitizer, reproducibility, and NGA1 fuzz tests for Nemo Graphics V2."""

from __future__ import annotations

import hashlib
import json
import struct
import tempfile
import unittest
from pathlib import Path

from PIL import Image

from deskbot_assets.catalog_v2 import load_catalog, validate_catalog_v2
from deskbot_assets.clip_packer import (
    _ENTRY_FMT,
    _HEADER_FMT,
    pack_nga1,
    pack_staging_bundle,
    verify_nga1,
    verify_staging_bundle,
)
from deskbot_assets.motion_compiler import evaluate_motion_clip
from deskbot_assets.qa_graphics import check_icon_qa
from deskbot_assets.sprite_pipeline import decode_lvgl9_bin_header, encode_lvgl9_bin
from deskbot_assets.vector_renderer import rasterize_svg, roundtrip_rgb565a8_image, sanitize_svg

REPO_ROOT = Path(__file__).resolve().parents[3]
GRAPHICS_ROOT = REPO_ROOT / "assets" / "graphics" / "v2"
E2D_ROOT = GRAPHICS_ROOT / "expressive_2d"
HERO_IDS = ["p001", "p011", "p021", "p061", "p092"]


class GraphicsV2Tests(unittest.TestCase):
    def test_catalog_v2_schema_and_counts(self) -> None:
        errors = validate_catalog_v2(GRAPHICS_ROOT)
        self.assertEqual(errors, [], f"Catalog validation errors: {errors}")
        cat = load_catalog(GRAPHICS_ROOT)
        self.assertEqual(len(cat["icons"]), 100)
        self.assertEqual(sum(1 for i in cat["icons"] if i["priority"] == "P0"), 20)
        # Only the 5 hero concepts are in review_required; remaining 95 stay planned.
        review_req = sorted(i["id"] for i in cat["icons"] if i["review_status"] == "review_required")
        planned = sum(1 for i in cat["icons"] if i["review_status"] == "planned")
        self.assertEqual(review_req, HERO_IDS)
        self.assertEqual(planned, 95)

    def test_svg_sanitizer_rejects_unsafe_constructs(self) -> None:
        bad_svgs = [
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><script>alert(1)</script></svg>',
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><image href="https://example.com/a.png"/></svg>',
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect onclick="x()" width="10" height="10"/></svg>',
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect fill="url(https://evil.example/g)"/></svg>',
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><text>hi</text></svg>',
            '<!DOCTYPE svg SYSTEM "http://evil.example/a.dtd"><svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"/>',
        ]
        for bad in bad_svgs:
            with self.assertRaises(ValueError, msg=f"Should reject: {bad}"):
                sanitize_svg(bad, source_name="test.svg")

    def test_five_hero_icons_reproducible_and_qa_pass(self) -> None:
        cat = {i["id"]: i for i in load_catalog(GRAPHICS_ROOT)["icons"]}
        for iid in HERO_IDS:
            item = cat[iid]
            svg_text = (GRAPHICS_ROOT / item["source_svg"]).read_text(encoding="utf-8")
            size = int(item["native_size_px"])
            img1 = rasterize_svg(svg_text, size, supersample=2, source_name=f"{iid}.svg")
            img2 = rasterize_svg(svg_text, size, supersample=2, source_name=f"{iid}.svg")
            _, b1 = roundtrip_rgb565a8_image(img1)
            _, b2 = roundtrip_rgb565a8_image(img2)
            self.assertEqual(hashlib.sha256(b1).hexdigest(), hashlib.sha256(b2).hexdigest(), f"Non-deterministic render for {iid}")

            qa = check_icon_qa(img1, icon_id=iid, native_size_px=size)
            self.assertTrue(qa["ok"], f"QA failed for {iid}: {qa['issues']}")
            self.assertEqual(qa["min_alpha"], 0)
            self.assertEqual(qa["edge_opaque_px"], 0)
            self.assertTrue(qa["safe_circle_ok"])

    def test_five_pilot_motions_and_nga1_roundtrip(self) -> None:
        clips_dir = GRAPHICS_ROOT / "motion" / "clips"
        clip_files = sorted(clips_dir.glob("*.json"))
        self.assertEqual(len(clip_files), 5)
        for clip_path in clip_files:
            spec = json.loads(clip_path.read_text(encoding="utf-8"))
            svg_path = GRAPHICS_ROOT / "icons" / f"{spec['icon_id']}.svg"
            frames, ts_ms, dur_ms, meta = evaluate_motion_clip(spec, svg_path, supersample=1)
            expected_frames = round(spec["duration_ms"] * spec["fps"] / 1000.0)
            self.assertEqual(len(frames), expected_frames, clip_path.name)
            # Loop clips must not duplicate the endpoint frame at t == duration_ms
            if spec.get("loop"):
                self.assertLess(ts_ms[-1], spec["duration_ms"], clip_path.name)

            nga = pack_nga1(frames, ts_ms, dur_ms, pivot_norm=spec.get("pivot_normalized", [0.5, 0.5]))
            info = verify_nga1(nga)
            self.assertEqual(info["frame_count"], expected_frames)
            self.assertEqual(info["canvas"], [spec["canvas_px"], spec["canvas_px"]])
            self.assertIsNotNone(meta["union_bbox"])

    def test_nga1_negative_and_fuzz_validation(self) -> None:
        frames = [Image.new("RGBA", (16, 16), (53, 220, 255, 255)) for _ in range(2)]
        good = bytearray(pack_nga1(frames, [0, 50], [50, 50]))
        verify_nga1(bytes(good))

        # Truncated header
        with self.assertRaises(ValueError):
            verify_nga1(bytes(good[:10]))

        # Bad magic
        bad = bytearray(good)
        bad[0:4] = b"XXXX"
        with self.assertRaises(ValueError):
            verify_nga1(bytes(bad))

        # Corrupted header CRC
        bad = bytearray(good)
        bad[22] ^= 0xFF
        with self.assertRaises(ValueError):
            verify_nga1(bytes(bad))

        # Truncated frame table / payload
        with self.assertRaises(ValueError):
            verify_nga1(bytes(good[:-1]))

        # Corrupted payload CRC
        bad = bytearray(good)
        bad[-1] ^= 0x01
        with self.assertRaises(ValueError):
            verify_nga1(bytes(bad))

        # Bad stride in entry 0
        bad = bytearray(good)
        hdr_sz = struct.calcsize(_HEADER_FMT)
        entry = list(struct.unpack_from(_ENTRY_FMT, bad, hdr_sz))
        entry[6] = 999  # stride mismatch
        struct.pack_into(_ENTRY_FMT, bad, hdr_sz, *entry)
        with self.assertRaises(ValueError):
            verify_nga1(bytes(bad))

    def test_staging_pack_guards_and_verify(self) -> None:
        with tempfile.TemporaryDirectory(prefix="nemo_v2_pack_") as tmp_str:
            tmp = Path(tmp_str)
            render_dir = tmp / "render"
            (render_dir / "sprites").mkdir(parents=True)
            cat = {i["id"]: i for i in load_catalog(GRAPHICS_ROOT)["icons"]}
            item = cat["p001"]
            svg_text = (GRAPHICS_ROOT / item["source_svg"]).read_text(encoding="utf-8")
            img = rasterize_svg(svg_text, 128, supersample=1, source_name="p001.svg")
            _, bin_bytes = roundtrip_rgb565a8_image(img)
            (render_dir / "sprites" / "p001.bin").write_bytes(bin_bytes)

            # Must refuse packing review_required assets without --allow-unapproved-pilot
            with self.assertRaises(ValueError):
                pack_staging_bundle(
                    GRAPHICS_ROOT,
                    render_dir,
                    tmp / "staging_blocked",
                    icon_ids=["p001"],
                    approved_only=True,
                    allow_unapproved_pilot=False,
                )

            # Must refuse writing into legacy library50 directory
            with self.assertRaises(ValueError):
                pack_staging_bundle(
                    GRAPHICS_ROOT,
                    render_dir,
                    tmp / "library50_voice_v5",
                    icon_ids=["p001"],
                    approved_only=False,
                    allow_unapproved_pilot=True,
                )

            # Explicit pilot staging pack verifies cleanly
            staging = tmp / "staging_ok"
            manifest = pack_staging_bundle(
                GRAPHICS_ROOT,
                render_dir,
                staging,
                icon_ids=["p001"],
                approved_only=True,
                allow_unapproved_pilot=True,
            )
            self.assertFalse(manifest["firmware_clip_reader_ready"])
            ok, errs = verify_staging_bundle(staging)
            self.assertTrue(ok, errs)

            # Tampered byte must fail verify_staging_bundle
            sp_path = staging / "media" / "sprites" / "nemo_v2" / "p001.bin"
            raw = bytearray(sp_path.read_bytes())
            raw[-1] ^= 0xAA
            sp_path.write_bytes(bytes(raw))
            ok_bad, errs_bad = verify_staging_bundle(staging)
            self.assertFalse(ok_bad)
            self.assertTrue(len(errs_bad) > 0)

    def test_lvgl9_strict_stride_validation_and_4x2_alpha_fixture(self) -> None:
        pixels = [
            (53, 220, 255, 0),    (255, 183, 43, 64),   (255, 92, 141, 128),  (44, 229, 155, 192),
            (53, 220, 255, 255),  (255, 183, 43, 192),  (255, 92, 141, 128),  (240, 248, 255, 64),
        ]
        im = Image.new("RGBA", (4, 2))
        im.putdata(pixels)
        good = encode_lvgl9_bin(im, with_alpha=True)
        hdr = decode_lvgl9_bin_header(good)
        self.assertEqual(hdr["stride"], 8)
        self.assertEqual(hdr["width"], 4)
        self.assertEqual(hdr["height"], 2)
        for bad_stride in (0, 4, 10, 16):
            bad = bytearray(good)
            struct.pack_into("<H", bad, 8, bad_stride)
            with self.assertRaises(ValueError, msg=f"Should reject stride={bad_stride}"):
                decode_lvgl9_bin_header(bytes(bad))

    def test_expressive_2d_five_heroes_and_clips(self) -> None:
        cat = {i["id"]: i for i in load_catalog(GRAPHICS_ROOT)["icons"]}
        for name in ("p001_flat.svg", "p001_soft_toon.svg"):
            sanitize_svg((E2D_ROOT / "icons" / name).read_text(encoding="utf-8"), source_name=name)
        for iid in HERO_IDS:
            svg_path = E2D_ROOT / "icons" / f"{iid}.svg"
            svg_text = svg_path.read_text(encoding="utf-8")
            size = int(cat[iid]["native_size_px"])
            im1 = rasterize_svg(svg_text, size, supersample=2, source_name=svg_path.name)
            im2 = rasterize_svg(svg_text, size, supersample=2, source_name=svg_path.name)
            _, b1 = roundtrip_rgb565a8_image(im1)
            _, b2 = roundtrip_rgb565a8_image(im2)
            self.assertEqual(hashlib.sha256(b1).hexdigest(), hashlib.sha256(b2).hexdigest())
            qa = check_icon_qa(im1, icon_id=iid, native_size_px=size)
            self.assertTrue(qa["ok"], qa["issues"])
            self.assertEqual(qa["edge_opaque_px"], 0)
            self.assertTrue(qa["safe_circle_ok"])

        clip_files = sorted((E2D_ROOT / "motion" / "clips").glob("*.json"))
        self.assertEqual(len(clip_files), 5)
        for cp in clip_files:
            spec = json.loads(cp.read_text(encoding="utf-8"))
            svg_path = E2D_ROOT / "icons" / f"{spec['icon_id']}.svg"
            frames, ts_ms, dur_ms, _ = evaluate_motion_clip(spec, svg_path, supersample=1)
            expected = round(spec["duration_ms"] * spec["fps"] / 1000.0)
            self.assertEqual(len(frames), expected, cp.name)
            nga = pack_nga1(frames, ts_ms, dur_ms, pivot_norm=spec["pivot_normalized"])
            info = verify_nga1(nga)
            self.assertEqual(info["frame_count"], expected)

    def test_stage_25d_pilot_specs_and_catalog_untouched(self) -> None:
        import ast

        stage_root = GRAPHICS_ROOT / "stage_25d"
        tokens = json.loads((stage_root / "design_tokens.json").read_text(encoding="utf-8"))
        self.assertEqual(tokens["render_engine"], "CYCLES")
        self.assertEqual(tokens["view_transform"], "Standard")
        self.assertFalse(tokens["composition"]["bake_eyes_into_prop_asset"])
        self.assertEqual(len(tokens["stage_layers"]), 3)

        builder_src = (stage_root / "blender" / "nemo_stage_builder.py").read_text(encoding="utf-8")
        ast.parse(builder_src)

        scene_files = sorted((stage_root / "scenes").glob("*.json"))
        self.assertEqual(len(scene_files), 3)
        for sf in scene_files:
            sc = json.loads(sf.read_text(encoding="utf-8"))
            self.assertEqual(sc["eye_fps"], 30)
            self.assertEqual(sc["prop_fps"], 20)
            self.assertGreaterEqual(sc["duration_ms"], 2000)
            self.assertLessEqual(sc["duration_ms"], 4000)
            self.assertTrue(len(sc["eye_cues"]) >= 4)

        # Canonical catalog stays unchanged at 5 review_required, 95 planned
        cat = load_catalog(GRAPHICS_ROOT)
        self.assertEqual(sorted(i["id"] for i in cat["icons"] if i["review_status"] == "review_required"), HERO_IDS)
        self.assertEqual(sum(1 for i in cat["icons"] if i["review_status"] == "planned"), 95)

    def test_stage_25d_rev3_art_studio_specs(self) -> None:
        import ast

        rev3_root = GRAPHICS_ROOT / "stage_25d_rev3"
        tokens = json.loads((rev3_root / "design_tokens.json").read_text(encoding="utf-8"))
        self.assertEqual(tokens["revision"], "rev3")
        self.assertEqual(tokens["scene_scope"], "stage_s03_art_studio_only")
        self.assertFalse(tokens["display"]["hud_rings_in_main_preview"])
        self.assertEqual(set(tokens["layer_contract"].keys()), {"L0", "L1", "L2", "L3"})
        self.assertFalse(tokens["occlusion_target"]["bake_eyes_into_prop"])

        builder_src = (rev3_root / "blender" / "art_studio_rev3_builder.py").read_text(encoding="utf-8")
        ast.parse(builder_src)

        sc = json.loads((rev3_root / "scenes" / "art_studio_rev3.json").read_text(encoding="utf-8"))
        self.assertFalse(sc["hud_rings"])
        self.assertEqual(sc["eye_fps"], 30)
        self.assertEqual(sc["prop_fps"], 20)
        self.assertEqual(len(sc["storyboard"]), 5)

    def test_stage_25d_rev4_pilot_specs_and_catalog_untouched(self) -> None:
        import ast

        rev4_root = GRAPHICS_ROOT / "stage_25d_rev4"
        tokens = json.loads((rev4_root / "design_tokens.json").read_text(encoding="utf-8"))
        self.assertEqual(tokens["revision"], "rev4")
        self.assertEqual(tokens["status"], "review_required")
        self.assertFalse(tokens["display"]["hud_rings_in_main_preview"])
        self.assertEqual(tokens["display"]["safe_circle_qa_only_radius_px"], 200)
        self.assertEqual(set(tokens["layer_contract"].keys()), {"L0", "L1", "L2", "L3"})
        self.assertFalse(tokens["occlusion_target"]["bake_eyes_into_prop"])
        self.assertEqual(tokens["shared_hand_rig"]["builder"], "build_nemo_robot_hand")

        builder_src = (rev4_root / "blender" / "nemo_stage_rev4_builder.py").read_text(encoding="utf-8")
        ast.parse(builder_src)
        self.assertIn("def build_nemo_robot_hand(", builder_src)

        scene_files = sorted((rev4_root / "scenes").glob("*.json"))
        self.assertEqual(len(scene_files), 3)
        for sf in scene_files:
            sc = json.loads(sf.read_text(encoding="utf-8"))
            self.assertEqual(sc["status"], "review_required")
            self.assertFalse(sc["hud_rings"])
            self.assertEqual(sc["eye_fps"], 30)
            self.assertEqual(sc["prop_fps"], 20)
            self.assertEqual(len(sc["storyboard"]), 6)

        # Canonical catalog stays untouched at 5 review_required, 95 planned
        cat = load_catalog(GRAPHICS_ROOT)
        self.assertEqual(sorted(i["id"] for i in cat["icons"] if i["review_status"] == "review_required"), HERO_IDS)
        self.assertEqual(sum(1 for i in cat["icons"] if i["review_status"] == "planned"), 95)

    def test_stage_25d_rev5_pilot_specs_and_catalog_untouched(self) -> None:
        import ast

        rev5_root = GRAPHICS_ROOT / "stage_25d_rev5"
        tokens = json.loads((rev5_root / "design_tokens.json").read_text(encoding="utf-8"))
        self.assertEqual(tokens["revision"], "rev5-pilot-v1")
        self.assertEqual(tokens["status"], "approved_for_p3_p4_bench")
        self.assertFalse(tokens["display"]["hud_rings_in_main_preview"])
        self.assertEqual(tokens["display"]["safe_circle_qa_only_radius_px"], 200)
        self.assertEqual(set(tokens["layer_contract"].keys()), {"L0", "L1", "L2", "L3"})
        self.assertFalse(tokens["occlusion_target"]["bake_eyes_into_prop"])
        self.assertEqual(tokens["shared_hand_rig"]["builder"], "build_nemo_robot_hand")

        builder_src = (rev5_root / "blender" / "nemo_stage_rev5_builder.py").read_text(encoding="utf-8")
        ast.parse(builder_src)
        self.assertIn("SteamCurve_", builder_src)

        scene_files = sorted((rev5_root / "scenes").glob("*.json"))
        self.assertEqual(len(scene_files), 3)
        for sf in scene_files:
            sc = json.loads(sf.read_text(encoding="utf-8"))
            self.assertEqual(sc["revision"], "rev5-pilot-v1")
            self.assertFalse(sc["hud_rings"])
            self.assertEqual(sc["eye_fps"], 30)
            self.assertEqual(sc["prop_fps"], 20)
            self.assertTrue(len(sc["eye_cues"]) >= 5)

        # Canonical catalog stays untouched at 5 review_required, 95 planned
        cat = load_catalog(GRAPHICS_ROOT)
        self.assertEqual(sorted(i["id"] for i in cat["icons"] if i["review_status"] == "review_required"), HERO_IDS)
        self.assertEqual(sum(1 for i in cat["icons"] if i["review_status"] == "planned"), 95)

    def test_nga1_lz4_roundtrip_fallback_and_negative_cases(self) -> None:
        import random
        import zlib
        from deskbot_assets.clip_packer import (
            NGA1_FLAG_ALLOW_LZ4,
            NGA1_FLAG_RAW_SEQUENTIAL,
            pack_nga1_raw_payloads,
        )

        # 1. Compressible frame round-trips identically with matching RGB565+Alpha+CRC32.
        w, h = 64, 48
        raw_len = w * h * 3
        comp_frame = (b"\x1F\x00" * (w * h)) + (b"\xFF" * (w * h))
        raw_nga = pack_nga1_raw_payloads([comp_frame], (w, h), [0], [50], compression="raw")
        lz4_nga = pack_nga1_raw_payloads([comp_frame], (w, h), [0], [50], compression="lz4")
        self.assertLess(len(lz4_nga), len(raw_nga) // 2)
        raw_info = verify_nga1(raw_nga)
        lz4_info = verify_nga1(lz4_nga)
        self.assertEqual(lz4_info["flags"], NGA1_FLAG_RAW_SEQUENTIAL | NGA1_FLAG_ALLOW_LZ4)
        self.assertEqual(lz4_info["codec_summary"]["lz4_frames"], 1)
        self.assertEqual(lz4_info["codec_summary"]["raw_frames"], 0)
        self.assertEqual(raw_info["frames"][0]["crc32"], lz4_info["frames"][0]["crc32"])

        # 2. Incompressible pseudo-random frame triggers automatic RAW fallback.
        rng = random.Random(42)
        rand_frame = rng.randbytes(raw_len)
        fb_nga = pack_nga1_raw_payloads([rand_frame], (w, h), [0], [50], compression="lz4")
        fb_info = verify_nga1(fb_nga)
        self.assertEqual(fb_info["flags"], NGA1_FLAG_RAW_SEQUENTIAL)
        self.assertEqual(fb_info["codec_summary"]["raw_frames"], 1)
        self.assertEqual(fb_info["codec_summary"]["lz4_frames"], 0)

        # 3. Mixed clip: frame 0 LZ4, frame 1 RAW fallback.
        mix_nga = pack_nga1_raw_payloads([comp_frame, rand_frame], (w, h), [0, 50], [50, 50], compression="lz4")
        mix_info = verify_nga1(mix_nga)
        self.assertEqual(mix_info["flags"], NGA1_FLAG_RAW_SEQUENTIAL | NGA1_FLAG_ALLOW_LZ4)
        self.assertEqual(mix_info["codec_summary"]["lz4_frames"], 1)
        self.assertEqual(mix_info["codec_summary"]["raw_frames"], 1)
        self.assertEqual(mix_info["frames"][0]["codec"], "lz4")
        self.assertEqual(mix_info["frames"][1]["codec"], "raw")

        # 4. Negative cases: corrupt LZ4 payload, missing ALLOW_LZ4 header flag, unknown entry.flags.
        bad_payload = bytearray(lz4_nga)
        bad_payload[-1] ^= 0x55
        with self.assertRaises(ValueError):
            verify_nga1(bytes(bad_payload))

        bad_hdr = bytearray(lz4_nga)
        struct.pack_into("<H", bad_hdr, 6, NGA1_FLAG_RAW_SEQUENTIAL)
        struct.pack_into("<I", bad_hdr, 22, zlib.crc32(bad_hdr[:22]) & 0xFFFFFFFF)
        with self.assertRaises(ValueError):
            verify_nga1(bytes(bad_hdr))

        bad_fflag = bytearray(lz4_nga)
        struct.pack_into("<H", bad_fflag, 26 + 30, 0x0002)
        with self.assertRaises(ValueError):
            verify_nga1(bytes(bad_fflag))


if __name__ == "__main__":
    unittest.main()
