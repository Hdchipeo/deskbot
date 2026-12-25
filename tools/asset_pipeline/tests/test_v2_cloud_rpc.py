#!/usr/bin/env python3
"""Stdlib loopback RFC 6455 WebSocket unit tests for deskbot_v2_cloud_rpc.py."""

from __future__ import annotations

import base64
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import socket
import struct
import sys
import tempfile
import threading
from typing import Any, Callable
import unittest
from unittest import mock
import uuid

PIPELINE_DIR = Path(__file__).resolve().parents[1]
if str(PIPELINE_DIR) not in sys.path:
    sys.path.insert(0, str(PIPELINE_DIR))

import deskbot_v2_cloud_rpc as rpc_cli  # noqa: E402
from deskbot_assets.sd_sync import _MiniWsClient  # noqa: E402

WS_MAGIC = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
TEST_DEVICE = "deskbot-01"


def _default_device_status(**overrides: Any) -> dict[str, Any]:
    base: dict[str, Any] = {
        "voice_state": "idle",
        "sd_mounted": True,
        "sd_free_mb": 7485,
        "scenario": "none",
        "psram": 564412,
        "dma_free": 20219,
        "uptime_s": 42,
    }
    base.update(overrides)
    return base


def _default_v2_status(**overrides: Any) -> dict[str, Any]:
    base: dict[str, Any] = {
        "enabled": False,
        "active": False,
        "ring_slots": 2,
        "psram_free": 564412,
        "psram_largest": 524288,
    }
    base.update(overrides)
    return base


class _LoopbackWsServer:
    """Minimal RFC 6455 loopback server on 127.0.0.1:0 for deterministic RPC tests."""

    def __init__(
        self,
        handler: Callable[[dict[str, Any], "_LoopbackWsServer"], dict[str, Any]],
        *,
        send_noise: bool = False,
        send_ping: bool = False,
        expected_device: str = TEST_DEVICE,
    ) -> None:
        self._handler = handler
        self._send_noise = send_noise
        self._send_ping = send_ping
        self._expected_device = expected_device
        self.received: list[dict[str, Any]] = []
        self.errors: list[str] = []
        self.pongs_received = 0
        self.request_path = ""
        self._sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._sock.bind(("127.0.0.1", 0))
        self._sock.listen(1)
        self._sock.settimeout(2.0)
        self.port = self._sock.getsockname()[1]
        self.url = f"ws://127.0.0.1:{self.port}/ws/client?device={expected_device}"
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._serve_once, daemon=True)

    def __enter__(self) -> "_LoopbackWsServer":
        self._thread.start()
        return self

    def __exit__(self, exc_type: Any, exc: Any, tb: Any) -> None:
        self._stop.set()
        try:
            self._sock.close()
        except OSError:
            pass
        self._thread.join(timeout=3.0)

    def _recv_exact(self, conn: socket.socket, buf: bytearray, n: int) -> bytes:
        while len(buf) < n:
            chunk = conn.recv(max(4096, n - len(buf)))
            if not chunk:
                raise EOFError("Client closed connection")
            buf.extend(chunk)
        out = bytes(buf[:n])
        del buf[:n]
        return out

    def _send_frame(self, conn: socket.socket, opcode: int, payload: bytes) -> None:
        length = len(payload)
        hdr = bytearray([0x80 | opcode])
        if length < 126:
            hdr.append(length)
        elif length < 65536:
            hdr.append(126)
            hdr.extend(struct.pack("!H", length))
        else:
            hdr.append(127)
            hdr.extend(struct.pack("!Q", length))
        conn.sendall(bytes(hdr) + payload)

    def send_text(self, conn: socket.socket, text: str) -> None:
        self._send_frame(conn, 0x1, text.encode("utf-8"))

    def _serve_once(self) -> None:
        try:
            conn, _ = self._sock.accept()
        except OSError:
            return
        conn.settimeout(2.0)
        buf = bytearray()
        try:
            header_end = -1
            while header_end == -1:
                chunk = conn.recv(4096)
                if not chunk:
                    return
                buf.extend(chunk)
                header_end = buf.find(b"\r\n\r\n")
            raw_hdr = bytes(buf[:header_end]).decode("latin-1")
            del buf[: header_end + 4]
            lines = raw_hdr.split("\r\n")
            parts = lines[0].split(" ")
            if len(parts) >= 2:
                self.request_path = parts[1]
            hdrs: dict[str, str] = {}
            for line in lines[1:]:
                if ":" in line:
                    k, v = line.split(":", 1)
                    hdrs[k.strip().lower()] = v.strip()
            ws_key = hdrs.get("sec-websocket-key", "")
            accept = base64.b64encode(hashlib.sha1((ws_key + WS_MAGIC).encode("ascii")).digest()).decode("ascii")
            resp = (
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                f"Sec-WebSocket-Accept: {accept}\r\n\r\n"
            )
            conn.sendall(resp.encode("latin-1"))

            while not self._stop.is_set():
                try:
                    b0, b1 = self._recv_exact(conn, buf, 2)
                except (EOFError, TimeoutError, OSError):
                    break
                opcode = b0 & 0x0F
                masked = (b1 & 0x80) != 0
                length = b1 & 0x7F
                if length == 126:
                    length = struct.unpack("!H", self._recv_exact(conn, buf, 2))[0]
                elif length == 127:
                    length = struct.unpack("!Q", self._recv_exact(conn, buf, 8))[0]
                if not masked and opcode in (0x1, 0x2):
                    self.errors.append("Unmasked client frame received")
                mask = self._recv_exact(conn, buf, 4) if masked else b""
                payload = self._recv_exact(conn, buf, length) if length > 0 else b""
                if masked:
                    payload = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))

                if opcode == 0x8:  # close
                    break
                if opcode == 0xA:  # pong
                    self.pongs_received += 1
                    continue
                if opcode == 0x9:  # ping
                    self._send_frame(conn, 0xA, payload)
                    continue
                if opcode != 0x1:
                    continue

                msg = json.loads(payload.decode("utf-8"))
                self.received.append(msg)
                if msg.get("type") != "rpc":
                    self.errors.append(f"Unexpected frame type: {msg.get('type')}")
                if msg.get("device_id") != self._expected_device:
                    self.errors.append(f"Unexpected device_id: {msg.get('device_id')}")
                req_id = msg.get("req_id", "")
                try:
                    parsed_uuid = uuid.UUID(str(req_id))
                    if str(parsed_uuid) != str(req_id):
                        self.errors.append(f"Non-canonical UUID req_id: {req_id}")
                except ValueError:
                    self.errors.append(f"Invalid UUID req_id: {req_id}")

                if self._send_ping:
                    self._send_frame(conn, 0x9, b"hb")
                if self._send_noise:
                    self.send_text(conn, json.dumps({"type": "telemetry", "voice_state": "idle"}))
                    self.send_text(
                        conn,
                        json.dumps({"type": "rpc_reply", "req_id": "stale-other-req", "ok": False, "error": "ignore"}),
                    )

                reply = self._handler(msg, self)
                reply_payload = {
                    "type": "rpc_reply",
                    "req_id": req_id,
                    "device_id": self._expected_device,
                    **reply,
                }
                self.send_text(conn, json.dumps(reply_payload))
        except Exception as exc:  # noqa: BLE001
            self.errors.append(f"Server exception: {exc}")
        finally:
            try:
                conn.close()
            except OSError:
                pass


def _run_cli(argv: list[str], env: dict[str, str] | None = None) -> tuple[int, str, str]:
    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    env_patch = env if env is not None else {}
    with mock.patch.dict(os.environ, env_patch, clear=False):
        with redirect_stdout(stdout_buf), redirect_stderr(stderr_buf):
            rc = rpc_cli.main(argv)
    return rc, stdout_buf.getvalue(), stderr_buf.getvalue()


class TestV2CloudRpcCredentialsAndAuth(unittest.TestCase):
    def _clean_env(self) -> dict[str, str]:
        return {k: v for k, v in os.environ.items() if k not in rpc_cli.ALLOWED_CRED_KEYS}

    def test_missing_credentials_exits_2(self) -> None:
        with mock.patch.dict(os.environ, self._clean_env(), clear=True):
            rc, out, err = _run_cli(["status"])
        self.assertEqual(rc, 2)
        self.assertEqual(out, "")
        self.assertIn("MISSING_CREDENTIAL", err)

    def test_env_file_parsing_priority_permissions_and_no_secret_leak(self) -> None:
        admin_sentinel = "ADMIN_SENTINEL_DO_NOT_LEAK_9f8e7d"
        nemo_sentinel = "NEMO_SENTINEL_DO_NOT_LEAK_1a2b3c"
        with tempfile.TemporaryDirectory() as tmp:
            env_path = Path(tmp) / "rpc.env"
            env_path.write_text(
                "\n".join(
                    [
                        "# comment line",
                        "IGNORED_KEY=something",
                        f"export NEMO_ACCESS_TOKEN='{nemo_sentinel}'",
                        f'DESKBOT_ADMIN_KEY="{admin_sentinel}"',
                        "",
                    ]
                ),
                encoding="utf-8",
            )
            os.chmod(env_path, 0o644)
            stderr_buf = io.StringIO()
            with mock.patch.dict(os.environ, self._clean_env(), clear=True), redirect_stderr(stderr_buf):
                mode, secret = rpc_cli._resolve_credentials(str(env_path))
            warn_out = stderr_buf.getvalue()
            self.assertEqual(mode, "admin_key")
            self.assertEqual(secret, admin_sentinel)
            self.assertIn("chmod 600", warn_out)
            self.assertNotIn(admin_sentinel, warn_out)
            self.assertNotIn(nemo_sentinel, warn_out)

            # 0600 file should emit no warning
            os.chmod(env_path, 0o600)
            stderr_buf = io.StringIO()
            with mock.patch.dict(os.environ, self._clean_env(), clear=True), redirect_stderr(stderr_buf):
                loaded = rpc_cli._load_env_file(str(env_path))
            self.assertEqual(stderr_buf.getvalue(), "")
            self.assertEqual(
                loaded,
                {
                    "NEMO_ACCESS_TOKEN": nemo_sentinel,
                    "DESKBOT_ADMIN_KEY": admin_sentinel,
                },
            )

            # DASHBOARD_ADMIN_KEY takes priority over NEMO_ACCESS_TOKEN
            env_path.write_text(
                f"NEMO_ACCESS_TOKEN={nemo_sentinel}\nDASHBOARD_ADMIN_KEY={admin_sentinel}\n",
                encoding="utf-8",
            )
            os.chmod(env_path, 0o600)
            with mock.patch.dict(os.environ, self._clean_env(), clear=True):
                mode2, secret2 = rpc_cli._resolve_credentials(str(env_path))
            self.assertEqual((mode2, secret2), ("admin_key", admin_sentinel))

            # NEMO_ACCESS_TOKEN used when no admin key is present
            env_path.write_text(f"export NEMO_ACCESS_TOKEN={nemo_sentinel}\n", encoding="utf-8")
            os.chmod(env_path, 0o600)
            with mock.patch.dict(os.environ, self._clean_env(), clear=True):
                mode3, secret3 = rpc_cli._resolve_credentials(str(env_path))
            self.assertEqual((mode3, secret3), ("nemo_token", nemo_sentinel))

            # Ensure secret sentinel never leaks to stdout/stderr when auth fails
            with mock.patch.dict(os.environ, self._clean_env(), clear=True):
                with mock.patch.object(rpc_cli, "_http_json", return_value=(401, {"ok": False}, {})):
                    rc, out, err = _run_cli(["--env-file", str(env_path), "status"])
            self.assertEqual(rc, 1)
            self.assertNotIn(nemo_sentinel, out)
            self.assertNotIn(nemo_sentinel, err)

    def test_open_rpc_ws_rejects_non_https(self) -> None:
        with self.assertRaisesRegex(RuntimeError, "Refusing non-HTTPS origin"):
            rpc_cli._open_rpc_ws("http://deskbot.chotdiy.store", TEST_DEVICE, "admin_key", "dummy", 5.0)

    def test_open_rpc_ws_admin_key_handshake(self) -> None:
        fake_ws = object()
        with mock.patch.object(
            rpc_cli,
            "_http_json",
            return_value=(200, {"ok": True}, {"Set-Cookie": "deskbot_session=abc123; Path=/; HttpOnly; Secure"}),
        ) as mock_http, mock.patch.object(rpc_cli, "_MiniWsClient", return_value=fake_ws) as mock_ws:
            out = rpc_cli._open_rpc_ws("https://deskbot.chotdiy.store/", TEST_DEVICE, "admin_key", "adm-key", 12.0)

        self.assertIs(out, fake_ws)
        mock_http.assert_called_once_with(
            "POST",
            "https://deskbot.chotdiy.store/api/auth/login",
            body={"key": "adm-key"},
            timeout=12.0,
        )
        mock_ws.assert_called_once_with(
            "wss://deskbot.chotdiy.store/ws/client?device=deskbot-01",
            headers={"Cookie": "deskbot_session=abc123"},
            timeout=12.0,
        )

    def test_open_rpc_ws_nemo_token_handshake(self) -> None:
        fake_ws = object()
        with mock.patch.object(
            rpc_cli,
            "_http_json",
            return_value=(200, {"token": "ws-tok-xyz"}, {}),
        ) as mock_http, mock.patch.object(rpc_cli, "_MiniWsClient", return_value=fake_ws) as mock_ws:
            out = rpc_cli._open_rpc_ws("https://deskbot.chotdiy.store", TEST_DEVICE, "nemo_token", "bearer-123", 9.0)

        self.assertIs(out, fake_ws)
        mock_http.assert_called_once_with(
            "POST",
            "https://deskbot.chotdiy.store/api/v1/devices/deskbot-01/ws-token",
            headers={"Authorization": "Bearer bearer-123"},
            timeout=9.0,
        )
        mock_ws.assert_called_once_with(
            "wss://deskbot.chotdiy.store/ws/client?device=deskbot-01&token=ws-tok-xyz",
            headers={},
            timeout=9.0,
        )


class TestV2CloudRpcLoopbackWebSocket(unittest.TestCase):
    def _run_with_server(
        self,
        srv: _LoopbackWsServer,
        argv: list[str],
    ) -> tuple[int, str, str]:
        sentinel = "LOOPBACK_TEST_SECRET_7744"

        def _fake_open(_origin: str, _device: str, _mode: str, _secret: str, timeout: float) -> _MiniWsClient:
            return _MiniWsClient(srv.url, timeout=timeout)

        with mock.patch.dict(os.environ, {"DASHBOARD_ADMIN_KEY": sentinel}, clear=False):
            with mock.patch.object(rpc_cli, "_open_rpc_ws", side_effect=_fake_open):
                with mock.patch.object(rpc_cli.time, "sleep", return_value=None):
                    rc, out, err = _run_cli(argv)
        self.assertNotIn(sentinel, out)
        self.assertNotIn(sentinel, err)
        self.assertEqual(srv.errors, [])
        return rc, out, err

    def test_preflight_pass(self) -> None:
        def handler(msg: dict[str, Any], _srv: _LoopbackWsServer) -> dict[str, Any]:
            if msg["cmd"] == "get_status":
                return {"ok": True, "data": _default_device_status()}
            if msg["cmd"] == "graphics_v2" and msg["params"].get("action") == "status":
                return {"ok": True, "data": _default_v2_status()}
            return {"ok": False, "error": "unexpected"}

        with _LoopbackWsServer(handler) as srv:
            rc, out, _ = self._run_with_server(srv, ["preflight"])

        self.assertEqual(rc, 0)
        parsed = json.loads(out)
        self.assertTrue(parsed["ok"])
        self.assertEqual(parsed["issues"], [])
        self.assertEqual([m["cmd"] for m in srv.received], ["get_status", "graphics_v2"])

    def test_preflight_rejects_all_unsafe_conditions(self) -> None:
        cases = [
            ("v2_not_off", _default_device_status(), _default_v2_status(enabled=True)),
            ("voice_not_idle:speaking", _default_device_status(voice_state="speaking"), _default_v2_status()),
            ("scenario_active:workout", _default_device_status(scenario="workout"), _default_v2_status()),
            ("sd_not_mounted", _default_device_status(sd_mounted=False), _default_v2_status()),
        ]
        for expected_issue, dev_st, v2_st in cases:
            with self.subTest(issue=expected_issue):
                def handler(
                    msg: dict[str, Any],
                    _srv: _LoopbackWsServer,
                    _dev: dict[str, Any] = dev_st,
                    _v2: dict[str, Any] = v2_st,
                ) -> dict[str, Any]:
                    if msg["cmd"] == "get_status":
                        return {"ok": True, "data": _dev}
                    return {"ok": True, "data": _v2}

                with _LoopbackWsServer(handler) as srv:
                    rc, out, _ = self._run_with_server(srv, ["preflight"])
                self.assertEqual(rc, 3)
                parsed = json.loads(out)
                self.assertFalse(parsed["ok"])
                self.assertIn(expected_issue, parsed["issues"])

    def test_pull_pilot_happy_path_with_interleaved_noise_and_ping(self) -> None:
        poll_states = iter(
            [
                {
                    "running": True,
                    "state": "downloading",
                    "files_done": 4,
                    "files_total": 11,
                    "bytes_done": 8192000,
                    "current_file": "art_l2.nga",
                    "last_error": "",
                },
                {
                    "running": False,
                    "state": "completed",
                    "files_done": 11,
                    "files_total": 11,
                    "bytes_done": 25270000,
                    "current_file": "",
                    "last_error": "",
                },
            ]
        )

        def handler(msg: dict[str, Any], _srv: _LoopbackWsServer) -> dict[str, Any]:
            cmd = msg["cmd"]
            params = msg["params"]
            if cmd == "get_status":
                return {"ok": True, "data": _default_device_status()}
            if cmd == "graphics_v2":
                act = params.get("action")
                if act == "status":
                    return {"ok": True, "data": _default_v2_status(enabled=False)}
                if act == "pull_pilot":
                    self.assertEqual(params.get("url"), "http://192.168.1.7:8765")
                    return {"ok": True, "data": {"started": True}}
                if act == "pull_status":
                    return {"ok": True, "data": next(poll_states)}
            return {"ok": False, "error": f"unexpected {cmd} {params}"}

        with _LoopbackWsServer(handler, send_noise=True, send_ping=True) as srv:
            rc, out, err = self._run_with_server(srv, ["pull-pilot", "--url", "http://192.168.1.7:8765"])

        self.assertEqual(rc, 0)
        parsed = json.loads(out)
        self.assertTrue(parsed["ok"])
        self.assertEqual(parsed["stage"], "completed")
        self.assertEqual(parsed["pull_status"]["files_done"], 11)
        self.assertFalse(parsed["graphics_v2_status"]["enabled"])
        self.assertIn("files=4/11", err)
        self.assertIn("files=11/11", err)
        self.assertGreaterEqual(srv.pongs_received, 1)
        actions = [(m["cmd"], m["params"].get("action")) for m in srv.received]
        self.assertEqual(
            actions,
            [
                ("get_status", None),
                ("graphics_v2", "status"),
                ("graphics_v2", "pull_pilot"),
                ("graphics_v2", "pull_status"),
                ("graphics_v2", "pull_status"),
                ("graphics_v2", "status"),
            ],
        )

    def test_pull_pilot_aborts_when_preflight_fails(self) -> None:
        def handler(msg: dict[str, Any], _srv: _LoopbackWsServer) -> dict[str, Any]:
            if msg["cmd"] == "get_status":
                return {"ok": True, "data": _default_device_status()}
            return {"ok": True, "data": _default_v2_status(enabled=True)}

        with _LoopbackWsServer(handler) as srv:
            rc, out, _ = self._run_with_server(srv, ["pull-pilot", "--url", "http://192.168.1.7:8765"])

        self.assertEqual(rc, 3)
        parsed = json.loads(out)
        self.assertEqual(parsed["stage"], "preflight_failed")
        self.assertIn("v2_not_off", parsed["issues"])
        actions = [m["params"].get("action") for m in srv.received if m["cmd"] == "graphics_v2"]
        self.assertNotIn("pull_pilot", actions)

    def test_pull_pilot_failure_conditions(self) -> None:
        cases = [
            (
                "state_failed",
                {
                    "running": False,
                    "state": "failed",
                    "files_done": 3,
                    "files_total": 11,
                    "bytes_done": 1000,
                    "current_file": "coffee_l2.nga",
                    "last_error": "sums_untrusted_hash",
                },
                False,
            ),
            (
                "incomplete_count",
                {
                    "running": False,
                    "state": "completed",
                    "files_done": 10,
                    "files_total": 11,
                    "bytes_done": 2000,
                    "current_file": "",
                    "last_error": "",
                },
                False,
            ),
            (
                "v2_enabled_after_pull",
                {
                    "running": False,
                    "state": "completed",
                    "files_done": 11,
                    "files_total": 11,
                    "bytes_done": 25270000,
                    "current_file": "",
                    "last_error": "",
                },
                True,
            ),
        ]
        for label, final_pull, enabled_after in cases:
            with self.subTest(case=label):
                status_calls = 0

                def handler(
                    msg: dict[str, Any],
                    _srv: _LoopbackWsServer,
                    _fp: dict[str, Any] = final_pull,
                    _ea: bool = enabled_after,
                ) -> dict[str, Any]:
                    nonlocal status_calls
                    if msg["cmd"] == "get_status":
                        return {"ok": True, "data": _default_device_status()}
                    act = msg["params"].get("action")
                    if act == "status":
                        status_calls += 1
                        enabled = False if status_calls == 1 else _ea
                        return {"ok": True, "data": _default_v2_status(enabled=enabled)}
                    if act == "pull_pilot":
                        return {"ok": True, "data": {"started": True}}
                    if act == "pull_status":
                        return {"ok": True, "data": _fp}
                    return {"ok": False, "error": "unexpected"}

                with _LoopbackWsServer(handler) as srv:
                    rc, out, _ = self._run_with_server(srv, ["pull-pilot", "--url", "http://192.168.1.7:8765"])
                self.assertEqual(rc, 1)
                parsed = json.loads(out)
                self.assertFalse(parsed["ok"])
                self.assertEqual(parsed["stage"], "failed")

    def test_play_fps_validation_and_valid_call(self) -> None:
        def handler(msg: dict[str, Any], _srv: _LoopbackWsServer) -> dict[str, Any]:
            return {"ok": True, "data": {"playing": msg["params"].get("scene"), "fps": msg["params"].get("fps")}}

        with _LoopbackWsServer(handler) as srv:
            rc_bad, _, err_bad = self._run_with_server(srv, ["play", "--scene", "coffee", "--fps", "25"])
            self.assertEqual(rc_bad, 1)
            self.assertIn("--fps must be between 6 and 20", err_bad)
            self.assertEqual(srv.received, [])

        with _LoopbackWsServer(handler) as srv:
            rc_ok, out_ok, _ = self._run_with_server(srv, ["play", "--scene", "coffee", "--fps", "12"])
            self.assertEqual(rc_ok, 0)
            self.assertTrue(json.loads(out_ok)["ok"])
            self.assertEqual(len(srv.received), 1)
            self.assertEqual(srv.received[0]["cmd"], "graphics_v2")
            self.assertEqual(srv.received[0]["params"], {"action": "play", "scene": "coffee", "fps": 12})


if __name__ == "__main__":
    unittest.main()
