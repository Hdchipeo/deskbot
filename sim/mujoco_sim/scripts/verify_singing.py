"""Replay the native 50 Hz servo trace and measure dips against vocal attacks."""
import json
import sys
from pathlib import Path
import mujoco
import numpy as np

root = Path(sys.argv[1])
model = mujoco.MjModel.from_xml_path(str(Path(__file__).resolve().parents[1]/'assets/deskbot2.xml'))
steps = round(.020/model.opt.timestep)
report = {}
for song in json.loads((root/'manifest.json').read_text()):
    name = song['name']
    data = mujoco.MjData(model)
    times, angles = [], []
    for row in (root/(name+'.log')).read_text().splitlines():
        if not row.startswith('SING_SERVO,'):
            continue
        _, ms, pan, tilt, vx, vy = row.split(',')
        assert int(ms) == 20*(1+len(times)//steps)
        data.ctrl[:2] = np.radians([float(pan),float(tilt)])
        for i in range(steps):
            mujoco.mj_step(model,data)
            times.append(float(ms)+(i+1)*model.opt.timestep*1000)
            angles.append(np.degrees(data.joint('tilt_joint').qpos[0]))
    t, a = np.array(times), np.array(angles)
    assert np.isfinite(a).all() and t[-1]>=song['scene_ms']
    errors, spans = [], []
    beats = song['accent_ms']
    for j, hit in enumerate(beats):
        lo, hi = np.searchsorted(t,[hit-160,hit+160])
        bottom = lo + np.argmin(a[lo:hi])
        left = np.searchsorted(t,max(hit-450,beats[j-1] if j else 0))
        right = np.searchsorted(t,min(hit+450,beats[j+1] if j+1<len(beats) else t[-1]))
        span = min(a[left:bottom].max(),a[bottom:right].max())-a[bottom]
        spans.append(float(span))
        errors.append(float(t[bottom]-hit))
    good = sum(abs(e)<=60 and s>=.5 for e,s in zip(errors,spans))
    print(name,good,len(beats), 'median ms/deg',np.median(errors),round(np.median(spans),2),'outliers',[(b,e,round(s,1)) for b,e,s in zip(beats,errors,spans) if abs(e)>60 or s<.5][:5])
    report[name]=dict(hits=good,total=len(beats),median_swing_deg=float(np.median(spans)),p95_ms=float(np.percentile(np.abs(errors),95)),offsets_ms=errors,swings_deg=spans)
(root/'sync.json').write_text(json.dumps(report,indent=2))
