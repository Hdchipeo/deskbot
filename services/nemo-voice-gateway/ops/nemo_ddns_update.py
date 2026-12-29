#!/usr/bin/env python3
"""Least-privilege Cloudflare DDNS updater for Nemo Direct Gateway Production v1.0.

Scoped strictly to ONE DNS-only A record: voice-direct.chotdiy.store (TTL 120, proxied=false).
Cross-checks two independent public IPv4 sources, rejects RFC1918/invalid addresses,
and stores only a SHA-256 fingerprint of the last pushed IP (never logs raw home IP).
"""
from __future__ import annotations

import argparse
import hashlib
import ipaddress
import json
import os
import sys
import urllib.error
import urllib.request
from pathlib import Path

HOSTNAME = "voice-direct.chotdiy.store"
DEFAULT_TTL = 120
IP_CHECK_URLS = ("https://api.ipify.org", "https://ipv4.icanhazip.com")
DEFAULT_STATE_FILE = Path.home() / ".config/nemo-voice-gateway/direct-prod/ddns_state.json"


def validate_public_ipv4(raw: str) -> str:
    s = raw.strip()
    try:
        ip = ipaddress.ip_address(s)
    except ValueError as exc:
        raise ValueError("invalid_ipv4_response") from exc
    if ip.version != 4 or not ip.is_global:
        raise ValueError("non_global_or_non_ipv4")
    return s


def hash_ip(ip_str: str) -> str:
    return hashlib.sha256(ip_str.encode("ascii")).hexdigest()[:16]


def fetch_verified_wan_ipv4(fetcher=None) -> str:
    if fetcher is None:
        def fetcher(url: str) -> str:
            req = urllib.request.Request(url, headers={"User-Agent": "NemoDirectDDNS/1.0"})
            with urllib.request.urlopen(req, timeout=8) as r:
                return r.read().decode("utf-8")
    ip1 = validate_public_ipv4(fetcher(IP_CHECK_URLS[0]))
    ip2 = validate_public_ipv4(fetcher(IP_CHECK_URLS[1]))
    if ip1 != ip2:
        raise ValueError("wan_ipv4_sources_disagree")
    return ip1


def load_state(state_file: Path) -> dict:
    if not state_file.is_file():
        return {}
    try:
        data = json.loads(state_file.read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else {}
    except Exception:
        return {}


def save_state(state_file: Path, record_id: str, ip_sha16: str, hostname: str) -> None:
    state_file.parent.mkdir(parents=True, exist_ok=True)
    tmp = state_file.with_suffix(".tmp")
    payload = {
        "hostname": hostname,
        "record_id": record_id,
        "ip_sha16": ip_sha16,
    }
    tmp.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    os.chmod(tmp, 0o600)
    os.replace(tmp, state_file)


def cf_request(method: str, path: str, token: str, body: dict | None = None) -> dict:
    url = f"https://api.cloudflare.com/client/v4{path}"
    data = None if body is None else json.dumps(body).encode("utf-8")
    req = urllib.request.Request(
        url,
        data=data,
        method=method,
        headers={
            "Authorization": f"Bearer {token}",
            "Content-Type": "application/json",
            "User-Agent": "NemoDirectDDNS/1.0",
        },
    )
    with urllib.request.urlopen(req, timeout=15) as r:
        res = json.loads(r.read().decode("utf-8"))
    if not res.get("success"):
        raise RuntimeError(f"cf_api_error: {res.get('errors')}")
    return res


def update_ddns(
    *,
    zone_id: str,
    api_token: str,
    hostname: str = HOSTNAME,
    state_file: Path = DEFAULT_STATE_FILE,
    dry_run: bool = False,
    wan_fetcher=None,
    api_caller=cf_request,
) -> dict:
    if hostname != HOSTNAME:
        raise ValueError(f"ddns_hostname_not_allowed: {hostname}")
    wan_ip = fetch_verified_wan_ipv4(wan_fetcher)
    ip_fp = hash_ip(wan_ip)
    state = load_state(state_file)

    if state.get("ip_sha16") == ip_fp and state.get("hostname") == hostname and state.get("record_id"):
        return {"action": "noop", "hostname": hostname, "ip_sha16": ip_fp, "record_id": state["record_id"]}

    if dry_run:
        return {"action": "dry_run_would_update", "hostname": hostname, "ip_sha16": ip_fp}

    if not zone_id or not api_token:
        raise ValueError("missing_cloudflare_credentials")

    q = api_caller("GET", f"/zones/{zone_id}/dns_records?type=A&name={hostname}", api_token, None)
    existing = q.get("result") or []
    payload = {
        "type": "A",
        "name": hostname,
        "content": wan_ip,
        "ttl": DEFAULT_TTL,
        "proxied": False,
        "comment": "Nemo Direct Gateway Production v1.0 (Mac mini M4, DNS-only)",
    }
    if existing:
        rec = existing[0]
        rec_id = rec["id"]
        if rec.get("content") == wan_ip and rec.get("proxied") is False and rec.get("ttl") == DEFAULT_TTL:
            save_state(state_file, rec_id, ip_fp, hostname)
            return {"action": "synced_state", "hostname": hostname, "ip_sha16": ip_fp, "record_id": rec_id}
        upd = api_caller("PUT", f"/zones/{zone_id}/dns_records/{rec_id}", api_token, payload)
        rec_id = upd["result"]["id"]
        save_state(state_file, rec_id, ip_fp, hostname)
        return {"action": "updated", "hostname": hostname, "ip_sha16": ip_fp, "record_id": rec_id}

    crt = api_caller("POST", f"/zones/{zone_id}/dns_records", api_token, payload)
    rec_id = crt["result"]["id"]
    save_state(state_file, rec_id, ip_fp, hostname)
    return {"action": "created", "hostname": hostname, "ip_sha16": ip_fp, "record_id": rec_id}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--state-file", type=Path, default=DEFAULT_STATE_FILE)
    args = ap.parse_args(argv)
    try:
        res = update_ddns(
            zone_id=os.environ.get("CF_ZONE_ID", "").strip(),
            api_token=os.environ.get("CF_DNS_API_TOKEN", "").strip(),
            state_file=args.state_file,
            dry_run=args.dry_run,
        )
        print(json.dumps({"ok": True, **res}))
        return 0
    except Exception as exc:
        print(json.dumps({"ok": False, "error": f"{type(exc).__name__}: {exc}"}), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
