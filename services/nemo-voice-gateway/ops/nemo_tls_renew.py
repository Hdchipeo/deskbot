#!/usr/bin/env python3
"""Automated Let's Encrypt DNS-01 TLS renewal helper for voice-direct.chotdiy.store.

- Renews only when certificate has < 30 days remaining (or --force is passed).
- Scoped strictly to _acme-challenge.voice-direct.chotdiy.store TXT record.
- Guarantees TXT cleanup in finally: even if issuance fails.
- Validates certificate chain via openssl before atomic swap.
- Sends SIGHUP to tls_proxy PID for zero-downtime hot-reload.
"""
from __future__ import annotations

import argparse
import datetime
import json
import os
import re
import signal
import subprocess
import sys
import tempfile
from pathlib import Path

HOSTNAME = "voice-direct.chotdiy.store"
DEFAULT_TLS_DIR = Path.home() / ".config/nemo-voice-gateway/direct-prod/tls"
DEFAULT_RENEW_DAYS = 30


def parse_cert_days_remaining(cert_path: Path, now_utc: datetime.datetime | None = None) -> float:
    out = subprocess.check_output(
        ["openssl", "x509", "-in", str(cert_path), "-noout", "-enddate"],
        text=True,
    ).strip()
    if not out.startswith("notAfter="):
        raise ValueError(f"unexpected_enddate_output: {out}")
    date_str = out.split("=", 1)[1].strip()
    # OpenSSL prints e.g. 'Mar 28 16:12:48 2027 GMT'
    end_dt = datetime.datetime.strptime(date_str, "%b %d %H:%M:%S %Y %Z").replace(
        tzinfo=datetime.timezone.utc
    )
    now = now_utc or datetime.datetime.now(datetime.timezone.utc)
    return (end_dt - now).total_seconds() / 86400.0


def verify_fullchain_pem(fullchain_path: Path, ca_file: str = "/etc/ssl/cert.pem") -> bool:
    pem = fullchain_path.read_text(encoding="utf-8")
    certs = re.findall(r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----\s*", pem, re.S)
    if not certs:
        return False
    with tempfile.TemporaryDirectory() as td:
        leaf = Path(td) / "leaf.pem"
        chain = Path(td) / "chain.pem"
        leaf.write_text(certs[0], encoding="utf-8")
        chain.write_text("".join(certs[1:]), encoding="utf-8")
        cmd = ["openssl", "verify", "-CAfile", ca_file]
        if len(certs) > 1:
            cmd += ["-untrusted", str(chain)]
        cmd.append(str(leaf))
        proc = subprocess.run(cmd, capture_output=True, text=True)
        return proc.returncode == 0


def reload_proxy_sighup(pid_file: Path | None = None, port: int = 8444) -> list[int]:
    pids: list[int] = []
    if pid_file and pid_file.is_file():
        raw = pid_file.read_text(encoding="utf-8").strip()
        if raw.isdigit():
            pids.append(int(raw))
    if not pids:
        proc = subprocess.run(
            ["lsof", f"-tiTCP:{port}", "-sTCP:LISTEN"],
            capture_output=True, text=True,
        )
        for tok in proc.stdout.split():
            if tok.isdigit():
                pids.append(int(tok))
    signaled: list[int] = []
    for pid in pids:
        try:
            os.kill(pid, signal.SIGHUP)
            signaled.append(pid)
        except ProcessLookupError:
            pass
    return signaled


def atomic_install_cert(src_fullchain: Path, src_privkey: Path, dst_dir: Path) -> None:
    dst_dir.mkdir(parents=True, exist_ok=True)
    os.chmod(dst_dir, 0o700)
    tmp_cert = dst_dir / "fullchain.pem.tmp"
    tmp_key = dst_dir / "privkey.pem.tmp"
    tmp_cert.write_bytes(src_fullchain.read_bytes())
    tmp_key.write_bytes(src_privkey.read_bytes())
    os.chmod(tmp_cert, 0o644)
    os.chmod(tmp_key, 0o600)
    if not verify_fullchain_pem(tmp_cert):
        tmp_cert.unlink(missing_ok=True)
        tmp_key.unlink(missing_ok=True)
        raise RuntimeError("new_certificate_chain_verification_failed")
    os.replace(tmp_cert, dst_dir / "fullchain.pem")
    os.replace(tmp_key, dst_dir / "privkey.pem")


def run_renewal_cycle(
    *,
    tls_dir: Path,
    renew_days: int = DEFAULT_RENEW_DAYS,
    force: bool = False,
    check_only: bool = False,
    acme_issuer=None,
    txt_creator=None,
    txt_deleter=None,
    reloader=None,
    days_fn=parse_cert_days_remaining,
) -> dict:
    cert_path = tls_dir / "fullchain.pem"
    days_left = None
    if cert_path.is_file():
        days_left = round(days_fn(cert_path), 2)
        if not force and days_left >= renew_days:
            return {"action": "skip_valid", "days_remaining": days_left, "renew_threshold_days": renew_days}
    if check_only:
        return {"action": "renewal_needed" if (days_left is None or days_left < renew_days) else "ok", "days_remaining": days_left}

    if acme_issuer is None or txt_creator is None or txt_deleter is None:
        raise RuntimeError("acme_or_dns_hooks_missing")

    txt_name = f"_acme-challenge.{HOSTNAME}"
    txt_id = None
    try:
        challenge = acme_issuer("init", HOSTNAME)
        txt_id = txt_creator(txt_name, challenge["txt_value"])
        issued = acme_issuer("finish", HOSTNAME)
        atomic_install_cert(Path(issued["fullchain"]), Path(issued["privkey"]), tls_dir)
        signaled = reloader() if reloader else []
        return {
            "action": "renewed",
            "previous_days_remaining": days_left,
            "signaled_pids": signaled,
        }
    finally:
        if txt_id is not None:
            txt_deleter(txt_id)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tls-dir", type=Path, default=DEFAULT_TLS_DIR)
    ap.add_argument("--renew-days", type=int, default=DEFAULT_RENEW_DAYS)
    ap.add_argument("--check-only", action="store_true")
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args(argv)
    try:
        res = run_renewal_cycle(
            tls_dir=args.tls_dir,
            renew_days=args.renew_days,
            force=args.force,
            check_only=args.check_only,
        )
        print(json.dumps({"ok": True, **res}))
        return 0
    except Exception as exc:
        print(json.dumps({"ok": False, "error": f"{type(exc).__name__}: {exc}"}), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
