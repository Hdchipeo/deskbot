"""Vectorized NumPy procedural multi-genre loopable music library generator for Deskbot-2."""

from __future__ import annotations

import math
import os
import tempfile
import wave
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from .audio_pipeline import probe_audio, transcode_to_opus

SAMPLE_RATE = 24000


@dataclass(frozen=True)
class MusicTrackSpec:
    genre: str
    filename: str
    bpm: int
    root_midi: int
    scale: tuple[int, ...]
    chords: tuple[tuple[int, ...], ...]
    melody: tuple[int, ...]
    seed: int


MUSIC_TRACKS: tuple[MusicTrackSpec, ...] = (
    # ---- lofi (5) ----
    MusicTrackSpec("lofi", "rain_coffee_82bpm", 82, 60, (0, 2, 3, 5, 7, 10),
                   ((0, 3, 7, 10), (5, 8, 12, 15), (7, 10, 14, 17), (3, 7, 10, 14)),
                   (0, 2, 4, 2, 5, 4, 2, 0), 101),
    MusicTrackSpec("lofi", "midnight_study_78bpm", 78, 57, (0, 2, 3, 5, 7, 10),
                   ((0, 3, 7, 10), (3, 7, 10, 14), (5, 8, 12, 15), (2, 5, 9, 12)),
                   (4, 3, 2, 0, 2, 4, 5, 3), 102),
    MusicTrackSpec("lofi", "sakura_breeze_86bpm", 86, 62, (0, 2, 4, 7, 9, 12),
                   ((0, 4, 7, 11), (9, 12, 16, 19), (5, 9, 12, 16), (7, 11, 14, 17)),
                   (0, 2, 3, 4, 3, 2, 1, 0), 103),
    MusicTrackSpec("lofi", "warm_vinyl_84bpm", 84, 65, (0, 2, 4, 5, 7, 9),
                   ((0, 4, 7, 11), (7, 11, 14, 17), (9, 12, 16, 19), (5, 9, 12, 16)),
                   (2, 4, 5, 4, 2, 1, 2, 0), 104),
    MusicTrackSpec("lofi", "lazy_sunday_80bpm", 80, 60, (0, 2, 4, 7, 9, 11),
                   ((0, 4, 7, 11), (5, 9, 12, 16), (2, 5, 9, 12), (7, 11, 14, 17)),
                   (3, 2, 0, 1, 2, 4, 3, 1), 105),
    # ---- chiptune (4) ----
    MusicTrackSpec("chiptune", "pixel_adventure_128bpm", 128, 60, (0, 2, 4, 5, 7, 9, 11),
                   ((0, 4, 7), (7, 11, 14), (9, 12, 16), (5, 9, 12)),
                   (0, 2, 4, 7, 5, 4, 2, 4), 201),
    MusicTrackSpec("chiptune", "arcade_boss_136bpm", 136, 57, (0, 2, 3, 5, 7, 8, 11),
                   ((0, 3, 7), (5, 8, 12), (7, 11, 14), (0, 3, 7)),
                   (0, 4, 3, 6, 4, 2, 1, 0), 202),
    MusicTrackSpec("chiptune", "retro_quest_120bpm", 120, 62, (0, 2, 4, 7, 9, 12),
                   ((0, 4, 7), (5, 9, 12), (7, 11, 14), (0, 4, 7)),
                   (0, 1, 2, 4, 5, 4, 2, 1), 203),
    MusicTrackSpec("chiptune", "coin_dash_132bpm", 132, 64, (0, 2, 4, 5, 7, 9, 11),
                   ((0, 4, 7), (9, 12, 16), (5, 9, 12), (7, 11, 14)),
                   (4, 2, 4, 6, 5, 4, 2, 0), 204),
    # ---- synthwave (4) ----
    MusicTrackSpec("synthwave", "neon_highway_112bpm", 112, 57, (0, 2, 3, 5, 7, 8, 10),
                   ((0, 3, 7), (8, 12, 15), (3, 7, 10), (10, 14, 17)),
                   (0, 2, 3, 4, 3, 2, 0, 4), 301),
    MusicTrackSpec("synthwave", "cyber_pulse_118bpm", 118, 55, (0, 2, 3, 5, 7, 10),
                   ((0, 3, 7), (5, 8, 12), (10, 14, 17), (7, 10, 14)),
                   (0, 3, 4, 5, 4, 2, 3, 1), 302),
    MusicTrackSpec("synthwave", "sunset_drive_106bpm", 106, 60, (0, 2, 4, 7, 9, 11),
                   ((0, 4, 7), (9, 12, 16), (5, 9, 12), (7, 11, 14)),
                   (2, 4, 5, 4, 2, 0, 1, 2), 303),
    MusicTrackSpec("synthwave", "starlight_grid_115bpm", 115, 59, (0, 2, 3, 5, 7, 8, 10),
                   ((0, 3, 7), (7, 10, 14), (8, 12, 15), (5, 8, 12)),
                   (4, 3, 2, 0, 2, 3, 4, 6), 304),
    # ---- ambient (4) ----
    MusicTrackSpec("ambient", "aurora_drift_68bpm", 68, 60, (0, 2, 4, 7, 9, 12),
                   ((0, 4, 7, 11), (7, 11, 14, 19), (5, 9, 12, 16), (0, 4, 7, 14)),
                   (0, 2, 4, 5, 4, 2, 1, 0), 401),
    MusicTrackSpec("ambient", "deep_space_float_64bpm", 64, 57, (0, 2, 3, 7, 9, 12),
                   ((0, 7, 12, 15), (3, 7, 10, 14), (5, 12, 15, 19), (0, 7, 10, 14)),
                   (0, 3, 4, 5, 3, 2, 0, 1), 402),
    MusicTrackSpec("ambient", "zen_garden_72bpm", 72, 62, (0, 2, 4, 7, 9, 12),
                   ((0, 7, 12), (5, 9, 16), (2, 7, 14), (0, 7, 12)),
                   (2, 4, 5, 4, 2, 1, 2, 0), 403),
    MusicTrackSpec("ambient", "ocean_horizon_70bpm", 70, 64, (0, 2, 4, 7, 9, 11),
                   ((0, 4, 7, 11), (5, 9, 12, 16), (7, 11, 14, 17), (0, 4, 7, 11)),
                   (0, 1, 3, 4, 3, 2, 1, 0), 404),
    # ---- acoustic (4) ----
    MusicTrackSpec("acoustic", "morning_guitar_96bpm", 96, 60, (0, 2, 4, 5, 7, 9, 11),
                   ((0, 4, 7, 12), (7, 11, 14, 19), (9, 12, 16, 19), (5, 9, 12, 17)),
                   (0, 2, 4, 2, 5, 4, 2, 0), 501),
    MusicTrackSpec("acoustic", "cozy_ukulele_104bpm", 104, 65, (0, 2, 4, 7, 9, 12),
                   ((0, 4, 7, 12), (7, 11, 14, 19), (9, 12, 16, 19), (5, 9, 12, 17)),
                   (2, 3, 4, 5, 4, 2, 1, 0), 502),
    MusicTrackSpec("acoustic", "campfire_folk_92bpm", 92, 55, (0, 2, 4, 7, 9, 12),
                   ((0, 4, 7, 12), (5, 9, 12, 17), (7, 11, 14, 19), (0, 4, 7, 12)),
                   (0, 1, 2, 4, 2, 1, 0, 2), 503),
    MusicTrackSpec("acoustic", "sunny_walk_108bpm", 108, 62, (0, 2, 4, 5, 7, 9, 11),
                   ((0, 4, 7, 12), (9, 12, 16, 19), (5, 9, 12, 17), (7, 11, 14, 19)),
                   (4, 2, 0, 2, 4, 6, 4, 2), 504),
    # ---- holiday (3) ----
    MusicTrackSpec("holiday", "tet_spring_joy_116bpm", 116, 62, (0, 2, 4, 7, 9, 12),
                   ((0, 4, 7), (5, 9, 12), (7, 11, 14), (0, 4, 7)),
                   (0, 2, 4, 5, 4, 2, 4, 0), 601),
    MusicTrackSpec("holiday", "winter_bells_110bpm", 110, 64, (0, 2, 4, 5, 7, 9, 11),
                   ((0, 4, 7), (5, 9, 12), (7, 11, 14), (0, 4, 7)),
                   (2, 2, 2, 4, 0, 1, 2, 0), 602),
    MusicTrackSpec("holiday", "birthday_groove_120bpm", 120, 60, (0, 2, 4, 5, 7, 9, 11),
                   ((0, 4, 7), (7, 11, 14), (5, 9, 12), (0, 4, 7)),
                   (0, 0, 1, 0, 3, 2, 4, 0), 603),
)


def _midi_hz(midi: float) -> float:
    return 440.0 * (2.0 ** ((midi - 69.0) / 12.0))


def _synthesize_track(spec: MusicTrackSpec) -> np.ndarray:
    sr = SAMPLE_RATE
    beat_s = 60.0 / float(spec.bpm)
    bar_s = 4.0 * beat_s
    # Choose 4 or 8 bars so track lands cleanly in 14..24s range
    n_bars = 8 if bar_s * 8.0 <= 24.0 else 4
    total_s = bar_s * float(n_bars)
    n_samples = int(round(total_s * sr))
    t = np.arange(n_samples, dtype=np.float32) / float(sr)
    rng = np.random.default_rng(spec.seed)
    mix = np.zeros(n_samples, dtype=np.float32)

    bar_samples = int(round(bar_s * sr))
    beat_samples = int(round(beat_s * sr))
    total_beats = n_bars * 4

    # 1. Chord & Bass Layer across bars
    for bi in range(n_bars):
        s0 = bi * bar_samples
        s1 = min(n_samples, (bi + 1) * bar_samples)
        if s1 <= s0:
            continue
        tb = np.arange(s1 - s0, dtype=np.float32) / float(sr)
        chord = spec.chords[bi % len(spec.chords)]
        chord_sig = np.zeros_like(tb)

        if spec.genre in ("lofi", "ambient"):
            env = np.minimum(1.0, tb / 0.04) * np.exp(-tb * (0.45 if spec.genre == "lofi" else 0.18))
            for iv in chord:
                f = _midi_hz(spec.root_midi + iv)
                chord_sig += 0.30 * np.sin(2.0 * np.pi * f * tb) + 0.06 * np.sin(4.0 * np.pi * f * tb)
            mix[s0:s1] += 0.28 * chord_sig * env
        elif spec.genre == "synthwave":
            pump = 0.55 + 0.45 * np.clip(((tb / beat_s) % 1.0) * 1.4, 0.0, 1.0)
            for iv in chord:
                f = _midi_hz(spec.root_midi + iv)
                ph1 = (tb * f) % 1.0
                ph2 = (tb * f * 1.005) % 1.0
                saw = (2.0 * ph1 - 1.0) + (2.0 * ph2 - 1.0)
                chord_sig += 0.14 * saw
            mix[s0:s1] += 0.25 * chord_sig * pump
        elif spec.genre == "chiptune":
            arp_step = max(1, int(round(beat_samples / 4.0)))
            for ai in range(0, s1 - s0, arp_step):
                a1 = min(s1 - s0, ai + arp_step)
                iv = chord[(ai // arp_step) % len(chord)]
                f = _midi_hz(spec.root_midi + iv)
                ta = tb[ai:a1] - tb[ai]
                pulse = np.where(((ta * f) % 1.0) < 0.25, 1.0, -1.0)
                env = np.exp(-ta * 6.0)
                mix[s0 + ai : s0 + a1] += 0.18 * pulse * env
        else:  # acoustic / holiday
            strum_step = max(1, beat_samples)
            for si_b in range(0, s1 - s0, strum_step):
                a1 = min(s1 - s0, si_b + strum_step)
                ts = tb[si_b:a1] - tb[si_b]
                env = np.minimum(1.0, ts / 0.008) * np.exp(-ts * 4.5)
                str_sig = np.zeros_like(ts)
                for iv in chord:
                    f = _midi_hz(spec.root_midi + iv)
                    str_sig += 0.35 * np.sin(2.0 * np.pi * f * ts) + 0.12 * np.sin(4.0 * np.pi * f * ts)
                mix[s0 + si_b : s0 + a1] += 0.24 * str_sig * env

        # Sub / Bass note at root (beats 0 and 2)
        f_bass = _midi_hz(spec.root_midi - 12 + chord[0])
        if spec.genre in ("synthwave", "chiptune"):
            step = max(1, beat_samples // 2)
            for b8 in range(0, s1 - s0, step):
                a1 = min(s1 - s0, b8 + step)
                t8 = tb[b8:a1] - tb[b8]
                env_b = np.exp(-t8 * 7.5)
                tri = 2.0 * np.abs(2.0 * ((t8 * f_bass) % 1.0) - 1.0) - 1.0
                mix[s0 + b8 : s0 + a1] += 0.24 * tri * env_b
        else:
            env_b = np.minimum(1.0, tb / 0.015) * np.exp(-tb * 1.4)
            mix[s0:s1] += 0.24 * np.sin(2.0 * np.pi * f_bass * tb) * env_b

    # 2. Melody Lead Layer (half-beat resolution across 8 bars)
    step_s = beat_s * (1.0 if spec.genre == "ambient" else 0.5)
    n_steps = int(round(total_s / step_s))
    step_n = max(1, int(round(step_s * sr)))
    for mi in range(n_steps):
        s0 = mi * step_n
        s1 = min(n_samples, s0 + step_n)
        if s1 <= s0:
            break
        deg = spec.melody[mi % len(spec.melody)]
        semi = spec.scale[deg % len(spec.scale)] + 12 * (deg // len(spec.scale))
        f_mel = _midi_hz(spec.root_midi + 12 + semi)
        tm = np.arange(s1 - s0, dtype=np.float32) / float(sr)
        if spec.genre == "chiptune":
            wave_m = np.where(((tm * f_mel) % 1.0) < 0.25, 1.0, -1.0)
            env_m = np.minimum(1.0, tm / 0.005) * np.exp(-tm * 5.0)
            mix[s0:s1] += 0.22 * wave_m * env_m
        elif spec.genre == "ambient":
            if (mi % 2) == 0:
                env_m = np.minimum(1.0, tm / 0.03) * np.exp(-tm * 2.2)
                mix[s0:s1] += 0.18 * (np.sin(2.0 * np.pi * f_mel * tm) + 0.25 * np.sin(6.0 * np.pi * f_mel * tm)) * env_m
        elif spec.genre == "synthwave":
            env_m = np.minimum(1.0, tm / 0.015) * np.exp(-tm * 3.0)
            ph = (tm * f_mel) % 1.0
            mix[s0:s1] += 0.20 * (2.0 * ph - 1.0) * env_m
        else:
            env_m = np.minimum(1.0, tm / 0.010) * np.exp(-tm * 3.8)
            mix[s0:s1] += 0.22 * (np.sin(2.0 * np.pi * f_mel * tm) + 0.15 * np.sin(4.0 * np.pi * f_mel * tm)) * env_m

    # 3. Percussion / Vinyl / Ocean Texture Layer
    if spec.genre in ("lofi", "chiptune", "synthwave", "holiday", "acoustic"):
        drum_step = max(1, beat_samples // 2)
        for di, d0 in enumerate(range(0, n_samples, drum_step)):
            d1 = min(n_samples, d0 + min(int(0.18 * sr), n_samples - d0))
            td = np.arange(d1 - d0, dtype=np.float32) / float(sr)
            sub_beat = di % 8
            if sub_beat in (0, 3 if spec.genre == "lofi" else 4) and spec.genre != "ambient":
                # Kick
                fk = 130.0 * np.exp(-td * 28.0) + 46.0
                phk = 2.0 * np.pi * np.cumsum(fk) / float(sr)
                mix[d0:d1] += (0.28 if spec.genre == "synthwave" else 0.22) * np.sin(phk) * np.exp(-td * 16.0)
            elif sub_beat in (2, 6):
                # Snare / Clap noise burst
                ns = rng.normal(0.0, 1.0, size=d1 - d0).astype(np.float32)
                mix[d0:d1] += 0.12 * ns * np.exp(-td * 26.0)
            else:
                # Closed hi-hat / shaker tick
                ns = rng.normal(0.0, 1.0, size=d1 - d0).astype(np.float32)
                mix[d0:d1] += 0.05 * ns * np.exp(-td * 55.0)
        if spec.genre == "lofi":
            # Gentle vinyl dust texture
            crackle = rng.normal(0.0, 0.008, size=n_samples).astype(np.float32)
            mix += crackle
    else:
        # Ambient soft ocean/air swell aligned smoothly to total duration
        swell = 0.5 + 0.5 * np.sin(2.0 * np.pi * t / (bar_s * 2.0))
        air = rng.normal(0.0, 0.015, size=n_samples).astype(np.float32)
        mix += air * swell.astype(np.float32)

    # 15 ms seamless loop tail crossfade (wrap end tail into start so looping never clicks)
    xfade_n = min(int(0.015 * sr), n_samples // 16)
    if xfade_n > 8:
        ramp = np.linspace(0.0, 1.0, xfade_n, dtype=np.float32)
        end_slice = mix[-xfade_n:].copy()
        mix[:xfade_n] = mix[:xfade_n] * ramp + end_slice * (1.0 - ramp)

    peak = float(np.max(np.abs(mix))) if n_samples > 0 else 1.0
    if peak > 1e-6:
        mix = mix * (0.84 / peak)
    return np.clip(mix * 32767.0, -32767.0, 32767.0).astype(np.int16)


def _write_wav(path: Path, pcm: np.ndarray, sr: int = SAMPLE_RATE) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(pcm.tobytes())


def generate_music_library(
    out_dir: Path,
    genres: list[str] | None = None,
    force: bool = False,
    max_workers: int = 6,
) -> dict[str, Any]:
    """Generates 24 loopable multi-genre .ogg Opus tracks into <out_dir>/music/<genre>/."""
    selected = set(genres or ["all"])
    all_flag = "all" in selected or not selected
    targets = [t for t in MUSIC_TRACKS if all_flag or t.genre in selected]

    created = 0
    skipped = 0
    per_genre: dict[str, int] = {}

    with tempfile.TemporaryDirectory(prefix="deskbot_music_gen_") as tmp_dir_str:
        tmp_dir = Path(tmp_dir_str)

        def _build_one(spec: MusicTrackSpec) -> tuple[str, bool]:
            dst = out_dir / "music" / spec.genre / f"{spec.filename}.ogg"
            if not force and dst.is_file() and dst.stat().st_size > 1024:
                try:
                    info = probe_audio(dst)
                    if info["codec"] == "opus" and info["channels"] == 1 and info["duration_s"] > 5.0:
                        return spec.genre, True
                except Exception:
                    pass
            pcm = _synthesize_track(spec)
            wav_path = tmp_dir / f"{spec.genre}_{spec.filename}.wav"
            _write_wav(wav_path, pcm)
            transcode_to_opus(wav_path, dst, profile="music", force=True)
            return spec.genre, False

        with ThreadPoolExecutor(max_workers=max_workers) as pool:
            futs = [pool.submit(_build_one, sp) for sp in targets]
            for fut in as_completed(futs):
                genre, was_skipped = fut.result()
                per_genre[genre] = per_genre.get(genre, 0) + 1
                if was_skipped:
                    skipped += 1
                else:
                    created += 1

    return {
        "total_tracks": created + skipped,
        "created": created,
        "skipped": skipped,
        "breakdown": dict(sorted(per_genre.items())),
    }
