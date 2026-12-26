#!/usr/bin/env python3
"""Minimal read-only LAN HTTP server for the 11 extracted Graphics V2 pilot files.

Security rules:
- Binds strictly to an explicit private LAN IP (refuses 0.0.0.0 unless --allow-any is passed).
- Disables directory listings and blocks every path outside the 11 allowlisted files + SHA256SUMS.
- Verifies all 11 file SHA-256 digests against SHA256SUMS before accepting connections.
"""

from __future__ import annotations

import argparse
import hashlib
import http.server
import ipaddress
import pathlib
import sys

ALLOWED_FILES_11 = {
    "SHA256SUMS",
    "manifest.json",
    "art_l2.nga",
    "art_l2.bin",
    "art_l3.nga",
    "art_l3.bin",
    "cof_l2.nga",
    "cof_l2.bin",
    "cof_l3.nga",
    "cof_l3.bin",
    "wrk_l2.nga",
    "wrk_l2.bin",
}
ALLOWED_FILES_PAIR = {
    "SHA256SUMS",
    "manifest.json",
    "art_pair.ngp",
    "art_l2.bin",
    "art_l3.bin",
    "cof_pair.ngp",
    "cof_l2.bin",
    "cof_l3.bin",
    "wrk_pair.ngp",
    "wrk_l2.bin",
}
ALLOWED_FILES = ALLOWED_FILES_11


def verify_dir(root: pathlib.Path, mode: str = "pilot") -> None:
    allowed = ALLOWED_FILES_PAIR if mode == "pair" else ALLOWED_FILES_11
    expected_n = 9 if mode == "pair" else 11
    sums_path = root / "SHA256SUMS"
    if not sums_path.is_file():
        raise SystemExit(f"Missing {sums_path}")
    seen: set[str] = set()
    for raw in sums_path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line:
            continue
        expected, name = line.split(None, 1)
        name = name.lstrip("*")
        if name not in allowed or name == "SHA256SUMS":
            raise SystemExit(f"Unexpected entry in SHA256SUMS: {name}")
        fp = root / name
        if not fp.is_file():
            raise SystemExit(f"Missing file: {fp}")
        actual = hashlib.sha256(fp.read_bytes()).hexdigest()
        if actual != expected.lower():
            raise SystemExit(f"SHA256 mismatch for {name}: got={actual} exp={expected}")
        seen.add(name)
    if len(seen) != expected_n:
        raise SystemExit(f"Expected {expected_n} pilot files in SHA256SUMS, got {len(seen)}")


def make_handler(root: pathlib.Path, allowed: set[str] = ALLOWED_FILES_11):
    class AllowlistHandler(http.server.BaseHTTPRequestHandler):
        def do_GET(self) -> None:
            path = self.path.split("?", 1)[0].split("#", 1)[0]
            if not path.startswith("/"):
                self.send_error(404)
                return
            name = path[1:]
            if name not in allowed or "/" in name or "\\" in name or ".." in name:
                self.send_error(404)
                return
            fp = root / name
            if not fp.is_file():
                self.send_error(404)
                return
            size = fp.stat().st_size
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(size))
            self.send_header("Connection", "close")
            self.end_headers()
            with fp.open("rb") as f:
                while chunk := f.read(16384):
                    self.wfile.write(chunk)

        def log_message(self, fmt: str, *args) -> None:
            print(f"[pilot-lan] {self.address_string()} {fmt % args}", flush=True)

    return AllowlistHandler


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--bind", required=True, help="Explicit private LAN IPv4 address (e.g. 192.168.1.7)")
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--directory", required=True)
    ap.add_argument("--allow-any", action="store_true")
    ap.add_argument("--mode", choices=("pilot", "pair"), default="pilot")
    args = ap.parse_args()

    if args.bind == "0.0.0.0" and not args.allow_any:
        raise SystemExit("Refusing to bind 0.0.0.0 without --allow-any; pass explicit LAN IP.")
    if args.bind != "0.0.0.0":
        ip = ipaddress.ip_address(args.bind)
        if not ip.is_private:
            raise SystemExit(f"Refusing non-private bind IP: {args.bind}")

    root = pathlib.Path(args.directory).resolve()
    allowed = ALLOWED_FILES_PAIR if args.mode == "pair" else ALLOWED_FILES_11
    n_files = 9 if args.mode == "pair" else 11
    verify_dir(root, args.mode)
    print(f"[pilot-lan] Verified {n_files}/{n_files} {args.mode} files in {root}", flush=True)
    print(f"[pilot-lan] Serving ONLY allowlisted {n_files} files + SHA256SUMS on http://{args.bind}:{args.port}/", flush=True)

    srv = http.server.ThreadingHTTPServer((args.bind, args.port), make_handler(root, allowed))
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
