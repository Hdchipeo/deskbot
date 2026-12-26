"""Original procedural Foley synthesizer extension for Nemo P5-C Daily Companion.

Adds 24 original deterministic NumPy DSP clips (21 P5-C prop clips + 3 eye/micro SFX)
on top of the 33 P5-B clips -> 57 total authored clips (48 kHz/24-bit WAV masters
+ 24 kHz mono Opus .ogg runtime exports). Leaves P5B_GENERATORS (33 clips) untouched
so P5-B regression tests continue to pass verbatim.
"""

from __future__ import annotations

import json
import math
from pathlib import Path
from typing import Any, Callable

import numpy as np

from .audio_pipeline import transcode_to_opus
from .p5b_foley import (
    MASTER_SR,
    P5B_GENERATORS,
    _fade_edges,
    _normalize_clip,
    _rng,
    _simple_bp,
    _simple_lp,
    _sine_sweep,
    _t,
    _write_wav_24bit,
)


def _gen_amb_breeze_soft(_v: int) -> np.ndarray:
    rng = _rng("amb_breeze_soft")
    t = _t(4.0)
    mod = 0.55 + 0.45 * np.sin(2 * np.pi * 0.35 * t + 0.4)
    bed = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 260, 1400) * mod
    return _normalize_clip(bed, -6.0, fade_in_ms=30, fade_out_ms=30)


def _gen_amb_rain_soft(_v: int) -> np.ndarray:
    rng = _rng("amb_rain_soft")
    t = _t(4.2)
    hiss = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 900, 4600) * 0.55
    body = _simple_lp(rng.standard_normal(len(t)).astype(np.float32), 700) * 0.25
    # Subtle soft raindrop sparkle taps inside the bed
    y = hiss + body
    for ms in (240, 710, 1180, 1690, 2140, 2720, 3190, 3660):
        off = int(ms * 0.001 * MASTER_SR)
        d = 0.045
        drop = _sine_sweep(d, 1650 + (ms % 3) * 180, 720) * np.exp(-_t(d) * 75.0) * 0.18
        end = min(len(y), off + len(drop))
        y[off:end] += drop[: end - off]
    return _normalize_clip(y, -5.5, fade_in_ms=30, fade_out_ms=30)


def _gen_alarm_ring(v: int) -> np.ndarray:
    t = _t(0.65)
    y = np.zeros_like(t)
    # Friendly speaker-safe twin-bell ring (alternating hammer strikes)
    base_f = 1320.0 + v * 65.0
    for i in range(11):
        off = int(i * 0.052 * MASTER_SR)
        d = 0.09
        f1 = base_f if i % 2 == 0 else base_f * 1.12
        seg = (
            np.sin(2 * np.pi * f1 * _t(d)) * 0.65
            + np.sin(2 * np.pi * f1 * 2.02 * _t(d)) * 0.22
        ) * np.exp(-_t(d) * 28.0)
        end = min(len(y), off + len(seg))
        y[off:end] += seg[: end - off]
    return _normalize_clip(_simple_lp(y, 5200), -3.5, fade_in_ms=6, fade_out_ms=26)


def _gen_bell_ring(v: int) -> np.ndarray:
    t = _t(0.48)
    f0 = 1175.0 + v * 90.0
    sig = (
        np.sin(2 * np.pi * f0 * t) * np.exp(-t * 6.5) * 0.72
        + np.sin(2 * np.pi * (f0 * 2.01) * t) * np.exp(-t * 10.5) * 0.30
        + np.sin(2 * np.pi * (f0 * 3.04) * t) * np.exp(-t * 15.0) * 0.14
    )
    return _normalize_clip(sig, -3.5, fade_in_ms=4, fade_out_ms=28)


def _gen_box_squeeze(v: int) -> np.ndarray:
    rng = _rng(f"box_sq_{v}")
    t = _t(0.28)
    env = np.sin(np.pi * np.clip(t / 0.28, 0.0, 1.0)) ** 0.8
    crinkle = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 750 + v * 100, 3600) * env
    crinkle *= (0.45 + 0.55 * np.abs(np.sin(2 * np.pi * 17.0 * t)))
    return _normalize_clip(crinkle, -4.5, fade_in_ms=10, fade_out_ms=22)


def _gen_clock_tick(v: int) -> np.ndarray:
    rng = _rng(f"clk_tick_{v}")
    t = _t(0.08)
    f0 = 980.0 + v * 260.0
    click = np.sin(2 * np.pi * f0 * t) * np.exp(-t * 95.0) * 0.65
    wood = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 600, 2800) * np.exp(-t * 110.0) * 0.45
    return _normalize_clip(click + wood, -4.5, fade_in_ms=2, fade_out_ms=14)


def _gen_connector_click(v: int) -> np.ndarray:
    rng = _rng(f"conn_{v}")
    t = _t(0.13)
    snap1 = np.sin(2 * np.pi * (1420 + v * 90) * t) * np.exp(-t * 88.0) * 0.55
    body = _sine_sweep(0.13, 380 + v * 25, 160) * np.exp(-t * 52.0) * 0.45
    grit = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1400, 5200) * np.exp(-t * 120.0) * 0.45
    return _normalize_clip(snap1 + body + grit, -3.5, fade_in_ms=2, fade_out_ms=14)


def _gen_crisp_bite(v: int) -> np.ndarray:
    rng = _rng(f"cbite_{v}")
    t = _t(0.24)
    crunch = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 950 + v * 120, 4800)
    env = np.exp(-t * 20.0) * (0.55 + 0.45 * np.abs(np.sin(2 * np.pi * 34.0 * t)))
    thud = _sine_sweep(0.24, 290, 120) * np.exp(-t * 32.0) * 0.42
    return _normalize_clip(crunch * env + thud, -3.5, fade_in_ms=4, fade_out_ms=18)


def _gen_gear_ratchet(v: int) -> np.ndarray:
    t = _t(0.32)
    y = np.zeros_like(t)
    rng = _rng(f"gear_{v}")
    for i in range(5):
        off = int(i * 0.056 * MASTER_SR)
        d = 0.036
        f = 760 + v * 70 + i * 35
        tk = np.sin(2 * np.pi * f * _t(d)) * np.exp(-_t(d) * 95.0) * 0.55
        nz = _simple_bp(rng.standard_normal(len(tk)).astype(np.float32), 1200, 4200) * np.exp(-_t(d) * 120.0) * 0.35
        end = min(len(y), off + len(tk))
        y[off:end] += (tk + nz)[: end - off]
    return _normalize_clip(y, -4.0, fade_in_ms=4, fade_out_ms=18)


def _gen_ice_clink(v: int) -> np.ndarray:
    t = _t(0.18)
    f1 = 2640.0 + v * 220.0
    sig = (
        np.sin(2 * np.pi * f1 * t) * np.exp(-t * 34.0) * 0.62
        + np.sin(2 * np.pi * (f1 * 1.47) * t) * np.exp(-t * 48.0) * 0.34
    )
    return _normalize_clip(sig, -4.0, fade_in_ms=2, fade_out_ms=18)


def _gen_latch_open(v: int) -> np.ndarray:
    t = _t(0.22)
    rng = _rng(f"latch_{v}")
    c1 = _sine_sweep(0.08, 420 + v * 30, 190) * np.exp(-_t(0.08) * 58.0) * 0.65
    y = np.zeros_like(t)
    y[: len(c1)] += c1
    off = int(0.075 * MASTER_SR)
    c2 = np.sin(2 * np.pi * (1520 + v * 90) * _t(0.10)) * np.exp(-_t(0.10) * 48.0) * 0.55
    c2 += _simple_bp(rng.standard_normal(len(c2)).astype(np.float32), 1100, 3800) * np.exp(-_t(0.10) * 70.0) * 0.38
    end = min(len(y), off + len(c2))
    y[off:end] += c2[: end - off]
    return _normalize_clip(y, -3.5, fade_in_ms=3, fade_out_ms=18)


def _gen_metal_tick(v: int) -> np.ndarray:
    t = _t(0.14)
    f0 = 1880.0 + v * 190.0
    sig = (
        np.sin(2 * np.pi * f0 * t) * np.exp(-t * 42.0) * 0.62
        + np.sin(2 * np.pi * (f0 * 2.13) * t) * np.exp(-t * 68.0) * 0.25
    )
    return _normalize_clip(sig, -4.0, fade_in_ms=2, fade_out_ms=14)


def _gen_mouse_click(v: int) -> np.ndarray:
    rng = _rng(f"mclk_{v}")
    t = _t(0.09)
    tap = np.sin(2 * np.pi * (1280 + v * 140) * t) * np.exp(-t * 130.0) * 0.62
    nz = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1500, 5600) * np.exp(-t * 140.0) * 0.50
    return _normalize_clip(tap + nz, -4.0, fade_in_ms=2, fade_out_ms=10)


def _gen_nemo_orbit(_v: int) -> np.ndarray:
    t = _t(0.52)
    env = np.sin(np.pi * np.clip(t / 0.52, 0.0, 1.0)) ** 1.15
    s1 = _sine_sweep(0.52, 320, 620) * env * 0.52
    s2 = _sine_sweep(0.52, 480, 930) * env * 0.22
    return _normalize_clip(_simple_lp(s1 + s2, 3200), -5.0, fade_in_ms=24, fade_out_ms=30)


def _gen_noodle_slurp(v: int) -> np.ndarray:
    rng = _rng(f"slurp_{v}")
    t = _t(0.48)
    env = np.sin(np.pi * np.clip(t / 0.48, 0.0, 1.0)) ** 0.75
    air = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 800, 3200) * env
    air *= (0.55 + 0.45 * np.sin(2 * np.pi * (18.0 + v * 3.0) * t))
    bub = _sine_sweep(0.48, 420 + v * 35, 980) * env * 0.30
    return _normalize_clip(air * 0.62 + bub, -4.5, fade_in_ms=18, fade_out_ms=28)


def _gen_page_flip(v: int) -> np.ndarray:
    rng = _rng(f"pflip_{v}")
    t = _t(0.28)
    env = np.sin(np.pi * np.clip(t / 0.28, 0.0, 1.0)) ** 0.9
    sw = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 620 + v * 90, 3600) * env
    return _normalize_clip(sw, -4.5, fade_in_ms=16, fade_out_ms=24)


def _gen_rain_patter(v: int) -> np.ndarray:
    t = _t(0.60)
    y = np.zeros_like(t)
    rng = _rng(f"rpatter_{v}")
    for ms in (20, 115, 220, 310, 425, 515):
        off = int(ms * 0.001 * MASTER_SR)
        d = 0.075
        f0 = 1320 + int(rng.integers(-220, 260))
        drop = _sine_sweep(d, f0, f0 * 0.46) * np.exp(-_t(d) * 52.0) * float(rng.uniform(0.45, 0.85))
        end = min(len(y), off + len(drop))
        y[off:end] += drop[: end - off]
    return _normalize_clip(_simple_lp(y, 4400), -4.0, fade_in_ms=5, fade_out_ms=22)


def _gen_sand_trickle(_v: int) -> np.ndarray:
    rng = _rng("sand_trickle")
    t = _t(0.80)
    env = np.sin(np.pi * np.clip(t / 0.80, 0.0, 1.0)) ** 1.1
    grit = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 2000, 6200) * env
    return _normalize_clip(grit, -6.0, fade_in_ms=25, fade_out_ms=30)


def _gen_soft_bite(v: int) -> np.ndarray:
    rng = _rng(f"sbite_{v}")
    t = _t(0.26)
    env = np.exp(-t * 16.0) * np.sin(np.pi * np.clip(t / 0.26, 0.0, 1.0)) ** 0.5
    puff = _simple_lp(rng.standard_normal(len(t)).astype(np.float32), 1400 + v * 150) * env * 0.65
    thud = _sine_sweep(0.26, 220, 105) * np.exp(-t * 26.0) * 0.45
    return _normalize_clip(puff + thud, -4.5, fade_in_ms=8, fade_out_ms=22)


def _gen_straw_sip(v: int) -> np.ndarray:
    rng = _rng(f"straw_{v}")
    t = _t(0.36)
    env = np.sin(np.pi * np.clip(t / 0.36, 0.0, 1.0)) ** 0.8
    suck = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1100 + v * 140, 4000) * env * 0.55
    bub = _sine_sweep(0.36, 540, 1040) * env * (0.25 + 0.16 * np.sin(2 * np.pi * 21.0 * t))
    return _normalize_clip(suck + bub, -4.5, fade_in_ms=14, fade_out_ms=26)


def _gen_thunder_tiny(_v: int) -> np.ndarray:
    rng = _rng("thunder_tiny")
    t = _t(0.75)
    env = np.exp(-t * 3.8) * np.sin(np.pi * np.clip(t / 0.75, 0.0, 1.0)) ** 0.45
    rumble = _simple_lp(rng.standard_normal(len(t)).astype(np.float32), 240) * env
    sub = _sine_sweep(0.75, 118, 52) * env * 0.35
    return _normalize_clip(rumble + sub, -4.5, fade_in_ms=18, fade_out_ms=30)


def _gen_nemo_blink_tick(v: int) -> np.ndarray:
    t = _t(0.06)
    s = _sine_sweep(0.06, 980 + v * 120, 620) * np.exp(-t * 80.0)
    return _normalize_clip(s, -6.0, fade_in_ms=3, fade_out_ms=12)


def _gen_nemo_curious(v: int) -> np.ndarray:
    t = _t(0.24)
    s = _sine_sweep(0.24, 480 + v * 45, 920 + v * 65) * np.sin(np.pi * np.clip(t / 0.24, 0.0, 1.0)) ** 0.75
    s += 0.22 * _sine_sweep(0.24, 960 + v * 90, 1840 + v * 120) * np.sin(np.pi * np.clip(t / 0.24, 0.0, 1.0))
    return _normalize_clip(_simple_lp(s, 4200), -3.5, fade_in_ms=8, fade_out_ms=22)


def _gen_nemo_wink(v: int) -> np.ndarray:
    t = _t(0.14)
    s = _sine_sweep(0.14, 720 + v * 80, 1260 + v * 90) * np.exp(-t * 22.0)
    return _normalize_clip(s, -4.0, fade_in_ms=4, fade_out_ms=16)


def _gen_nemo_idea(_v: int) -> np.ndarray:
    t = _t(0.32)
    y = np.zeros_like(t)
    # Bright gentle two-tone chime + harmonic sparkle ("aha!" lightbulb moment)
    seg1 = (np.sin(2 * np.pi * 880.0 * _t(0.14)) + 0.28 * np.sin(2 * np.pi * 1760.0 * _t(0.14))) * np.exp(-_t(0.14) * 18.0)
    y[: len(seg1)] += seg1 * 0.65
    off = int(0.085 * MASTER_SR)
    d2 = 0.22
    seg2 = (
        np.sin(2 * np.pi * 1318.5 * _t(d2)) * 0.72
        + np.sin(2 * np.pi * 2637.0 * _t(d2)) * 0.22
        + np.sin(2 * np.pi * 1975.5 * _t(d2)) * 0.14
    ) * np.exp(-_t(d2) * 12.0)
    end = min(len(y), off + len(seg2))
    y[off:end] += seg2[: end - off]
    return _normalize_clip(_simple_lp(y, 5600), -3.5, fade_in_ms=6, fade_out_ms=24)


P5C_NEW_GENERATORS: dict[str, tuple[str, int, Callable[[int], np.ndarray]]] = {
    "amb_breeze_soft": ("ambience", 1, _gen_amb_breeze_soft),
    "amb_rain_soft": ("ambience", 1, _gen_amb_rain_soft),
    "fx_alarm_ring": ("foley", 2, _gen_alarm_ring),
    "fx_bell_ring": ("foley", 2, _gen_bell_ring),
    "fx_box_squeeze": ("foley", 2, _gen_box_squeeze),
    "fx_clock_tick": ("foley", 2, _gen_clock_tick),
    "fx_connector_click": ("foley", 2, _gen_connector_click),
    "fx_crisp_bite": ("foley", 3, _gen_crisp_bite),
    "fx_gear_ratchet": ("foley", 2, _gen_gear_ratchet),
    "fx_ice_clink": ("foley", 2, _gen_ice_clink),
    "fx_latch_open": ("foley", 2, _gen_latch_open),
    "fx_metal_tick": ("foley", 2, _gen_metal_tick),
    "fx_mouse_click": ("foley", 2, _gen_mouse_click),
    "fx_nemo_orbit": ("character_sfx", 1, _gen_nemo_orbit),
    "fx_noodle_slurp": ("foley", 2, _gen_noodle_slurp),
    "fx_page_flip": ("foley", 3, _gen_page_flip),
    "fx_rain_patter": ("foley", 2, _gen_rain_patter),
    "fx_sand_trickle": ("foley", 1, _gen_sand_trickle),
    "fx_soft_bite": ("foley", 2, _gen_soft_bite),
    "fx_straw_sip": ("foley", 2, _gen_straw_sip),
    "fx_thunder_tiny": ("foley", 1, _gen_thunder_tiny),
    "fx_nemo_blink_tick": ("character_sfx", 2, _gen_nemo_blink_tick),
    "fx_nemo_curious": ("character_sfx", 2, _gen_nemo_curious),
    "fx_nemo_idea": ("character_sfx", 1, _gen_nemo_idea),
    "fx_nemo_wink": ("character_sfx", 2, _gen_nemo_wink),
}

P5C_ALL_GENERATORS: dict[str, tuple[str, int, Callable[[int], np.ndarray]]] = {
    **P5B_GENERATORS,
    **P5C_NEW_GENERATORS,
}


def build_p5c_foley_library(out_dir: Path, graphics_root: Path | None = None) -> dict[str, Any]:
    """Synthesizes all 58 P5-B+P5-C clips (48 kHz/24-bit WAV masters + 24 kHz mono Opus runtime)."""
    masters_dir = out_dir / "foley" / "masters"
    runtime_dir = out_dir / "foley" / "runtime_24k"
    masters_dir.mkdir(parents=True, exist_ok=True)
    runtime_dir.mkdir(parents=True, exist_ok=True)

    library: dict[str, Any] = {}
    for clip_id, (bus, variations, fn) in sorted(P5C_ALL_GENERATORS.items()):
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
                "## Policy (P5-C Updated)",
                "- All Foley effects, character synth accents, and ambience beds are **original Nemo procedural creations** (`original_nemo_synth` / `original_nemo_foley`, deterministic NumPy DSP seeds in `p5b_foley.py` + `p5c_foley.py`).",
                "- **Zero ripped audio:** No samples, voice lines, chimes, or effects from LivingAI EMO, commercial robots, games, films, or copyrighted music tracks.",
                "- **Master vs Runtime:** Lossless WAV PCM `48 kHz / 24-bit` (`5–30 ms` edge fades, DC `< 1e-4`, peak `≤ -1.0 dBFS`). Runtime exports: `24 kHz mono` `.ogg` Opus for `DeskbotSdAudioStreamer`.",
                f"- **P5-C Status:** `{len(library)}` clips synthesized (`status: \"authored\"`); remaining catalog clips stay `planned` for P5-D/E.",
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
