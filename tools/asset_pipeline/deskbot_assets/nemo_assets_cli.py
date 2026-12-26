"""CLI entry point for Nemo Graphics V2 Asset Factory (`nemo-assets`)."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
from typing import Any

from PIL import Image

from .catalog_v2 import load_animations, load_catalog, select_icons, validate_catalog_v2
from .clip_packer import pack_nga1, pack_staging_bundle, verify_nga1, verify_staging_bundle
from .motion_compiler import compute_clip_input_hash, evaluate_motion_clip
from .p5_studio import export_p5_inventory, render_p5a_preview_sheets, validate_p5_studio
from .p5b_canary import DEFAULT_P5B_OUT, run_p5b_build
from .p5b1_refinement import DEFAULT_P5B1_OUT, run_p5b1_build
from .p5c_daily_companion import DEFAULT_P5C_OUT, run_p5c_build
from .p5d_playful_nemo import DEFAULT_P5D_OUT, run_p5d_build
from .p5e_catalog_completion import DEFAULT_P5E_OUT, run_p5e_build
from .p5f_final_qa import DEFAULT_P5F_OUT, run_p5f_audit
from .qa_graphics import check_icon_qa, render_ab_legacy_sheet, render_multisize_contact_sheet, render_silent_preview_mp4
from .vector_renderer import rasterize_svg, roundtrip_rgb565a8_image

REPO_ROOT = Path(__file__).resolve().parents[3]
DEFAULT_GRAPHICS_ROOT = REPO_ROOT / "assets" / "graphics" / "v2"
DEFAULT_OUT_DIR = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_pilot"
PREVIEW_SIZES: tuple[int, ...] = (64, 96, 128, 160)


def _parse_ids(raw: str | None) -> list[str] | None:
    if not raw:
        return None
    return [part.strip() for part in raw.split(",") if part.strip()]


def _file_sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _cmd_plan(args: argparse.Namespace) -> int:
    root = args.graphics_root.resolve()
    errors = validate_catalog_v2(root)
    cat = load_catalog(root)
    anims = load_animations(root)
    selected = select_icons(cat, ids=_parse_ids(args.ids), priority=args.priority, approved_only=args.approved_only)
    summary = {
        "ok": len(errors) == 0,
        "errors": errors,
        "catalog_counts": cat.get("counts"),
        "animation_counts": anims.get("counts"),
        "selected_count": len(selected),
        "selected": [
            {
                "id": i["id"],
                "slug": i["slug"],
                "priority": i["priority"],
                "native_size_px": i["native_size_px"],
                "motion": i["default_motion"],
                "review_status": i["review_status"],
                "source_exists": (root / i["source_svg"]).is_file(),
            }
            for i in selected
        ],
    }
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0 if not errors else 1


def _cmd_render(args: argparse.Namespace) -> int:
    root = args.graphics_root.resolve()
    out_dir = args.out.resolve()
    cat = load_catalog(root)
    selected = select_icons(cat, ids=_parse_ids(args.ids), priority=args.priority, approved_only=args.approved_only)
    if not selected:
        raise SystemExit("No icons matched selection.")

    sprites_dir = out_dir / "sprites"
    png_dir = out_dir / "png"
    clips_dir = out_dir / "clips"
    sprites_dir.mkdir(parents=True, exist_ok=True)
    png_dir.mkdir(parents=True, exist_ok=True)
    clips_dir.mkdir(parents=True, exist_ok=True)

    state_file = out_dir / "render_cache.json"
    cache: dict[str, str] = json.loads(state_file.read_text(encoding="utf-8")) if (args.changed_only and state_file.is_file()) else {}

    rendered_icons: list[dict[str, Any]] = []
    for item in selected:
        iid = item["id"]
        svg_path = root / item["source_svg"]
        if not svg_path.is_file():
            raise FileNotFoundError(f"Missing master SVG for {iid}: {svg_path}")
        svg_bytes = svg_path.read_bytes()
        src_hash = hashlib.sha256(svg_bytes).hexdigest()
        cache_key = f"icon:{iid}:{item['native_size_px']}"
        bin_path = sprites_dir / f"{iid}.bin"
        if args.changed_only and cache.get(cache_key) == src_hash and bin_path.is_file():
            rendered_icons.append({"id": iid, "skipped": True, "source_sha256": src_hash})
            continue

        svg_text = svg_bytes.decode("utf-8")
        native = int(item["native_size_px"])
        for sz in PREVIEW_SIZES:
            img = rasterize_svg(svg_text, sz, supersample=2, source_name=svg_path.name)
            img.save(png_dir / f"{iid}_{sz}.png", format="PNG")
            if sz == native:
                _, bin_bytes = roundtrip_rgb565a8_image(img)
                bin_path.write_bytes(bin_bytes)

        cache[cache_key] = src_hash
        rendered_icons.append({
            "id": iid,
            "slug": item["slug"],
            "native_size_px": native,
            "bin_bytes": bin_path.stat().st_size,
            "bin_sha256": _file_sha256(bin_path),
            "source_sha256": src_hash,
        })

    rendered_clips: list[dict[str, Any]] = []
    selected_ids = {i["id"] for i in selected}
    clips_src_dir = root / "motion" / "clips"
    if clips_src_dir.is_dir():
        for clip_json in sorted(clips_src_dir.glob("*.json")):
            clip_spec = json.loads(clip_json.read_text(encoding="utf-8"))
            iid = clip_spec["icon_id"]
            if iid not in selected_ids:
                continue
            svg_path = root / f"icons/{iid}.svg"
            in_hash = compute_clip_input_hash(clip_spec, svg_path.read_bytes())
            nga_path = clips_dir / f"{clip_spec['id']}.nga"
            cache_key = f"clip:{clip_spec['id']}"
            if args.changed_only and cache.get(cache_key) == in_hash and nga_path.is_file():
                rendered_clips.append({"id": clip_spec["id"], "skipped": True, "input_hash": in_hash})
                continue

            frames, ts_ms, dur_ms, meta = evaluate_motion_clip(clip_spec, svg_path, supersample=2)
            nga_bytes = pack_nga1(frames, ts_ms, dur_ms, pivot_norm=clip_spec.get("pivot_normalized", [0.5, 0.5]))
            verify_nga1(nga_bytes)
            nga_path.write_bytes(nga_bytes)
            cache[cache_key] = in_hash
            rendered_clips.append({
                "id": clip_spec["id"],
                "icon_id": iid,
                "frame_count": meta["frame_count"],
                "fps": meta["fps"],
                "duration_ms": meta["duration_ms"],
                "loop": meta["loop"],
                "nga_bytes": len(nga_bytes),
                "nga_sha256": _file_sha256(nga_path),
                "union_bbox": meta["union_bbox"],
            })

    state_file.write_text(json.dumps(cache, indent=2) + "\n", encoding="utf-8")
    report = {"icons": rendered_icons, "clips": rendered_clips}
    (out_dir / "render_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0


def _cmd_qa(args: argparse.Namespace) -> int:
    root = args.graphics_root.resolve()
    out_dir = args.out.resolve()
    cat = load_catalog(root)
    selected = select_icons(cat, ids=_parse_ids(args.ids), priority=args.priority)
    png_dir = out_dir / "png"

    qa_icons: list[dict[str, Any]] = []
    sheet_items: list[dict[str, Any]] = []
    all_ok = True

    for item in selected:
        iid = item["id"]
        native = int(item["native_size_px"])
        nat_img = Image.open(png_dir / f"{iid}_{native}.png").convert("RGBA")
        res = check_icon_qa(nat_img, icon_id=iid, native_size_px=native)
        qa_icons.append(res)
        if not res["ok"]:
            all_ok = False

        q_by_size: dict[int, Image.Image] = {}
        b_by_size: dict[int, int] = {}
        for sz in PREVIEW_SIZES:
            im = Image.open(png_dir / f"{iid}_{sz}.png").convert("RGBA")
            q_im, bin_bytes = roundtrip_rgb565a8_image(im)
            q_by_size[sz] = q_im
            b_by_size[sz] = len(bin_bytes)

        sheet_items.append({
            "id": iid,
            "slug": item["slug"],
            "native_size_px": native,
            "motion": item["default_motion"],
            "review_status": item["review_status"],
            "quantized_by_size": q_by_size,
            "bin_bytes_by_size": b_by_size,
        })

    review_dir = out_dir / "review"
    contact_path = render_multisize_contact_sheet(sheet_items, review_dir / "contact_sheet_v2.png", sizes=PREVIEW_SIZES)
    ab_path = render_ab_legacy_sheet(sheet_items, review_dir / "ab_legacy_vs_v2.png")

    report = {
        "ok": all_ok,
        "icons": qa_icons,
        "contact_sheet": str(contact_path),
        "ab_legacy_sheet": str(ab_path),
    }
    (out_dir / "qa_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0 if all_ok else 1


def _cmd_preview(args: argparse.Namespace) -> int:
    root = args.graphics_root.resolve()
    out_dir = args.out.resolve()
    cat = load_catalog(root)
    selected_ids = {i["id"] for i in select_icons(cat, ids=_parse_ids(args.ids), priority=args.priority)}
    clips_src_dir = root / "motion" / "clips"
    preview_dir = out_dir / "review" / "previews"
    previews: list[dict[str, Any]] = []

    if clips_src_dir.is_dir():
        for clip_json in sorted(clips_src_dir.glob("*.json")):
            clip_spec = json.loads(clip_json.read_text(encoding="utf-8"))
            iid = clip_spec["icon_id"]
            if iid not in selected_ids:
                continue
            svg_path = root / f"icons/{iid}.svg"
            frames, _, _, meta = evaluate_motion_clip(clip_spec, svg_path, supersample=2)
            # Quantize preview frames through RGB565A8 so preview matches AMOLED output
            q_frames = [roundtrip_rgb565a8_image(fr)[0] for fr in frames]
            mp4 = preview_dir / f"{clip_spec['id']}_preview.mp4"
            info = render_silent_preview_mp4(q_frames, meta["fps"], mp4, canvas_px=256)
            info["id"] = clip_spec["id"]
            previews.append(info)

    report = {"ok": True, "previews": previews}
    (out_dir / "preview_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0


def _cmd_pack(args: argparse.Namespace) -> int:
    root = args.graphics_root.resolve()
    cat = load_catalog(root)
    selected = select_icons(cat, ids=_parse_ids(args.ids), priority=args.priority)
    manifest = pack_staging_bundle(
        root,
        args.render_dir.resolve(),
        args.out.resolve(),
        icon_ids=[i["id"] for i in selected],
        approved_only=args.approved_only,
        allow_unapproved_pilot=args.allow_unapproved_pilot,
    )
    print(json.dumps({
        "ok": True,
        "pack_name": manifest["pack_name"],
        "icon_count": len(manifest["icons"]),
        "clip_count": len(manifest["clips"]),
        "pilot_unapproved": manifest["pilot_unapproved"],
        "firmware_clip_reader_ready": manifest["firmware_clip_reader_ready"],
        "out": str(args.out.resolve()),
    }, indent=2))
    return 0


def _cmd_verify(args: argparse.Namespace) -> int:
    ok, errs = verify_staging_bundle(args.bundle.resolve())
    print(json.dumps({"ok": ok, "bundle": str(args.bundle.resolve()), "errors": errs}, indent=2))
    return 0 if ok else 1


def _cmd_p5_validate(args: argparse.Namespace) -> int:
    root = args.graphics_root.resolve()
    result = validate_p5_studio(root)
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if result["ok"] else 1


def _cmd_inventory(args: argparse.Namespace) -> int:
    root = args.graphics_root.resolve()
    out_dir = args.out.resolve()
    manifest = export_p5_inventory(root, out_dir, baseline_commit=args.baseline)
    print(json.dumps({
        "ok": True,
        "milestone": manifest["milestone"],
        "baseline_commit": manifest["baseline_commit"],
        "counts": manifest["counts"],
        "batch_counts": manifest["batch_counts"],
        "out": str(out_dir / "manifests"),
    }, indent=2, ensure_ascii=False))
    return 0


def _cmd_p5_preview(args: argparse.Namespace) -> int:
    root = args.graphics_root.resolve()
    out_dir = args.out.resolve()
    files = render_p5a_preview_sheets(root, out_dir)
    print(json.dumps({"ok": True, "previews": files}, indent=2))
    return 0


def _cmd_p5b_build(args: argparse.Namespace) -> int:
    summary = run_p5b_build(args.out.resolve())
    print(json.dumps({
        "ok": summary["ok"],
        "props_count": summary["props_count"],
        "foley_clips_authored": summary["foley_clips_authored"],
        "scenes": [s["scene_id"] for s in summary["scenes"]],
        "metrics_file": str(args.out.resolve() / "p5b_report_metrics.json"),
    }, indent=2))
    return 0


def _cmd_p5b1_build(args: argparse.Namespace) -> int:
    summary = run_p5b1_build(args.out.resolve())
    print(json.dumps({
        "ok": summary["ok"],
        "props_count": summary["props_count"],
        "foley_clips_authored": summary["foley_clips_authored"],
        "scenes": [s["scene_id"] for s in summary["scenes"]],
        "metrics_file": str(args.out.resolve() / "p5b1_report_metrics.json"),
    }, indent=2))
    return 0


def _cmd_p5c_build(args: argparse.Namespace) -> int:
    summary = run_p5c_build(args.out.resolve())
    print(json.dumps({
        "ok": summary["ok"],
        "props_count": summary["props_count"],
        "foley_clips_authored": summary["foley_clips_authored"],
        "timelines_authored": summary["timelines_authored"],
        "scenes": [s["scene_id"] for s in summary["scenes"]],
        "eye_animations": [e["scene_id"] for e in summary["eye_animations"]],
        "metrics_file": str(args.out.resolve() / "p5c_report_metrics.json"),
    }, indent=2))
    return 0


def _cmd_p5d_build(args: argparse.Namespace) -> int:
    summary = run_p5d_build(args.out.resolve())
    print(json.dumps({
        "ok": summary["ok"],
        "props_count": summary["props_count"],
        "foley_clips_authored": summary["foley_clips_authored"],
        "timelines_authored": summary["timelines_authored"],
        "scenes": [s["scene_id"] for s in summary["scenes"]],
        "metrics_file": str(args.out.resolve() / "p5d_report_metrics.json"),
    }, indent=2))
    return 0


def _cmd_p5e_build(args: argparse.Namespace) -> int:
    summary = run_p5e_build(args.out.resolve())
    print(json.dumps({
        "ok": summary["ok"],
        "props_count": summary["props_count"],
        "foley_clips_authored": summary["foley_clips_authored"],
        "timelines_authored": summary["timelines_authored"],
        "scenes": [s["scene_id"] for s in summary["scenes"]],
        "all100_contact_sheet": summary["all100_contact_sheet"],
        "metrics_file": str(args.out.resolve() / "p5e_report_metrics.json"),
    }, indent=2))
    return 0


def _cmd_p5f_audit(args: argparse.Namespace) -> int:
    summary = run_p5f_audit(args.out.resolve(), args.graphics_root.resolve())
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0 if summary["ok"] else 1


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="nemo-assets", description="Nemo Graphics V2 Asset Factory CLI")
    parser.add_argument("--graphics-root", type=Path, default=DEFAULT_GRAPHICS_ROOT)
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_plan = sub.add_parser("plan", help="Validate catalog 100/40 and show selected icons")
    p_plan.add_argument("--ids", default=None)
    p_plan.add_argument("--priority", default=None, choices=["P0", "P1"])
    p_plan.add_argument("--approved-only", action="store_true")

    p_ren = sub.add_parser("render", help="Render SVG masters and pilot motion clips")
    p_ren.add_argument("--ids", default=None)
    p_ren.add_argument("--priority", default=None, choices=["P0", "P1"])
    p_ren.add_argument("--approved-only", action="store_true")
    p_ren.add_argument("--changed-only", action="store_true")
    p_ren.add_argument("--out", type=Path, default=DEFAULT_OUT_DIR)

    p_qa = sub.add_parser("qa", help="Run technical QA checks and render contact + A/B sheets")
    p_qa.add_argument("--ids", default=None)
    p_qa.add_argument("--priority", default=None, choices=["P0", "P1"])
    p_qa.add_argument("--out", type=Path, default=DEFAULT_OUT_DIR)

    p_prev = sub.add_parser("preview", help="Render silent FFmpeg MP4 previews for pilot motion clips")
    p_prev.add_argument("--ids", default=None)
    p_prev.add_argument("--priority", default=None, choices=["P0", "P1"])
    p_prev.add_argument("--out", type=Path, default=DEFAULT_OUT_DIR)

    p_pack = sub.add_parser("pack", help="Pack rendered V2 assets into isolated staging directory")
    p_pack.add_argument("--ids", default=None)
    p_pack.add_argument("--priority", default=None, choices=["P0", "P1"])
    p_pack.add_argument("--render-dir", type=Path, default=DEFAULT_OUT_DIR)
    p_pack.add_argument("--out", type=Path, default=DEFAULT_OUT_DIR / "staging_pack")
    p_pack.add_argument("--approved-only", action="store_true", default=True)
    p_pack.add_argument("--allow-unapproved-pilot", action="store_true")

    p_ver = sub.add_parser("verify", help="Verify staging bundle SHA256SUMS, LVGL9 .bin, and NGA1 clips")
    p_ver.add_argument("--bundle", type=Path, required=True)

    sub.add_parser("p5-validate", help="Validate P5-A Art Bible, rigs, Foley, 100 prop cards, 40 animations, 6 timelines")

    p_inv = sub.add_parser("inventory", help="Export P5-A inventory manifest JSON and CSV tables")
    p_inv.add_argument("--baseline", default="0302c31")
    p_inv.add_argument("--out", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "nemo_p5_a")

    p_p5prev = sub.add_parser("p5-preview", help="Render P5-A visual review sheets (anchors, 6 timelines, 100-prop roadmap)")
    p_p5prev.add_argument("--out", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "nemo_p5_a")

    p_p5b = sub.add_parser("p5b-build", help="Run P5-B Signature Canary build (20 props, Foley stems, 6 scenes @ 30/12fps)")
    p_p5b.add_argument("--out", type=Path, default=DEFAULT_P5B_OUT)

    p_p5b1 = sub.add_parser("p5b1-build", help="Run P5-B.1 Spatial & Acting Refinement build + A/B comparison sheets")
    p_p5b1.add_argument("--out", type=Path, default=DEFAULT_P5B1_OUT)

    p_p5c = sub.add_parser("p5c-build", help="Run P5-C Daily Companion build (30 props, 58 Foley, 19 anims @ 30/12fps)")
    p_p5c.add_argument("--out", type=Path, default=DEFAULT_P5C_OUT)

    p_p5d = sub.add_parser("p5d-build", help="Run P5-D Playful Nemo build (30 props, 76 Foley, 14 anims @ 30/12fps)")
    p_p5d.add_argument("--out", type=Path, default=DEFAULT_P5D_OUT)

    p_p5e = sub.add_parser("p5e-build", help="Run P5-E Catalog Completion build (20 props -> 100/100, m11 -> 40/40, 80/80 Foley)")
    p_p5e.add_argument("--out", type=Path, default=DEFAULT_P5E_OUT)

    p_p5f = sub.add_parser("p5f-audit", help="Run P5-F final 100/40/80 audit, audio QA pack & versioned candidate bundle")
    p_p5f.add_argument("--out", type=Path, default=DEFAULT_P5F_OUT)

    args = parser.parse_args(argv)
    dispatch = {
        "plan": _cmd_plan,
        "render": _cmd_render,
        "qa": _cmd_qa,
        "preview": _cmd_preview,
        "pack": _cmd_pack,
        "verify": _cmd_verify,
        "p5-validate": _cmd_p5_validate,
        "inventory": _cmd_inventory,
        "p5-preview": _cmd_p5_preview,
        "p5b-build": _cmd_p5b_build,
        "p5b1-build": _cmd_p5b1_build,
        "p5c-build": _cmd_p5c_build,
        "p5d-build": _cmd_p5d_build,
        "p5e-build": _cmd_p5e_build,
        "p5f-audit": _cmd_p5f_audit,
    }
    return dispatch[args.cmd](args)


if __name__ == "__main__":
    raise SystemExit(main())
