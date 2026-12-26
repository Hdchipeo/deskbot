"""Replay deskbot_music_test CSV. Each command starts at its PCM timestamp."""
import argparse
from pathlib import Path

import mujoco
import numpy as np

parser = argparse.ArgumentParser()
parser.add_argument("trace", type=Path)
args = parser.parse_args()
model = mujoco.MjModel.from_xml_path(str(Path(__file__).resolve().parents[1] / "assets/deskbot2.xml"))
steps = round(0.020 / model.opt.timestep)
assert abs(steps * model.opt.timestep - 0.020) < 1e-7
rows = np.loadtxt(args.trace, delimiter=",", skiprows=1)
assert set(rows[:, 0]) == {72, 96, 120, 140, 160}
errors = []
for bpm in np.unique(rows[:, 0]):
    data = mujoco.MjData(model)
    times, angles = [], []
    for _, time_ms, pan, tilt in rows[rows[:, 0] == bpm]:
        assert time_ms == len(times) * 20 / steps + 20
        data.ctrl[:2] = np.radians([pan, tilt])
        for step in range(steps):
            mujoco.mj_step(model, data)
            times.append(time_ms + 20 * (step + 1) / steps)
            angles.append(np.degrees(data.joint("tilt_joint").qpos[0]))
    times, angles = np.asarray(times), np.asarray(angles)
    assert times[-1] >= 36000 and np.isfinite(angles).all()
    period = 60000 / bpm
    offsets, amplitudes = [], []
    for beat in np.arange(0, 35000, period):
        if beat < 8000:
            continue
        start, end = np.searchsorted(times, [beat - period / 2, beat + period / 2])
        segment = angles[start:end]
        offsets.append(times[start + np.argmin(segment)] - beat)
        amplitudes.append(np.ptp(segment) / 2)
    errors.extend(np.abs(offsets))
    print(f"{bpm:.0f} BPM n={len(offsets)} median_signed={np.median(offsets):.1f} ms "
          f"p95_abs={np.percentile(np.abs(offsets), 95):.1f} ms "
          f"max_abs={max(np.abs(offsets)):.1f} ms amplitude={np.median(amplitudes):.2f} deg")
    assert min(amplitudes) > 0.25
print(f"{len(errors)} beats, median_abs={np.median(errors):.1f} ms, p95_abs={np.percentile(errors,95):.1f} ms")
if max(errors) > 60 or np.percentile(errors, 95) > 40:
    raise SystemExit("Outside beat timing tolerance")
