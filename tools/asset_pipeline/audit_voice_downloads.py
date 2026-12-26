#!/usr/bin/env python3
"""Read-only audit of Fish downloads against authored Deskbot voice scripts.

Filename matches establish intended coverage, not recognition of spoken content.
The source folder and production scenario/SD files are never modified.
"""
from __future__ import annotations

import argparse
from array import array
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
import json
import math
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
EXTENSIONS = {".mp3", ".wav", ".ogg", ".opus", ".flac", ".m4a", ".aac"}


def normalize(text: str) -> str:
    return re.sub(r"[^a-z0-9]", "", text.lower())


def match_file(path: Path, clips: list[dict]) -> tuple[list[dict], str]:
    stem = re.sub(r"^Minion-\d{4}-\d{2}-\d{2}-\d{2}-\d{2}-", "", path.stem)
    stem = re.sub(r"^\[[^\]]*\]-?", "", stem)
    key = normalize(stem)
    exact = [c for c in clips if path.stem == c["clip_id"] or key == normalize(c["text_plain"])]
    if exact:
        return exact, "exact_id_or_normalized_words"
    return [c for c in clips if len(key) >= 8 and normalize(c["text_plain"]).startswith(key)], "unique_truncated_filename_prefix"


def inspect(path: Path) -> dict:
    record = {"filename": path.name, "path": str(path), "bytes": path.stat().st_size,
              "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}
    try:
        probe = json.loads(subprocess.check_output([
            "ffprobe", "-v", "error", "-show_entries",
            "format=duration:stream=codec_type,codec_name,sample_rate,channels", "-of", "json", str(path),
        ], stderr=subprocess.PIPE))
        stream = next(s for s in probe["streams"] if s["codec_type"] == "audio")
        record.update(codec=stream["codec_name"], sample_rate=int(stream["sample_rate"]),
                      channels=int(stream["channels"]), container_duration_s=float(probe["format"]["duration"]))
        decoded = subprocess.run([
            "ffmpeg", "-v", "error", "-xerror", "-i", str(path), "-vn", "-ac", "1",
            "-f", "f32le", "pipe:1",
        ], capture_output=True, check=True)
        samples = array("f"); samples.frombytes(decoded.stdout)
        assert samples, "No decoded audio samples"
        record["pcm_mono_sha256"] = hashlib.sha256(decoded.stdout).hexdigest()
        record["decoded_duration_s"] = len(samples)/record["sample_rate"]
        peak = max(abs(v) for v in samples)
        record["sample_peak_dbfs"] = 20*math.log10(max(peak, 1e-12))
        record["peak_at_or_above_full_scale"] = peak >= 1.0
        hop = max(1, round(record["sample_rate"]*.01))
        active = []
        for start in range(0, len(samples), hop):
            frame = samples[start:start+hop]
            if math.sqrt(sum(v*v for v in frame)/len(frame)) > .01:
                active.append(start)
        record["rms_threshold_dbfs"] = -40
        record["energy_start_s"] = active[0]/record["sample_rate"] if active else None
        record["energy_end_s"] = min(len(samples), active[-1]+hop)/record["sample_rate"] if active else None
        record["energy_span_s"] = record["energy_end_s"]-record["energy_start_s"] if active else None
        record["decode_status"] = "PASS"
    except (subprocess.CalledProcessError, ValueError, KeyError, StopIteration, AssertionError) as error:
        record["decode_status"] = "FAIL"
        record["error"] = str(error)
    return record


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--manifest", type=Path, default=ROOT/"assets/voice/deskbabble_v1/voice-scripts.json")
    parser.add_argument("--out", type=Path, default=ROOT/"scenarios/dist/voice_review_v1/download-audit")
    args = parser.parse_args()
    folder = args.folder.resolve(strict=True)
    manifest = json.loads(args.manifest.read_text())
    clips = [c for scene in manifest["scenes"] for c in scene["clips"]]
    files = sorted(p for p in folder.rglob("*") if p.is_file() and not p.name.startswith("."))
    audio_files = [p for p in files if p.suffix.lower() in EXTENSIONS]
    with ThreadPoolExecutor(max_workers=4) as pool:
        records = list(pool.map(inspect, audio_files))
    grouped = defaultdict(list)
    for path, record in zip(audio_files, records):
        matches, method = match_file(path, clips)
        record["matched_clip_id"] = matches[0]["clip_id"] if len(matches) == 1 else None
        record["match_method"] = method if len(matches) == 1 else "ambiguous" if matches else "unmatched"
        record["candidate_ids"] = [c["clip_id"] for c in matches]
        record["tagged_filename"] = "[" in path.stem
        if len(matches) == 1:
            clip = matches[0]
            record["budget_ms"] = clip["max_duration_ms"]
            if record["decode_status"] == "PASS":
                budget = clip["max_duration_ms"]/1000
                record["over_budget_ms"] = round(max(0, record["decoded_duration_s"]-budget)*1000)
                record["duration_class"] = "fits" if record["decoded_duration_s"] <= budget else (
                    "energy_span_fits_trim_candidate" if record["energy_span_s"] is not None and record["energy_span_s"] <= budget else "over_budget")
            grouped[clip["clip_id"]].append(record)
    clip_results = []
    for clip in clips:
        takes = grouped[clip["clip_id"]]
        valid = [t for t in takes if t["decode_status"] == "PASS"]
        fitting = [t for t in valid if t["duration_class"] == "fits"]
        trim = [t for t in valid if t["duration_class"] == "energy_span_fits_trim_candidate"]
        state = "missing" if not takes else "invalid_audio" if not valid else "fits" if fitting else "trim_candidate" if trim else "needs_shorter_take_or_timing_change"
        clip_results.append({"clip_id": clip["clip_id"], "scene_title": clip["scene_title"],
                             "text": clip["text_plain"], "budget_ms": clip["max_duration_ms"],
                             "take_count": len(takes), "status": state,
                             "shortest_decoded_ms": round(min(t["decoded_duration_s"] for t in valid)*1000) if valid else None,
                             "shortest_energy_span_ms": round(min(t["energy_span_s"] for t in valid if t["energy_span_s"] is not None)*1000) if any(t.get("energy_span_s") is not None for t in valid) else None,
                             "takes": [t["filename"] for t in takes]})
    hashes = defaultdict(list)
    for r in records: hashes[r["sha256"]].append(r["filename"])
    report = {
        "source_directory": str(folder), "expected_clip_count": len(clips),
        "file_count": len(files), "audio_file_count": len(audio_files),
        "matched_file_count": sum(r["matched_clip_id"] is not None for r in records),
        "covered_clip_count": sum(bool(grouped[c["clip_id"]]) for c in clips),
        "missing_clip_ids": [c["clip_id"] for c in clips if not grouped[c["clip_id"]]],
        "unmatched_files": [r["filename"] for r in records if r["match_method"] == "unmatched"],
        "ambiguous_files": [r["filename"] for r in records if r["match_method"] == "ambiguous"],
        "other_files": [p.name for p in files if p.suffix.lower() not in EXTENSIONS],
        "decode_failures": [r["filename"] for r in records if r["decode_status"] != "PASS"],
        "exact_duplicate_groups": [v for v in hashes.values() if len(v)>1],
        "clip_status_counts": dict(Counter(c["status"] for c in clip_results)),
        "take_count_distribution": dict(Counter(len(grouped[c["clip_id"]]) for c in clips)),
        "audio_format_counts": dict(Counter(f"{r.get('codec')} {r.get('sample_rate')}Hz {r.get('channels')}ch" for r in records)),
        "peak_full_scale_files": [r["filename"] for r in records if r.get("peak_at_or_above_full_scale")],
        "limits": ["Intended text matched from filename; no speech recognition or direct listening performed.",
                   "Energy span at -40dBFS is only a trimming estimate; it may exclude quiet breaths/whispers or include background noise.",
                   "Full-scale sample peak is not a true-peak or perceptual clipping test.",
                   "No source files renamed/changed; no scenario, firmware, SD or cloud modification."],
        "clips": clip_results, "files": records,
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.with_suffix(".json").write_text(json.dumps(report, indent=2, ensure_ascii=False)+"\n")
    for suffix, rows in [(".csv", clip_results), ("-duration-issues.csv", [c for c in clip_results if c["status"] != "fits"])]:
        target = args.out.with_suffix(".csv") if suffix == ".csv" else args.out.with_name(args.out.name+suffix)
        with target.open("w", encoding="utf-8-sig", newline="") as f:
            fields = [k for k in clip_results[0] if k != "takes"]
            writer = csv.DictWriter(f, fieldnames=fields, extrasaction="ignore"); writer.writeheader(); writer.writerows(rows)
    print(json.dumps({k: v for k, v in report.items() if k not in ("clips", "files", "limits")}, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
