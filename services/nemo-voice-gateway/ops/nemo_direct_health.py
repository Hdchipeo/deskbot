#!/usr/bin/env python3
"""Health monitor for Nemo Direct Gateway Production v1.0 (Mac mini M4).

Checks:
  1. Loopback Gateway (/healthz?metrics=1): ok, active, idle, usage_pending.
  2. Direct TLS proxy port (:8444): TLS handshake + /healthz returns 404 (non-exposure).
  3. Certificate expiry days remaining (warn < 21d, crit < 7d).
  4. Active LAN IPv4 binding consistency (expects 192.168.1.7 on en0/en1).
Writes redacted JSONL status (never logs raw public IP or tokens).
"""
from __future__ import annotations

import argparse
import datetime
import json
import socket
import ssl
import subprocess
import sys
import urllib.request
from pathlib import Path

DEFAULT_LOG = Path.home() / "Library/Logs/nemo-direct-health.jsonl"
DEFAULT_CERT = Path.home() / ".config/nemo-voice-gateway/direct-prod/tls/fullchain.pem"


def check_gateway(port: int = 8080) -> dict:
    try:
        with urllib.request.urlopen(f"http://127.0.0.1:{port}/healthz?metrics=1", timeout=4) as r:
            d = json.loads(r.read().decode("utf-8"))
        return {
            "ok": bool(d.get("ok")),
            "active": int(d.get("active", 0)),
            "idle": int(d.get("idle", 0)),
            "usage_pending": int(d.get("usage_pending", 0)),
        }
    except Exception as exc:
        return {"ok": False, "error": type(exc).__name__}


def check_proxy(host: str, port: int, sni: str, ca_file: str = "/etc/ssl/cert.pem") -> dict:
    try:
        ctx = ssl.create_default_context(cafile=ca_file)
        with socket.create_connection((host, port), timeout=4) as sock:
            with ctx.wrap_socket(sock, server_hostname=sni) as ssock:
                req = f"GET /healthz HTTP/1.1\r\nHost: {sni}:{port}\r\nConnection: close\r\n\r\n"
                ssock.sendall(req.encode("ascii"))
                first = ssock.recv(256).decode("utf-8", errors="replace").splitlines()[0]
                return {
                    "ok": "404" in first,
                    "status_line": first[:48],
                    "tls": ssock.version(),
                }
    except Exception as exc:
        return {"ok": False, "error": type(exc).__name__}


def check_cert_days(cert_path: Path) -> dict:
    if not cert_path.is_file():
        return {"ok": False, "error": "cert_missing"}
    try:
        out = subprocess.check_output(
            ["openssl", "x509", "-in", str(cert_path), "-noout", "-enddate"],
            text=True,
        ).strip()
        end_dt = datetime.datetime.strptime(out.split("=", 1)[1].strip(), "%b %d %H:%M:%S %Y %Z").replace(
            tzinfo=datetime.timezone.utc
        )
        days = round((end_dt - datetime.datetime.now(datetime.timezone.utc)).total_seconds() / 86400.0, 2)
        level = "ok" if days >= 21 else ("warn" if days >= 7 else "crit")
        return {"ok": days >= 7, "level": level, "days_remaining": days}
    except Exception as exc:
        return {"ok": False, "error": type(exc).__name__}


def check_lan_ip(expected_ip: str = "192.168.1.7") -> dict:
    found = []
    for iface in ("en0", "en1"):
        p = subprocess.run(["ipconfig", "getifaddr", iface], capture_output=True, text=True)
        ip = p.stdout.strip()
        if p.returncode == 0 and ip:
            found.append({"iface": iface, "matches_expected": ip == expected_ip})
    return {"ok": any(x["matches_expected"] for x in found), "interfaces": found}


def run_health_check(
    *,
    gw_port: int = 8080,
    proxy_host: str = "192.168.1.7",
    proxy_port: int = 8444,
    sni: str = "voice-direct.chotdiy.store",
    cert_path: Path = DEFAULT_CERT,
    ca_file: str = "/etc/ssl/cert.pem",
) -> dict:
    gw = check_gateway(gw_port)
    px = check_proxy(proxy_host, proxy_port, sni, ca_file=ca_file)
    cert = check_cert_days(cert_path)
    lan = check_lan_ip(proxy_host)
    overall = gw["ok"] and px["ok"] and cert["ok"] and lan["ok"]
    return {
        "ts_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "ok": overall,
        "gateway": gw,
        "proxy": px,
        "cert": cert,
        "lan": lan,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--gw-port", type=int, default=8080)
    ap.add_argument("--proxy-host", default="192.168.1.7")
    ap.add_argument("--proxy-port", type=int, default=8444)
    ap.add_argument("--sni", default="voice-direct.chotdiy.store")
    ap.add_argument("--cert", type=Path, default=DEFAULT_CERT)
    ap.add_argument("--ca-file", default="/etc/ssl/cert.pem")
    ap.add_argument("--out-log", type=Path, default=DEFAULT_LOG)
    args = ap.parse_args(argv)
    res = run_health_check(
        gw_port=args.gw_port,
        proxy_host=args.proxy_host,
        proxy_port=args.proxy_port,
        sni=args.sni,
        cert_path=args.cert,
        ca_file=args.ca_file,
    )
    args.out_log.parent.mkdir(parents=True, exist_ok=True)
    with open(args.out_log, "a", encoding="utf-8") as f:
        f.write(json.dumps(res) + "\n")
    print(json.dumps(res))
    return 0 if res["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
