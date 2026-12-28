#!/usr/bin/env python3
"""Production stdlib + openssl ACME v2 DNS-01 client (RSA-2048 RS256 account key).

Scoped strictly to voice-direct.chotdiy.store by default.
Private keys are always created/written with chmod 0600.
"""
from __future__ import annotations

import base64
import hashlib
import json
import os
import subprocess
import time
import urllib.error
import urllib.request
from pathlib import Path

LE_DIRECTORY = "https://acme-v02.api.letsencrypt.org/directory"
ALLOWED_DOMAIN = "voice-direct.chotdiy.store"


def b64u(data: bytes) -> str:
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode("ascii")


def run_openssl(args: list[str], input_bytes: bytes | None = None) -> bytes:
    p = subprocess.run(
        ["openssl"] + args,
        input=input_bytes,
        capture_output=True,
        check=True,
    )
    return p.stdout


def extract_rsa_jwk(key_path: Path) -> dict:
    txt = run_openssl(["rsa", "-in", str(key_path), "-noout", "-text"]).decode("utf-8")
    mod_hex: list[str] = []
    in_mod = False
    exp_val: bytes | None = None
    for line in txt.splitlines():
        s = line.strip()
        if s.startswith("modulus:"):
            in_mod = True
            continue
        if s.startswith("publicExponent:"):
            in_mod = False
            exp_int = int(s.split()[1])
            exp_val = exp_int.to_bytes((exp_int.bit_length() + 7) // 8, "big")
            continue
        if in_mod:
            mod_hex.append(s.replace(":", ""))
    mod_bytes = bytes.fromhex("".join(mod_hex))
    while mod_bytes and mod_bytes[0] == 0:
        mod_bytes = mod_bytes[1:]
    if not exp_val:
        raise RuntimeError("failed_to_parse_rsa_public_exponent")
    return {"e": b64u(exp_val), "kty": "RSA", "n": b64u(mod_bytes)}


def jwk_thumbprint(jwk: dict) -> str:
    canonical = json.dumps(jwk, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return b64u(hashlib.sha256(canonical).digest())


class AcmeClient:
    def __init__(self, acct_key: Path, acct_url: str | None = None, directory_url: str = LE_DIRECTORY):
        self.acct_key = acct_key
        self.jwk = extract_rsa_jwk(acct_key)
        self.thumbprint = jwk_thumbprint(self.jwk)
        self.acct_url = acct_url
        with urllib.request.urlopen(directory_url, timeout=20) as r:
            self.directory = json.loads(r.read().decode("utf-8"))
        self.nonce = self._new_nonce()

    def _new_nonce(self) -> str:
        req = urllib.request.Request(self.directory["newNonce"], method="HEAD")
        with urllib.request.urlopen(req, timeout=20) as r:
            return r.headers["Replay-Nonce"]

    def post(self, url: str, payload: dict | None, use_jwk: bool = False):
        protected: dict = {"alg": "RS256", "nonce": self.nonce, "url": url}
        if use_jwk:
            protected["jwk"] = self.jwk
        else:
            if not self.acct_url:
                raise RuntimeError("acct_url_not_set")
            protected["kid"] = self.acct_url
        prot_b64 = b64u(json.dumps(protected, separators=(",", ":")).encode("utf-8"))
        pay_b64 = "" if payload is None else b64u(json.dumps(payload, separators=(",", ":")).encode("utf-8"))
        signing_input = f"{prot_b64}.{pay_b64}".encode("ascii")
        sig = run_openssl(["dgst", "-sha256", "-sign", str(self.acct_key)], input_bytes=signing_input)
        body = json.dumps({"protected": prot_b64, "payload": pay_b64, "signature": b64u(sig)}).encode("utf-8")
        req = urllib.request.Request(
            url,
            data=body,
            headers={"Content-Type": "application/jose+json", "User-Agent": "NemoDirectACME/1.0"},
            method="POST",
        )
        try:
            with urllib.request.urlopen(req, timeout=30) as r:
                self.nonce = r.headers.get("Replay-Nonce") or self._new_nonce()
                return r.status, dict(r.headers), r.read()
        except urllib.error.HTTPError as e:
            self.nonce = e.headers.get("Replay-Nonce") or self._new_nonce()
            err_body = e.read().decode("utf-8", errors="replace")
            raise RuntimeError(f"acme_http_{e.code}: {err_body[:400]}") from e


def init_order(
    domain: str,
    work_dir: Path,
    out_dir: Path,
    *,
    allowed_domain: str = ALLOWED_DOMAIN,
    directory_url: str = LE_DIRECTORY,
) -> dict:
    if domain != allowed_domain:
        raise ValueError(f"acme_domain_not_allowed: {domain}")
    work_dir.mkdir(parents=True, exist_ok=True)
    out_dir.mkdir(parents=True, exist_ok=True)
    os.chmod(work_dir, 0o700)
    os.chmod(out_dir, 0o700)

    acct_key = work_dir / "account.key"
    if not acct_key.exists():
        run_openssl(["genrsa", "-out", str(acct_key), "2048"])
    os.chmod(acct_key, 0o600)

    domain_key = out_dir / "privkey.pem"
    if not domain_key.exists():
        run_openssl(["ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", str(domain_key)])
    os.chmod(domain_key, 0o600)

    csr_der = work_dir / "domain.csr.der"
    ext_cfg = work_dir / "csr.cnf"
    ext_cfg.write_text(
        "[req]\n"
        "distinguished_name = dn\n"
        "req_extensions = req_ext\n"
        "prompt = no\n"
        "[dn]\n"
        f"CN = {domain}\n"
        "[req_ext]\n"
        f"subjectAltName = DNS:{domain}\n",
        encoding="utf-8",
    )
    run_openssl([
        "req", "-new", "-key", str(domain_key), "-out", str(csr_der),
        "-outform", "DER", "-config", str(ext_cfg),
    ])

    client = AcmeClient(acct_key, directory_url=directory_url)
    _, hdrs, _ = client.post(
        client.directory["newAccount"],
        {"termsOfServiceAgreed": True},
        use_jwk=True,
    )
    acct_url = hdrs.get("Location") or hdrs.get("location")
    if not acct_url:
        raise RuntimeError("missing_account_location_header")
    client.acct_url = acct_url

    _, hdrs, raw = client.post(
        client.directory["newOrder"],
        {"identifiers": [{"type": "dns", "value": domain}]},
    )
    order_url = hdrs.get("Location") or hdrs.get("location")
    order = json.loads(raw.decode("utf-8"))
    authz_url = order["authorizations"][0]

    _, _, authz_raw = client.post(authz_url, None)
    authz = json.loads(authz_raw.decode("utf-8"))
    dns_chal = next(c for c in authz["challenges"] if c["type"] == "dns-01")
    key_auth = f"{dns_chal['token']}.{client.thumbprint}"
    txt_val = b64u(hashlib.sha256(key_auth.encode("ascii")).digest())

    state = {
        "domain": domain,
        "account_url": acct_url,
        "order_url": order_url,
        "finalize_url": order["finalize"],
        "authz_url": authz_url,
        "challenge_url": dns_chal["url"],
        "txt_name": f"_acme-challenge.{domain}",
        "txt_value": txt_val,
        "authz_status": authz["status"],
        "challenge_status": dns_chal["status"],
    }
    state_path = work_dir / "state.json"
    state_path.write_text(json.dumps(state, indent=2) + "\n", encoding="utf-8")
    os.chmod(state_path, 0o600)
    return {
        "txt_name": state["txt_name"],
        "txt_value": state["txt_value"],
        "authz_status": state["authz_status"],
        "order_status": order["status"],
        "privkey": str(domain_key),
    }


def finish_order(
    work_dir: Path,
    out_dir: Path,
    *,
    allowed_domain: str = ALLOWED_DOMAIN,
    directory_url: str = LE_DIRECTORY,
) -> dict:
    state = json.loads((work_dir / "state.json").read_text(encoding="utf-8"))
    if state.get("domain") != allowed_domain:
        raise ValueError(f"acme_domain_not_allowed: {state.get('domain')}")
    acct_key = work_dir / "account.key"
    client = AcmeClient(acct_key, acct_url=state["account_url"], directory_url=directory_url)

    if state.get("challenge_status") != "valid":
        client.post(state["challenge_url"], {})
        deadline = time.monotonic() + 180
        while time.monotonic() < deadline:
            _, _, raw = client.post(state["authz_url"], None)
            authz = json.loads(raw.decode("utf-8"))
            st = authz["status"]
            if st == "valid":
                break
            if st == "invalid":
                raise RuntimeError(f"acme_authorization_invalid: {st}")
            time.sleep(3)
        else:
            raise RuntimeError("acme_authorization_timeout")

    csr_bytes = (work_dir / "domain.csr.der").read_bytes()
    _, _, fin_raw = client.post(state["finalize_url"], {"csr": b64u(csr_bytes)})
    order = json.loads(fin_raw.decode("utf-8"))
    deadline = time.monotonic() + 120
    while order["status"] not in ("valid", "invalid") and time.monotonic() < deadline:
        time.sleep(2)
        _, _, o_raw = client.post(state["order_url"], None)
        order = json.loads(o_raw.decode("utf-8"))
    if order["status"] != "valid":
        raise RuntimeError(f"acme_order_failed: {order.get('status')}")

    _, _, cert_pem = client.post(order["certificate"], None)
    out_dir.mkdir(parents=True, exist_ok=True)
    os.chmod(out_dir, 0o700)
    fullchain = out_dir / "fullchain.pem"
    fullchain.write_bytes(cert_pem)
    os.chmod(fullchain, 0o644)
    return {
        "ok": True,
        "fullchain": str(fullchain),
        "privkey": str(out_dir / "privkey.pem"),
        "bytes": len(cert_pem),
    }
