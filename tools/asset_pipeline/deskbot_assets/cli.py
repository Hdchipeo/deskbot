"""CLI entry point for Deskbot-2 microSD Asset Pipeline."""

from __future__ import annotations

import argparse
import json
import math
import shutil
import struct
import tempfile
import wave
from pathlib import Path

from PIL import Image, ImageDraw

from .audio_pipeline import transcode_to_opus
from .gif_pipeline import normalize_gif
from .manifest_builder import build_sd_bundle, verify_sd_bundle
from .media_designer import generate_media_library
from .music_designer import generate_music_library
from .scenario_designer import generate_scenarios_library
from .sd_sync import DEFAULT_API_BASE, DEFAULT_BUCKET, publish_audio_catalog, sync_device_audio_ota
from .sound_designer import generate_audio_library
from .sprite_pipeline import convert_sprite, decode_lvgl9_bin_header

REPO_ROOT = Path(__file__).resolve().parents[3]


def _run_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="deskbot_pipeline_test_") as tmp_str:
        tmp = Path(tmp_str)
        raw = tmp / "raw"
        scen_dir = tmp / "scenarios"
        bundle = tmp / "sdcard_bundle"
        (raw / "sounds" / "sfx").mkdir(parents=True)
        (raw / "sounds" / "voice").mkdir(parents=True)
        (raw / "music" / "lofi").mkdir(parents=True)
        (raw / "media" / "gifs" / "meme").mkdir(parents=True)
        (raw / "media" / "gifs" / "bg").mkdir(parents=True)
        (raw / "media" / "sprites").mkdir(parents=True)
        (raw / "media" / "wallpapers").mkdir(parents=True)
        (scen_dir / "conversation").mkdir(parents=True)

        # 1. Generate synthetic 44.1kHz stereo WAV (0.8s) + short blink WAV (0.045s)
        def write_sine_wav(path: Path, dur_s: float, sr: int = 44100, ch: int = 2) -> None:
            n_frames = int(dur_s * sr)
            with wave.open(str(path), "wb") as wf:
                wf.setnchannels(ch)
                wf.setsampwidth(2)
                wf.setframerate(sr)
                frames = bytearray()
                for i in range(n_frames):
                    val = int(12000 * math.sin(2.0 * math.pi * 440.0 * i / sr))
                    for _ in range(ch):
                        frames += struct.pack("<h", val)
                wf.writeframes(bytes(frames))

        write_sine_wav(raw / "sounds" / "sfx" / "test_chime.wav", 0.8)
        write_sine_wav(raw / "sounds" / "voice" / "eye_blink_01.wav", 0.045, sr=24000, ch=1)
        write_sine_wav(raw / "music" / "lofi" / "rain_coffee_88bpm.wav", 1.2)

        # 2. Generate 320x320 multi-frame animated GIFs (meme + bg)
        def write_anim_gif(path: Path, size: int = 320, transparent: bool = False) -> None:
            frames = []
            for k in range(6):
                im = Image.new("RGBA", (size, size), (0, 0, 0, 0 if transparent else 255))
                dr = ImageDraw.Draw(im)
                dr.ellipse((40 + k * 10, 40, 220 + k * 10, 220), fill=(53, 220, 255, 255))
                frames.append(im)
            frames[0].save(path, save_all=True, append_images=frames[1:], duration=80, loop=0)

        write_anim_gif(raw / "media" / "gifs" / "meme" / "mind_blown.gif", 320, transparent=True)
        write_anim_gif(raw / "media" / "gifs" / "bg" / "neon_stars.gif", 320, transparent=False)

        # 3. Generate RGBA PNG sprites & wallpaper
        sp = Image.new("RGBA", (128, 128), (0, 0, 0, 0))
        ImageDraw.Draw(sp).rounded_rectangle((16, 16, 112, 112), radius=24, fill=(255, 119, 183, 255))
        sp.save(raw / "media" / "sprites" / "heart_badge.png")

        wp = Image.new("RGBA", (512, 512), (20, 40, 80, 255))
        ImageDraw.Draw(wp).ellipse((80, 80, 432, 432), fill=(80, 180, 240, 255))
        wp.save(raw / "media" / "wallpapers" / "aurora.png")

        # 4. Write a .dbs v3 scenario JSON referencing the generated assets
        sc = {
            "name": "celebrate_win__v1",
            "family": "celebrate_win",
            "category": "idle_play",
            "context_mode": "talk_overlay",
            "duration_ms": 6000,
            "loop": False,
            "priority": 25,
            "idle_weight": 15,
            "tags": "win,happy,celebrate",
            "bg_media_asset": "gifs/bg/neon_stars.gif",
            "bg_media_opacity": 180,
            "media_asset": "gifs/meme/mind_blown.gif",
            "media_placement": "top",
            "eye_keys": [{"t_ms": 0, "emotion": "happy"}],
            "motion_keys": [{"t_ms": 0, "pan_deg": 0.0, "tilt_deg": 10.0, "duration_ms": 350, "ease": "min_jerk"}],
            "props": [],
            "emitters": [{"type": "sakura_petals", "count": 6, "color_hex": "#FF77B7", "accent_hex": "#FFFFFF"}],
            "audio_keys": [{"t_ms": 0, "cue": "ta_da", "volume_pct": 85, "pitch_semitones": 0, "asset": "sfx/test_chime.ogg"}],
        }
        (scen_dir / "conversation" / "celebrate_win__v1.deskbot.json").write_text(
            json.dumps(sc, indent=2), encoding="utf-8"
        )

        # 5. Run end-to-end build & verify
        manifest = build_sd_bundle(scen_dir, bundle, assets_src=raw, force=True)
        ok, errs = verify_sd_bundle(bundle)
        assert ok, f"verify_sd_bundle failed: {errs}"
        assert manifest["scenario_count"] == 1
        assert manifest["gif_count"] == 2
        assert manifest["music_count"] == 1
        assert manifest["missing_refs"] == [], f"Missing refs: {manifest['missing_refs']}"

        # Verify LVGL 9.5 binary sprite & wallpaper headers
        hdr_sp = decode_lvgl9_bin_header((bundle / "media" / "sprites" / "heart_badge.bin").read_bytes())
        assert hdr_sp["width"] == 64 and hdr_sp["height"] == 64 and hdr_sp["cf"] == 0x14
        hdr_wp = decode_lvgl9_bin_header((bundle / "media" / "wallpapers" / "aurora.bin").read_bytes())
        assert hdr_wp["width"] == 466 and hdr_wp["height"] == 466 and hdr_wp["cf"] == 0x12

        # Verify normalized GIF dimensions are even and <= 260
        gif_idx = json.loads((bundle / "media" / "gifs" / "gif_index.json").read_text(encoding="utf-8"))
        assert gif_idx["count"] == 2
        for item in gif_idx["items"]:
            assert item["w"] <= 260 and item["h"] <= 260
            assert (item["w"] % 2 == 0) and (item["h"] % 2 == 0)

        print(
            f"[PASS] Asset Pipeline self-test: scenarios={manifest['scenario_count']}, "
            f"gifs={manifest['gif_count']}, music={manifest['music_count']}, "
            f"sounds={manifest['sound_file_count']}, LVGL9 RGB565A8/RGB565 verified"
        )
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="deskbot-pack", description="Deskbot-2 microSD Asset Pipeline")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_aud = sub.add_parser("audio", help="Transcode & loudness-normalize audio to 24kHz mono .ogg Opus")
    p_aud.add_argument("src", type=Path)
    p_aud.add_argument("dst", type=Path)
    p_aud.add_argument("--profile", default="sfx", choices=["sfx", "voice", "notify", "alarm", "relax", "music"])
    p_aud.add_argument("--force", action="store_true")

    p_gif = sub.add_parser("gif", help="Normalize GIF/WebP for Waveshare CO5300 round AMOLED")
    p_gif.add_argument("src", type=Path)
    p_gif.add_argument("dst", type=Path)
    p_gif.add_argument("--preset", default="meme", choices=["meme", "explain", "emotion", "holiday", "bg", "eye_overlay", "reaction", "fullscreen", "story"])

    p_spr = sub.add_parser("sprite", help="Convert PNG/WebP to LVGL 9.5 RGB565A8/RGB565 .bin or optimized PNG")
    p_spr.add_argument("src", type=Path)
    p_spr.add_argument("dst", type=Path)
    p_spr.add_argument("--size", type=int, default=64)
    p_spr.add_argument("--format", default="rgb565a8", choices=["rgb565a8", "rgb565", "png"])
    p_spr.add_argument("--circular", action="store_true")

    p_bnd = sub.add_parser("build-bundle", help="Compile scenarios (.dbs v3), ingest assets, and emit manifests")
    p_bnd.add_argument("--scenarios-dir", type=Path, default=REPO_ROOT / "scenarios")
    p_bnd.add_argument("--assets-src", type=Path, default=None)
    p_bnd.add_argument("--tags-override", type=Path, default=None)
    p_bnd.add_argument("--out-dir", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "library50")
    p_bnd.add_argument("--force", action="store_true")

    p_ver = sub.add_parser("verify-bundle", help="Validate .dbs CRC32, GIF bounds, LVGL9 .bin, Opus & manifests")
    p_ver.add_argument("--bundle-dir", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "library50")

    p_gen = sub.add_parser("generate-audio-lib", help="Generate Deskbot signature voice packs, alarms, relax & notify .ogg")
    p_gen.add_argument("--out-dir", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "library50")
    p_gen.add_argument("--packs", default="nemo_cyber_future,deskbot_core,droid_sci_fi")
    p_gen.add_argument("--force", action="store_true")

    p_med = sub.add_parser("generate-media-lib", help="Generate multi-style sprites, AMOLED wallpapers, eye overlays & GIF library")
    p_med.add_argument("--out-dir", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "library50")
    p_med.add_argument("--categories", default="all")
    p_med.add_argument("--force", action="store_true")

    p_sc = sub.add_parser("generate-scenarios", help="Validate the authored library50 production profile")
    p_sc.add_argument("--scenarios-dir", type=Path, default=REPO_ROOT / "scenarios")
    p_sc.add_argument("--bundle-dir", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "library50")
    p_sc.add_argument("--force", action="store_true")

    p_mus = sub.add_parser("generate-music-lib", help="Generate 24 loopable multi-genre Opus tracks in music/")
    p_mus.add_argument("--out-dir", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "library50")
    p_mus.add_argument("--genres", default="all")
    p_mus.add_argument("--force", action="store_true")

    p_pub = sub.add_parser("publish-audio-catalog", help="Upload audio catalog .ogg files + manifest.json to Cloudflare R2")
    p_pub.add_argument("--sounds-dir", type=Path, default=REPO_ROOT / "scenarios" / "dist" / "library50" / "sounds")
    p_pub.add_argument("--bucket", default=DEFAULT_BUCKET)
    p_pub.add_argument("--groups", default="alarms,notify_all,nemo_cyber_future,droid_sci_fi")
    p_pub.add_argument("--workers", type=int, default=8)
    p_pub.add_argument("--force", action="store_true")

    p_sync = sub.add_parser("sync-sd", help="Incrementally sync R2 audio catalog to Deskbot microSD via sd_pull")
    p_sync.add_argument("--device", required=True)
    p_sync.add_argument("--groups", default="alarms,notify_flagship")
    p_sync.add_argument("--api-base", default=DEFAULT_API_BASE)
    p_sync.add_argument("--admin-key", default=None)
    p_sync.add_argument("--email", default=None)
    p_sync.add_argument("--password", default=None)
    p_sync.add_argument("--prune-old-alarms", action="store_true")
    p_sync.add_argument("--activate-pack", default=None)
    p_sync.add_argument("--set-default-ringtones", action="store_true")

    sub.add_parser("self-test", help="Run end-to-end synthetic asset pipeline verification")

    args = parser.parse_args(argv)
    if args.cmd == "audio":
        res = transcode_to_opus(args.src.expanduser(), args.dst.expanduser(), profile=args.profile, force=args.force)
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "gif":
        res = normalize_gif(args.src.expanduser(), args.dst.expanduser(), preset=args.preset)
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "sprite":
        res = convert_sprite(args.src.expanduser(), args.dst.expanduser(), size=args.size, fmt=args.format, circular_mask=args.circular)
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "build-bundle":
        res = build_sd_bundle(
            args.scenarios_dir.expanduser(),
            args.out_dir.expanduser(),
            assets_src=args.assets_src.expanduser() if args.assets_src else None,
            tags_override=args.tags_override.expanduser() if args.tags_override else None,
            force=args.force,
        )
        print(json.dumps({k: res[k] for k in ("schema_version", "scenario_count", "family_count", "gif_count", "sprite_count", "wallpaper_count", "eye_overlay_count", "music_count", "sound_file_count", "total_bytes", "missing_refs")}, indent=2))
        return 0
    if args.cmd == "verify-bundle":
        ok, errs = verify_sd_bundle(args.bundle_dir.expanduser())
        if not ok:
            print(json.dumps({"ok": False, "errors": errs}, indent=2))
            return 1
        print(json.dumps({"ok": True, "bundle": str(args.bundle_dir)}))
        return 0
    if args.cmd == "generate-audio-lib":
        packs = [p.strip() for p in str(args.packs).split(",") if p.strip()]
        res = generate_audio_library(args.out_dir.expanduser(), packs=packs, force=args.force)
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "generate-media-lib":
        cats = [c.strip() for c in str(args.categories).split(",") if c.strip()]
        res = generate_media_library(args.out_dir.expanduser(), categories=cats, force=args.force)
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "generate-scenarios":
        res = generate_scenarios_library(args.scenarios_dir.expanduser(), args.bundle_dir.expanduser(), force=args.force)
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "generate-music-lib":
        genres = [g.strip() for g in str(args.genres).split(",") if g.strip()]
        res = generate_music_library(args.out_dir.expanduser(), genres=genres, force=args.force)
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "publish-audio-catalog":
        groups = [g.strip() for g in str(args.groups).split(",") if g.strip()]
        res = publish_audio_catalog(
            args.sounds_dir.expanduser(),
            bucket=args.bucket,
            groups=groups,
            force=args.force,
            max_workers=args.workers,
        )
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "sync-sd":
        groups = [g.strip() for g in str(args.groups).split(",") if g.strip()]
        res = sync_device_audio_ota(
            device_id=args.device,
            groups=groups,
            api_base=args.api_base,
            admin_key=args.admin_key,
            email=args.email,
            password=args.password,
            prune_old_alarms=args.prune_old_alarms,
            activate_pack=args.activate_pack,
            set_default_ringtones=args.set_default_ringtones,
        )
        print(json.dumps(res, indent=2))
        return 0 if res.get("ok") else 1
    if args.cmd == "self-test":
        return _run_self_test()
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
