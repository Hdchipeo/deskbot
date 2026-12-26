"""Original procedural Foley synthesizer extension for Nemo P5-E Catalog Completion.

Adds the final 4 original deterministic NumPy DSP clips on top of the 76 P5-B+C+D clips
-> 80/80 total authored clips (`0` planned remaining).
  - fx_toothbrush  (foley, 2 vars, 420 ms)
  - fx_fan_whirr   (foley, 1 var,  650 ms)
  - fx_bird_chirp  (foley, 2 vars, 280 ms)
  - fx_nemo_notice (character_sfx, 2 vars, 220 ms)
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Callable

import numpy as np

from .audio_pipeline import transcode_to_opus
from .p5b_foley import (
    MASTER_SR,
    _normalize_clip,
    _rng,
    _simple_bp,
    _simple_lp,
    _sine_sweep,
    _t,
    _write_wav_24bit,
)
from .p5d_foley import P5D_ALL_GENERATORS


def _gen_toothbrush(v: int) -> np.ndarray:
    rng = _rng(f"fx_toothbrush_{v}")
    dur = 0.42
    t = _t(dur)
    # 3 gentle rhythmic bristle back-and-forth strokes
    rate = 3.2 + 0.3 * v
    mod = (0.5 + 0.5 * np.sin(2.0 * np.pi * rate * t)) ** 1.8
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 0.7
    bristle = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 2400, 7200)
    return _normalize_clip(bristle * mod * env, -5.5, fade_in_ms=14, fade_out_ms=22)


def _gen_fan_whirr(_v: int) -> np.ndarray:
    rng = _rng("fx_fan_whirr_0")
    dur = 0.65
    t = _t(dur)
    # Quiet desk fan spin-up hum + soft airflow
    ramp = 1.0 - np.exp(-t * 5.0)
    freq = 95.0 + 48.0 * ramp
    ph = 2.0 * np.pi * np.cumsum(freq) / MASTER_SR
    hum = 0.24 * np.sin(ph) + 0.10 * np.sin(2.0 * ph)
    air = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 320, 1800) * 0.55 * ramp
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 0.65
    return _normalize_clip(_simple_lp((hum + air) * env, 2400), -6.5, fade_in_ms=24, fade_out_ms=30)


def _gen_bird_chirp(v: int) -> np.ndarray:
    # Original friendly two-note toy-robot chirp
    dur = 0.28
    y = np.zeros(int(dur * MASTER_SR), dtype=np.float32)
    notes = ((0.01, 0.095, 1480 + v * 90, 2120 + v * 110), (0.135, 0.115, 1760 + v * 80, 2460 + v * 100))
    for ts, d, f0, f1 in notes:
        tt = _t(d)
        env = np.sin(np.pi * np.clip(tt / d, 0.0, 1.0)) ** 1.1
        tone = _sine_sweep(d, f0, f1) * env * 0.8 + np.sin(2.0 * np.pi * (f0 * 0.5) * tt) * env * 0.14
        off = int(ts * MASTER_SR)
        end = min(len(y), off + len(tt))
        y[off:end] += tone[: end - off]
    return _normalize_clip(y, -4.0, fade_in_ms=6, fade_out_ms=16)


def _gen_nemo_notice(v: int) -> np.ndarray:
    # Neutral gentle system status notice (battery / wifi / temp)
    dur = 0.22
    t = _t(dur)
    f1 = 587.3 + v * 45.0
    f2 = 784.0 + v * 50.0
    y = np.zeros_like(t)
    d1 = 0.095
    tt1 = _t(d1)
    n1 = np.sin(2.0 * np.pi * f1 * tt1) * np.exp(-tt1 * 24.0) * (1.0 - np.exp(-tt1 * 220.0))
    y[: len(n1)] += n1 * 0.72
    off = int(0.09 * MASTER_SR)
    tt2 = _t(dur - 0.09)
    n2 = np.sin(2.0 * np.pi * f2 * tt2) * np.exp(-tt2 * 18.0) * (1.0 - np.exp(-tt2 * 220.0))
    y[off : off + len(n2)] += n2[: len(y) - off] * 0.85
    return _normalize_clip(y, -4.0, fade_in_ms=5, fade_out_ms=16)


P5E_NEW_GENERATORS: dict[str, tuple[str, int, Callable[[int], np.ndarray]]] = {
    "fx_toothbrush": ("foley", 2, _gen_toothbrush),
    "fx_fan_whirr": ("foley", 1, _gen_fan_whirr),
    "fx_bird_chirp": ("foley", 2, _gen_bird_chirp),
    "fx_nemo_notice": ("character_sfx", 2, _gen_nemo_notice),
}

P5E_ALL_GENERATORS: dict[str, tuple[str, int, Callable[[int], np.ndarray]]] = {
    **P5D_ALL_GENERATORS,
    **P5E_NEW_GENERATORS,
}


def build_p5e_foley_library(out_dir: Path, graphics_root: Path | None = None) -> dict[str, Any]:
    """Synthesizes all 80/80 catalog Foley clips (48 kHz/24-bit WAV + 24 kHz mono Opus .ogg)."""
    masters_dir = out_dir / "foley" / "masters"
    runtime_dir = out_dir / "foley" / "runtime_24k"
    masters_dir.mkdir(parents=True, exist_ok=True)
    runtime_dir.mkdir(parents=True, exist_ok=True)

    library: dict[str, Any] = {}
    for clip_id, (bus, variations, fn) in sorted(P5E_ALL_GENERATORS.items()):
        vars_meta: list[dict[str, Any]] = []
        for vi in range(variations):
            wav_p = masters_dir / f"{clip_id}_v{vi + 1:02d}.wav"
            samples = fn(vi)
            meta = _write_wav_24bit(wav_p, samples)
            vars_meta.append({"variation": vi + 1, "master_wav": str(wav_p), **meta})
        rt_prof = "relax" if bus == "ambience" else "sfx"
        rt_ogg = runtime_dir / f"{clip_id}.ogg"
        rt_info = transcode_to_opus(Path(vars_meta[0]["master_wav"]), rt_ogg, profile=rt_prof, force=True, deterministic=True)
        library[clip_id] = {
            "id": clip_id,
            "bus": bus,
            "variations": vars_meta,
            "runtime_ogg": str(rt_ogg),
            "runtime_bytes": rt_info["bytes"],
            "runtime_codec": rt_info["codec"],
            "runtime_sr": rt_info["sample_rate"],
        }

    if graphics_root is not None:
        cat_p = graphics_root / "foley" / "catalog.json"
        if cat_p.is_file():
            cat_doc = json.loads(cat_p.read_text(encoding="utf-8"))
            for c in cat_doc["clips"]:
                if c["id"] in library:
                    c["status"] = "authored"
            cat_p.write_text(json.dumps(cat_doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        prov_p = graphics_root / "foley" / "licenses" / "PROVENANCE.md"
        if prov_p.is_file():
            rows = [
                "# Nemo Foley & Audio Library — Provenance & Licensing",
                "",
                "## Policy (P5-E Catalog Complete — 80/80)",
                "- All Foley effects, character synth accents, and ambience beds are **original Nemo procedural creations** (`original_nemo_synth` / `original_nemo_foley`, deterministic NumPy DSP seeds in `p5b_foley.py`, `p5c_foley.py`, `p5d_foley.py`, and `p5e_foley.py`).",
                "- **Zero ripped audio:** No samples, voice lines, chimes, or effects from LivingAI EMO, commercial robots, games, films, or copyrighted music tracks.",
                "- **Master vs Runtime:** Lossless WAV PCM `48 kHz / 24-bit` (`5–30 ms` edge fades, DC `< 1e-4`, peak `≤ -1.0 dBFS`). Runtime exports: `24 kHz mono` `.ogg` Opus for `DeskbotSdAudioStreamer`.",
                f"- **P5-E Status:** `{len(library)}/80` clips synthesized (`status: \"authored\"`); `0` remaining.",
                "",
                "## Authored Master Checksums (Variation 01)",
                "| Clip ID | Bus | Vars | Duration (ms) | Peak (dBFS) | Master SHA256 |",
                "| --- | --- | ---: | ---: | ---: | --- |",
            ]
            for cid, info in sorted(library.items()):
                v1 = info["variations"][0]
                rows.append(
                    f"| `{cid}` | `{info['bus']}` | `{len(info['variations'])}` | `{v1['duration_ms']}` | `{v1['peak_dbfs']}` | `{v1['sha256']}` |"
                )
            prov_p.write_text("\n".join(rows) + "\n", encoding="utf-8")

    return library
