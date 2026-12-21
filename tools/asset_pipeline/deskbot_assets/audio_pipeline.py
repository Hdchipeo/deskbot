"""Audio normalization and 24 kHz mono Opus transcoding for Deskbot-2 microSD."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path
from typing import Any

AUDIO_PROFILES: dict[str, dict[str, Any]] = {
    "sfx": {"sample_rate": 24000, "channels": 1, "bitrate": "32k", "lufs": -16, "lra": 11},
    "voice": {"sample_rate": 24000, "channels": 1, "bitrate": "32k", "lufs": -16, "lra": 11},
    "notify": {"sample_rate": 24000, "channels": 1, "bitrate": "32k", "lufs": -16, "lra": 11},
    "alarm": {"sample_rate": 24000, "channels": 1, "bitrate": "48k", "lufs": -15, "lra": 11},
    "relax": {"sample_rate": 24000, "channels": 1, "bitrate": "48k", "lufs": -20, "lra": 14},
    "music": {"sample_rate": 24000, "channels": 1, "bitrate": "56k", "lufs": -14, "lra": 11},
}

SUPPORTED_AUDIO_EXTS = {".wav", ".ogg", ".mp3", ".m4a", ".flac", ".aac", ".opus", ".webm"}


def _require_bin(name: str) -> str:
    path = shutil.which(name)
    if not path:
        raise RuntimeError(f"Required binary '{name}' not found in PATH")
    return path


def probe_audio(path: Path) -> dict[str, Any]:
    ffprobe = _require_bin("ffprobe")
    proc = subprocess.run(
        [
            ffprobe,
            "-v",
            "quiet",
            "-print_format",
            "json",
            "-show_format",
            "-show_streams",
            str(path),
        ],
        capture_output=True,
        text=True,
        check=True,
    )
    info = json.loads(proc.stdout or "{}")
    streams = [s for s in info.get("streams", []) if s.get("codec_type") == "audio"]
    fmt = info.get("format", {})
    stream = streams[0] if streams else {}
    duration_raw = stream.get("duration") or fmt.get("duration") or 0.0
    sr_raw = stream.get("sample_rate") or 0
    ch_raw = stream.get("channels") or 0
    br_raw = fmt.get("bit_rate") or stream.get("bit_rate") or 0
    return {
        "path": str(path),
        "codec": str(stream.get("codec_name", "")),
        "sample_rate": int(sr_raw),
        "channels": int(ch_raw),
        "duration_s": round(float(duration_raw), 3),
        "bit_rate": int(br_raw),
        "bytes": path.stat().st_size if path.is_file() else 0,
    }


def transcode_to_opus(
    src: Path,
    dst: Path,
    profile: str = "sfx",
    force: bool = False,
    *,
    deterministic: bool = False,
    post_gain_db: float = 0.0,
) -> dict[str, Any]:
    if profile not in AUDIO_PROFILES:
        raise ValueError(f"Unknown audio profile '{profile}'. Expected one of {sorted(AUDIO_PROFILES)}")
    if not src.is_file():
        raise FileNotFoundError(f"Source audio not found: {src}")

    ffmpeg = _require_bin("ffmpeg")
    cfg = AUDIO_PROFILES[profile]
    dst = dst.with_suffix(".ogg")
    dst.parent.mkdir(parents=True, exist_ok=True)

    if not force and dst.is_file() and dst.stat().st_mtime >= src.stat().st_mtime:
        probed = probe_audio(dst)
        if probed["codec"] == "opus" and probed["channels"] == 1 and probed["duration_s"] > 0.01:
            probed["profile"] = profile
            probed["skipped"] = True
            return probed

    src_info = probe_audio(src)
    if src_info["duration_s"] < 0.50:
        # EBU R128 loudnorm can under-read short transients (<500ms); keep crisp via limiter.
        af = "alimiter=limit=-1.5dB:attack=2:release=25"
    else:
        af = f"loudnorm=I={cfg['lufs']}:TP=-1.5:LRA={cfg['lra']}"
    if post_gain_db:
        af += f",volume={post_gain_db:.4f}dB"

    tmp = dst.with_name(f".{dst.stem}.tmp{dst.suffix}")
    try:
        subprocess.run(
            [
                ffmpeg,
                "-y",
                "-i",
                str(src),
                "-vn",
                "-ac",
                str(cfg["channels"]),
                "-ar",
                str(cfg["sample_rate"]),
                "-af",
                af,
                "-c:a",
                "libopus",
                "-b:a",
                str(cfg["bitrate"]),
                "-vbr",
                "on",
                "-application",
                "audio",
                *(["-fflags", "+bitexact", "-flags:a", "+bitexact", "-map_metadata", "-1"] if deterministic else []),
                str(tmp),
            ],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        os.replace(tmp, dst)
    finally:
        if tmp.exists():
            tmp.unlink(missing_ok=True)

    out_info = probe_audio(dst)
    if out_info["codec"] != "opus" or out_info["channels"] != 1 or out_info["duration_s"] <= 0.01:
        raise AssertionError(f"Invalid transcoded Opus output for {dst}: {out_info}")
    out_info["profile"] = profile
    out_info["skipped"] = False
    return out_info


def batch_process_audio(
    src_dir: Path,
    dst_dir: Path,
    profile: str = "sfx",
    force: bool = False,
) -> list[dict[str, Any]]:
    results: list[dict[str, Any]] = []
    if not src_dir.is_dir():
        return results
    for src in sorted(src_dir.rglob("*")):
        if not src.is_file() or src.name.startswith("."):
            continue
        if src.suffix.lower() not in SUPPORTED_AUDIO_EXTS:
            continue
        rel = src.relative_to(src_dir)
        dst = (dst_dir / rel).with_suffix(".ogg")
        results.append(transcode_to_opus(src, dst, profile=profile, force=force))
    return results
