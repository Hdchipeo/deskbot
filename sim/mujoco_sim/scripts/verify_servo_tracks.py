#!/usr/bin/env python3
"""Replay actual C++ planner traces through the existing MG90S MuJoCo model."""
import argparse,csv,json,math
from pathlib import Path
import mujoco
import numpy as np
ROOT=Path(__file__).resolve().parents[3]
p=argparse.ArgumentParser();p.add_argument('trace',type=Path);p.add_argument('--out',type=Path,required=True);args=p.parse_args()
model=mujoco.MjModel.from_xml_path(str(ROOT/'sim/mujoco_sim/assets/deskbot2.xml'))
joints=[mujoco.mj_name2id(model,mujoco.mjtObj.mjOBJ_JOINT,n) for n in ['pan_joint','tilt_joint']]
indices=[model.jnt_qposadr[j] for j in joints]
groups={}
for row in csv.DictReader(args.trace.open()):groups.setdefault(row['scene'],[]).append(row)
assert len(groups)==50
results=[]
for scene,rows in groups.items():
    data=mujoco.MjData(model);maximum=np.zeros(2);settled=np.zeros(2)
    for row in rows:
        target=np.radians([float(row['pan']),float(row['tilt'])]);data.ctrl[:2]=target
        for _ in range(round(.020/model.opt.timestep)):mujoco.mj_step(model,data)
        actual=data.qpos[indices];error=np.abs(np.degrees(actual-target));maximum=np.maximum(maximum,error)
        if abs(float(row['pan_velocity']))<1 and abs(float(row['tilt_velocity']))<1:settled=np.maximum(settled,error)
        assert np.isfinite(data.qpos).all() and np.isfinite(data.qvel).all(),scene
    ok=bool((maximum<=2).all())
    result={'scene':scene,'max_error_deg':maximum.tolist(),'settled_error_deg':settled.tolist(),'pass':ok};results.append(result)
    print(('PASS' if ok else 'FAIL'),scene,'max error',maximum.round(3).tolist(),flush=True)
report={'model':'existing deskbot2.xml; no gains/inertia retuned','source':'actual shared C++ MotionEngine/ScenarioEngine traces','scene_count':len(results),'tolerance_deg':2,'physical_robot_tested':False,'pass':all(r['pass'] for r in results),'scenes':results}
args.out.write_text(json.dumps(report,indent=2)+'\n')
raise SystemExit(0 if report['pass'] else 1)
