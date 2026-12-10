"""Vectorized studio DSP synthesizer for Deskbot-2 signature voice & utility audio libraries."""

from __future__ import annotations

import math
import tempfile
import wave
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import Any, Callable

import numpy as np

from .audio_pipeline import transcode_to_opus

SR = 24000

# All 69 SoundCueId names matching components/deskbot_audio/include/deskbot_audio_types.h 1-to-1
ALL_69_CUES: list[str] = [
    "emo_neutral", "emo_happy", "emo_laughing", "emo_funny", "emo_sad", "emo_angry", "emo_crying",
    "emo_loving", "emo_embarrassed", "emo_surprised", "emo_shocked", "emo_thinking", "emo_winking",
    "emo_cool", "emo_relaxed", "emo_delicious", "emo_kissy", "emo_confident", "emo_sleepy",
    "emo_silly", "emo_confused",
    "boot_greeting", "wake_ack", "pet_start", "pet_purr", "poke_react",
    "ack_yes", "ack_no", "curious", "error", "power_up", "sleep_sigh",
    "holiday_jingle", "firework_pop", "birthday_tune", "groove_beat", "steam_sip", "yummy_munch",
    "ocean_wave", "popcorn_pop", "data_scan", "rain_plink", "thunder_rumble", "shiver_brrr",
    "hot_pant", "bounce_boing", "peekaboo_hide", "peekaboo_boo", "yawn_stretch", "cat_meow",
    "dog_bark", "bubble_blip", "arcade_beep", "zen_chime", "dizzy_spin",
    "eye_blink", "eye_wink", "eye_look", "sneeze", "giggle", "sigh_relief",
    "gasp_wow", "idea_ding", "drumroll", "ta_da", "fail_trombone",
    "notify_chime", "alarm_gentle", "water_remind",
]

SIX_VARIANT_CUES = {
    "emo_happy", "emo_laughing", "emo_loving", "wake_ack", "eye_blink", "giggle", "pet_purr",
}

DROID_CORE_CUES: list[str] = [
    "emo_neutral", "emo_happy", "emo_laughing", "emo_funny", "emo_sad", "emo_angry", "emo_crying",
    "emo_loving", "emo_embarrassed", "emo_surprised", "emo_shocked", "emo_thinking", "emo_winking",
    "emo_cool", "emo_relaxed", "emo_delicious", "emo_kissy", "emo_confident", "emo_sleepy",
    "emo_silly", "emo_confused",
    "boot_greeting", "wake_ack", "pet_start", "pet_purr", "poke_react",
    "ack_yes", "ack_no", "curious", "error", "eye_blink", "eye_wink", "eye_look",
]

# Vowel formant targets: (F1, F2, F3, BW1, BW2, BW3, att)
VOWELS: dict[str, tuple[float, float, float, float, float, float, float]] = {
    "ah": (740.0, 1180.0, 2550.0, 95.0, 120.0, 170.0, 1.00),
    "ee": (315.0, 2280.0, 3050.0, 75.0, 115.0, 170.0, 1.00),
    "oo": (345.0, 880.0, 2350.0, 80.0, 105.0, 150.0, 1.00),
    "eh": (560.0, 1920.0, 2650.0, 85.0, 115.0, 160.0, 1.00),
    "oh": (590.0, 920.0, 2450.0, 88.0, 112.0, 160.0, 1.00),
    "uh": (650.0, 1280.0, 2480.0, 90.0, 115.0, 160.0, 1.00),
    "mm": (295.0, 960.0, 2200.0, 85.0, 150.0, 190.0, 0.38),
}


def _seed_for(tag: str) -> np.random.Generator:
    h = 2166136261
    for ch in tag.encode("utf-8"):
        h = ((h ^ ch) * 16777619) & 0xFFFFFFFF
    return np.random.default_rng(h)


def _adsr(n: int, att_s: float, dec_s: float, sus: float, rel_s: float) -> np.ndarray:
    if n <= 0:
        return np.zeros(0, dtype=np.float32)
    na = min(n, max(1, int(round(att_s * SR))))
    nr = min(max(0, n - na), max(1, int(round(rel_s * SR))))
    nd = min(max(0, n - na - nr), max(0, int(round(dec_s * SR))))
    ns = max(0, n - na - nd - nr)
    parts: list[np.ndarray] = [
        0.5 * (1.0 - np.cos(np.pi * np.linspace(0.0, 1.0, na, dtype=np.float32)))
    ]
    if nd > 0:
        parts.append(np.linspace(1.0, sus, nd, dtype=np.float32))
    if ns > 0:
        parts.append(np.full(ns, sus, dtype=np.float32))
    if nr > 0:
        start_lvl = sus if (nd > 0 or ns > 0) else 1.0
        parts.append(start_lvl * 0.5 * (1.0 + np.cos(np.pi * np.linspace(0.0, 1.0, nr, dtype=np.float32))))
    env = np.concatenate(parts)
    return env[:n]


def pitch_contour(
    n: int,
    f0: float,
    fmid: float,
    f1: float,
    curve: str = "arch",
    vib_hz: float = 0.0,
    vib_semi: float = 0.0,
) -> np.ndarray:
    u = np.linspace(0.0, 1.0, n, dtype=np.float32)
    if curve == "linear":
        f = f0 + (f1 - f0) * u
    elif curve == "exp":
        safe_f0 = max(20.0, f0)
        safe_f1 = max(20.0, f1)
        f = safe_f0 * np.power(safe_f1 / safe_f0, u)
    elif curve == "arch":
        f = np.where(
            u < 0.5,
            f0 + (fmid - f0) * (1.0 - np.cos(np.pi * (u * 2.0))) * 0.5,
            fmid + (f1 - fmid) * (1.0 - np.cos(np.pi * ((u - 0.5) * 2.0))) * 0.5,
        )
    elif curve == "dip":
        f = np.where(
            u < 0.45,
            f0 + (fmid - f0) * np.sin((u / 0.45) * (np.pi * 0.5)),
            fmid + (f1 - fmid) * (1.0 - np.cos(((u - 0.45) / 0.55) * (np.pi * 0.5))),
        )
    else:  # scurve
        s = u * u * (3.0 - 2.0 * u)
        f = f0 + (f1 - f0) * s

    if vib_hz > 0.1 and vib_semi > 0.001:
        t = np.arange(n, dtype=np.float32) / SR
        vib_fade = np.minimum(1.0, u * 3.0)
        f = f * np.power(2.0, (vib_semi * vib_fade * np.sin(2.0 * np.pi * vib_hz * t)) / 12.0)
    return f.astype(np.float32)


def synth_filtered_noise(
    dur_s: float,
    lo_hz: float,
    hi_hz: float,
    rng: np.random.Generator,
    gain: float = 0.5,
    tilt_db_oct: float = 0.0,
    mod_hz: float = 0.0,
    mod_depth: float = 0.0,
) -> np.ndarray:
    n = max(16, int(round(dur_s * SR)))
    noise = rng.standard_normal(n).astype(np.float32)
    spec = np.fft.rfft(noise)
    freqs = np.fft.rfftfreq(n, 1.0 / SR).astype(np.float32)
    mask = np.ones_like(freqs)
    if lo_hz > 1.0:
        mask *= np.clip((freqs - lo_hz * 0.7) / max(1.0, lo_hz * 0.6), 0.0, 1.0)
    if hi_hz < SR * 0.49:
        mask *= np.clip((hi_hz * 1.3 - freqs) / max(1.0, hi_hz * 0.6), 0.0, 1.0)
    if abs(tilt_db_oct) > 0.1:
        ref = np.maximum(freqs, 60.0) / 500.0
        mask *= np.power(ref, tilt_db_oct / 6.0)
    out = np.fft.irfft(spec * mask, n=n).astype(np.float32)
    peak = float(np.max(np.abs(out))) + 1e-6
    out = (out / peak) * gain
    if mod_hz > 0.05 and mod_depth > 0.0:
        t = np.arange(n, dtype=np.float32) / SR
        out *= (1.0 - mod_depth * 0.5 + mod_depth * 0.5 * np.sin(2.0 * np.pi * mod_hz * t))
    return out


def synth_formant_syllable(
    dur_s: float,
    f0: float,
    fmid: float,
    f1: float,
    curve: str,
    v0: str,
    v1: str,
    rng: np.random.Generator,
    formant_scale: float = 1.24,
    sheen: float = 0.14,
    breath: float = 0.10,
    asp_s: float = 0.012,
    vib_hz: float = 10.0,
    vib_semi: float = 0.18,
    gain: float = 0.80,
    att_s: float = 0.016,
    rel_s: float = 0.065,
) -> np.ndarray:
    n = max(64, int(round(dur_s * SR)))
    f_inst = pitch_contour(n, f0, fmid, f1, curve=curve, vib_hz=vib_hz, vib_semi=vib_semi)
    phase = 2.0 * np.pi * np.cumsum(f_inst / SR, dtype=np.float64)

    u = np.linspace(0.0, 1.0, n, dtype=np.float32)
    vt0 = VOWELS.get(v0, VOWELS["uh"])
    vt1 = VOWELS.get(v1, VOWELS["uh"])
    F1 = (vt0[0] + (vt1[0] - vt0[0]) * u) * formant_scale
    F2 = (vt0[1] + (vt1[1] - vt0[1]) * u) * formant_scale
    F3 = (vt0[2] + (vt1[2] - vt0[2]) * u) * formant_scale
    BW1 = vt0[3] + (vt1[3] - vt0[3]) * u
    BW2 = vt0[4] + (vt1[4] - vt0[4]) * u
    BW3 = vt0[5] + (vt1[5] - vt0[5]) * u
    nasal = vt0[6] + (vt1[6] - vt0[6]) * u

    sig = np.zeros(n, dtype=np.float32)
    nyq = SR * 0.46
    for k in range(1, 18):
        fk = f_inst * k
        if float(np.min(fk)) > nyq:
            break
        band_mask = (fk < nyq).astype(np.float32)
        src_amp = (1.0 / (k ** 1.32)) * (1.0 + sheen * 0.35 * (1 if k == 2 else 0))
        r1 = 1.0 / (1.0 + ((fk - F1) / (BW1 * 0.65)) ** 2)
        r2 = 0.68 / (1.0 + ((fk - F2) / (BW2 * 0.70)) ** 2)
        r3 = 0.32 / (1.0 + ((fk - F3) / (BW3 * 0.75)) ** 2)
        vt_gain = (r1 + r2 * nasal + r3 * nasal) * band_mask
        sig += src_amp * vt_gain * np.sin(phase * k).astype(np.float32)

    if breath > 0.005:
        b_noise = synth_filtered_noise(dur_s, 750.0, 3400.0, rng, gain=breath * 0.32)
        sig += b_noise
    if asp_s > 0.002:
        na = min(n, int(round(asp_s * SR)))
        asp = synth_filtered_noise(na / SR, 1200.0, 4200.0, rng, gain=0.22)
        asp_env = np.sin(np.pi * np.linspace(0.0, 1.0, na, dtype=np.float32))
        sig[:na] += asp * asp_env

    sig = sig / (float(np.max(np.abs(sig))) + 1e-5)
    env = _adsr(n, att_s=att_s, dec_s=min(0.06, dur_s * 0.2), sus=0.84, rel_s=min(rel_s, dur_s * 0.45))
    return (sig * env * gain).astype(np.float32)


def synth_fm_tone(
    dur_s: float,
    f0: float,
    fmid: float,
    f1: float,
    curve: str = "linear",
    wave: str = "sine",
    fm_ratio: float = 1.0,
    fm_index: float = 0.0,
    att_s: float = 0.006,
    dec_s: float = 0.06,
    sus: float = 0.65,
    rel_s: float = 0.08,
    vib_hz: float = 0.0,
    vib_semi: float = 0.0,
    gain: float = 0.75,
) -> np.ndarray:
    n = max(32, int(round(dur_s * SR)))
    f_inst = pitch_contour(n, f0, fmid, f1, curve=curve, vib_hz=vib_hz, vib_semi=vib_semi)
    phase = 2.0 * np.pi * np.cumsum(f_inst / SR, dtype=np.float64)
    mod_env = np.linspace(1.0, 0.25, n, dtype=np.float32)
    fm_mod = (fm_index * mod_env) * np.sin(phase * fm_ratio).astype(np.float32)
    p = phase.astype(np.float32) + fm_mod

    if wave == "triangle":
        norm = np.mod(p / (2.0 * np.pi), 1.0)
        y = np.where(norm < 0.5, 4.0 * norm - 1.0, 3.0 - 4.0 * norm)
    elif wave == "soft_saw":
        y = 0.62 * np.sin(p) + 0.30 * np.sin(2.0 * p) + 0.16 * np.sin(3.0 * p) + 0.08 * np.sin(4.0 * p)
    elif wave == "bell":
        t = np.arange(n, dtype=np.float32) / SR
        y = (
            0.70 * np.sin(p) * np.exp(-t * 3.5)
            + 0.40 * np.sin(2.0 * p) * np.exp(-t * 5.2)
            + 0.25 * np.sin(3.41 * p) * np.exp(-t * 8.0)
        )
    elif wave == "marimba":
        t = np.arange(n, dtype=np.float32) / SR
        y = 0.82 * np.sin(p) * np.exp(-t * 6.5) + 0.28 * np.sin(4.0 * p) * np.exp(-t * 28.0)
    elif wave == "pluck":
        t = np.arange(n, dtype=np.float32) / SR
        y = (
            0.65 * np.sin(p) * np.exp(-t * 4.5)
            + 0.38 * np.sin(2.0 * p) * np.exp(-t * 8.0)
            + 0.22 * np.sin(3.0 * p) * np.exp(-t * 14.0)
            + 0.12 * np.sin(4.0 * p) * np.exp(-t * 20.0)
        )
    elif wave == "singing_bowl":
        t = np.arange(n, dtype=np.float32) / SR
        y = (
            0.65 * np.sin(p) * (1.0 + 0.15 * np.sin(2.0 * np.pi * 1.6 * t))
            + 0.32 * np.sin(2.756 * p) * np.exp(-t * 1.4)
            + 0.18 * np.sin(5.404 * p) * np.exp(-t * 2.5)
        )
    else:
        y = np.sin(p)

    env = _adsr(n, att_s=att_s, dec_s=dec_s, sus=sus, rel_s=rel_s)
    return (y * env * gain).astype(np.float32)


def assemble_sequence(items: list[tuple[float, np.ndarray]], pad_tail_s: float = 0.12) -> np.ndarray:
    if not items:
        return np.zeros(int(0.1 * SR), dtype=np.float32)
    max_end = 0
    indexed: list[tuple[int, np.ndarray]] = []
    for start_s, buf in items:
        idx0 = max(0, int(round(start_s * SR)))
        indexed.append((idx0, buf))
        max_end = max(max_end, idx0 + len(buf))
    total = max_end + int(round(pad_tail_s * SR))
    out = np.zeros(total, dtype=np.float32)
    for idx0, buf in indexed:
        out[idx0 : idx0 + len(buf)] += buf
    return out


def apply_studio_master(
    sig: np.ndarray,
    reverb_wet: float = 0.14,
    reverb_rt60: float = 0.24,
    hpf_hz: float = 250.0,
    seed: int = 1234,
) -> np.ndarray:
    if len(sig) == 0:
        return sig
    x = np.nan_to_num(sig.astype(np.float32), nan=0.0, posinf=0.0, neginf=0.0)

    # 1. Micro-speaker HPF (zero-phase FFT high-pass for crystal clean mids/highs)
    if hpf_hz > 10.0:
        spec = np.fft.rfft(x)
        freqs = np.fft.rfftfreq(len(x), 1.0 / SR).astype(np.float32)
        hpf = np.clip((freqs / hpf_hz) ** 2 / (1.0 + (freqs / hpf_hz) ** 2), 0.0, 1.0)
        x = np.fft.irfft(spec * hpf, n=len(x)).astype(np.float32)

    # 2. Gentle studio room reverb tail
    if reverb_wet > 0.005 and len(x) > 120:
        rng = np.random.default_rng(seed)
        ir_len = min(int(reverb_rt60 * SR), 12000)
        t_ir = np.arange(ir_len, dtype=np.float32) / SR
        ir = rng.standard_normal(ir_len).astype(np.float32) * np.exp(-6.9 * t_ir / max(0.05, reverb_rt60))
        ir[0] = 1.0
        # Early reflections
        for tap_ms, tap_g in ((11, 0.35), (23, 0.24), (37, 0.16)):
            idx = int(tap_ms * SR / 1000)
            if idx < ir_len:
                ir[idx] += tap_g
        ir /= float(np.sqrt(np.sum(ir * ir)) + 1e-6)
        nfft = 1 << int(math.ceil(math.log2(len(x) + ir_len)))
        wet = np.fft.irfft(np.fft.rfft(x, n=nfft) * np.fft.rfft(ir, n=nfft), n=nfft)[: len(x)].astype(np.float32)
        x = (1.0 - reverb_wet) * x + reverb_wet * wet

    # 3. Analog soft saturation + fade edges (zero DC click)
    x = np.tanh(x * 1.15).astype(np.float32)
    peak = float(np.max(np.abs(x)))
    if peak > 1e-5:
        x = x * min(0.92 / peak, 1.4)

    nf_in = min(len(x) // 4, int(0.004 * SR))
    nf_out = min(len(x) // 3, int(0.015 * SR))
    if nf_in > 1:
        x[:nf_in] *= np.linspace(0.0, 1.0, nf_in, dtype=np.float32)
    if nf_out > 1:
        x[-nf_out:] *= np.linspace(1.0, 0.0, nf_out, dtype=np.float32)
    return x


def make_seamless_loop(sig: np.ndarray, crossfade_s: float = 1.5) -> np.ndarray:
    cf = min(len(sig) // 4, int(round(crossfade_s * SR)))
    if cf < 64:
        return sig
    body = sig[:-cf].copy()
    tail = sig[-cf:]
    ang = np.linspace(0.0, np.pi * 0.5, cf, dtype=np.float32)
    body[:cf] = body[:cf] * np.sin(ang) + tail * np.cos(ang)
    return body


def _write_wav(path: Path, sig: np.ndarray) -> None:
    pcm = np.clip(np.round(sig * 32767.0), -32768, 32767).astype("<i2")
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(pcm.tobytes())


# =============================================================================
# Signature Deskbot Voice Generator (5-6 rich variants per SoundCueId)
# =============================================================================
_EMO_VOWELS: dict[str, tuple[str, str, str, float, float]] = {
    # cue: (v0, v1, curve, base_hz, delta_hz)
    "emo_neutral":     ("mm", "uh", "arch",   380.0,   45.0),
    "emo_happy":       ("ee", "ah", "exp",    430.0,  210.0),
    "emo_laughing":    ("ah", "ee", "arch",   470.0,  230.0),
    "emo_funny":       ("oo", "ee", "dip",    410.0,  240.0),
    "emo_sad":         ("oh", "oo", "scurve", 390.0, -140.0),
    "emo_angry":       ("ah", "eh", "dip",    340.0, -110.0),
    "emo_crying":      ("oo", "uh", "arch",   420.0, -165.0),
    "emo_loving":      ("mm", "ah", "arch",   410.0,  150.0),
    "emo_embarrassed": ("eh", "uh", "scurve", 400.0,  120.0),
    "emo_surprised":   ("oh", "ah", "exp",    420.0,  280.0),
    "emo_shocked":     ("ah", "ee", "exp",    460.0,  310.0),
    "emo_thinking":    ("mm", "uh", "dip",    350.0,   75.0),
    "emo_winking":     ("ee", "eh", "arch",   440.0,  180.0),
    "emo_cool":        ("eh", "oh", "scurve", 355.0,  -65.0),
    "emo_relaxed":     ("ah", "oo", "scurve", 365.0,  -75.0),
    "emo_delicious":   ("mm", "ah", "arch",   395.0,  175.0),
    "emo_kissy":       ("oo", "mm", "exp",    440.0,  185.0),
    "emo_confident":   ("eh", "ah", "exp",    385.0,  140.0),
    "emo_sleepy":      ("oh", "oo", "scurve", 340.0, -115.0),
    "emo_silly":       ("oo", "ee", "dip",    430.0,  240.0),
    "emo_confused":    ("uh", "ah", "exp",    375.0,  195.0),
}


def _gen_deskbot_core_cue(cue: str, var_idx: int) -> tuple[np.ndarray, bool]:
    """Returns (pcm_float32, is_ultra_short_transient)."""
    rng = _seed_for(f"core:{cue}:{var_idx}")
    pitch_mul = [0.95, 1.00, 1.06, 0.91, 1.11, 1.03][var_idx % 6]

    # 1. Ultra-soft Eye Blink & Look micro-interactions
    if cue == "eye_blink":
        durs = [0.042, 0.048, 0.040, 0.054, 0.045, 0.050]
        f_hi = [660.0, 740.0, 590.0, 710.0, 630.0, 770.0]
        w = synth_fm_tone(
            durs[var_idx % 6],
            f_hi[var_idx % 6], f_hi[var_idx % 6] * 0.80, f_hi[var_idx % 6] * 0.54,
            curve="scurve", wave="triangle" if var_idx == 3 else "sine",
            att_s=0.004, dec_s=0.015, sus=0.35, rel_s=0.020, gain=0.45,
        )
        return apply_studio_master(w, reverb_wet=0.04, hpf_hz=280.0, seed=var_idx), True

    if cue == "eye_wink":
        f0 = 760.0 * pitch_mul
        seq = [
            (0.0, synth_fm_tone(0.11, f0, f0 * 1.45, f0 * 1.85, curve="exp", wave="triangle", att_s=0.006, dec_s=0.03, sus=0.55, rel_s=0.045, gain=0.62)),
            (0.05, synth_formant_syllable(0.14, 460.0 * pitch_mul, 580.0, 640.0, "exp", "ee", "eh", rng, gain=0.48, rel_s=0.05)),
        ]
        return apply_studio_master(assemble_sequence(seq, 0.06), reverb_wet=0.12, seed=var_idx), True

    if cue == "eye_look":
        dir_up = (var_idx % 2 == 0)
        f0 = 430.0 * pitch_mul if dir_up else 540.0 * pitch_mul
        f1 = 580.0 * pitch_mul if dir_up else 410.0 * pitch_mul
        w = synth_fm_tone(0.058, f0, (f0 + f1) * 0.52, f1, curve="scurve", wave="sine", att_s=0.006, dec_s=0.018, sus=0.40, rel_s=0.024, gain=0.42)
        return apply_studio_master(w, reverb_wet=0.05, seed=var_idx), True

    # 2. Musical / Melodic cues (longer 0.7s..2.2s expressive phrases)
    if cue in ("holiday_jingle", "birthday_tune", "ta_da", "idea_ding", "notify_chime", "alarm_gentle", "power_up", "boot_greeting"):
        melodies: dict[str, list[list[float]]] = {
            "holiday_jingle": [[659.3, 659.3, 659.3, 784.0, 1046.5], [784.0, 659.3, 784.0, 1046.5, 1318.5]],
            "birthday_tune":  [[523.3, 523.3, 587.3, 523.3, 698.5, 659.3], [587.3, 587.3, 659.3, 587.3, 784.0, 740.0]],
            "ta_da":          [[784.0, 1046.5, 1318.5], [880.0, 1174.7, 1568.0]],
            "idea_ding":      [[1046.5, 1568.0], [1174.7, 1760.0]],
            "notify_chime":   [[880.0, 1318.5], [987.8, 1480.0]],
            "alarm_gentle":   [[659.3, 784.0, 987.8, 1318.5], [587.3, 740.0, 880.0, 1174.7]],
            "power_up":       [[440.0, 554.4, 659.3, 880.0, 1108.7], [523.3, 659.3, 784.0, 1046.5, 1318.5]],
            "boot_greeting":  [[523.3, 659.3, 784.0, 1046.5], [587.3, 784.0, 987.8, 1174.7]],
        }
        notes = melodies[cue][var_idx % 2]
        seq: list[tuple[float, np.ndarray]] = []
        t_cur = 0.0
        wave_kind = ["bell", "marimba", "pluck", "bell", "triangle"][var_idx % 5]
        for idx, n_hz in enumerate(notes):
            is_last = (idx == len(notes) - 1)
            dur = 0.42 if is_last else (0.14 + (var_idx % 2) * 0.03)
            seq.append((t_cur, synth_fm_tone(dur, n_hz * pitch_mul, n_hz * pitch_mul, n_hz * pitch_mul, wave=wave_kind, att_s=0.005, dec_s=0.06, sus=0.6, rel_s=0.18 if is_last else 0.05, gain=0.68)))
            t_cur += 0.13 + (0.02 if var_idx >= 3 else 0.0)
        # Signature Deskbot vocal flourish at the end of boot/holiday/birthday
        if cue in ("boot_greeting", "holiday_jingle", "birthday_tune"):
            seq.append((t_cur - 0.06, synth_formant_syllable(0.32, 410.0 * pitch_mul, 540.0 * pitch_mul, 590.0 * pitch_mul, "arch", "ee", "ah", rng, gain=0.68)))
        return apply_studio_master(assemble_sequence(seq, 0.22), reverb_wet=0.20, reverb_rt60=0.35, seed=var_idx), False

    if cue in ("rain_plink", "water_remind", "bubble_blip", "popcorn_pop"):
        drops = 3 + (var_idx % 3)
        seq = []
        t_cur = 0.0
        for d in range(drops):
            f_start = (480.0 + d * 130.0) * pitch_mul
            seq.append((t_cur, synth_fm_tone(0.14, f_start, f_start * 1.55, f_start * 2.1, curve="exp", wave="sine", att_s=0.005, dec_s=0.04, sus=0.5, rel_s=0.06, gain=0.65)))
            t_cur += 0.11 + (var_idx % 2) * 0.04
        seq.append((t_cur + 0.02, synth_formant_syllable(0.28, 420.0 * pitch_mul, 520.0 * pitch_mul, 560.0 * pitch_mul, "scurve", "oo", "ah", rng, gain=0.58)))
        return apply_studio_master(assemble_sequence(seq, 0.16), reverb_wet=0.22, seed=var_idx), False

    if cue in ("ocean_wave", "thunder_rumble", "steam_sip"):
        dur = 1.45 + (var_idx % 3) * 0.25
        if cue == "ocean_wave":
            n_surf = synth_filtered_noise(dur, 260.0, 2600.0, rng, gain=0.70, tilt_db_oct=-3.5, mod_hz=0.7, mod_depth=0.75)
            v = synth_formant_syllable(0.45, 360.0 * pitch_mul, 430.0, 340.0, "arch", "ah", "oo", rng, breath=0.24, gain=0.55)
            out = assemble_sequence([(0.0, n_surf), (dur * 0.35, v)], 0.18)
        elif cue == "thunder_rumble":
            n_th = synth_filtered_noise(dur, 180.0, 950.0, rng, gain=0.80, tilt_db_oct=-5.0, mod_hz=2.5, mod_depth=0.45)
            v = synth_formant_syllable(0.32, 330.0, 280.0, 240.0, "scurve", "oh", "oo", rng, breath=0.20, gain=0.62)
            out = assemble_sequence([(0.0, n_th), (0.18, v)], 0.18)
        else:  # steam_sip
            n_st = synth_filtered_noise(0.65, 900.0, 4200.0, rng, gain=0.45)
            v = synth_formant_syllable(0.42, 380.0 * pitch_mul, 480.0, 420.0, "arch", "mm", "ah", rng, gain=0.72)
            out = assemble_sequence([(0.0, n_st), (0.45, v)], 0.15)
        return apply_studio_master(out, reverb_wet=0.22, reverb_rt60=0.32, seed=var_idx), False

    if cue in ("drumroll", "fail_trombone", "arcade_beep", "groove_beat", "data_scan", "zen_chime", "firework_pop"):
        seq = []
        if cue == "drumroll":
            for i in range(6 + (var_idx % 3)):
                n_sn = synth_filtered_noise(0.08, 450.0, 3800.0, rng, gain=0.45 + i * 0.06)
                t_sn = synth_fm_tone(0.08, 220.0 + i * 18.0, 200.0 + i * 18.0, 180.0, wave="triangle", att_s=0.003, dec_s=0.025, sus=0.3, rel_s=0.03, gain=0.55)
                seq.append((i * 0.085, n_sn + t_sn))
        elif cue == "fail_trombone":
            freqs = [440.0, 415.3, 392.0, 370.0]
            for i, fz in enumerate(freqs):
                dur = 0.42 if i == 3 else 0.21
                seq.append((i * 0.22, synth_fm_tone(dur, fz * pitch_mul, fz * pitch_mul * 0.94, fz * pitch_mul * (0.72 if i == 3 else 0.96), curve="scurve", wave="soft_saw", vib_hz=7.0, vib_semi=0.35, gain=0.65)))
        elif cue == "zen_chime":
            f_base = 528.0 * pitch_mul
            seq.append((0.0, synth_fm_tone(1.65, f_base, f_base, f_base, wave="singing_bowl", att_s=0.025, dec_s=0.35, sus=0.55, rel_s=0.65, gain=0.75)))
            seq.append((0.18, synth_fm_tone(1.45, f_base * 1.5, f_base * 1.5, f_base * 1.5, wave="bell", att_s=0.020, dec_s=0.30, sus=0.45, rel_s=0.60, gain=0.45)))
        elif cue == "firework_pop":
            seq.append((0.0, synth_fm_tone(0.32, 320.0, 680.0, 1250.0, curve="exp", wave="sine", gain=0.55)))
            seq.append((0.30, synth_filtered_noise(0.45, 500.0, 4800.0, rng, gain=0.80)))
            seq.append((0.40, synth_formant_syllable(0.35, 450.0 * pitch_mul, 620.0, 560.0, "arch", "oh", "ah", rng, gain=0.75)))
        elif cue == "data_scan":
            for i in range(5 + (var_idx % 3)):
                f_hz = (580.0 + ((i * 190 + var_idx * 90) % 900)) * pitch_mul
                seq.append((i * 0.095, synth_fm_tone(0.085, f_hz, f_hz * 1.15, f_hz * 1.05, wave="triangle", fm_ratio=2.0, fm_index=0.6, gain=0.58)))
        else:  # arcade_beep / groove_beat
            base_notes = [523.3, 659.3, 784.0, 1046.5] if cue == "arcade_beep" else [261.6, 392.0, 523.3, 659.3, 523.3]
            for i, fz in enumerate(base_notes):
                seq.append((i * 0.13, synth_fm_tone(0.14, fz * pitch_mul, fz * pitch_mul, fz * pitch_mul, wave="pluck", gain=0.68)))
            seq.append((len(base_notes) * 0.13, synth_formant_syllable(0.34, 440.0 * pitch_mul, 590.0 * pitch_mul, 630.0 * pitch_mul, "exp", "ee", "ah", rng, gain=0.72)))
        return apply_studio_master(assemble_sequence(seq, 0.18), reverb_wet=0.18, seed=var_idx), False

    # 3. Expressive 21 Emotions + Deskbot Personality Vocal Phrases (0.55s .. 1.95s, 2-4 syllables + bell/chirp tail)
    v0, v1, curve, base_hz, delta_hz = _EMO_VOWELS.get(cue, ("uh", "ah", "arch", 400.0, 120.0))
    f0 = base_hz * pitch_mul
    f1 = max(210.0, (base_hz + delta_hz) * pitch_mul)
    fmid = max(220.0, (f0 + f1) * 0.54)

    n_syl = 2 + (var_idx % 3)  # 2, 3, or 4 syllables across variants!
    if cue in ("emo_neutral", "ack_yes", "ack_no", "sigh_relief"):
        n_syl = 1 + (var_idx % 2)
    elif cue in ("giggle", "emo_laughing", "shiver_brrr", "yawn_stretch", "sneeze"):
        n_syl = 3 if cue != "yawn_stretch" else 2

    seq = []
    t_cur = 0.0
    for s in range(n_syl):
        s_scale = 1.0 + (s * 0.07 if delta_hz >= 0 else -s * 0.05)
        dur_s = (0.20 if n_syl >= 3 else 0.28) + (0.04 if s == n_syl - 1 else 0.0)
        if cue == "yawn_stretch":
            dur_s = 0.52
        elif cue == "sigh_relief":
            dur_s = 0.46
        elif cue == "pet_purr":
            dur_s = 0.34
        v_a = v0 if (s % 2 == 0) else v1
        v_b = v1 if (s % 2 == 0) else "ah"
        if cue == "pet_purr":
            v_a, v_b = "mm", "mm"
        elif cue == "cat_meow":
            v_a, v_b = "ee", "ah"
        elif cue == "dog_bark":
            v_a, v_b = "ah", "oo"
        syl = synth_formant_syllable(
            dur_s,
            f0 * s_scale,
            fmid * s_scale,
            f1 * s_scale,
            curve=curve,
            v0=v_a,
            v1=v_b,
            rng=rng,
            formant_scale=1.22 + (var_idx % 3) * 0.03,
            sheen=0.14 + (var_idx % 2) * 0.05,
            breath=0.22 if cue in ("sigh_relief", "yawn_stretch", "emo_sleepy", "hot_pant") else 0.10,
            vib_hz=12.0 if cue in ("shiver_brrr", "emo_crying", "dizzy_spin") else 9.0,
            vib_semi=0.45 if cue in ("shiver_brrr", "dizzy_spin") else 0.18,
            gain=0.78,
        )
        seq.append((t_cur, syl))
        t_cur += dur_s * 0.82

    # Signature Deskbot melodic bell/chirp harmonic tail on positive/expressive cues
    if cue in ("emo_happy", "emo_loving", "emo_winking", "emo_confident", "emo_surprised", "wake_ack", "giggle", "gasp_wow", "peekaboo_boo"):
        bell_hz = (780.0 + (var_idx % 4) * 140.0) * pitch_mul
        seq.append((t_cur - 0.04, synth_fm_tone(0.24, bell_hz, bell_hz * 1.25, bell_hz * 1.45, curve="exp", wave="bell", att_s=0.008, dec_s=0.08, sus=0.45, rel_s=0.11, gain=0.42)))
    elif cue in ("sneeze",):
        seq.append((t_cur - 0.05, synth_filtered_noise(0.18, 900.0, 4400.0, rng, gain=0.78)))

    return apply_studio_master(assemble_sequence(seq, 0.18), reverb_wet=0.16, reverb_rt60=0.26, seed=var_idx), False


def _gen_droid_scifi_cue(cue: str, var_idx: int) -> tuple[np.ndarray, bool]:
    rng = _seed_for(f"droid:{cue}:{var_idx}")
    if cue == "eye_blink":
        w = synth_fm_tone(0.042, 1180.0 + var_idx * 90.0, 920.0, 680.0, curve="exp", wave="sine", fm_ratio=2.0, fm_index=0.4, att_s=0.004, dec_s=0.015, sus=0.3, rel_s=0.018, gain=0.42)
        return apply_studio_master(w, reverb_wet=0.05, seed=var_idx), True
    if cue == "eye_look":
        w = synth_fm_tone(0.055, 620.0 + var_idx * 60.0, 740.0, 820.0, curve="scurve", wave="triangle", att_s=0.005, dec_s=0.016, sus=0.35, rel_s=0.022, gain=0.40)
        return apply_studio_master(w, reverb_wet=0.05, seed=var_idx), True

    n_chirps = 3 + (var_idx % 3)
    seq: list[tuple[float, np.ndarray]] = []
    t_cur = 0.0
    is_dark = cue in ("emo_sad", "emo_angry", "emo_crying", "error", "ack_no", "emo_sleepy")
    base = 520.0 if is_dark else 840.0
    for i in range(n_chirps):
        f_a = base * float(rng.uniform(0.82, 1.55))
        f_b = base * float(rng.uniform(0.75 if is_dark else 1.05, 1.85))
        dur = float(rng.uniform(0.075, 0.155))
        seq.append((
            t_cur,
            synth_fm_tone(
                dur, f_a, (f_a + f_b) * 0.5, f_b,
                curve="exp" if (i % 2 == 0) else "arch",
                wave="soft_saw" if is_dark else "triangle",
                fm_ratio=1.5 + (var_idx % 3) * 0.5,
                fm_index=1.4 + (i % 2) * 0.8,
                vib_hz=22.0,
                vib_semi=0.45,
                gain=0.65,
            ),
        ))
        t_cur += dur * 0.85 + float(rng.uniform(0.01, 0.04))
    return apply_studio_master(assemble_sequence(seq, 0.14), reverb_wet=0.14, seed=var_idx), False


# =============================================================================
# Utility Audio Generators: Alarms (12), Relax (12), Notify (15x3), SFX (16)
# =============================================================================
def _gen_alarm_track(name: str) -> np.ndarray:
    rng = _seed_for(f"alarm:{name}")
    dur_s = 12.0
    seq: list[tuple[float, np.ndarray]] = []
    scales: dict[str, tuple[list[float], str, float]] = {
        "sunrise_harp":       ([523.3, 659.3, 784.0, 987.8, 1046.5, 987.8, 784.0, 659.3], "pluck", 0.36),
        "morning_birds":      ([1174.7, 1568.0, 1760.0, 1318.5, 1568.0, 1975.5], "sine", 0.30),
        "soft_marimba":       ([440.0, 554.4, 659.3, 880.0, 659.3, 554.4], "marimba", 0.38),
        "gentle_piano":       ([392.0, 493.9, 587.3, 784.0, 740.0, 587.3], "bell", 0.45),
        "chiptune_hero":      ([523.3, 659.3, 784.0, 1046.5, 784.0, 1046.5, 1318.5], "triangle", 0.22),
        "happy_robot_wakeup": ([659.3, 784.0, 1046.5, 880.0, 1174.7, 1046.5], "bell", 0.28),
        "funky_synth":        ([329.6, 392.0, 440.0, 523.3, 587.3, 659.3], "soft_saw", 0.25),
        "arcade_morning":     ([587.3, 740.0, 880.0, 1174.7, 880.0, 740.0], "pluck", 0.24),
        "rooster_robot":      ([784.0, 987.8, 1174.7, 1568.0, 1318.5], "soft_saw", 0.30),
        "deskbot_nudge":      ([523.3, 659.3, 784.0, 659.3, 880.0, 1046.5], "bell", 0.32),
        "crystal_bells":      ([784.0, 1174.7, 1568.0, 1318.5, 1046.5], "bell", 0.40),
        "classic_warm_chime": ([659.3, 523.3, 587.3, 392.0, 392.0, 587.3, 659.3, 523.3], "bell", 0.42),
    }
    notes, wave, step_s = scales[name]
    t = 0.2
    idx = 0
    while t < dur_s - 1.2:
        hz = notes[idx % len(notes)]
        if name == "morning_birds":
            seq.append((t, synth_fm_tone(0.16, hz, hz * 1.25, hz * 0.95, curve="arch", wave="sine", vib_hz=26.0, vib_semi=0.9, gain=0.62)))
        else:
            seq.append((t, synth_fm_tone(step_s * 1.4, hz, hz, hz, wave=wave, att_s=0.008, dec_s=0.08, sus=0.55, rel_s=0.16, gain=0.65)))
        if name in ("happy_robot_wakeup", "deskbot_nudge", "rooster_robot") and (idx % 6 == 4):
            seq.append((t + 0.15, synth_formant_syllable(0.28, 430.0, 560.0, 610.0, "exp", "ee", "ah", rng, gain=0.65)))
        t += step_s
        idx += 1

    raw = assemble_sequence(seq, pad_tail_s=1.0)[: int(dur_s * SR)]
    return make_seamless_loop(apply_studio_master(raw, reverb_wet=0.20, reverb_rt60=0.35), crossfade_s=1.2)


def _gen_relax_track(name: str) -> np.ndarray:
    rng = _seed_for(f"relax:{name}")
    dur_s = 18.0
    n = int(dur_s * SR)
    t = np.arange(n, dtype=np.float32) / SR

    if name == "rain_window":
        out = synth_filtered_noise(dur_s, 300.0, 3800.0, rng, gain=0.65, tilt_db_oct=-2.5, mod_hz=0.18, mod_depth=0.22)
    elif name == "heavy_thunder_rain":
        rain = synth_filtered_noise(dur_s, 260.0, 4200.0, rng, gain=0.62, tilt_db_oct=-2.0)
        rumble = synth_filtered_noise(dur_s, 140.0, 520.0, rng, gain=0.55, tilt_db_oct=-5.0, mod_hz=0.25, mod_depth=0.80)
        out = rain + rumble * 0.65
    elif name == "ocean_waves":
        surf = synth_filtered_noise(dur_s, 220.0, 2600.0, rng, gain=0.72, tilt_db_oct=-3.8, mod_hz=0.22, mod_depth=0.82)
        out = surf
    elif name == "cozy_fireplace":
        bed = synth_filtered_noise(dur_s, 180.0, 1400.0, rng, gain=0.45, tilt_db_oct=-4.5)
        pops: list[tuple[float, np.ndarray]] = [(0.0, bed)]
        for pt in np.linspace(0.4, dur_s - 0.8, 36):
            jitter = float(rng.uniform(-0.15, 0.15))
            pops.append((max(0.1, pt + jitter), synth_filtered_noise(0.035, 1100.0, 4800.0, rng, gain=float(rng.uniform(0.25, 0.55)))))
        out = assemble_sequence(pops, 0.2)[:n]
    elif name == "forest_night_crickets":
        wind = synth_filtered_noise(dur_s, 260.0, 1600.0, rng, gain=0.28, tilt_db_oct=-3.5, mod_hz=0.15, mod_depth=0.4)
        items: list[tuple[float, np.ndarray]] = [(0.0, wind)]
        for ct in np.arange(0.3, dur_s - 0.8, 1.35):
            for pulse in range(4):
                items.append((ct + pulse * 0.08, synth_fm_tone(0.05, 3600.0, 3750.0, 3600.0, wave="sine", att_s=0.005, dec_s=0.015, sus=0.4, rel_s=0.02, gain=0.26)))
        out = assemble_sequence(items, 0.2)[:n]
    elif name == "cafe_ambience":
        murmur = synth_filtered_noise(dur_s, 240.0, 1900.0, rng, gain=0.48, tilt_db_oct=-3.2, mod_hz=0.35, mod_depth=0.35)
        items = [(0.0, murmur)]
        for k in range(8):
            items.append((1.2 + k * 2.0, synth_fm_tone(0.28, 1480.0 + (k % 3) * 210.0, 1480.0, 1480.0, wave="bell", gain=0.18)))
        out = assemble_sequence(items, 0.2)[:n]
    elif name == "brown_noise":
        out = synth_filtered_noise(dur_s, 180.0, 1400.0, rng, gain=0.70, tilt_db_oct=-6.0)
    elif name == "pink_noise":
        out = synth_filtered_noise(dur_s, 220.0, 3600.0, rng, gain=0.68, tilt_db_oct=-3.0)
    elif name == "zen_singing_bowl":
        items = []
        for idx, bt in enumerate(np.arange(0.3, dur_s - 3.5, 4.2)):
            f = [396.0, 432.0, 528.0, 432.0][idx % 4]
            items.append((bt, synth_fm_tone(3.8, f, f, f, wave="singing_bowl", att_s=0.08, dec_s=0.6, sus=0.5, rel_s=1.4, gain=0.65)))
        out = assemble_sequence(items, 0.5)[:n]
    elif name == "lofi_rain_pad":
        rain = synth_filtered_noise(dur_s, 320.0, 3200.0, rng, gain=0.40, tilt_db_oct=-3.0)
        pad = 0.28 * np.sin(2.0 * np.pi * 261.63 * t) + 0.22 * np.sin(2.0 * np.pi * 329.63 * t) + 0.18 * np.sin(2.0 * np.pi * 392.00 * t)
        pad *= (0.75 + 0.25 * np.sin(2.0 * np.pi * 0.22 * t))
        out = rain + pad.astype(np.float32)
    elif name == "wind_chimes":
        breeze = synth_filtered_noise(dur_s, 240.0, 2000.0, rng, gain=0.25, tilt_db_oct=-3.5, mod_hz=0.2, mod_depth=0.5)
        items = [(0.0, breeze)]
        pent = [523.3, 587.3, 659.3, 784.0, 880.0, 1046.5]
        for k in range(22):
            bt = 0.4 + k * 0.78 + float(rng.uniform(-0.1, 0.1))
            f = pent[int(rng.integers(0, len(pent)))]
            items.append((bt, synth_fm_tone(0.85, f, f, f, wave="bell", att_s=0.01, dec_s=0.2, sus=0.4, rel_s=0.45, gain=0.36)))
        out = assemble_sequence(items, 0.3)[:n]
    else:  # space_drone
        drone = (
            0.35 * np.sin(2.0 * np.pi * 220.0 * t + 0.3 * np.sin(2.0 * np.pi * 0.18 * t))
            + 0.24 * np.sin(2.0 * np.pi * 330.0 * t)
            + 0.16 * np.sin(2.0 * np.pi * 440.0 * t * (1.0 + 0.002 * np.sin(2.0 * np.pi * 0.11 * t)))
        )
        shimmer = synth_filtered_noise(dur_s, 400.0, 1800.0, rng, gain=0.18, mod_hz=0.12, mod_depth=0.6)
        out = drone.astype(np.float32) + shimmer

    return make_seamless_loop(apply_studio_master(out, reverb_wet=0.22, reverb_rt60=0.40, hpf_hz=200.0), crossfade_s=2.0)


NOTIFY_SPECS: list[str] = [
    "chime_soft", "chime_crystal", "water_drop", "stretch_bell", "pomodoro_work_done",
    "pomodoro_break_done", "timer_finish", "battery_low", "charging_start", "wifi_connected",
    "message_pop", "achievement_unlock", "calendar_ping", "focus_start", "goodnight_lullaby",
]


def _gen_notify_cue(name: str, var_idx: int) -> np.ndarray:
    rng = _seed_for(f"notify:{name}:{var_idx}")
    mul = [1.0, 1.06, 0.94][var_idx % 3]
    seq: list[tuple[float, np.ndarray]] = []

    if name == "water_drop":
        for i in range(2):
            f = (560.0 + i * 180.0) * mul
            seq.append((i * 0.14, synth_fm_tone(0.16, f, f * 1.5, f * 2.1, curve="exp", wave="sine", gain=0.72)))
    elif name == "battery_low":
        for i, f in enumerate([659.3, 523.3, 392.0]):
            seq.append((i * 0.16, synth_fm_tone(0.18, f * mul, f * mul, f * mul * 0.92, wave="triangle", gain=0.68)))
    elif name in ("pomodoro_work_done", "achievement_unlock", "timer_finish"):
        for i, f in enumerate([523.3, 659.3, 784.0, 1046.5]):
            seq.append((i * 0.11, synth_fm_tone(0.30 if i == 3 else 0.14, f * mul, f * mul, f * mul, wave="bell", rel_s=0.16 if i == 3 else 0.05, gain=0.68)))
    elif name == "goodnight_lullaby":
        for i, f in enumerate([659.3, 523.3, 440.0, 392.0]):
            seq.append((i * 0.22, synth_fm_tone(0.36, f * mul, f * mul, f * mul, wave="bell", att_s=0.02, rel_s=0.18, gain=0.60)))
    elif name == "message_pop":
        seq.append((0.0, synth_fm_tone(0.09, 540.0 * mul, 920.0 * mul, 1280.0 * mul, curve="exp", wave="sine", gain=0.72)))
    else:
        notes = [784.0, 1174.7] if name in ("chime_crystal", "wifi_connected", "charging_start") else [659.3, 987.8]
        for i, f in enumerate(notes):
            seq.append((i * 0.13, synth_fm_tone(0.32 if i == 1 else 0.16, f * mul, f * mul, f * mul, wave="bell" if "crystal" in name or "bell" in name else "marimba", rel_s=0.18, gain=0.70)))
    if name in ("stretch_bell", "pomodoro_break_done"):
        seq.append((0.26, synth_formant_syllable(0.24, 420.0 * mul, 530.0 * mul, 560.0 * mul, "arch", "ee", "ah", rng, gain=0.55)))

    return apply_studio_master(assemble_sequence(seq, 0.18), reverb_wet=0.18, seed=var_idx)


SFX_SPECS: list[str] = [
    "camera_shutter", "magic_sparkle", "fanfare_win", "rimshot_joke",
    "level_up", "coin_flip", "dice_roll", "laser_zap",
    "boing_cartoon", "pop_bubble", "whoosh_swipe", "heartbeat_love",
    "typing_keyboard", "radar_ping", "alarm_snooze", "thunder_crack",
]


def _gen_sfx(name: str) -> np.ndarray:
    rng = _seed_for(f"sfx:{name}")
    seq: list[tuple[float, np.ndarray]] = []
    if name == "camera_shutter":
        seq.append((0.0, synth_filtered_noise(0.035, 900.0, 4800.0, rng, gain=0.80)))
        seq.append((0.055, synth_filtered_noise(0.045, 700.0, 4200.0, rng, gain=0.70)))
    elif name == "magic_sparkle":
        for i, f in enumerate([880, 1046.5, 1318.5, 1568, 1975.5, 2349.3]):
            seq.append((i * 0.065, synth_fm_tone(0.24, float(f), float(f), float(f), wave="bell", rel_s=0.14, gain=0.55)))
    elif name in ("fanfare_win", "level_up"):
        notes = [523.3, 659.3, 784.0, 1046.5] if name == "level_up" else [523.3, 523.3, 523.3, 659.3, 784.0, 1046.5]
        for i, f in enumerate(notes):
            is_last = (i == len(notes) - 1)
            seq.append((i * 0.12, synth_fm_tone(0.42 if is_last else 0.13, f, f, f, wave="soft_saw" if name == "fanfare_win" else "pluck", rel_s=0.18 if is_last else 0.04, gain=0.68)))
    elif name == "rimshot_joke":
        seq.append((0.0, synth_filtered_noise(0.08, 500.0, 3800.0, rng, gain=0.65) + synth_fm_tone(0.08, 260.0, 210.0, 180.0, wave="triangle", gain=0.65)))
        seq.append((0.15, synth_filtered_noise(0.08, 500.0, 3800.0, rng, gain=0.65) + synth_fm_tone(0.08, 280.0, 220.0, 190.0, wave="triangle", gain=0.65)))
        seq.append((0.30, synth_filtered_noise(0.45, 1600.0, 5600.0, rng, gain=0.75)))
    elif name == "coin_flip":
        seq.append((0.0, synth_fm_tone(0.18, 987.8, 987.8, 987.8, wave="bell", gain=0.68)))
        seq.append((0.09, synth_fm_tone(0.32, 1318.5, 1318.5, 1318.5, wave="bell", rel_s=0.18, gain=0.72)))
    elif name == "dice_roll":
        for i in range(6):
            seq.append((i * 0.065, synth_filtered_noise(0.03, 900.0, 3800.0, rng, gain=0.55) + synth_fm_tone(0.03, 420.0 + i * 40.0, 320.0, 260.0, wave="marimba", gain=0.5)))
    elif name == "laser_zap":
        seq.append((0.0, synth_fm_tone(0.24, 1850.0, 760.0, 240.0, curve="exp", wave="soft_saw", fm_ratio=2.0, fm_index=1.2, gain=0.75)))
    elif name == "boing_cartoon":
        seq.append((0.0, synth_fm_tone(0.42, 260.0, 620.0, 480.0, curve="arch", wave="sine", vib_hz=18.0, vib_semi=2.2, gain=0.78)))
    elif name == "pop_bubble":
        seq.append((0.0, synth_fm_tone(0.11, 440.0, 920.0, 1480.0, curve="exp", wave="sine", gain=0.78)))
    elif name == "whoosh_swipe":
        seq.append((0.0, synth_filtered_noise(0.28, 350.0, 3600.0, rng, gain=0.75, mod_hz=1.8, mod_depth=0.9)))
    elif name == "heartbeat_love":
        for bt in (0.0, 0.22, 0.65, 0.87):
            seq.append((bt, synth_fm_tone(0.12, 140.0, 95.0, 75.0, curve="exp", wave="sine", gain=0.78)))
    elif name == "typing_keyboard":
        for i in range(7):
            seq.append((i * 0.07, synth_filtered_noise(0.025, 1100.0, 4200.0, rng, gain=0.50)))
    elif name == "radar_ping":
        seq.append((0.0, synth_fm_tone(0.55, 1174.7, 1174.7, 1174.7, wave="sine", att_s=0.005, dec_s=0.15, sus=0.45, rel_s=0.30, gain=0.72)))
    elif name == "alarm_snooze":
        seq.append((0.0, synth_fm_tone(0.22, 659.3, 523.3, 440.0, curve="scurve", wave="marimba", gain=0.70)))
    else:  # thunder_crack
        seq.append((0.0, synth_filtered_noise(0.95, 180.0, 2400.0, rng, gain=0.85, tilt_db_oct=-3.8)))

    return apply_studio_master(assemble_sequence(seq, 0.16), reverb_wet=0.18)


def generate_audio_library(
    sd_out_dir: Path,
    packs: list[str] | None = None,
    force: bool = False,
    max_workers: int = 6,
) -> dict[str, Any]:
    """Synthesizes and encodes all Phase 3 voice packs & utility libraries to 24 kHz Opus .ogg."""
    selected_packs = packs if packs is not None else ["deskbot_core", "droid_sci_fi"]
    jobs: list[tuple[str, Path, str, Callable[[], np.ndarray]]] = []

    if "deskbot_core" in selected_packs:
        pack_dir = sd_out_dir / "sounds" / "packs" / "deskbot_core"
        for cue in ALL_69_CUES:
            n_vars = 6 if cue in SIX_VARIANT_CUES else 5
            for v in range(n_vars):
                dst = pack_dir / f"{cue}_{v + 1:02d}.ogg"
                jobs.append(("deskbot_core", dst, "voice", lambda c=cue, vi=v: _gen_deskbot_core_cue(c, vi)[0]))

    if "droid_sci_fi" in selected_packs:
        pack_dir = sd_out_dir / "sounds" / "packs" / "droid_sci_fi"
        for cue in DROID_CORE_CUES:
            for v in range(5):
                dst = pack_dir / f"{cue}_{v + 1:02d}.ogg"
                jobs.append(("droid_sci_fi", dst, "sfx", lambda c=cue, vi=v: _gen_droid_scifi_cue(c, vi)[0]))

    # Alarms (12)
    alarm_names = [
        "sunrise_harp", "morning_birds", "soft_marimba", "gentle_piano",
        "chiptune_hero", "happy_robot_wakeup", "funky_synth", "arcade_morning",
        "rooster_robot", "deskbot_nudge", "crystal_bells", "classic_warm_chime",
    ]
    for aname in alarm_names:
        dst = sd_out_dir / "sounds" / "alarms" / f"{aname}.ogg"
        jobs.append(("alarms", dst, "alarm", lambda n=aname: _gen_alarm_track(n)))

    # Relax / Ambient (12)
    relax_names = [
        "rain_window", "heavy_thunder_rain", "ocean_waves", "cozy_fireplace",
        "forest_night_crickets", "cafe_ambience", "brown_noise", "pink_noise",
        "zen_singing_bowl", "lofi_rain_pad", "wind_chimes", "space_drone",
    ]
    for rname in relax_names:
        dst = sd_out_dir / "sounds" / "relax" / f"{rname}.ogg"
        jobs.append(("relax", dst, "relax", lambda n=rname: _gen_relax_track(n)))

    # Notifications (15 x 3 = 45)
    for nname in NOTIFY_SPECS:
        for v in range(3):
            dst = sd_out_dir / "sounds" / "notify" / f"{nname}_{v + 1:02d}.ogg"
            jobs.append(("notify", dst, "notify", lambda n=nname, vi=v: _gen_notify_cue(n, vi)))

    # Standalone SFX (16)
    for sname in SFX_SPECS:
        dst = sd_out_dir / "sounds" / "sfx" / f"{sname}.ogg"
        jobs.append(("sfx", dst, "sfx", lambda n=sname: _gen_sfx(n)))

    counts: dict[str, int] = {}
    with tempfile.TemporaryDirectory(prefix="deskbot_synth_wav_") as tmp_dir_str:
        tmp_dir = Path(tmp_dir_str)

        def _run_job(idx: int, group: str, dst: Path, profile: str, fn: Callable[[], np.ndarray]) -> tuple[str, dict[str, Any]]:
            if not force and dst.is_file() and dst.stat().st_size > 0:
                return group, {"path": str(dst), "skipped": True}
            pcm = fn()
            wav_path = tmp_dir / f"job_{idx:04d}.wav"
            _write_wav(wav_path, pcm)
            info = transcode_to_opus(wav_path, dst, profile=profile, force=True)
            wav_path.unlink(missing_ok=True)
            return group, info

        with ThreadPoolExecutor(max_workers=max(1, max_workers)) as pool:
            futs = [pool.submit(_run_job, i, g, d, p, fn) for i, (g, d, p, fn) in enumerate(jobs)]
            for fut in as_completed(futs):
                grp, _res = fut.result()
                counts[grp] = counts.get(grp, 0) + 1

    return {
        "total_files": sum(counts.values()),
        "breakdown": counts,
        "packs": selected_packs,
    }
