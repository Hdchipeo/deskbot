#!/usr/bin/env python3
"""Deskbot-2 3D MuJoCo Simulator — Real CAD Assembly (DeskBot-2.iges) + Phase 3 C++ MotionEngine.

Modes:
  1. Live Coupled (default): Listens on UDP 127.0.0.1:19876 for live Pan/Tilt + Emotion packets
     streamed at 50 Hz from sim/macos_deskbot_sim/build/deskbot_sim. Automatically falls back to
     standalone C++ choreography showcase if no UDP stream is active.
  2. Standalone Demo (--demo): Cycles through Deskbot-2 emotion & gesture choreographies using the
     exact C++ libdeskbot_motion_c.dylib engine.
  3. Headless Physics Verification (--verify): Validates MJCF model, MG90S position tracking under
     real dynamics, zero NaN stability, and renders an offscreen preview image.
"""

import argparse
import ctypes
import json
import math
import os
import socket
import sys
import time

import mujoco
import numpy as np

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
MJCF_PATH = os.path.join(SCRIPT_DIR, "assets", "deskbot2.xml")
MOTION_DYLIB_PATH = os.path.abspath(
    os.path.join(SCRIPT_DIR, "../macos_deskbot_sim/build/libdeskbot_motion_c.dylib")
)

EMOTION_COLORS_RGBA = {
    "neutral":     (0.21, 0.86, 1.00, 0.95),
    "happy":       (0.30, 0.95, 1.00, 0.95),
    "laughing":    (0.38, 0.97, 0.85, 0.95),
    "funny":       (0.49, 1.00, 0.62, 0.95),
    "sad":         (0.31, 0.55, 1.00, 0.95),
    "angry":       (1.00, 0.31, 0.37, 0.95),
    "crying":      (0.36, 0.66, 1.00, 0.95),
    "loving":      (1.00, 0.42, 0.71, 0.95),
    "embarrassed": (1.00, 0.59, 0.75, 0.95),
    "surprised":   (0.49, 0.96, 1.00, 0.95),
    "shocked":     (1.00, 0.95, 0.46, 0.95),
    "thinking":    (0.29, 0.83, 1.00, 0.95),
    "winking":     (0.30, 0.95, 1.00, 0.95),
    "cool":        (0.17, 0.91, 0.76, 0.95),
    "relaxed":     (0.36, 0.90, 0.90, 0.95),
    "delicious":   (1.00, 0.72, 0.30, 0.95),
    "kissy":       (1.00, 0.48, 0.78, 0.95),
    "confident":   (0.24, 0.91, 0.71, 0.95),
    "sleepy":      (0.23, 0.47, 0.72, 0.80),
    "silly":       (0.62, 0.48, 1.00, 0.95),
    "confused":    (0.34, 0.78, 1.00, 0.95),
}


class DeskbotMotionStateC(ctypes.Structure):
    _fields_ = [
        ("pan_deg", ctypes.c_float),
        ("tilt_deg", ctypes.c_float),
        ("pan_target_deg", ctypes.c_float),
        ("tilt_target_deg", ctypes.c_float),
        ("pan_vel_dps", ctypes.c_float),
        ("tilt_vel_dps", ctypes.c_float),
        ("pan_pulse_us", ctypes.c_uint16),
        ("tilt_pulse_us", ctypes.c_uint16),
        ("pan_attached", ctypes.c_uint8),
        ("tilt_attached", ctypes.c_uint8),
        ("est_current_ma", ctypes.c_float),
    ]


class NativeMotionBridge:
    """Thin ctypes wrapper around components/deskbot_motion C++ engine."""

    def __init__(self, dylib_path: str = MOTION_DYLIB_PATH):
        if not os.path.exists(dylib_path):
            raise FileNotFoundError(
                f"Missing {dylib_path}. Build sim/macos_deskbot_sim first."
            )
        self.lib = ctypes.CDLL(dylib_path)
        self.lib.deskbot_motion_create.restype = ctypes.c_void_p
        self.lib.deskbot_motion_destroy.argtypes = [ctypes.c_void_p]
        self.lib.deskbot_motion_play_emotion.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        self.lib.deskbot_motion_play_gesture.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        self.lib.deskbot_motion_set_target.argtypes = [
            ctypes.c_void_p, ctypes.c_float, ctypes.c_float, ctypes.c_float
        ]
        self.lib.deskbot_motion_tick.argtypes = [
            ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(DeskbotMotionStateC)
        ]
        self.handle = self.lib.deskbot_motion_create()
        self.state = DeskbotMotionStateC()

    def close(self):
        if getattr(self, "handle", None):
            self.lib.deskbot_motion_destroy(self.handle)
            self.handle = None

    def play_emotion(self, name: str):
        self.lib.deskbot_motion_play_emotion(self.handle, name.encode("utf-8"))

    def play_gesture(self, gesture_id: int):
        self.lib.deskbot_motion_play_gesture(self.handle, gesture_id)

    def tick(self, dt_ms: int) -> DeskbotMotionStateC:
        self.lib.deskbot_motion_tick(self.handle, dt_ms, ctypes.byref(self.state))
        return self.state


class UdpPoseReceiver:
    def __init__(self, host: str = "127.0.0.1", port: int = 19876):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind((host, port))
        self.sock.setblocking(False)
        self.last_rx_time = 0.0
        self.last_pkt = None

    def poll(self):
        while True:
            try:
                raw, _ = self.sock.recvfrom(1024)
                self.last_pkt = json.loads(raw.decode("utf-8"))
                self.last_rx_time = time.monotonic()
            except BlockingIOError:
                break
            except Exception:
                break
        return self.last_pkt, (time.monotonic() - self.last_rx_time)

    def close(self):
        self.sock.close()


def apply_eye_color(model: mujoco.MjModel, emotion: str):
    rgba = EMOTION_COLORS_RGBA.get(emotion, EMOTION_COLORS_RGBA["neutral"])
    mat_id = mujoco.mj_name2id(model, mujoco.mjtObj.mjOBJ_MATERIAL, "amoled_glow_mat")
    if mat_id >= 0:
        model.mat_rgba[mat_id] = rgba


def run_verify(render_preview: bool = True) -> int:
    print(f"[VERIFY] Loading MuJoCo MJCF: {MJCF_PATH}")
    model = mujoco.MjModel.from_xml_path(MJCF_PATH)
    data = mujoco.MjData(model)
    motion = NativeMotionBridge()

    pan_id = mujoco.mj_name2id(model, mujoco.mjtObj.mjOBJ_JOINT, "pan_joint")
    tilt_id = mujoco.mj_name2id(model, mujoco.mjtObj.mjOBJ_JOINT, "tilt_joint")
    assert pan_id >= 0 and tilt_id >= 0, "Missing pan_joint or tilt_joint"

    # Test 1: Command (pan=+35 deg, tilt=+18 deg) via C++ MotionEngine and step real physics
    motion.lib.deskbot_motion_set_target(motion.handle, 35.0, 18.0, 300.0)
    steps_per_tick = int(round(0.020 / model.opt.timestep))  # 10 physics steps per 20ms servo frame

    for _ in range(75):  # 1.5 seconds simulated
        st = motion.tick(20)
        data.ctrl[0] = math.radians(st.pan_deg)
        data.ctrl[1] = math.radians(st.tilt_deg)
        for _ in range(steps_per_tick):
            mujoco.mj_step(model, data)

    actual_pan_deg = math.degrees(data.qpos[model.jnt_qposadr[pan_id]])
    actual_tilt_deg = math.degrees(data.qpos[model.jnt_qposadr[tilt_id]])
    pan_err = abs(actual_pan_deg - 35.0)
    tilt_err = abs(actual_tilt_deg - 18.0)

    if np.isnan(data.qpos).any() or np.isnan(data.qvel).any():
        print("[FAIL] NaN detected in MuJoCo state!", file=sys.stderr)
        motion.close()
        return 1

    if pan_err > 2.0 or tilt_err > 2.0:
        print(f"[FAIL] Joint tracking error too high: pan={actual_pan_deg:.2f} (err {pan_err:.2f}), "
              f"tilt={actual_tilt_deg:.2f} (err {tilt_err:.2f})", file=sys.stderr)
        motion.close()
        return 2

    print(f"[PASS] MuJoCo MG90S dynamics tracking: Pan={actual_pan_deg:+.2f} deg (err {pan_err:.2f}), "
          f"Tilt={actual_tilt_deg:+.2f} deg (err {tilt_err:.2f})")

    # Test 2: Run expressive emotion choreography sequence and render preview PNG
    motion.play_emotion("happy")
    apply_eye_color(model, "happy")
    for _ in range(30):
        st = motion.tick(20)
        data.ctrl[0] = math.radians(st.pan_deg)
        data.ctrl[1] = math.radians(st.tilt_deg)
        for _ in range(steps_per_tick):
            mujoco.mj_step(model, data)

    if render_preview:
        try:
            from PIL import Image
            renderer = mujoco.Renderer(model, height=540, width=720)
            renderer.update_scene(data, camera="hero_front")
            img = renderer.render()
            out_png = os.path.join(SCRIPT_DIR, "assets", "deskbot2_mujoco_preview.png")
            Image.fromarray(img).save(out_png)
            renderer.close()
            print(f"[PASS] Rendered 3D MuJoCo preview -> {out_png}")
        except Exception as e:
            print(f"[WARN] Offscreen preview render skipped ({e})")

    motion.close()
    return 0


def run_interactive(force_demo: bool = False, udp_port: int = 19876) -> int:
    import mujoco.viewer

    model = mujoco.MjModel.from_xml_path(MJCF_PATH)
    data = mujoco.MjData(model)
    motion = NativeMotionBridge()
    udp = None if force_demo else UdpPoseReceiver("127.0.0.1", udp_port)

    demo_sequence = [
        ("happy", None, 2.4),
        ("surprised", None, 1.8),
        ("thinking", None, 3.0),
        ("confused", None, 2.4),
        ("angry", None, 2.2),
        ("loving", None, 2.6),
        ("sad", None, 2.6),
        ("neutral", 3, 3.0),   # Gesture: Look Around
        ("happy", 1, 2.0),     # Gesture: Nod Yes
        ("angry", 2, 2.0),     # Gesture: Shake No
    ]
    demo_idx = 0
    demo_next_switch = time.monotonic()

    print("=================================================================")
    print(" Deskbot-2 MuJoCo 3D Simulator (Real DeskBot-2.iges CAD Assembly)")
    print(f" Mode: {'Standalone Demo' if force_demo else f'Live UDP:{udp_port} + Auto-Demo Fallback'}")
    print(" Tip: Run ./sim/macos_deskbot_sim/run.sh alongside to drive 3D live!")
    print("=================================================================")

    steps_per_frame = int(round(0.016 / model.opt.timestep))  # ~60 Hz render loop

    try:
        with mujoco.viewer.launch_passive(model, data) as viewer:
            # Start on hero_front camera
            cam_id = mujoco.mj_name2id(model, mujoco.mjtObj.mjOBJ_CAMERA, "hero_front")
            if cam_id >= 0:
                viewer.cam.type = mujoco.mjtCamera.mjCAMERA_FIXED
                viewer.cam.fixedcamid = cam_id

            last_time = time.monotonic()
            active_emotion = "neutral"

            while viewer.is_running():
                now = time.monotonic()
                dt_ms = max(1, min(50, int((now - last_time) * 1000.0)))
                last_time = now

                live_udp = False
                if udp is not None:
                    pkt, age = udp.poll()
                    if pkt is not None and age < 2.0:
                        live_udp = True
                        pan_deg = float(pkt.get("pan_deg", 0.0))
                        tilt_deg = float(pkt.get("tilt_deg", 0.0))
                        emo = str(pkt.get("emotion", "neutral"))
                        if emo != active_emotion:
                            active_emotion = emo
                            apply_eye_color(model, emo)
                        data.ctrl[0] = math.radians(pan_deg)
                        data.ctrl[1] = math.radians(tilt_deg)

                if not live_udp:
                    if now >= demo_next_switch:
                        emo, gest, dur = demo_sequence[demo_idx]
                        demo_idx = (demo_idx + 1) % len(demo_sequence)
                        demo_next_switch = now + dur
                        active_emotion = emo
                        apply_eye_color(model, emo)
                        if gest is not None:
                            motion.play_gesture(gest)
                        else:
                            motion.play_emotion(emo)
                    st = motion.tick(dt_ms)
                    data.ctrl[0] = math.radians(st.pan_deg)
                    data.ctrl[1] = math.radians(st.tilt_deg)

                for _ in range(steps_per_frame):
                    mujoco.mj_step(model, data)

                viewer.sync()
                elapsed = time.monotonic() - now
                if elapsed < 0.016:
                    time.sleep(0.016 - elapsed)
    finally:
        motion.close()
        if udp is not None:
            udp.close()

    return 0


def main():
    parser = argparse.ArgumentParser(description="Deskbot-2 MuJoCo 3D Motion Simulator")
    parser.add_argument("--verify", action="store_true", help="Run headless physics & tracking verification")
    parser.add_argument("--demo", action="store_true", help="Run standalone choreography showcase")
    parser.add_argument("--port", type=int, default=19876, help="UDP port from macOS LVGL simulator")
    args = parser.parse_args()

    if args.verify:
        return run_verify(render_preview=True)
    return run_interactive(force_demo=args.demo, udp_port=args.port)


if __name__ == "__main__":
    raise SystemExit(main())
