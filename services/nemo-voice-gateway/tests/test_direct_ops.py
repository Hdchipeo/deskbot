#!/usr/bin/env python3
"""Unit tests for Nemo Direct Gateway Production v1.0 Mac mini M4 ops suite."""
from __future__ import annotations

import datetime
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

OPS_DIR = Path(__file__).resolve().parents[1] / "ops"
sys.path.insert(0, str(OPS_DIR))

import nemo_ddns_update as ddns
import nemo_direct_health as health
import nemo_tls_renew as renew


class DdnsTests(unittest.TestCase):
    def test_validates_public_ipv4_only(self):
        self.assertEqual(ddns.validate_public_ipv4("1.1.1.1\n"), "1.1.1.1")
        for bad in ("192.168.1.7", "10.0.0.1", "127.0.0.1", "100.64.0.1", "2001:db8::1", "not-an-ip"):
            with self.assertRaises(ValueError):
                ddns.validate_public_ipv4(bad)

    def test_rejects_source_disagreement(self):
        vals = iter(["1.1.1.1", "8.8.8.8"])
        with self.assertRaisesRegex(ValueError, "disagree"):
            ddns.fetch_verified_wan_ipv4(lambda _u: next(vals))

    def test_create_noop_and_update_without_leaking_ip(self):
        calls = []

        def fake_cf(method, path, _tok, body):
            calls.append((method, path, body))
            if method == "GET":
                return {"success": True, "result": []} if len(calls) == 1 else {
                    "success": True,
                    "result": [{"id": "rec1", "content": "1.1.1.1", "proxied": False, "ttl": 120}],
                }
            return {"success": True, "result": {"id": "rec1"}}

        with tempfile.TemporaryDirectory() as td:
            sf = Path(td) / "ddns_state.json"
            r1 = ddns.update_ddns(
                zone_id="z1", api_token="t1", state_file=sf,
                wan_fetcher=lambda _u: "1.1.1.1", api_caller=fake_cf,
            )
            self.assertEqual(r1["action"], "created")
            self.assertNotIn("1.1.1.1", sf.read_text())

            # Unchanged IP -> noop (zero API calls)
            before = len(calls)
            r2 = ddns.update_ddns(
                zone_id="z1", api_token="t1", state_file=sf,
                wan_fetcher=lambda _u: "1.1.1.1", api_caller=fake_cf,
            )
            self.assertEqual(r2["action"], "noop")
            self.assertEqual(len(calls), before)

            # Changed IP -> PUT update strictly on rec1
            r3 = ddns.update_ddns(
                zone_id="z1", api_token="t1", state_file=sf,
                wan_fetcher=lambda _u: "8.8.4.4", api_caller=fake_cf,
            )
            self.assertEqual(r3["action"], "updated")
            self.assertNotIn("8.8.4.4", json.dumps(r3))
            self.assertNotIn("8.8.4.4", sf.read_text())

    def test_rejects_other_hostname(self):
        with self.assertRaisesRegex(ValueError, "not_allowed"):
            ddns.update_ddns(zone_id="z1", api_token="t1", hostname="voice.chotdiy.store")


class TlsRenewTests(unittest.TestCase):
    def test_skip_when_valid_and_cleanup_txt_on_failure(self):
        with tempfile.TemporaryDirectory() as td:
            tls_dir = Path(td)
            (tls_dir / "fullchain.pem").write_text("dummy")
            res = renew.run_renewal_cycle(tls_dir=tls_dir, renew_days=30, days_fn=lambda _p: 55.0)
            self.assertEqual(res["action"], "skip_valid")

            deleted = []

            def failing_acme(step, _host):
                if step == "init":
                    return {"txt_value": "abc"}
                raise RuntimeError("acme_boom")

            with self.assertRaisesRegex(RuntimeError, "acme_boom"):
                renew.run_renewal_cycle(
                    tls_dir=tls_dir,
                    renew_days=30,
                    force=True,
                    days_fn=lambda _p: 5.0,
                    acme_issuer=failing_acme,
                    txt_creator=lambda _n, _v: "txt-123",
                    txt_deleter=deleted.append,
                )
            self.assertEqual(deleted, ["txt-123"])

    def test_cf_acme_txt_scoped_and_plists_lint(self):
        with self.assertRaisesRegex(ValueError, "not_allowed"):
            renew.create_cf_acme_txt(
                "_acme-challenge.voice.chotdiy.store", "val",
                zone_id="z1", api_token="t1",
                api_caller=lambda *_a, **_k: {"success": True, "result": {"id": "bad"}},
            )
        calls = []

        def fake_cf(method, path, _tok, body):
            calls.append((method, path, body))
            return {"success": True, "result": {"id": "txt-999"}}

        rid = renew.create_cf_acme_txt(
            "_acme-challenge.voice-direct.chotdiy.store", "tokval",
            zone_id="z1", api_token="t1", api_caller=fake_cf,
        )
        self.assertEqual(rid, "txt-999")
        renew.delete_cf_acme_txt(rid, zone_id="z1", api_token="t1", api_caller=fake_cf)
        self.assertEqual([c[0] for c in calls], ["POST", "DELETE"])
        plists = sorted((OPS_DIR / "launchd").glob("*.plist"))
        self.assertEqual(len(plists), 5)
        for p in plists:
            res = subprocess.run(["plutil", "-lint", str(p)], capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, msg=res.stdout + res.stderr)


class HealthAndLogRotateTests(unittest.TestCase):
    def test_health_flags_missing_cert(self):
        res = health.check_cert_days(Path("/nonexistent/fullchain.pem"))
        self.assertFalse(res["ok"])
        self.assertEqual(res["error"], "cert_missing")

    def test_log_rotate_compresses_and_truncates(self):
        with tempfile.TemporaryDirectory() as td:
            log_dir = Path(td)
            target = log_dir / "nemo-direct-proxy.log"
            target.write_bytes(b"X" * 2048)
            env = {**os.environ, "NEMO_LOG_DIR": str(log_dir), "NEMO_LOG_MAX_BYTES": "1024", "NEMO_LOG_KEEP_GENS": "3"}
            subprocess.run(["bash", str(OPS_DIR / "nemo_log_rotate.sh")], env=env, check=True)
            self.assertEqual(target.stat().st_size, 0)
            self.assertTrue((log_dir / "nemo-direct-proxy.log.1.gz").is_file())


if __name__ == "__main__":
    unittest.main()
