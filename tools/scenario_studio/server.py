#!/usr/bin/env python3
"""
Deskbot-2 Scenario Studio Local Server (macOS Authoring Tool).
Serves the interactive Timeline/Stage UI and streams .dbs frames over UDP 19877
into macos_deskbot_sim (LVGL 9.5 + CO5300 + MuJoCo 3D) for true 60 FPS preview.
"""

from __future__ import annotations

import argparse
import json
import re
import socket
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any
from urllib.parse import unquote

from codec import (
    WEATHERS,
    encode_cmd,
    encode_dbs,
    enum_idx,
    export_cpp_header,
    export_sd_bundle,
    get_schema,
)

REPO_ROOT = Path(__file__).resolve().parents[2]
SCENARIOS_DIR = REPO_ROOT / "scenarios"
DIST_DIR = SCENARIOS_DIR / "dist"
STATIC_DIR = Path(__file__).resolve().parent / "static"


def sanitize_name(raw: str) -> str:
    cleaned = re.sub(r"[^a-zA-Z0-9_-]", "_", raw.strip())
    if not cleaned:
        raise ValueError("Empty scenario name")
    return cleaned[:31]


def scenario_path(raw: str) -> Path:
    """Accept relative library paths while keeping reads/writes inside scenarios/."""
    rel = Path(raw)
    if rel.is_absolute() or ".." in rel.parts or "dist" in rel.parts:
        raise ValueError("Invalid scenario path")
    if not raw.endswith(".deskbot.json"):
        rel = rel.with_name(sanitize_name(rel.name) + ".deskbot.json")
    catalog_path=SCENARIOS_DIR/'catalog.library50.json'
    if catalog_path.is_file():
        catalog=json.loads(catalog_path.read_text())
        if catalog.get('status')=='active':
            name=rel.name.removesuffix('.deskbot.json')
            aliases=json.loads((SCENARIOS_DIR/'library50-aliases.json').read_text())['aliases']
            name=aliases.get(name,name)
            entry=next((e for e in catalog['entries'] if e['canonical_id']==name),None)
            if entry is None:raise ValueError('Scenario not_available in library50')
            rel=Path(entry['source']).relative_to('scenarios')
    result = (SCENARIOS_DIR / rel).resolve()
    if not result.is_relative_to(SCENARIOS_DIR.resolve()):
        raise ValueError("Scenario path escapes library")
    return result


class UdpClient:
    def __init__(self, host: str = "127.0.0.1", port: int = 19877) -> None:
        self.addr = (host, port)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    def send(self, payload: bytes) -> int:
        return self.sock.sendto(payload, self.addr)


def make_handler(udp_client: UdpClient):
    class StudioHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt: str, *args: Any) -> None:
            return  # Keep terminal logs clean

        def _send_json(self, obj: Any, status: int = 200) -> None:
            raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(raw)

        def _send_text(self, body: bytes, ctype: str, status: int = 200) -> None:
            self.send_response(status)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def _read_json(self) -> dict[str, Any]:
            length = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(length) if length > 0 else b"{}"
            return json.loads(raw.decode("utf-8"))

        def do_GET(self) -> None:
            path = self.path.split("?", 1)[0]
            if path in ("/", "/index.html"):
                html = (STATIC_DIR / "index.html").read_bytes()
                self._send_text(html, "text/html; charset=utf-8")
                return

            if path == "/api/schema":
                self._send_json(get_schema())
                return

            if path == "/api/scenarios":
                SCENARIOS_DIR.mkdir(parents=True, exist_ok=True)
                items = []
                for p in sorted(SCENARIOS_DIR.rglob("*.deskbot.json")):
                    if "dist" in p.relative_to(SCENARIOS_DIR).parts:
                        continue
                    try:
                        data = json.loads(p.read_text(encoding="utf-8"))
                        items.append({
                            "name": data.get("name", p.stem.replace(".deskbot", "")),
                            "category": data.get("category", "idle_play"),
                            "duration_ms": data.get("duration_ms", 7000),
                            "file": p.relative_to(SCENARIOS_DIR).as_posix(),
                        })
                    except Exception:
                        continue
                self._send_json({"scenarios": items})
                return

            if path.startswith("/api/scenarios/"):
                raw_name = unquote(path[len("/api/scenarios/"):])
                try:
                    fp = scenario_path(raw_name)
                except ValueError as exc:
                    self._send_json({"error": str(exc)}, HTTPStatus.BAD_REQUEST)
                    return
                if not fp.is_file():
                    self._send_json({"error": "Not found"}, HTTPStatus.NOT_FOUND)
                    return
                self._send_json(json.loads(fp.read_text(encoding="utf-8")))
                return

            self._send_json({"error": "Unknown route"}, HTTPStatus.NOT_FOUND)

        def do_POST(self) -> None:
            path = self.path.split("?", 1)[0]
            try:
                body = self._read_json()
            except Exception as exc:
                self._send_json({"error": f"Invalid JSON: {exc}"}, HTTPStatus.BAD_REQUEST)
                return

            if path == "/api/preview":
                dbs = encode_dbs(body)
                sent = udp_client.send(dbs)
                self._send_json({"ok": True, "bytes": sent, "name": body.get("name", "custom")})
                return

            if path == "/api/preview/stop":
                udp_client.send(encode_cmd(1))
                self._send_json({"ok": True})
                return

            if path == "/api/preview/weather":
                cond_idx = enum_idx(WEATHERS, body.get("condition", "sunny"), 1)
                temp_c = int(body.get("temp_c", 26))
                show_now = 1 if body.get("show_now", True) else 0
                udp_client.send(encode_cmd(2, cond_idx, temp_c, show_now))
                self._send_json({"ok": True, "condition": WEATHERS[cond_idx], "temp_c": temp_c})
                return

            if path == "/api/preview/kawaii":
                enabled = 1 if body.get("enabled", True) else 0
                udp_client.send(encode_cmd(3, enabled))
                self._send_json({"ok": True, "enabled": bool(enabled)})
                return

            if path == "/api/scenarios/save":
                try:
                    name = sanitize_name(str(body.get("name", "custom_scenario")))
                    source_file = str(body.pop("source_file", "") or "")
                    source_path = scenario_path(source_file) if source_file else None
                    out_path = scenario_path(name)
                    # Keep the nested file on edits. Renames still resolve via the active catalog.
                    if source_path and source_path.name == out_path.name:
                        out_path = source_path
                    name=out_path.name.removesuffix('.deskbot.json')
                except ValueError as exc:
                    self._send_json({"error": str(exc)}, HTTPStatus.BAD_REQUEST)
                    return
                body["name"] = name
                if out_path.is_file():
                    previous=json.loads(out_path.read_text())
                    for field in ('renderer','rig_recipe','eye_policy','beats','game_mode','demo_result','description'):
                        if field not in body and field in previous:body[field]=previous[field]
                SCENARIOS_DIR.mkdir(parents=True, exist_ok=True)
                out_path.parent.mkdir(parents=True, exist_ok=True)
                out_path.write_text(json.dumps(body, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
                self._send_json({"ok": True, "path": str(out_path.relative_to(REPO_ROOT)), "name": name})
                return

            if path == "/api/export/dbs":
                try:
                    name = sanitize_name(str(body.get("name", "custom_scenario")))
                except ValueError as exc:
                    self._send_json({"error": str(exc)}, HTTPStatus.BAD_REQUEST)
                    return
                body["name"] = name
                DIST_DIR.mkdir(parents=True, exist_ok=True)
                dbs = encode_dbs(body)
                out_path = DIST_DIR / f"{name}.dbs"
                out_path.write_bytes(dbs)
                self._send_json({"ok": True, "path": str(out_path.relative_to(REPO_ROOT)), "bytes": len(dbs)})
                return

            if path == "/api/export/header":
                try:
                    name = sanitize_name(str(body.get("name", "custom_scenario")))
                except ValueError as exc:
                    self._send_json({"error": str(exc)}, HTTPStatus.BAD_REQUEST)
                    return
                body["name"] = name
                DIST_DIR.mkdir(parents=True, exist_ok=True)
                hdr = export_cpp_header(body)
                out_path = DIST_DIR / f"{name}.h"
                out_path.write_text(hdr, encoding="utf-8")
                self._send_json({"ok": True, "path": str(out_path.relative_to(REPO_ROOT)), "code": hdr})
                return

            if path == "/api/export/sd_bundle":
                raw_target = str(body.get("target_dir", "")).strip()
                target_dir = Path(raw_target).expanduser() if raw_target else (DIST_DIR / "library50")
                audio_raw = str(body.get("audio_src_dir", "")).strip()
                audio_dir = Path(audio_raw).expanduser() if audio_raw else None
                try:
                    res = export_sd_bundle(SCENARIOS_DIR, target_dir, audio_dir)
                except Exception as exc:
                    self._send_json({"error": str(exc)}, HTTPStatus.BAD_REQUEST)
                    return
                self._send_json({"ok": True, **res})
                return

            self._send_json({"error": "Unknown route"}, HTTPStatus.NOT_FOUND)

    return StudioHandler


def main() -> int:
    parser = argparse.ArgumentParser(description="Deskbot-2 Scenario Studio Server")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=19880)
    parser.add_argument("--udp-port", type=int, default=19877)
    args = parser.parse_args()

    udp = UdpClient(args.host, args.udp_port)
    srv = ThreadingHTTPServer((args.host, args.port), make_handler(udp))
    print(f"Deskbot-2 Scenario Studio listening at http://{args.host}:{args.port} (UDP -> {args.host}:{args.udp_port})",
          flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
