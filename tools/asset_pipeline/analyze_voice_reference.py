#!/usr/bin/env python3
"""Measure a voice reference; no ASR or claims of perceptual voice identification.

Run with uv run --with librosa --with matplotlib python analyze_voice_reference.py
INPUT --out REPORT.json --plot PLOT.png. Does not change the source audio.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
from pathlib import Path

import librosa
import numpy as np


def analyze(source: Path, report_path: Path, plot_path: Path) -> None:
    probe = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_entries",
        "format=duration,size:stream=codec_name,sample_rate,channels",
        "-of", "json", str(source),
    ]))
    raw = subprocess.check_output([
        "ffmpeg", "-v", "error", "-i", str(source), "-f", "f32le",
        "-ac", "1", "-ar", "22050", "pipe:1",
    ])
    y = np.frombuffer(raw, dtype="<f4").copy()
    sr, hop = 22050, 220
    f0, voiced, probability = librosa.pyin(
        y, sr=sr, fmin=75, fmax=950, frame_length=1024, hop_length=hop,
    )
    rms = librosa.feature.rms(y=y, frame_length=1024, hop_length=hop)[0]
    db = librosa.amplitude_to_db(rms, ref=1.0)
    valid = voiced & (probability >= .5) & (db > -40)
    pitch = f0[valid]
    stats = None
    if len(pitch):
        p10, median, p90 = np.percentile(pitch, [10, 50, 90])
        stats = {"p10_hz": float(p10), "median_hz": float(median),
                 "p90_hz": float(p90), "p10_p90_span_semitones": float(12*np.log2(p90/p10)),
                 "accepted_frames": int(valid.sum()), "total_frames": len(f0)}
    loud = subprocess.run([
        "ffmpeg", "-hide_banner", "-i", str(source), "-af",
        "loudnorm=I=-16:TP=-1.5:LRA=11:print_format=json", "-f", "null", "-",
    ], capture_output=True, text=True, check=True)
    measurement, _ = json.JSONDecoder().raw_decode(loud.stderr[loud.stderr.rfind("{"):])
    report = {
        "source_filename": source.name,
        "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
        "ffprobe": probe,
        "decoded_duration_s": len(y)/sr,
        "analysis_sample_rate_hz": sr,
        "pitch_method": "librosa pYIN 75–950Hz; voiced probability >=0.5, frame RMS >-40dBFS",
        "pitch": stats,
        "rms_active_threshold_dbfs": -40,
        "active_frame_fraction": float(np.mean(db > -40)),
        "sample_peak_dbfs": float(20*np.log10(max(float(np.max(np.abs(y))), 1e-10))),
        "input_loudness": {k: measurement[k] for k in ("input_i", "input_tp", "input_lra", "input_thresh")},
        "limits": ["Pitch estimate can contain octave errors; not a calibrated voice or speaker identity measurement.",
                   "No direct listening or ASR available in this session; wording comes from the user's supplied transcript.",
                   "Nasal/raspy/character identity cannot be established from these statistics alone."]
    }
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2, ensure_ascii=False)+"\n")
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, axes = plt.subplots(3, 1, figsize=(12, 7), sharex=True, layout="constrained")
    fig.suptitle("User voice reference — signal measurements, not listening/ASR")
    axes[0].plot(np.arange(0, len(y), 22)/sr, y[::22], linewidth=.5)
    axes[0].set_ylabel("Amplitude")
    times = librosa.frames_to_time(np.arange(len(f0)), sr=sr, hop_length=hop)
    axes[1].scatter(times[valid], f0[valid], s=2)
    axes[1].set_ylabel("Estimated F0 (Hz)")
    axes[2].plot(times, db, linewidth=.8)
    axes[2].axhline(-40, linestyle=":", color="grey")
    axes[2].set_ylabel("Frame RMS (dBFS)"); axes[2].set_xlabel("Time (s)")
    for ax in axes: ax.grid(alpha=.2)
    plot_path.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(plot_path, dpi=140); plt.close(fig)
    print(json.dumps({"duration_s": report["decoded_duration_s"], "pitch": stats,
                      "loudness": report["input_loudness"]}, ensure_ascii=False))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--plot", type=Path, required=True)
    args = parser.parse_args()
    analyze(args.source, args.out, args.plot)
