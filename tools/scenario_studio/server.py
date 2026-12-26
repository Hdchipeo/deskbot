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
from urllib.parse import parse_qs, unquote, urlparse

from codec import (
    WEATHERS,
    encode_cmd,
    encode_dbs,
    enum_idx,
    export_cpp_header,
    export_sd_bundle,
    get_schema,
)
from graphics_v2_catalog import (
    GraphicsV2Catalog,
    StagingManager,
    StudioError,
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


def make_handler(
    udp_client: UdpClient,
    v2_catalog: GraphicsV2Catalog | None = None,
    staging_mgr: StagingManager | None = None,
):
    catalog = v2_catalog or GraphicsV2Catalog()
    staging = staging_mgr or StagingManager(catalog)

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

        def _send_bytes(self, body: bytes, ctype: str, status: int = 200) -> None:
            self.send_response(status)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def _send_text(self, body: bytes, ctype: str, status: int = 200) -> None:
            self._send_bytes(body, ctype, status)

        def _read_json(self) -> dict[str, Any]:
            length = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(length) if length > 0 else b"{}"
            return json.loads(raw.decode("utf-8"))

        def _role(self) -> str:
            return (self.headers.get("X-Studio-Role") or "user").strip().lower()

        def _owner(self) -> str:
            return (self.headers.get("X-Studio-Owner") or "admin").strip()

        def do_GET(self) -> None:
            parsed = urlparse(self.path)
            path = parsed.path
            qs = parse_qs(parsed.query)
            if path in ("/", "/index.html"):
                html = (STATIC_DIR / "index.html").read_bytes()
                self._send_text(html, "text/html; charset=utf-8")
                return

            if path == "/api/schema":
                self._send_json(get_schema())
                return

            # --- Graphics V2 (P6) read-only catalog, thumbnails, audio, timelines, staging ---
            if path == "/api/v2/catalog":
                try:
                    self._send_json(catalog.load_summary())
                except Exception as exc:
                    self._send_json({"error": str(exc)}, HTTPStatus.INTERNAL_SERVER_ERROR)
                return

            if path.startswith("/api/v2/thumbnails/"):
                pid = unquote(path[len("/api/v2/thumbnails/"):]).strip()
                fp = catalog.resolve_thumbnail(pid)
                if fp is None:
                    self._send_json({"error": "Thumbnail not found"}, HTTPStatus.NOT_FOUND)
                    return
                self._send_bytes(fp.read_bytes(), "image/png")
                return

            if path.startswith("/api/v2/audio/"):
                parts = [unquote(p) for p in path[len("/api/v2/audio/"):].split("/") if p]
                if len(parts) != 2:
                    self._send_json({"error": "Expected /api/v2/audio/<scene_id>/<stem>"}, HTTPStatus.BAD_REQUEST)
                    return
                fp = catalog.resolve_audio(parts[0], parts[1])
                if fp is None:
                    self._send_json({"error": "Audio stem not found"}, HTTPStatus.NOT_FOUND)
                    return
                self._send_bytes(fp.read_bytes(), "audio/wav")
                return

            if path.startswith("/api/v2/timelines/"):
                anim_id = unquote(path[len("/api/v2/timelines/"):]).strip()
                try:
                    doc, source = catalog.load_timeline(anim_id, staging.staging_dir)
                    self._send_json({"ok": True, "anim_id": anim_id, "source": source, "timeline": doc})
                except StudioError as exc:
                    self._send_json({"error": str(exc), "code": exc.code}, exc.status)
                return

            if path == "/api/v2/staging/status":
                dev_id = (qs.get("device_id") or [None])[0]
                self._send_json(staging.status(dev_id))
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

        def do_PUT(self) -> None:
            path = urlparse(self.path).path
            try:
                body = self._read_json()
            except Exception as exc:
                self._send_json({"error": f"Invalid JSON: {exc}"}, HTTPStatus.BAD_REQUEST)
                return

            if path.startswith("/api/v2/timelines/"):
                anim_id = unquote(path[len("/api/v2/timelines/"):]).strip()
                tl_doc = body.get("timeline") if isinstance(body.get("timeline"), dict) else body
                try:
                    res = staging.save_timeline_draft(anim_id, tl_doc, self._role())
                    self._send_json(res)
                except StudioError as exc:
                    self._send_json({"error": str(exc), "code": exc.code}, exc.status)
                return

            self._send_json({"error": "Unknown route"}, HTTPStatus.NOT_FOUND)

        def do_POST(self) -> None:
            path = self.path.split("?", 1)[0]
            try:
                body = self._read_json()
            except Exception as exc:
                self._send_json({"error": f"Invalid JSON: {exc}"}, HTTPStatus.BAD_REQUEST)
                return

            # --- Graphics V2 (P6) staging workflow & simulator preview ---
            if path.startswith("/api/v2/"):
                try:
                    if path == "/api/v2/prefs":
                        res = staging.save_device_prefs(
                            str(body.get("device_id", "deskbot-01")),
                            body,
                            self._role(),
                        )
                        self._send_json(res)
                        return
                    if path == "/api/v2/staging/draft":
                        res = staging.create_draft(
                            role=self._role(),
                            owner_id=self._owner(),
                            device_id=str(body.get("device_id", "deskbot-01")),
                            anim_ids=body.get("anim_ids", []),
                            expected_revision=body.get("expected_revision"),
                            note=str(body.get("note", "")),
                        )
                        self._send_json(res)
                        return
                    if path == "/api/v2/staging/validate":
                        res = staging.validate_draft(
                            role=self._role(),
                            expected_revision=body.get("expected_revision"),
                        )
                        self._send_json(res)
                        return
                    if path == "/api/v2/staging/publish":
                        res = staging.publish_staging(
                            role=self._role(),
                            owner_id=self._owner(),
                            expected_revision=body.get("expected_revision"),
                        )
                        self._send_json(res)
                        return
                    if path == "/api/v2/staging/ack":
                        res = staging.record_device_ack(
                            device_id=str(body.get("device_id", "")),
                            file_id=str(body.get("file_id", "")),
                            dst_path=str(body.get("dst_path", "")),
                            revision=int(body.get("revision", -1)),
                            sha256=str(body.get("sha256", "")),
                        )
                        self._send_json(res)
                        return
                    if path == "/api/v2/staging/rollback":
                        res = staging.rollback(
                            role=self._role(),
                            expected_revision=body.get("expected_revision"),
                            reason=str(body.get("reason", "manual_rollback")),
                        )
                        self._send_json(res)
                        return
                    if path == "/api/v2/staging/cancel":
                        res = staging.cancel(
                            role=self._role(),
                            reason=str(body.get("reason", "user_or_voice_cancel")),
                        )
                        self._send_json(res)
                        return
                    if path == "/api/v2/preview/sim":
                        fps = 30 if int(body.get("preview_fps", 12)) >= 24 else 12
                        anim_id = str(body.get("anim_id", "s01_morning_coffee"))
                        # Encode lightweight preview command for macos_deskbot_sim UDP listener (19877)
                        sent = udp_client.send(encode_cmd(4, fps))
                        self._send_json({
                            "ok": True,
                            "bytes": sent,
                            "anim_id": anim_id,
                            "preview_fps": fps,
                            "device_hardware_fps_gate": "HOLD_UNTIL_P7",
                            "notice": f"Sent preview trigger ({fps} FPS authoring preview ≠ DB-001 hardware FPS).",
                        })
                        return
                except StudioError as exc:
                    self._send_json({"error": str(exc), "code": exc.code}, exc.status)
                    return
                self._send_json({"error": "Unknown v2 route"}, HTTPStatus.NOT_FOUND)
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
