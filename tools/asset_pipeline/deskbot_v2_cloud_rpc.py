#!/usr/bin/env python3
"""Controlled WebSocket Cloud RPC CLI for Deskbot Graphics V2 Gate C.

Uses only pre-configured valid credentials supplied via environment variables
or an explicit --env-file (never reads browser cookies, never prints secrets).

Supported auth modes (first match wins):
  1. DASHBOARD_ADMIN_KEY or DESKBOT_ADMIN_KEY:
       POST <origin>/api/auth/login -> session Cookie -> /ws/client?device=<id>
  2. NEMO_ACCESS_TOKEN:
       Authorization: Bearer <token> -> POST <origin>/api/v1/devices/<id>/ws-token
       -> /ws/client?device=<id>&token=<ws_token>
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import stat
import sys
import time
from typing import Any
import urllib.parse
import uuid

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

from deskbot_assets.sd_sync import _MiniWsClient, _http_json  # noqa: E402

DEFAULT_ORIGIN = "https://deskbot.chotdiy.store"
DEFAULT_DEVICE = "deskbot-01"
ALLOWED_CRED_KEYS = ("DASHBOARD_ADMIN_KEY", "DESKBOT_ADMIN_KEY", "NEMO_ACCESS_TOKEN")


def _load_env_file(path_str: str | None) -> dict[str, str]:
    """Read KEY=VALUE pairs from an explicit env file without printing values."""
    if not path_str:
        return {}
    path = Path(path_str).expanduser()
    if not path.is_file():
        raise RuntimeError(f"env file not found: {path}")
    try:
        mode = stat.S_IMODE(path.stat().st_mode)
        if mode & 0o077:
            print(
                f"WARNING: {path} is accessible by group/others (mode {oct(mode)}); recommend chmod 600",
                file=sys.stderr,
            )
    except OSError:
        pass
    loaded: dict[str, str] = {}
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        k, v = line.split("=", 1)
        k = k.strip()
        if k.startswith("export "):
            k = k[len("export ") :].strip()
        v = v.strip()
        if len(v) >= 2 and v[0] == v[-1] and v[0] in ("'", '"'):
            v = v[1:-1]
        if k in ALLOWED_CRED_KEYS and v:
            loaded[k] = v
    return loaded


def _resolve_credentials(env_file_path: str | None) -> tuple[str, str]:
    """Return (mode, secret_value) or raise RuntimeError('MISSING_CREDENTIAL: ...')."""
    file_env = _load_env_file(env_file_path)
    for key_name in ("DASHBOARD_ADMIN_KEY", "DESKBOT_ADMIN_KEY"):
        val = os.environ.get(key_name) or file_env.get(key_name) or ""
        if val:
            return ("admin_key", val)
    tok = os.environ.get("NEMO_ACCESS_TOKEN") or file_env.get("NEMO_ACCESS_TOKEN") or ""
    if tok:
        return ("nemo_token", tok)
    raise RuntimeError(
        "MISSING_CREDENTIAL: Set DASHBOARD_ADMIN_KEY, DESKBOT_ADMIN_KEY, or NEMO_ACCESS_TOKEN "
        "in the environment or pass --env-file <chmod-600-file>. Never paste secrets into chat."
    )


def _open_rpc_ws(origin: str, device_id: str, auth_mode: str, secret: str, timeout: float) -> _MiniWsClient:
    base = origin.rstrip("/")
    parsed = urllib.parse.urlparse(base)
    if parsed.scheme != "https":
        raise RuntimeError(f"Refusing non-HTTPS origin: {origin}")
    ws_base = f"wss://{parsed.netloc}"
    q_dev = urllib.parse.quote(device_id, safe="")

    ws_headers: dict[str, str] = {}
    if auth_mode == "admin_key":
        st, body, hdrs = _http_json("POST", f"{base}/api/auth/login", body={"key": secret}, timeout=timeout)
        if st != 200 or not body.get("ok"):
            raise RuntimeError(f"Admin login failed (HTTP {st})")
        set_cookie = hdrs.get("Set-Cookie", "")
        cookie = set_cookie.split(";", 1)[0].strip()
        if not cookie:
            raise RuntimeError("Admin login returned no session cookie")
        ws_headers["Cookie"] = cookie
        ws_url = f"{ws_base}/ws/client?device={q_dev}"
    elif auth_mode == "nemo_token":
        auth_hdr = {"Authorization": f"Bearer {secret}"}
        st, body, _ = _http_json(
            "POST",
            f"{base}/api/v1/devices/{q_dev}/ws-token",
            headers=auth_hdr,
            timeout=timeout,
        )
        ws_token = str(body.get("token") or "")
        if st != 200 or not ws_token:
            raise RuntimeError(f"Failed to obtain device ws-token (HTTP {st})")
        q_tok = urllib.parse.quote(ws_token, safe="")
        ws_url = f"{ws_base}/ws/client?device={q_dev}&token={q_tok}"
    else:
        raise RuntimeError(f"Unsupported auth mode: {auth_mode}")

    return _MiniWsClient(ws_url, headers=ws_headers, timeout=timeout)


def _rpc_call(
    ws: _MiniWsClient,
    device_id: str,
    cmd: str,
    params: dict[str, Any] | None = None,
    timeout: float = 30.0,
) -> dict[str, Any]:
    req_id = str(uuid.uuid4())
    payload = {
        "type": "rpc",
        "device_id": device_id,
        "req_id": req_id,
        "cmd": cmd,
        "params": params or {},
    }
    ws.send_text(json.dumps(payload))
    deadline = time.monotonic() + timeout
    while True:
        raw = ws.recv_text(deadline)
        try:
            msg = json.loads(raw)
        except json.JSONDecodeError:
            continue
        if msg.get("type") == "rpc_reply" and msg.get("req_id") == req_id:
            return msg


def _extract_data_dict(reply: dict[str, Any]) -> dict[str, Any]:
    data = reply.get("data")
    if isinstance(data, dict):
        return data
    if isinstance(data, str) and data.strip():
        try:
            parsed = json.loads(data)
            if isinstance(parsed, dict):
                return parsed
        except json.JSONDecodeError:
            return {"raw": data}
    return {}


def _check_preflight(
    ws: _MiniWsClient,
    device_id: str,
    timeout: float,
    require_v2_off: bool = True,
) -> dict[str, Any]:
    st_reply = _rpc_call(ws, device_id, "get_status", {}, timeout=timeout)
    if not st_reply.get("ok"):
        raise RuntimeError(f"Device preflight get_status failed: {st_reply.get('error', 'unknown')}")
    st_data = _extract_data_dict(st_reply)

    v2_reply = _rpc_call(ws, device_id, "graphics_v2", {"action": "status"}, timeout=timeout)
    if not v2_reply.get("ok"):
        raise RuntimeError(f"Device preflight graphics_v2(status) failed: {v2_reply.get('error', 'unknown')}")
    v2_data = _extract_data_dict(v2_reply)

    issues: list[str] = []
    if st_data.get("sd_mounted") is not True:
        issues.append("sd_not_mounted")
    voice_state = str(st_data.get("voice_state") or "")
    if voice_state != "idle":
        issues.append(f"voice_not_idle:{voice_state}")
    scenario = str(st_data.get("scenario") or "none")
    if scenario not in ("none", ""):
        issues.append(f"scenario_active:{scenario}")
    if require_v2_off and v2_data.get("enabled") is True:
        issues.append("v2_not_off")

    return {
        "ok": len(issues) == 0,
        "issues": issues,
        "device_status": st_data,
        "graphics_v2_status": v2_data,
    }


def _emit(obj: dict[str, Any]) -> None:
    print(json.dumps(obj, indent=2, sort_keys=False))


def _build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Deskbot Graphics V2 Cloud RPC CLI (no cookie extraction)")
    p.add_argument("--origin", default=DEFAULT_ORIGIN, help=f"Cloud HTTPS origin (default: {DEFAULT_ORIGIN})")
    p.add_argument("--device", default=DEFAULT_DEVICE, help=f"Target device ID (default: {DEFAULT_DEVICE})")
    p.add_argument("--env-file", default=None, help="Optional chmod-600 KEY=VALUE file with valid credentials")
    p.add_argument("--timeout", type=float, default=30.0, help="Per-RPC timeout in seconds (default: 30)")

    sub = p.add_subparsers(dest="command", required=True)
    sub.add_parser("preflight", help="Verify device online, SD mounted, audio idle, and V2 OFF")
    sub.add_parser("device-status", help="Call get_status RPC")
    sub.add_parser("status", help="Call graphics_v2(action=status)")
    sub.add_parser("pull-status", help="Call graphics_v2(action=pull_status)")
    sub.add_parser("pull-cancel", help="Call graphics_v2(action=pull_cancel)")
    sub.add_parser("enable", help="Call graphics_v2(action=enable)")
    sub.add_parser("disable", help="Call graphics_v2(action=disable)")
    sub.add_parser("stop", help="Call graphics_v2(action=stop)")
    sub.add_parser("io-buf-on", help="Call graphics_v2(action=io_buf_on)")
    sub.add_parser("io-buf-off", help="Call graphics_v2(action=io_buf_off)")

    play_p = sub.add_parser("play", help="Call graphics_v2(action=play)")
    play_p.add_argument("--scene", required=True, choices=("coffee", "workout", "art_studio"))
    play_p.add_argument("--fps", type=int, default=12, help="Target FPS cap 6..20 (default: 12)")

    pull_p = sub.add_parser(
        "pull-pilot",
        help="Preflight V2 OFF/idle, trigger pull_pilot, poll pull_status to 11/11 completed, keep V2 OFF",
    )
    pull_p.add_argument("--url", required=True, help="LAN base URL, e.g. http://192.168.1.7:8765")
    pull_p.add_argument("--poll-sec", type=float, default=5.0, help="Status poll interval (default: 5)")
    pull_p.add_argument("--max-wait", type=float, default=600.0, help="Max total wait seconds (default: 600)")
    return p


def main(argv: list[str] | None = None) -> int:
    args = _build_parser().parse_args(argv)
    try:
        auth_mode, secret = _resolve_credentials(args.env_file)
    except RuntimeError as exc:
        print(str(exc), file=sys.stderr)
        return 2

    ws: _MiniWsClient | None = None
    try:
        ws = _open_rpc_ws(args.origin, args.device, auth_mode, secret, timeout=args.timeout)
        del secret  # Drop reference immediately after handshake

        cmd = args.command
        if cmd == "preflight":
            res = _check_preflight(ws, args.device, args.timeout, require_v2_off=True)
            _emit(res)
            return 0 if res["ok"] else 3

        if cmd == "device-status":
            reply = _rpc_call(ws, args.device, "get_status", {}, timeout=args.timeout)
            _emit(reply)
            return 0 if reply.get("ok") else 1

        if cmd in ("status", "pull-status", "pull-cancel", "enable", "disable", "stop", "io-buf-on", "io-buf-off"):
            action = cmd.replace("-", "_")
            reply = _rpc_call(ws, args.device, "graphics_v2", {"action": action}, timeout=args.timeout)
            _emit(reply)
            return 0 if reply.get("ok") else 1

        if cmd == "play":
            if not (6 <= args.fps <= 20):
                raise RuntimeError("--fps must be between 6 and 20")
            reply = _rpc_call(
                ws,
                args.device,
                "graphics_v2",
                {"action": "play", "scene": args.scene, "fps": args.fps},
                timeout=args.timeout,
            )
            _emit(reply)
            return 0 if reply.get("ok") else 1

        if cmd == "pull-pilot":
            pf = _check_preflight(ws, args.device, args.timeout, require_v2_off=True)
            if not pf["ok"]:
                _emit({"stage": "preflight_failed", **pf})
                return 3

            start_reply = _rpc_call(
                ws,
                args.device,
                "graphics_v2",
                {"action": "pull_pilot", "url": args.url},
                timeout=args.timeout,
            )
            if not start_reply.get("ok"):
                _emit({"stage": "pull_pilot_rejected", "reply": start_reply})
                return 1

            print(
                f"Started pull_pilot on {args.device} from {args.url}; polling every {args.poll_sec:.1f}s...",
                file=sys.stderr,
                flush=True,
            )
            deadline = time.monotonic() + max(10.0, args.max_wait)
            final_status: dict[str, Any] = {}
            while time.monotonic() < deadline:
                time.sleep(max(1.0, args.poll_sec))
                st_reply = _rpc_call(ws, args.device, "graphics_v2", {"action": "pull_status"}, timeout=args.timeout)
                if not st_reply.get("ok"):
                    print(f"pull_status RPC error: {st_reply.get('error', 'unknown')}", file=sys.stderr, flush=True)
                    continue
                final_status = _extract_data_dict(st_reply)
                print(
                    f"  state={final_status.get('state')} "
                    f"files={final_status.get('files_done')}/{final_status.get('files_total')} "
                    f"bytes={final_status.get('bytes_done')} "
                    f"file={final_status.get('current_file') or '-'} "
                    f"err={final_status.get('last_error') or '-'}",
                    file=sys.stderr,
                    flush=True,
                )
                if not final_status.get("running", False):
                    break
            else:
                _emit({"stage": "pull_timeout", "last_status": final_status})
                return 4

            v2_after = _extract_data_dict(
                _rpc_call(ws, args.device, "graphics_v2", {"action": "status"}, timeout=args.timeout)
            )
            completed = (
                final_status.get("state") == "completed"
                and int(final_status.get("files_done") or 0) == 11
                and int(final_status.get("files_total") or 0) == 11
                and v2_after.get("enabled") is False
            )
            _emit(
                {
                    "ok": completed,
                    "stage": "completed" if completed else "failed",
                    "pull_status": final_status,
                    "graphics_v2_status": v2_after,
                }
            )
            return 0 if completed else 1

        raise RuntimeError(f"Unhandled command: {cmd}")
    except Exception as exc:  # noqa: BLE001
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    finally:
        if ws is not None:
            ws.close()


if __name__ == "__main__":
    raise SystemExit(main())
