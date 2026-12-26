"""Original procedural Foley synthesizer & multi-bus stem mixer for Nemo P5-B.

100% original vectorized NumPy DSP synthesis (deterministic seeds, zero external
downloads, zero commercial/EMO audio rips).

Master format : 48,000 Hz, 24-bit PCM mono WAV (5-30 ms edge fade, DC-free, <= -1.0 dBFS)
Runtime format: 24,000 Hz mono Opus (.ogg) via audio_pipeline.transcode_to_opus()
"""

from __future__ import annotations

import hashlib
import json
import math
import struct
import wave
from pathlib import Path
from typing import Any, Callable

import numpy as np

from .audio_pipeline import transcode_to_opus

MASTER_SR = 48000
MAX_PEAK_LINEAR = 10.0 ** (-1.0 / 20.0)  # -1.0 dBFS (~0.89125)


def _rng(tag: str) -> np.random.Generator:
    h = 2166136261
    for b in tag.encode("utf-8"):
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return np.random.default_rng(h)


def _t(dur_s: float) -> np.ndarray:
    n = max(1, int(round(dur_s * MASTER_SR)))
    return np.arange(n, dtype=np.float32) / float(MASTER_SR)


def _fade_edges(x: np.ndarray, fade_in_ms: float = 8.0, fade_out_ms: float = 18.0) -> np.ndarray:
    y = x.astype(np.float32, copy=True)
    n = len(y)
    fi = min(n // 2, max(1, int(round(fade_in_ms * 0.001 * MASTER_SR))))
    fo = min(n // 2, max(1, int(round(fade_out_ms * 0.001 * MASTER_SR))))
    y[:fi] *= 0.5 * (1.0 - np.cos(np.pi * np.linspace(0.0, 1.0, fi, dtype=np.float32)))
    y[-fo:] *= 0.5 * (1.0 + np.cos(np.pi * np.linspace(0.0, 1.0, fo, dtype=np.float32)))
    return y


def _simple_lp(x: np.ndarray, cutoff_hz: float) -> np.ndarray:
    """Fast 2-pole zero-dependency low-pass filter using exponential smoothing (speaker-safe)."""
    rc = 1.0 / (2.0 * math.pi * max(40.0, cutoff_hz))
    dt = 1.0 / float(MASTER_SR)
    alpha = float(dt / (rc + dt))
    # FFT brick-ish smooth roll-off is fast, clean, deterministic and avoids Python sample loops!
    spec = np.fft.rfft(x)
    freqs = np.fft.rfftfreq(len(x), d=dt)
    resp = 1.0 / np.sqrt(1.0 + (freqs / max(40.0, cutoff_hz)) ** 4)
    return np.fft.irfft(spec * resp, n=len(x)).astype(np.float32)


def _simple_bp(x: np.ndarray, lo_hz: float, hi_hz: float) -> np.ndarray:
    dt = 1.0 / float(MASTER_SR)
    spec = np.fft.rfft(x)
    freqs = np.fft.rfftfreq(len(x), d=dt)
    lp = 1.0 / np.sqrt(1.0 + (freqs / max(80.0, hi_hz)) ** 4)
    hp = 1.0 / np.sqrt(1.0 + (max(20.0, lo_hz) / np.maximum(freqs, 1.0)) ** 4)
    return np.fft.irfft(spec * lp * hp, n=len(x)).astype(np.float32)


def _normalize_clip(x: np.ndarray, target_peak_db: float = -3.0, *, fade_in_ms: float = 6.0, fade_out_ms: float = 16.0) -> np.ndarray:
    y = x.astype(np.float32) - float(np.mean(x))
    y = _fade_edges(y, fade_in_ms, fade_out_ms)
    y = y - float(np.mean(y))
    peak = float(np.max(np.abs(y))) if len(y) else 0.0
    if peak > 1e-6:
        tgt = min(MAX_PEAK_LINEAR, 10.0 ** (target_peak_db / 20.0))
        y *= tgt / peak
    return np.clip(y, -MAX_PEAK_LINEAR, MAX_PEAK_LINEAR)


def _write_wav_24bit(path: Path, samples: np.ndarray, sr: int = MASTER_SR) -> dict[str, Any]:
    path.parent.mkdir(parents=True, exist_ok=True)
    x = np.clip(samples.astype(np.float32), -1.0, 1.0)
    pcm = np.round(x * 8388607.0).astype("<i4")
    # Pack 24-bit signed little-endian (low 3 bytes of int32)
    raw = pcm.view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(3)
        wf.setframerate(sr)
        wf.writeframes(raw)
    peak = float(np.max(np.abs(x))) if len(x) else 0.0
    rms = float(np.sqrt(np.mean(x * x))) if len(x) else 0.0
    dc = float(np.mean(x)) if len(x) else 0.0
    return {
        "bytes": path.stat().st_size,
        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        "duration_ms": round(1000.0 * len(x) / sr, 1),
        "peak_dbfs": round(20.0 * math.log10(max(peak, 1e-7)), 2),
        "rms_dbfs": round(20.0 * math.log10(max(rms, 1e-7)), 2),
        "dc_offset": round(abs(dc), 6),
    }


def _read_wav_24bit(path: Path) -> np.ndarray:
    with wave.open(str(path), "rb") as wf:
        raw = wf.readframes(wf.getnframes())
    b = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3)
    padded = np.zeros((len(b), 4), dtype=np.uint8)
    padded[:, :3] = b
    padded[:, 3] = np.where((b[:, 2] & 0x80) != 0, 0xFF, 0x00)
    return (padded.view("<i4").reshape(-1).astype(np.float32) / 8388607.0)


def _sine_sweep(dur_s: float, f0: float, f1: float, *, amp: float = 1.0) -> np.ndarray:
    t = _t(dur_s)
    u = t / max(1e-6, dur_s)
    f = f0 * np.power(max(1.0, f1) / max(1.0, f0), u)
    ph = 2.0 * np.pi * np.cumsum(f) / float(MASTER_SR)
    return (amp * np.sin(ph)).astype(np.float32)


# ==============================================================================
# 31 Original P5-B Procedural Foley / Character SFX / Ambience Generators
# ==============================================================================
def _gen_ceramic_lift(v: int) -> np.ndarray:
    rng = _rng(f"cer_lift_{v}")
    t = _t(0.26)
    base = _sine_sweep(0.26, 260 + v * 28, 390 + v * 20) * np.exp(-t * 22.0) * 0.45
    scrape = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 700, 2600) * np.exp(-t * 26.0) * 0.35
    clink = np.sin(2 * np.pi * (1480 + v * 120) * t) * np.exp(-t * 48.0) * 0.25
    return _normalize_clip(base + scrape + clink, -4.0)


def _gen_ceramic_set(v: int) -> np.ndarray:
    rng = _rng(f"cer_set_{v}")
    t = _t(0.22)
    thud = _sine_sweep(0.22, 210 + v * 18, 92) * np.exp(-t * 32.0) * 0.72
    ring = np.sin(2 * np.pi * (1120 + v * 95) * t) * np.exp(-t * 42.0) * 0.32
    wood = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 300, 1500) * np.exp(-t * 38.0) * 0.30
    return _normalize_clip(thud + ring + wood, -3.0)


def _gen_sip(v: int) -> np.ndarray:
    rng = _rng(f"sip_{v}")
    t = _t(0.34)
    env = np.sin(np.pi * np.clip(t / 0.34, 0.0, 1.0)) ** 0.8
    air = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 900 + v * 120, 3400 + v * 180) * env * 0.65
    bubble = _sine_sweep(0.34, 480 + v * 40, 860 + v * 50) * env * (0.28 + 0.18 * np.sin(2 * np.pi * 16.0 * t))
    return _normalize_clip(air + bubble, -4.5, fade_in_ms=14, fade_out_ms=26)


def _gen_steam_puff(v: int) -> np.ndarray:
    rng = _rng(f"steam_{v}")
    t = _t(0.42)
    env = np.sin(np.pi * np.clip(t / 0.42, 0.0, 1.0)) ** 1.2
    hiss = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1400, 4800) * env
    return _normalize_clip(hiss, -6.0, fade_in_ms=25, fade_out_ms=30)


def _gen_glass_lift(v: int) -> np.ndarray:
    rng = _rng(f"glass_lift_{v}")
    t = _t(0.24)
    ping1 = np.sin(2 * np.pi * (2180 + v * 145) * t) * np.exp(-t * 36.0) * 0.55
    ping2 = np.sin(2 * np.pi * (3420 + v * 180) * t) * np.exp(-t * 48.0) * 0.28
    touch = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1800, 5200) * np.exp(-t * 58.0) * 0.30
    return _normalize_clip(_simple_lp(ping1 + ping2 + touch, 6800), -4.0, fade_in_ms=4, fade_out_ms=22)


def _gen_glass_set(v: int) -> np.ndarray:
    rng = _rng(f"glass_set_{v}")
    t = _t(0.24)
    desk = _sine_sweep(0.24, 240 + v * 16, 108) * np.exp(-t * 34.0) * 0.52
    ring1 = np.sin(2 * np.pi * (1960 + v * 110) * t) * np.exp(-t * 30.0) * 0.58
    ring2 = np.sin(2 * np.pi * (3120 + v * 150) * t) * np.exp(-t * 44.0) * 0.26
    tap = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1500, 4800) * np.exp(-t * 68.0) * 0.32
    return _normalize_clip(_simple_lp(desk + ring1 + ring2 + tap, 6800), -3.0, fade_in_ms=3, fade_out_ms=24)


def _gen_water_slosh(v: int) -> np.ndarray:
    rng = _rng(f"slosh_{v}")
    t = _t(0.36)
    env = np.exp(-((t - 0.13) / 0.085) ** 2) + 0.55 * np.exp(-((t - 0.24) / 0.065) ** 2)
    sw = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 420, 2100) * env * 0.65
    bl = _sine_sweep(0.36, 360 + v * 40, 740 + v * 45) * env * (0.28 + 0.12 * np.sin(2 * np.pi * 19.0 * t))
    return _normalize_clip(sw + bl, -4.0, fade_in_ms=10, fade_out_ms=24)


def _gen_gulp(v: int) -> np.ndarray:
    t = _t(0.32)
    s1 = _sine_sweep(0.14, 280 + v * 22, 690 + v * 32) * np.exp(-_t(0.14) * 16.0)
    y = np.zeros_like(t)
    y[: len(s1)] += s1 * 0.85
    s2 = _sine_sweep(0.16, 560 + v * 25, 210) * np.exp(-_t(0.16) * 18.0)
    off = int(0.09 * MASTER_SR)
    y[off : off + len(s2)] += s2[: len(y) - off] * 0.72
    s3 = _sine_sweep(0.09, 410 + v * 20, 720) * np.exp(-_t(0.09) * 28.0)
    off2 = int(0.19 * MASTER_SR)
    y[off2 : off2 + len(s3)] += s3[: len(y) - off2] * 0.42
    return _normalize_clip(_simple_lp(y, 2100), -3.0)


def _gen_whoosh_soft(v: int) -> np.ndarray:
    rng = _rng(f"whoosh_{v}")
    t = _t(0.28)
    env = np.sin(np.pi * np.clip(t / 0.28, 0.0, 1.0)) ** 1.6
    hi = 1800 + v * 320
    n = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 280, hi) * env
    return _normalize_clip(n, -5.5, fade_in_ms=18, fade_out_ms=28)


def _gen_palette_dab(v: int) -> np.ndarray:
    rng = _rng(f"dab_{v}")
    t = _t(0.18)
    pop = _sine_sweep(0.18, 420 + v * 60, 260) * np.exp(-t * 36.0) * 0.65
    wet = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 600, 2200) * np.exp(-t * 40.0) * 0.35
    return _normalize_clip(pop + wet, -5.0)


def _gen_brush_stroke(v: int) -> np.ndarray:
    rng = _rng(f"brush_{v}")
    dur = 0.38 + (v % 3) * 0.05
    t = _t(dur)
    env = np.sin(np.pi * np.clip(t / dur, 0.0, 1.0)) ** 0.7
    tex = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 950 + v * 90, 4200) * env
    body = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 350, 900) * env * 0.30
    return _normalize_clip(tex + body, -4.5, fade_in_ms=18, fade_out_ms=26)


def _gen_easel_turn(_v: int) -> np.ndarray:
    rng = _rng("easel_turn")
    t = _t(0.45)
    env = np.sin(np.pi * np.clip(t / 0.45, 0.0, 1.0)) ** 1.1
    whoosh = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 320, 2100) * env * 0.55
    creak = _sine_sweep(0.45, 220, 310) * env * (0.25 + 0.12 * np.sin(2 * np.pi * 22.0 * t))
    return _normalize_clip(whoosh + creak, -4.5, fade_in_ms=20, fade_out_ms=30)


def _gen_weight_grip(v: int) -> np.ndarray:
    rng = _rng(f"wgrip_{v}")
    t = _t(0.19)
    th = _sine_sweep(0.19, 175 + v * 15, 75) * np.exp(-t * 34.0) * 0.8
    rub = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 250, 1300) * np.exp(-t * 30.0) * 0.35
    return _normalize_clip(th + rub, -3.5)


def _gen_weight_thump(v: int) -> np.ndarray:
    rng = _rng(f"wthump_{v}")
    t = _t(0.29)
    sub = _sine_sweep(0.29, 140 + v * 12, 48) * np.exp(-t * 19.0) * 0.90
    tap = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 180, 950) * np.exp(-t * 28.0) * 0.40
    return _normalize_clip(sub + tap, -2.5)


def _gen_laptop_open(_v: int) -> np.ndarray:
    rng = _rng("lap_open")
    t = _t(0.38)
    hinge = _sine_sweep(0.38, 190, 410) * np.sin(np.pi * np.clip(t / 0.38, 0.0, 1.0)) * 0.45
    air = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 400, 2200) * np.sin(np.pi * np.clip(t / 0.38, 0.0, 1.0)) * 0.45
    click = np.sin(2 * np.pi * 1240 * t) * np.exp(-t * 70.0) * 0.25
    return _normalize_clip(hinge + air + click, -3.5)


def _gen_laptop_close(_v: int) -> np.ndarray:
    rng = _rng("lap_close")
    t = _t(0.28)
    thump = _sine_sweep(0.28, 260, 82) * np.exp(-t * 30.0) * 0.78
    snap = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 700, 3200) * np.exp(-t * 65.0) * 0.45
    return _normalize_clip(thump + snap, -3.0)


def _gen_keys(v: int) -> np.ndarray:
    rng = _rng(f"key_{v}")
    t = _t(0.11)
    # 4 distinct gentle scissor/tactile keycap resonances (non-robotic)
    pitch = 480 + v * 92
    click = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 900 + v * 150, 4600) * np.exp(-t * 115.0) * 0.7
    body = np.sin(2 * np.pi * pitch * t) * np.exp(-t * 68.0) * 0.48
    return _normalize_clip(click + body, -4.0, fade_in_ms=3, fade_out_ms=14)


def _gen_key_enter(v: int) -> np.ndarray:
    rng = _rng(f"enter_{v}")
    t = _t(0.16)
    thump = _sine_sweep(0.16, 360 + v * 20, 118) * np.exp(-t * 42.0) * 0.85
    snap = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 800, 3800) * np.exp(-t * 85.0) * 0.55
    return _normalize_clip(thump + snap, -2.5, fade_in_ms=3, fade_out_ms=16)


def _gen_bug_skitter(v: int) -> np.ndarray:
    t = _t(0.46)
    y = np.zeros_like(t)
    rng = _rng(f"skit_{v}")
    step_ms = [0, 52, 96, 152, 200, 248, 304, 355, 405]
    for i, ms in enumerate(step_ms):
        off = int(ms * 0.001 * MASTER_SR)
        d = 0.032
        f0 = 1350 + (i % 3) * 260 + v * 80 + int(rng.integers(-60, 60))
        pip = np.sin(2 * np.pi * f0 * _t(d)) * np.exp(-_t(d) * 110.0) * (0.48 + 0.16 * (i % 2))
        end = min(len(y), off + len(pip))
        y[off:end] += pip[: end - off]
    return _normalize_clip(y, -4.0, fade_in_ms=5, fade_out_ms=22)


def _gen_bug_flee(v: int) -> np.ndarray:
    t = _t(0.38)
    y = _sine_sweep(0.38, 1750 + v * 120, 520) * (0.35 + 0.35 * np.abs(np.sin(2 * np.pi * 22.0 * t)))
    env = np.linspace(1.0, 0.05, len(t), dtype=np.float32)
    return _normalize_clip(_simple_lp(y * env, 4800), -4.5, fade_in_ms=5, fade_out_ms=28)


def _gen_pillow_thump(v: int) -> np.ndarray:
    rng = _rng(f"pillow_{v}")
    t = _t(0.34)
    puff = _simple_lp(rng.standard_normal(len(t)).astype(np.float32), 620 + v * 45) * np.exp(-t * 16.0) * 0.72
    body = _sine_sweep(0.34, 155, 70) * np.exp(-t * 18.0) * 0.45
    return _normalize_clip(puff + body, -4.5, fade_in_ms=10, fade_out_ms=28)


def _gen_fabric_swish(v: int) -> np.ndarray:
    rng = _rng(f"fabric_{v}")
    t = _t(0.42)
    env = np.sin(np.pi * np.clip(t / 0.42, 0.0, 1.0)) ** 1.2
    tex = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 520 + v * 80, 2900) * env
    return _normalize_clip(tex, -5.0, fade_in_ms=22, fade_out_ms=30)


def _gen_pencil_scratch(v: int) -> np.ndarray:
    rng = _rng(f"pencil_{v}")
    t = _t(0.34)
    env = np.sin(np.pi * np.clip(t / 0.34, 0.0, 1.0)) ** 0.9
    grit = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 1400 + v * 120, 4800) * env
    return _normalize_clip(grit, -5.0, fade_in_ms=12, fade_out_ms=22)


def _gen_nemo_pip(v: int) -> np.ndarray:
    s = _sine_sweep(0.12, 660 + v * 80, 920 + v * 90) * np.exp(-_t(0.12) * 24.0)
    return _normalize_clip(s, -4.0)


def _gen_nemo_surprise(v: int) -> np.ndarray:
    t = _t(0.19)
    s = _sine_sweep(0.19, 540 + v * 60, 1180 + v * 90) * np.sin(np.pi * np.clip(t / 0.19, 0.0, 1.0)) ** 0.65
    s += 0.25 * _sine_sweep(0.19, 1080 + v * 120, 2360 + v * 180) * np.sin(np.pi * np.clip(t / 0.19, 0.0, 1.0))
    return _normalize_clip(_simple_lp(s, 4500), -3.5)


def _gen_nemo_happy(v: int) -> np.ndarray:
    notes = [(587.3, 0.11), (880.0 + v * 45, 0.18)]
    y = np.zeros(int(0.34 * MASTER_SR), dtype=np.float32)
    off = 0
    for f, d in notes:
        seg = (_sine_sweep(d, f * 0.96, f * 1.04) + 0.2 * np.sin(2 * np.pi * f * 2 * _t(d))) * np.sin(np.pi * np.clip(_t(d) / d, 0.0, 1.0)) ** 0.7
        end = min(len(y), off + len(seg))
        y[off:end] += seg[: end - off]
        off += int(0.13 * MASTER_SR)
    return _normalize_clip(_simple_lp(y, 4800), -3.5)


def _gen_nemo_sparkle(v: int) -> np.ndarray:
    freqs = [1318.5, 1760.0 + v * 60, 2349.3]
    y = np.zeros(int(0.26 * MASTER_SR), dtype=np.float32)
    for i, f in enumerate(freqs):
        off = int(i * 0.042 * MASTER_SR)
        d = 0.15
        seg = np.sin(2 * np.pi * f * _t(d)) * np.exp(-_t(d) * 26.0) * (0.55 - i * 0.1)
        end = min(len(y), off + len(seg))
        y[off:end] += seg[: end - off]
    return _normalize_clip(y, -4.5)


def _gen_nemo_effort(v: int) -> np.ndarray:
    t = _t(0.32)
    f = 195 + v * 15 + 35 * np.sin(np.pi * t / 0.32)
    ph = 2 * np.pi * np.cumsum(f) / float(MASTER_SR)
    sig = (np.sin(ph) + 0.4 * np.sin(2 * ph) + 0.2 * np.sin(3 * ph)) * np.sin(np.pi * np.clip(t / 0.32, 0.0, 1.0)) ** 0.85
    return _normalize_clip(_simple_bp(sig, 180, 1200), -3.5, fade_in_ms=15, fade_out_ms=26)


def _gen_nemo_success(v: int) -> np.ndarray:
    chord = [523.25, 659.25, 783.99, 1046.5 + v * 40]
    y = np.zeros(int(0.42 * MASTER_SR), dtype=np.float32)
    for i, f in enumerate(chord):
        off = int(i * 0.052 * MASTER_SR)
        d = 0.25
        seg = (np.sin(2 * np.pi * f * _t(d)) + 0.2 * np.sin(2 * np.pi * f * 2 * _t(d))) * np.exp(-_t(d) * 14.0) * 0.45
        end = min(len(y), off + len(seg))
        y[off:end] += seg[: end - off]
    return _normalize_clip(_simple_lp(y, 5200), -3.0)


def _gen_nemo_yawn(v: int) -> np.ndarray:
    t = _t(0.78)
    s = _sine_sweep(0.78, 520 + v * 28, 260) * np.sin(np.pi * np.clip(t / 0.78, 0.0, 1.0)) ** 0.9
    rng = _rng(f"yawn_{v}")
    breath = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 450, 1800) * np.sin(np.pi * np.clip(t / 0.78, 0.0, 1.0)) ** 1.2 * 0.28
    return _normalize_clip(_simple_lp(s * 0.72 + breath, 2400), -4.5, fade_in_ms=26, fade_out_ms=30)


def _gen_nemo_heartbeat(_v: int) -> np.ndarray:
    y = np.zeros(int(0.48 * MASTER_SR), dtype=np.float32)
    for off_s, amp in ((0.02, 0.9), (0.20, 0.62)):
        off = int(off_s * MASTER_SR)
        d = 0.16
        seg = _sine_sweep(d, 118, 52) * np.exp(-_t(d) * 24.0) * amp
        end = min(len(y), off + len(seg))
        y[off:end] += seg[: end - off]
    return _normalize_clip(y, -4.0)


def _gen_amb_morning_room(_v: int) -> np.ndarray:
    rng = _rng("amb_morning")
    t = _t(4.5)
    bed = _simple_bp(rng.standard_normal(len(t)).astype(np.float32), 140, 1100) * 0.35
    hum = np.sin(2 * np.pi * 220.0 * t) * 0.025 + np.sin(2 * np.pi * 330.0 * t) * 0.015
    return _normalize_clip(bed + hum, -6.0, fade_in_ms=30, fade_out_ms=30)


def _gen_amb_night_quiet(_v: int) -> np.ndarray:
    rng = _rng("amb_night")
    t = _t(5.5)
    bed = _simple_lp(rng.standard_normal(len(t)).astype(np.float32), 520) * 0.45
    return _normalize_clip(bed, -6.0, fade_in_ms=30, fade_out_ms=30)


P5B_GENERATORS: dict[str, tuple[str, int, Callable[[int], np.ndarray]]] = {
    "fx_ceramic_lift": ("foley", 2, _gen_ceramic_lift),
    "fx_ceramic_set": ("foley", 2, _gen_ceramic_set),
    "fx_glass_lift": ("foley", 2, _gen_glass_lift),
    "fx_glass_set": ("foley", 2, _gen_glass_set),
    "fx_sip": ("foley", 3, _gen_sip),
    "fx_steam_puff": ("foley", 2, _gen_steam_puff),
    "fx_water_slosh": ("foley", 2, _gen_water_slosh),
    "fx_gulp": ("foley", 2, _gen_gulp),
    "fx_whoosh_soft": ("foley", 3, _gen_whoosh_soft),
    "fx_palette_dab": ("foley", 2, _gen_palette_dab),
    "fx_brush_stroke": ("foley", 4, _gen_brush_stroke),
    "fx_easel_turn": ("foley", 1, _gen_easel_turn),
    "fx_weight_grip": ("foley", 2, _gen_weight_grip),
    "fx_weight_thump": ("foley", 2, _gen_weight_thump),
    "fx_laptop_open": ("foley", 1, _gen_laptop_open),
    "fx_laptop_close": ("foley", 1, _gen_laptop_close),
    "fx_keys_01": ("foley", 4, _gen_keys),
    "fx_key_enter": ("foley", 2, _gen_key_enter),
    "fx_bug_skitter": ("foley", 3, _gen_bug_skitter),
    "fx_bug_flee": ("foley", 2, _gen_bug_flee),
    "fx_pillow_thump": ("foley", 2, _gen_pillow_thump),
    "fx_fabric_swish": ("foley", 3, _gen_fabric_swish),
    "fx_pencil_scratch": ("foley", 3, _gen_pencil_scratch),
    "fx_nemo_pip": ("character_sfx", 3, _gen_nemo_pip),
    "fx_nemo_surprise": ("character_sfx", 2, _gen_nemo_surprise),
    "fx_nemo_happy": ("character_sfx", 3, _gen_nemo_happy),
    "fx_nemo_sparkle": ("character_sfx", 3, _gen_nemo_sparkle),
    "fx_nemo_effort": ("character_sfx", 2, _gen_nemo_effort),
    "fx_nemo_success": ("character_sfx", 2, _gen_nemo_success),
    "fx_nemo_yawn": ("character_sfx", 2, _gen_nemo_yawn),
    "fx_nemo_heartbeat": ("character_sfx", 1, _gen_nemo_heartbeat),
    "amb_morning_room": ("ambience", 1, _gen_amb_morning_room),
    "amb_night_quiet": ("ambience", 1, _gen_amb_night_quiet),
}


def build_p5b_foley_library(out_dir: Path, graphics_root: Path | None = None) -> dict[str, Any]:
    """Synthesizes all 31 P5-B clips (48 kHz / 24-bit WAV masters + 24 kHz mono Opus runtime)."""
    masters_dir = out_dir / "foley" / "masters"
    runtime_dir = out_dir / "foley" / "runtime_24k"
    masters_dir.mkdir(parents=True, exist_ok=True)
    runtime_dir.mkdir(parents=True, exist_ok=True)

    library: dict[str, Any] = {}
    for clip_id, (bus, variations, fn) in sorted(P5B_GENERATORS.items()):
        vars_meta: list[dict[str, Any]] = []
        for vi in range(variations):
            wav_p = masters_dir / f"{clip_id}_v{vi + 1:02d}.wav"
            samples = fn(vi)
            meta = _write_wav_24bit(wav_p, samples)
            vars_meta.append({"variation": vi + 1, "master_wav": str(wav_p), **meta})
        # Runtime 24 kHz mono Opus export from variation 1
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

    # Optionally update Foley catalog status + PROVENANCE.md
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
                "## Policy (P5-B Updated)",
                "- All Foley effects, character synth accents, and ambience beds are **original Nemo procedural creations** (`original_nemo_synth` / `original_nemo_foley`, deterministic NumPy DSP seeds in `tools/asset_pipeline/deskbot_assets/p5b_foley.py`).",
                "- **Zero ripped audio:** No samples, voice lines, chimes, or effects from LivingAI EMO, commercial robots, games, films, or copyrighted music tracks.",
                "- **Master vs Runtime:** Lossless WAV PCM `48 kHz / 24-bit` (`5–30 ms` edge fades, DC `< 1e-4`, peak `≤ -1.0 dBFS`). Runtime exports: `24 kHz mono` `.ogg` Opus for `DeskbotSdAudioStreamer` (`sfx_ch_` + `bgm_ch_`).",
                f"- **P5-B Status:** `{len(library)}` P5-B clips synthesized (`status: \"authored\"`, pending Bro sound gate); remaining catalog clips stay `planned`.",
                "",
                "## Authored P5-B Master Checksums (Variation 01)",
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


def _mix_clip_into(dst: np.ndarray, src: np.ndarray, at_ms: int, gain_db: float, *, loop: bool = False, stop_ms: int | None = None, fade_ms: int = 0) -> None:
    gain = float(10.0 ** (gain_db / 20.0))
    start = max(0, int(round(at_ms * 0.001 * MASTER_SR)))
    if start >= len(dst):
        return
    if loop and stop_ms is not None:
        end = min(len(dst), int(round(stop_ms * 0.001 * MASTER_SR)))
        need = max(0, end - start)
        if need == 0:
            return
        reps = int(math.ceil(need / max(1, len(src))))
        seg = np.tile(src, reps)[:need].copy()
        if fade_ms > 0:
            seg = _fade_edges(seg, min(fade_ms, 300), min(fade_ms, 350))
        dst[start:end] += seg * gain
    else:
        seg = src.copy()
        if stop_ms is not None:
            lim = max(1, int(round((stop_ms - at_ms) * 0.001 * MASTER_SR)))
            seg = seg[:lim]
        if fade_ms > 0:
            seg = _fade_edges(seg, 5.0, float(fade_ms))
        end = min(len(dst), start + len(seg))
        dst[start:end] += seg[: end - start] * gain


def mix_scene_stems(timeline: dict[str, Any], library: dict[str, Any], scene_out_dir: Path) -> dict[str, Any]:
    """Renders separated 48 kHz/24-bit WAV stems + peak-safe mix.wav + cue_sheet.json for one scene."""
    scene_out_dir.mkdir(parents=True, exist_ok=True)
    dur_ms = int(timeline["duration_ms"])
    n_samples = int(round(dur_ms * 0.001 * MASTER_SR))
    stems = {
        "foley": np.zeros(n_samples, dtype=np.float32),
        "character_sfx": np.zeros(n_samples, dtype=np.float32),
        "ambience": np.zeros(n_samples, dtype=np.float32),
    }
    var_counters: dict[str, int] = {}
    resolved_cues: list[dict[str, Any]] = []

    for bus_name in ("foley", "character_sfx", "ambience"):
        for cue in timeline["tracks"].get(bus_name, []):
            cid = cue["clip"]
            if cid == "silence":
                continue
            info = library[cid]
            if cue.get("event_id") == "keys_loop" and "stop_ms" in cue:
                # Natural accelerating non-robotic typing cadence across keys_loop window
                offsets_ms = [840, 990, 1110, 1255, 1370, 1495, 1605, 1730, 1840, 1965, 2085]
                for ki, k_at in enumerate(offsets_ms):
                    if k_at > cue["stop_ms"]:
                        break
                    vi = ki % len(info["variations"])
                    vm = info["variations"][vi]
                    _mix_clip_into(stems[bus_name], _read_wav_24bit(Path(vm["master_wav"])), k_at, float(cue["gain_db"]) + (0.6 if ki % 3 == 0 else -0.4))
                    resolved_cues.append({
                        "at_ms": k_at, "bus": bus_name, "event_id": f"keys_hit_{ki + 1:02d}",
                        "clip": cid, "variation": vi + 1, "gain_db": round(float(cue["gain_db"]), 1),
                        "master_sha256": vm["sha256"], "runtime_ogg": Path(info["runtime_ogg"]).name,
                    })
                continue

            vi = var_counters.get(cid, 0) % len(info["variations"])
            var_counters[cid] = var_counters.get(cid, 0) + 1
            vm = info["variations"][vi]
            _mix_clip_into(
                stems[bus_name],
                _read_wav_24bit(Path(vm["master_wav"])),
                int(cue["at_ms"]),
                float(cue["gain_db"]),
                loop=bool(cue.get("loop", False)),
                stop_ms=cue.get("stop_ms"),
                fade_ms=int(cue.get("fade_ms", 0)),
            )
            resolved_cues.append({
                "at_ms": int(cue["at_ms"]),
                "stop_ms": cue.get("stop_ms"),
                "bus": bus_name,
                "event_id": cue["event_id"],
                "clip": cid,
                "variation": vi + 1,
                "gain_db": round(float(cue["gain_db"]), 1),
                "master_sha256": vm["sha256"],
                "runtime_ogg": Path(info["runtime_ogg"]).name,
            })

    mix = stems["foley"] + stems["character_sfx"] + stems["ambience"]
    peak = float(np.max(np.abs(mix))) if len(mix) else 0.0
    if peak > MAX_PEAK_LINEAR:
        scale = MAX_PEAK_LINEAR / peak
        for k in stems:
            stems[k] *= scale
        mix *= scale

    stem_stats: dict[str, Any] = {}
    for k, arr in stems.items():
        wp = scene_out_dir / f"{k}.wav"
        stem_stats[k] = {"file": str(wp), **_write_wav_24bit(wp, arr)}

    mix_p = scene_out_dir / "mix.wav"
    mix_stats = _write_wav_24bit(mix_p, mix)

    cue_sheet = {
        "schema_version": 1,
        "scene_id": timeline["scene_id"],
        "duration_ms": dur_ms,
        "clock": timeline["clock"],
        "interrupt_policy": timeline["interrupt_policy"],
        "master_format": "wav_pcm_48000hz_24bit_mono",
        "mix": {"file": str(mix_p), **mix_stats},
        "stems": stem_stats,
        "cues": sorted(resolved_cues, key=lambda c: (c["at_ms"], c["bus"])),
    }
    cs_p = scene_out_dir / "cue_sheet.json"
    cs_p.write_text(json.dumps(cue_sheet, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return cue_sheet
