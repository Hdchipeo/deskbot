"""Cloudflare R2 Audio Catalog publisher & pure-stdlib OTA sd_pull sync CLI for Deskbot-2."""

from __future__ import annotations

import base64
import hashlib
import json
import os
import socket
import ssl
import struct
import subprocess
import tarfile
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import Any

AUDIO_CATALOG_PREFIX = "catalog/audio/v1/"
AUDIO_CATALOG_MANIFEST_KEY = "catalog/audio/v1/manifest.json"
DEFAULT_API_BASE = "https://deskbot-api.chotdiy.store"
DEFAULT_BUCKET = "deskbot-sd-staging"
DEFAULT_CATALOG_VERSION = "2026.12.24-v1"

LEGACY_ALARMS: list[str] = [
    "sunrise_harp.ogg",
    "morning_birds.ogg",
    "soft_marimba.ogg",
    "gentle_piano.ogg",
    "chiptune_hero.ogg",
    "happy_robot_wakeup.ogg",
    "funky_synth.ogg",
    "arcade_morning.ogg",
    "rooster_robot.ogg",
    "deskbot_nudge.ogg",
    "crystal_bells.ogg",
    "classic_warm_chime.ogg",
]

FLAGSHIP_NOTIFY_FILES: list[str] = [
    "ios_tri_glass.ogg",
    "ios_aurora_ping.ogg",
    "galaxy_spaceline.ogg",
    "galaxy_skyline.ogg",
    "pixel_popcorn_chime.ogg",
    "nemo_cyber_ping.ogg",
]


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _entry_for(sounds_dir: Path, file_path: Path) -> dict[str, Any]:
    rel = file_path.relative_to(sounds_dir).as_posix()
    dst_path = f"sounds/{rel}"
    return {
        "dst_path": dst_path,
        "r2_key": f"{AUDIO_CATALOG_PREFIX}{dst_path}",
        "sha256": _sha256_file(file_path),
        "size": int(file_path.stat().st_size),
    }


def build_tar_bundle(
    sounds_dir: Path,
    entries: list[dict[str, Any]],
    dst_tar: Path,
) -> dict[str, Any]:
    """Builds a deterministic uncompressed POSIX ustar archive under sounds/bundles/."""
    dst_tar.parent.mkdir(parents=True, exist_ok=True)
    with tarfile.open(dst_tar, "w", format=tarfile.USTAR_FORMAT) as tf:
        for ent in sorted(entries, key=lambda e: e["dst_path"]):
            rel = str(ent["dst_path"]).removeprefix("sounds/")
            src = sounds_dir / rel
            if not src.is_file():
                continue
            info = tf.gettarinfo(str(src), arcname=str(ent["dst_path"]))
            info.mtime = 0
            info.uid = 0
            info.gid = 0
            info.uname = ""
            info.gname = ""
            with src.open("rb") as f:
                tf.addfile(info, f)
    return _entry_for(sounds_dir, dst_tar)


def build_audio_catalog_manifest(
    sounds_dir: Path,
    version: str = DEFAULT_CATALOG_VERSION,
) -> dict[str, Any]:
    """Scans local sounds/ directory and builds a deterministic R2 audio catalog manifest + ustar bundles."""
    groups: dict[str, list[dict[str, Any]]] = {
        "alarms": [],
        "notify_flagship": [],
        "notify_all": [],
        "nemo_cyber_future": [],
        "droid_sci_fi": [],
    }

    alarms_dir = sounds_dir / "alarms"
    if alarms_dir.is_dir():
        for p in sorted(alarms_dir.glob("*.ogg")):
            if not p.name.startswith("."):
                groups["alarms"].append(_entry_for(sounds_dir, p))

    notify_dir = sounds_dir / "notify"
    flagship_set = set(FLAGSHIP_NOTIFY_FILES)
    if notify_dir.is_dir():
        for p in sorted(notify_dir.glob("*.ogg")):
            if p.name.startswith("."):
                continue
            ent = _entry_for(sounds_dir, p)
            groups["notify_all"].append(ent)
            if p.name in flagship_set:
                groups["notify_flagship"].append(ent)

    for pack_name in ("nemo_cyber_future", "droid_sci_fi"):
        pack_dir = sounds_dir / "packs" / pack_name
        if pack_dir.is_dir():
            for p in sorted(pack_dir.glob("*.ogg")):
                if not p.name.startswith("."):
                    groups[pack_name].append(_entry_for(sounds_dir, p))

    bundles_dir = sounds_dir / "bundles"
    bundles: dict[str, dict[str, Any]] = {}
    ringtone_entries = groups["alarms"] + groups["notify_flagship"]
    if ringtone_entries:
        bundles["ringtones"] = build_tar_bundle(sounds_dir, ringtone_entries, bundles_dir / "ringtones.tar")
    for pack_name in ("nemo_cyber_future", "droid_sci_fi"):
        if groups[pack_name]:
            bundles[pack_name] = build_tar_bundle(sounds_dir, groups[pack_name], bundles_dir / f"{pack_name}.tar")

    return {
        "version": version,
        "prefix": AUDIO_CATALOG_PREFIX,
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "legacy_alarms": list(LEGACY_ALARMS),
        "groups": groups,
        "bundles": bundles,
    }


def _run_wrangler_r2(cmd: list[str], cwd: Path, retries: int = 3) -> subprocess.CompletedProcess[str]:
    last_err: Exception | None = None
    for attempt in range(1, retries + 1):
        try:
            proc = subprocess.run(
                cmd,
                cwd=str(cwd),
                capture_output=True,
                text=True,
                timeout=90,
            )
            if proc.returncode == 0:
                return proc
            last_err = RuntimeError(f"wrangler exit {proc.returncode}: {(proc.stderr or proc.stdout).strip()[:400]}")
        except Exception as exc:  # noqa: BLE001
            last_err = exc
        if attempt < retries:
            time.sleep(1.2 * attempt)
    raise RuntimeError(f"wrangler command failed after {retries} attempts: {last_err}")


def _fetch_remote_manifest_sha_map(bucket: str, wrangler_cwd: Path) -> dict[str, str]:
    with tempfile.TemporaryDirectory(prefix="deskbot_r2_manifest_") as tmp:
        dst = Path(tmp) / "manifest.json"
        try:
            proc = subprocess.run(
                [
                    "npx",
                    "wrangler",
                    "r2",
                    "object",
                    "get",
                    f"{bucket}/{AUDIO_CATALOG_MANIFEST_KEY}",
                    "--file",
                    str(dst),
                    "--remote",
                ],
                cwd=str(wrangler_cwd),
                capture_output=True,
                text=True,
                timeout=45,
            )
            if proc.returncode != 0 or not dst.is_file():
                return {}
            data = json.loads(dst.read_text(encoding="utf-8"))
            sha_map: dict[str, str] = {}
            for entries in (data.get("groups") or {}).values():
                if not isinstance(entries, list):
                    continue
                for ent in entries:
                    if isinstance(ent, dict) and ent.get("r2_key") and ent.get("sha256"):
                        sha_map[str(ent["r2_key"])] = str(ent["sha256"])
            for ent in (data.get("bundles") or {}).values():
                if isinstance(ent, dict) and ent.get("r2_key") and ent.get("sha256"):
                    sha_map[str(ent["r2_key"])] = str(ent["sha256"])
            return sha_map
        except Exception:  # noqa: BLE001
            return {}


def publish_audio_catalog(
    sounds_dir: Path,
    bucket: str = DEFAULT_BUCKET,
    wrangler_cwd: Path | None = None,
    groups: list[str] | None = None,
    force: bool = False,
    max_workers: int = 8,
    version: str = DEFAULT_CATALOG_VERSION,
) -> dict[str, Any]:
    """Publishes audio catalog .ogg files to Cloudflare R2 and uploads manifest.json last."""
    if not sounds_dir.is_dir():
        raise FileNotFoundError(f"sounds_dir not found: {sounds_dir}")
    repo_root = Path(__file__).resolve().parents[3]
    cwd = wrangler_cwd if wrangler_cwd is not None else (repo_root / "cloud" / "deskbot-cloud")
    if not cwd.is_dir():
        raise FileNotFoundError(f"wrangler_cwd not found: {cwd}")

    manifest = build_audio_catalog_manifest(sounds_dir, version=version)
    manifest_local = sounds_dir / "catalog_manifest.json"
    manifest_local.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    selected_groups = groups or ["alarms", "notify_all", "nemo_cyber_future", "droid_sci_fi"]
    unique_entries: dict[str, dict[str, Any]] = {}
    for grp in selected_groups:
        if grp not in manifest["groups"]:
            raise ValueError(f"Unknown audio catalog group: {grp}")
        for ent in manifest["groups"][grp]:
            unique_entries[ent["r2_key"]] = ent
    for b_ent in (manifest.get("bundles") or {}).values():
        unique_entries[b_ent["r2_key"]] = b_ent

    remote_shas = {} if force else _fetch_remote_manifest_sha_map(bucket, cwd)
    to_upload: list[dict[str, Any]] = []
    skipped = 0
    for r2_key, ent in sorted(unique_entries.items()):
        if not force and remote_shas.get(r2_key) == ent["sha256"]:
            skipped += 1
        else:
            to_upload.append(ent)

    def _upload_one(ent: dict[str, Any]) -> str:
        rel = ent["dst_path"].removeprefix("sounds/")
        local_file = sounds_dir / rel
        ctype = "application/x-tar" if local_file.suffix == ".tar" else "audio/ogg"
        _run_wrangler_r2(
            [
                "npx",
                "wrangler",
                "r2",
                "object",
                "put",
                f"{bucket}/{ent['r2_key']}",
                "--file",
                str(local_file),
                "--content-type",
                ctype,
                "--remote",
            ],
            cwd=cwd,
        )
        return ent["r2_key"]

    uploaded = 0
    if to_upload:
        with ThreadPoolExecutor(max_workers=max(1, max_workers)) as pool:
            futs = [pool.submit(_upload_one, ent) for ent in to_upload]
            for fut in as_completed(futs):
                fut.result()
                uploaded += 1

    # Upload manifest.json LAST for atomic catalog activation.
    _run_wrangler_r2(
        [
            "npx",
            "wrangler",
            "r2",
            "object",
            "put",
            f"{bucket}/{AUDIO_CATALOG_MANIFEST_KEY}",
            "--file",
            str(manifest_local),
            "--content-type",
            "application/json",
            "--remote",
        ],
        cwd=cwd,
    )

    return {
        "ok": True,
        "bucket": bucket,
        "manifest_key": AUDIO_CATALOG_MANIFEST_KEY,
        "version": version,
        "groups": {k: len(v) for k, v in manifest["groups"].items()},
        "bundles": {k: v["size"] for k, v in (manifest.get("bundles") or {}).items()},
        "uploaded": uploaded,
        "skipped": skipped,
        "total_selected": len(unique_entries),
    }


# ---------------------------------------------------------------------------
# Pure-stdlib HTTPS + RFC 6455 TLS WebSocket Client for OTA sd_pull Sync
# ---------------------------------------------------------------------------
class _MiniWsClient:
    """Minimal blocking RFC 6455 TLS WebSocket client using Python stdlib only."""

    def __init__(self, url: str, headers: dict[str, str] | None = None, timeout: float = 30.0) -> None:
        parsed = urllib.parse.urlparse(url)
        if parsed.scheme not in ("wss", "ws"):
            raise ValueError(f"Unsupported WebSocket scheme: {parsed.scheme}")
        host = parsed.hostname or ""
        use_tls = parsed.scheme == "wss"
        port = parsed.port or (443 if use_tls else 80)
        target = parsed.path or "/"
        if parsed.query:
            target = f"{target}?{parsed.query}"

        raw_sock = socket.create_connection((host, port), timeout=timeout)
        if use_tls:
            ctx = ssl.create_default_context()
            self._sock: socket.socket = ctx.wrap_socket(raw_sock, server_hostname=host)
        else:
            self._sock = raw_sock
        self._sock.settimeout(timeout)
        self._buf = bytearray()

        ws_key = base64.b64encode(os.urandom(16)).decode("ascii")
        req_headers = {
            "Host": host if port in (80, 443) else f"{host}:{port}",
            "Upgrade": "websocket",
            "Connection": "Upgrade",
            "Sec-WebSocket-Key": ws_key,
            "Sec-WebSocket-Version": "13",
            "User-Agent": "deskbot-pack-sync/1.0",
        }
        if headers:
            req_headers.update(headers)
        lines = [f"GET {target} HTTP/1.1"] + [f"{k}: {v}" for k, v in req_headers.items()] + ["", ""]
        self._sock.sendall("\r\n".join(lines).encode("utf-8"))

        header_end = -1
        while header_end == -1:
            chunk = self._sock.recv(4096)
            if not chunk:
                raise ConnectionError("WebSocket handshake closed prematurely")
            self._buf.extend(chunk)
            header_end = self._buf.find(b"\r\n\r\n")
        raw_hdr = bytes(self._buf[:header_end]).decode("latin-1")
        del self._buf[: header_end + 4]
        status_line = raw_hdr.split("\r\n", 1)[0]
        if " 101 " not in status_line:
            raise ConnectionError(f"WebSocket handshake failed: {status_line}")

    def _recv_exact(self, n: int) -> bytes:
        while len(self._buf) < n:
            chunk = self._sock.recv(max(4096, n - len(self._buf)))
            if not chunk:
                raise ConnectionError("WebSocket closed unexpectedly")
            self._buf.extend(chunk)
        out = bytes(self._buf[:n])
        del self._buf[:n]
        return out

    def _send_frame(self, opcode: int, payload: bytes) -> None:
        mask_key = os.urandom(4)
        length = len(payload)
        hdr = bytearray([0x80 | opcode])
        if length < 126:
            hdr.append(0x80 | length)
        elif length < 65536:
            hdr.append(0x80 | 126)
            hdr.extend(struct.pack("!H", length))
        else:
            hdr.append(0x80 | 127)
            hdr.extend(struct.pack("!Q", length))
        hdr.extend(mask_key)
        masked = bytes(b ^ mask_key[i & 3] for i, b in enumerate(payload))
        self._sock.sendall(bytes(hdr) + masked)

    def send_text(self, text: str) -> None:
        self._send_frame(0x1, text.encode("utf-8"))

    def recv_text(self, deadline: float) -> str:
        msg_chunks: list[bytes] = []
        while True:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError("WebSocket receive timeout")
            self._sock.settimeout(min(rem, 15.0))
            b0, b1 = self._recv_exact(2)
            fin = (b0 & 0x80) != 0
            opcode = b0 & 0x0F
            masked = (b1 & 0x80) != 0
            length = b1 & 0x7F
            if length == 126:
                length = struct.unpack("!H", self._recv_exact(2))[0]
            elif length == 127:
                length = struct.unpack("!Q", self._recv_exact(8))[0]
            mask = self._recv_exact(4) if masked else b""
            data = self._recv_exact(length) if length > 0 else b""
            if masked:
                data = bytes(b ^ mask[i & 3] for i, b in enumerate(data))

            if opcode == 0x8:  # close
                raise ConnectionError("WebSocket closed by server")
            if opcode == 0x9:  # ping -> pong
                self._send_frame(0xA, data)
                continue
            if opcode == 0xA:  # pong
                continue
            if opcode in (0x1, 0x0):
                msg_chunks.append(data)
                if fin:
                    return b"".join(msg_chunks).decode("utf-8", errors="replace")

    def rpc(self, cmd: str, params: dict[str, Any] | None = None, timeout: float = 45.0) -> dict[str, Any]:
        req_id = f"sync-{uuid.uuid4().hex[:12]}"
        payload = {"type": "rpc", "req_id": req_id, "cmd": cmd, "params": params or {}}
        self.send_text(json.dumps(payload))
        deadline = time.monotonic() + timeout
        while True:
            raw = self.recv_text(deadline)
            try:
                msg = json.loads(raw)
            except json.JSONDecodeError:
                continue
            if msg.get("type") == "rpc_reply" and msg.get("req_id") == req_id:
                return msg

    def close(self) -> None:
        try:
            self._send_frame(0x8, b"")
        except Exception:  # noqa: BLE001
            pass
        try:
            self._sock.close()
        except Exception:  # noqa: BLE001
            pass


def _http_json(
    method: str,
    url: str,
    headers: dict[str, str] | None = None,
    body: dict[str, Any] | None = None,
    timeout: float = 30.0,
) -> tuple[int, dict[str, Any], Any]:
    data = json.dumps(body).encode("utf-8") if body is not None else None
    req_headers = {"Accept": "application/json", "User-Agent": "deskbot-pack-sync/1.0"}
    if body is not None:
        req_headers["Content-Type"] = "application/json"
    if headers:
        req_headers.update(headers)
    req = urllib.request.Request(url, data=data, headers=req_headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            raw = resp.read().decode("utf-8")
            return resp.status, json.loads(raw) if raw else {}, resp.headers
    except urllib.error.HTTPError as err:
        raw = err.read().decode("utf-8", errors="replace")
        try:
            parsed = json.loads(raw)
        except json.JSONDecodeError:
            parsed = {"ok": False, "error": raw[:300]}
        return err.code, parsed, err.headers


def sync_device_audio_ota(
    device_id: str,
    groups: list[str],
    api_base: str = DEFAULT_API_BASE,
    admin_key: str | None = None,
    email: str | None = None,
    password: str | None = None,
    prune_old_alarms: bool = False,
    activate_pack: str | None = None,
    set_default_ringtones: bool = False,
    retries: int = 3,
) -> dict[str, Any]:
    """Incrementally syncs R2 audio catalog groups to a Deskbot microSD via sd_pull."""
    base = api_base.rstrip("/")
    ws_base = base.replace("https://", "wss://").replace("http://", "ws://")

    auth_headers: dict[str, str] = {}
    ws_headers: dict[str, str] = {}
    if email and password:
        st, body, _ = _http_json("POST", f"{base}/api/v1/auth/login", body={"email": email, "password": password})
        if st != 200 or not body.get("access_token"):
            raise RuntimeError(f"Nemo user login failed (HTTP {st})")
        token = str(body["access_token"])
        auth_headers["Authorization"] = f"Bearer {token}"
        st_ws, ws_body, _ = _http_json("POST", f"{base}/api/v1/devices/{device_id}/ws-token", headers=auth_headers)
        if st_ws != 200 or not ws_body.get("token"):
            raise RuntimeError(f"Failed to obtain device ws-token (HTTP {st_ws})")
        ws_url = f"{ws_base}/ws/client?device={urllib.parse.quote(device_id)}&token={urllib.parse.quote(str(ws_body['token']))}"
        api_prefix = f"{base}/api/v1/devices/{device_id}/audio-catalog"
    else:
        key = admin_key or os.environ.get("DESKBOT_ADMIN_KEY", "")
        if not key:
            raise RuntimeError("Provide either --email/--password or --admin-key / DESKBOT_ADMIN_KEY")
        st, _, hdrs = _http_json("POST", f"{base}/api/auth/login", body={"key": key})
        if st != 200:
            raise RuntimeError(f"Admin login failed (HTTP {st})")
        cookie = hdrs.get("Set-Cookie", "").split(";", 1)[0]
        if not cookie:
            raise RuntimeError("Admin login returned no session cookie")
        auth_headers["Cookie"] = cookie
        ws_headers["Cookie"] = cookie
        ws_url = f"{ws_base}/ws/client?device={urllib.parse.quote(device_id)}"
        api_prefix = f"{base}/api/device/{device_id}/audio-catalog"

    st_m, manifest, _ = _http_json("GET", f"{api_prefix}/manifest", headers=auth_headers)
    if st_m != 200 or not manifest.get("groups"):
        raise RuntimeError(f"Failed to load R2 audio catalog manifest (HTTP {st_m}): {manifest.get('error', '')}")

    unique_entries: dict[str, dict[str, Any]] = {}
    for grp in groups:
        entries = manifest["groups"].get(grp)
        if not isinstance(entries, list):
            raise ValueError(f"Group '{grp}' not found in manifest")
        for ent in entries:
            unique_entries[str(ent["dst_path"])] = ent

    ws = _MiniWsClient(ws_url, headers=ws_headers, timeout=30.0)
    synced = 0
    skipped = 0
    failed: list[dict[str, str]] = []
    pruned = 0
    try:
        if prune_old_alarms:
            legacy_set = set(manifest.get("legacy_alarms") or LEGACY_ALARMS)
            lst = ws.rpc("sd_list", {"path": "sounds/alarms", "max_items": 160})
            items = (lst.get("data") or {}).get("items") or []
            for item in items:
                name = str(item.get("name") or "")
                if not item.get("dir") and name in legacy_set:
                    del_res = ws.rpc("sd_delete", {"path": f"sounds/alarms/{name}"})
                    if del_res.get("ok"):
                        pruned += 1

        total = len(unique_entries)
        for idx, (dst_path, ent) in enumerate(sorted(unique_entries.items()), start=1):
            # Incremental SHA-256 skip via sd_hash
            h_res = ws.rpc("sd_hash", {"path": dst_path}, timeout=20.0)
            remote_sha = str((h_res.get("data") or {}).get("sha256") or "")
            if h_res.get("ok") and remote_sha == ent["sha256"]:
                skipped += 1
                print(f"[{idx}/{total}] SKIP {dst_path}")
                continue

            ok = False
            last_err = ""
            for attempt in range(1, retries + 1):
                st_s, staged, _ = _http_json(
                    "POST",
                    f"{api_prefix}/stage",
                    headers=auth_headers,
                    body={"dst_path": dst_path},
                )
                if st_s != 200 or not staged.get("file_id"):
                    last_err = f"stage HTTP {st_s}: {staged.get('error', '')}"
                    time.sleep(0.8 * attempt)
                    continue
                pull_res = ws.rpc(
                    "sd_pull",
                    {
                        "file_id": staged["file_id"],
                        "dst_path": ent["dst_path"],
                        "sha256": ent["sha256"],
                        "size": ent["size"],
                    },
                    timeout=60.0,
                )
                if pull_res.get("ok"):
                    ok = True
                    break
                last_err = str(pull_res.get("error") or "sd_pull failed")
                time.sleep(0.8 * attempt)

            if ok:
                synced += 1
                print(f"[{idx}/{total}] OK   {dst_path} ({ent['size']} B)")
            else:
                failed.append({"dst_path": dst_path, "error": last_err})
                print(f"[{idx}/{total}] FAIL {dst_path}: {last_err}")

        ws.rpc("sd_rescan", {}, timeout=30.0)
        if activate_pack:
            ws.rpc("set_sound_pack", {"pack": activate_pack}, timeout=20.0)
        if set_default_ringtones:
            ws.rpc(
                "alarm",
                {
                    "action": "set_sound_config",
                    "alarm_sound": "alarms/apple_reflection_glow.ogg",
                    "notify_sound": "notify/ios_tri_glass.ogg",
                },
                timeout=20.0,
            )
    finally:
        ws.close()

    return {
        "ok": len(failed) == 0,
        "device_id": device_id,
        "total": len(unique_entries),
        "synced": synced,
        "skipped": skipped,
        "pruned": pruned,
        "failed": failed,
    }
