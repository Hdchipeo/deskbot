"""Original procedural Foley synthesizer extension for Nemo P5-D Playful Nemo.

Adds 18 original deterministic NumPy DSP clips on top of the 58 P5-B+P5-C clips
-> 76 total authored clips (48 kHz/24-bit WAV masters + 24 kHz mono Opus .ogg runtime).
Leaves 4 P5-E-only clips (`fx_toothbrush`, `fx_fan_whirr`, `fx_bird_chirp`, `fx_nemo_notice`)
as `planned` in `assets/graphics/v2/foley/catalog.json`.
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
from .p5c_foley import P5C_ALL_GENERATORS


def _gen_paper_rustle(v: int) -> np.ndarray:
    rng = _rng(f"fx_paper_rustle_{v}")
    dur = 0.28 + 0.04 * v
    t = _t(dur)
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 1.4
    env *= 0.65 + 0.35 * np.sin(2.0 * np.pi * (16.0 + 3.0 * v) * t)
    noise = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1800, 6800)
    return _normalize_clip(noise * env, -5.0, fade_in_ms=10, fade_out_ms=22)


def _gen_ribbon_pull(v: int) -> np.ndarray:
    rng = _rng(f"fx_ribbon_pull_{v}")
    dur = 0.34
    t = _t(dur)
    swish = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1400, 5200) * np.exp(-t * 5.0) * (1.0 - np.exp(-t * 45.0))
    pop = _sine_sweep(0.06, 460 + v * 35, 860 + v * 45) * np.exp(-_t(0.06) * 38.0) * 0.42
    y = swish.copy()
    off = int(0.18 * MASTER_SR)
    y[off : off + len(pop)] += pop[: len(y) - off]
    return _normalize_clip(y, -4.5, fade_in_ms=8, fade_out_ms=20)


def _gen_switch_click(v: int) -> np.ndarray:
    rng = _rng(f"fx_switch_click_{v}")
    t = _t(0.085)
    click = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1600, 5800) * np.exp(-t * 110.0)
    tone = _sine_sweep(0.085, 920 + v * 110, 560 + v * 60) * np.exp(-t * 65.0) * 0.5
    return _normalize_clip(click + tone, -4.0, fade_in_ms=5, fade_out_ms=10)


def _gen_gamepad_btn(v: int) -> np.ndarray:
    rng = _rng(f"fx_gamepad_btn_{v}")
    t = _t(0.075)
    cap = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 900, 3600) * np.exp(-t * 125.0)
    pip = np.sin(2.0 * np.pi * (680 + v * 85) * t) * np.exp(-t * 75.0) * 0.38
    return _normalize_clip(cap + pip, -4.5, fade_in_ms=5, fade_out_ms=10)


def _gen_dice_roll(v: int) -> np.ndarray:
    rng = _rng(f"fx_dice_roll_{v}")
    dur = 0.58
    y = np.zeros(int(dur * MASTER_SR), dtype=np.float32)
    taps = [0.02, 0.11, 0.18, 0.27, 0.35, 0.43, 0.50]
    for idx, ts in enumerate(taps):
        amp = 0.95 - 0.11 * idx
        d = 0.042
        tt = _t(d)
        f0 = 1320 + rng.uniform(-160, 220) + (idx * 25)
        clack = _sine_sweep(d, f0, f0 * 0.58) * np.exp(-tt * 92.0) * 0.55
        hit = _simple_bp(rng.standard_normal(len(tt)).astype(np.float32), 1200, 4800) * np.exp(-tt * 140.0) * 0.65
        off = int((ts + rng.uniform(-0.008, 0.008)) * MASTER_SR)
        off = max(0, off)
        end = min(len(y), off + len(tt))
        y[off:end] += (clack + hit)[: end - off] * amp
    return _normalize_clip(y, -3.5, fade_in_ms=5, fade_out_ms=18)


def _gen_card_flick(v: int) -> np.ndarray:
    rng = _rng(f"fx_card_flick_{v}")
    t = _t(0.11)
    snap = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 2000, 7400) * np.exp(-t * 88.0) * (1.0 - np.exp(-t * 280.0))
    body = _sine_sweep(0.11, 420 + v * 50, 190) * np.exp(-t * 58.0) * 0.3
    return _normalize_clip(snap + body, -4.5, fade_in_ms=5, fade_out_ms=12)


def _gen_puzzle_snap(v: int) -> np.ndarray:
    rng = _rng(f"fx_puzzle_snap_{v}")
    t = _t(0.16)
    clack = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1000, 4200) * np.exp(-t * 95.0) * 0.7
    chime = (
        np.sin(2.0 * np.pi * (660 + v * 30) * t) * np.exp(-t * 26.0) * 0.55
        + np.sin(2.0 * np.pi * (990 + v * 40) * t) * np.exp(-t * 22.0) * 0.35
    )
    return _normalize_clip(clack + chime, -3.5, fade_in_ms=5, fade_out_ms=18)


def _gen_wood_tap(v: int) -> np.ndarray:
    rng = _rng(f"fx_wood_tap_{v}")
    t = _t(0.12)
    body = _sine_sweep(0.12, 340 + v * 35, 220) * np.exp(-t * 52.0)
    over = np.sin(2.0 * np.pi * (860 + v * 65) * t) * np.exp(-t * 90.0) * 0.35
    hit = _simple_lp(rng.standard_normal(len(t)).astype(np.float32), 2000) * np.exp(-t * 140.0) * 0.3
    return _normalize_clip(body + over + hit, -4.0, fade_in_ms=5, fade_out_ms=12)


def _gen_vinyl_spin(v: int) -> np.ndarray:
    rng = _rng(f"fx_vinyl_spin_{v}")
    dur = 0.65
    t = _t(dur)
    hum = np.sin(2.0 * np.pi * (145 + v * 10) * t) * 0.16 + np.sin(2.0 * np.pi * (290 + v * 20) * t) * 0.08
    crackle = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1800, 5600) * 0.14
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 0.8
    return _normalize_clip((hum + crackle) * env, -6.5, fade_in_ms=20, fade_out_ms=25)


def _gen_camera_shutter(v: int) -> np.ndarray:
    rng = _rng(f"fx_camera_shutter_{v}")
    dur = 0.18
    y = np.zeros(int(dur * MASTER_SR), dtype=np.float32)
    for ts, f0, f1 in ((0.01, 2200, 5800), (0.065, 1400, 4400)):
        d = 0.045
        tt = _t(d)
        snap = _simple_bp(rng.standard_normal(len(tt)).astype(np.float32), f0, f1) * np.exp(-tt * 120.0)
        mech = _sine_sweep(d, 720, 260) * np.exp(-tt * 80.0) * 0.45
        off = int(ts * MASTER_SR)
        y[off : off + len(tt)] += snap + mech
    return _normalize_clip(y, -3.5, fade_in_ms=5, fade_out_ms=14)


def _gen_bubble_pop(v: int) -> np.ndarray:
    d = 0.09
    t = _t(d)
    y = _sine_sweep(d, 380 + v * 65, 1480 + v * 110) * np.exp(-t * 48.0) * (1.0 - np.exp(-t * 260.0))
    return _normalize_clip(y, -4.5, fade_in_ms=5, fade_out_ms=10)


def _gen_leaf_rustle(v: int) -> np.ndarray:
    rng = _rng(f"fx_leaf_rustle_{v}")
    dur = 0.34
    t = _t(dur)
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 1.3
    env *= 0.6 + 0.4 * np.cos(2.0 * np.pi * (11.0 + 2.0 * v) * t)
    noise = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1400, 5200)
    return _normalize_clip(noise * env, -6.0, fade_in_ms=14, fade_out_ms=22)


def _gen_water_plop(v: int) -> np.ndarray:
    d = 0.16
    t = _t(d)
    y = _sine_sweep(d, 320 + v * 35, 960 + v * 65) * np.exp(-t * 26.0) * (1.0 - np.exp(-t * 160.0))
    y += _sine_sweep(d, 640, 1420) * np.exp(-t * 36.0) * 0.25
    return _normalize_clip(y, -4.5, fade_in_ms=5, fade_out_ms=16)


def _gen_wing_flutter(v: int) -> np.ndarray:
    rng = _rng(f"fx_wing_flutter_{v}")
    dur = 0.42
    t = _t(dur)
    rate = 14.0 + 2.0 * v
    mod = (0.5 + 0.5 * np.sin(2.0 * np.pi * rate * t)) ** 2.2
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 0.7
    air = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 380, 1900)
    return _normalize_clip(air * mod * env, -6.0, fade_in_ms=16, fade_out_ms=24)


def _gen_cat_meow(v: int) -> np.ndarray:
    # Original soft robot-toy synth meow (formant-like harmonic glide, zero ripped samples)
    dur = 0.42
    t = _t(dur)
    f0 = 560.0 + v * 45.0
    freq = f0 * (0.92 + 0.34 * np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) - 0.16 * (t / dur))
    ph = 2.0 * np.pi * np.cumsum(freq) / MASTER_SR
    y = 0.58 * np.sin(ph) + 0.26 * np.sin(2.0 * ph + 0.2) + 0.12 * np.sin(3.0 * ph)
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 0.9
    return _normalize_clip(_simple_lp(y * env, 2600), -4.5, fade_in_ms=16, fade_out_ms=26)


def _gen_dog_woof(v: int) -> np.ndarray:
    dur = 0.24
    t = _t(dur)
    f0 = 260.0 + v * 28.0
    freq = f0 * (1.28 - 0.56 * np.clip(t / dur, 0.0, 1.0))
    ph = 2.0 * np.pi * np.cumsum(freq) / MASTER_SR
    y = 0.65 * np.sin(ph) + 0.28 * np.sin(2.0 * ph)
    env = (1.0 - np.exp(-t * 90.0)) * np.exp(-t * 14.0)
    return _normalize_clip(_simple_lp(y * env, 1400), -4.5, fade_in_ms=10, fade_out_ms=20)


def _gen_bounce_soft(v: int) -> np.ndarray:
    dur = 0.18
    t = _t(dur)
    y = _sine_sweep(dur, 180 + v * 20, 420 + v * 25) * np.exp(-t * 22.0) * (1.0 - np.exp(-t * 110.0))
    return _normalize_clip(y, -4.5, fade_in_ms=6, fade_out_ms=16)


def _gen_nemo_nervous(v: int) -> np.ndarray:
    dur = 0.30
    t = _t(dur)
    f0 = 640.0 + v * 35.0
    wob = np.sin(2.0 * np.pi * 19.0 * t) * 32.0
    ph = 2.0 * np.pi * np.cumsum(f0 - 95.0 * (t / dur) + wob) / MASTER_SR
    y = 0.72 * np.sin(ph) + 0.2 * np.sin(2.0 * ph)
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 0.85
    return _normalize_clip(y * env, -4.5, fade_in_ms=12, fade_out_ms=20)


P5D_NEW_GENERATORS: dict[str, tuple[str, int, Callable[[int], np.ndarray]]] = {
    "fx_paper_rustle": ("foley", 3, _gen_paper_rustle),
    "fx_ribbon_pull": ("foley", 2, _gen_ribbon_pull),
    "fx_switch_click": ("foley", 2, _gen_switch_click),
    "fx_gamepad_btn": ("foley", 3, _gen_gamepad_btn),
    "fx_dice_roll": ("foley", 2, _gen_dice_roll),
    "fx_card_flick": ("foley", 2, _gen_card_flick),
    "fx_puzzle_snap": ("foley", 2, _gen_puzzle_snap),
    "fx_wood_tap": ("foley", 2, _gen_wood_tap),
    "fx_vinyl_spin": ("foley", 1, _gen_vinyl_spin),
    "fx_camera_shutter": ("foley", 2, _gen_camera_shutter),
    "fx_bubble_pop": ("foley", 2, _gen_bubble_pop),
    "fx_leaf_rustle": ("foley", 2, _gen_leaf_rustle),
    "fx_water_plop": ("foley", 2, _gen_water_plop),
    "fx_wing_flutter": ("foley", 2, _gen_wing_flutter),
    "fx_cat_meow": ("foley", 2, _gen_cat_meow),
    "fx_dog_woof": ("foley", 2, _gen_dog_woof),
    "fx_bounce_soft": ("foley", 2, _gen_bounce_soft),
    "fx_nemo_nervous": ("character_sfx", 2, _gen_nemo_nervous),
}

P5D_ALL_GENERATORS: dict[str, tuple[str, int, Callable[[int], np.ndarray]]] = {
    **P5C_ALL_GENERATORS,
    **P5D_NEW_GENERATORS,
}


def build_p5d_foley_library(out_dir: Path, graphics_root: Path | None = None) -> dict[str, Any]:
    """Synthesizes all 76 P5-B+P5-C+P5-D clips (48 kHz/24-bit WAV + 24 kHz mono Opus .ogg)."""
    masters_dir = out_dir / "foley" / "masters"
    runtime_dir = out_dir / "foley" / "runtime_24k"
    masters_dir.mkdir(parents=True, exist_ok=True)
    runtime_dir.mkdir(parents=True, exist_ok=True)

    library: dict[str, Any] = {}
    for clip_id, (bus, variations, fn) in sorted(P5D_ALL_GENERATORS.items()):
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
                "## Policy (P5-D Updated)",
                "- All Foley effects, character synth accents, and ambience beds are **original Nemo procedural creations** (`original_nemo_synth` / `original_nemo_foley`, deterministic NumPy DSP seeds in `p5b_foley.py`, `p5c_foley.py`, and `p5d_foley.py`).",
                "- **Zero ripped audio:** No samples, voice lines, chimes, or effects from LivingAI EMO, commercial robots, games, films, or copyrighted music tracks.",
                "- **Master vs Runtime:** Lossless WAV PCM `48 kHz / 24-bit` (`5–30 ms` edge fades, DC `< 1e-4`, peak `≤ -1.0 dBFS`). Runtime exports: `24 kHz mono` `.ogg` Opus for `DeskbotSdAudioStreamer`.",
                f"- **P5-D Status:** `{len(library)}` clips synthesized (`status: \"authored\"`); remaining `4` P5-E-only catalog clips stay `planned`.",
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
