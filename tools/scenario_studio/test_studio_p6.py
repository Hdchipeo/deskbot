#!/usr/bin/env python3
"""Unit & HTTP API tests for P6 Scenario Studio Graphics V2 catalog & staging contract."""

from __future__ import annotations

import json
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from pathlib import Path

import sys

STUDIO_DIR = Path(__file__).resolve().parent
if str(STUDIO_DIR) not in sys.path:
    sys.path.insert(0, str(STUDIO_DIR))

from graphics_v2_catalog import (  # noqa: E402
    GraphicsV2Catalog,
    StagingManager,
    StudioError,
    validate_psram_policy,
)
import server as studio_server  # noqa: E402


class TestGraphicsV2CatalogAndStaging(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.staging_dir = Path(self.tmp.name) / "staging"
        self.catalog = GraphicsV2Catalog()
        self.mgr = StagingManager(self.catalog, self.staging_dir)

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def test_catalog_counts_and_relative_paths(self) -> None:
        summary = self.catalog.load_summary()
        self.assertEqual(summary["bundle_id"], "nemo-graphics-v2-p5f-rc1")
        self.assertEqual(len(summary["props"]), 100)
        self.assertEqual(len(summary["animations"]), 40)
        self.assertEqual(len(summary["foley"]), 80)
        self.assertEqual(summary["counts"]["props_approved"], 20)
        self.assertEqual(summary["counts"]["props_review_required"], 80)
        self.assertEqual(summary["reserved_animations"][0]["id"], "s16_focus_timer")
        self.assertEqual(summary["device_hardware_fps_gate"], "FAIL_HELD_TO_P7")
        # Ensure thumbnails and audio review files resolve for all 100 props
        missing_thumbs = [p["id"] for p in summary["props"] if not p["has_thumbnail"]]
        self.assertEqual(missing_thumbs, [])
        self.assertIsNotNone(self.catalog.resolve_thumbnail("p001"))
        self.assertIsNone(self.catalog.resolve_thumbnail("../../etc/passwd"))
        self.assertIsNotNone(self.catalog.resolve_audio("s01_morning_coffee", "mix"))
        self.assertIsNone(self.catalog.resolve_audio("s01_morning_coffee", "invalid_stem"))

    def test_psram_budget_validation(self) -> None:
        ok = validate_psram_policy(217.3)
        self.assertTrue(ok["ok"])
        self.assertEqual(ok["required_reserve_kib"], 160.0)
        over = validate_psram_policy(290.0)
        self.assertFalse(over["ok"])
        low_res = validate_psram_policy(180.0, min_reserve_kib=128.0)
        self.assertFalse(low_res["ok"])
        dma = validate_psram_policy(180.0, psram_dma_direct=True)
        self.assertFalse(dma["ok"])
        nocrc = validate_psram_policy(180.0, full_crc32=False)
        self.assertFalse(nocrc["ok"])

    def test_rbac_user_vs_admin(self) -> None:
        with self.assertRaises(StudioError) as ctx:
            self.mgr.create_draft(role="user", device_id="deskbot-01", anim_ids=["s01_morning_coffee"])
        self.assertEqual(ctx.exception.status, 403)
        # User can save device preferences (enable/disable/mixer)
        res = self.mgr.save_device_prefs("deskbot-01", {"enabled_scenarios": ["s01_morning_coffee"], "voice_duck_db": -12}, role="user")
        self.assertTrue(res["ok"])
        self.assertEqual(res["device_prefs"]["voice_duck_db"], -12)

    def test_approved_only_blocks_review_required(self) -> None:
        # s13_plant_care uses review_required props/anim
        self.mgr.create_draft(role="admin", device_id="deskbot-01", anim_ids=["s13_plant_care"])
        val = self.mgr.validate_draft(role="admin")
        self.assertFalse(val["last_validation"]["approved_only_ok"])
        self.assertEqual(val["state"], "draft")
        with self.assertRaises(StudioError) as ctx:
            self.mgr.publish_staging(role="admin")
        self.assertEqual(ctx.exception.status, 422)
        self.assertEqual(ctx.exception.code, "unapproved_asset_blocked")

    def test_full_draft_validate_publish_ack_conflict_rollback(self) -> None:
        d = self.mgr.create_draft(role="admin", device_id="deskbot-01", anim_ids=["s01_morning_coffee"], owner_id="admin_a")
        rev = d["revision"]
        self.assertEqual(d["state"], "draft")
        # 409 conflict on stale expected_revision
        with self.assertRaises(StudioError) as ctx:
            self.mgr.validate_draft(role="admin", expected_revision=rev + 99)
        self.assertEqual(ctx.exception.status, 409)

        val = self.mgr.validate_draft(role="admin", expected_revision=rev)
        self.assertTrue(val["last_validation"]["ok"])
        self.assertEqual(val["state"], "validated")

        # Ownership check
        with self.assertRaises(StudioError) as ctx:
            self.mgr.publish_staging(role="admin", owner_id="other_admin", expected_revision=rev)
        self.assertEqual(ctx.exception.status, 403)

        pub = self.mgr.publish_staging(role="admin", owner_id="admin_a", expected_revision=rev)
        self.assertEqual(pub["state"], "staging_published_awaiting_ack")
        ticket = pub["active_ticket"]
        self.assertFalse(ticket["applied"])

        # Mismatched ACK rejected
        with self.assertRaises(StudioError) as ctx:
            self.mgr.record_device_ack(
                device_id="deskbot-99",
                file_id=ticket["file_id"],
                dst_path=ticket["dst_path"],
                revision=ticket["revision"],
                sha256=ticket["bundle_sha256"],
            )
        self.assertEqual(ctx.exception.status, 409)
        self.assertEqual(self.mgr.status("deskbot-01")["state"], "staging_published_awaiting_ack")

        # Exact matching ACK transitions to applied
        applied = self.mgr.record_device_ack(
            device_id=ticket["device_id"],
            file_id=ticket["file_id"],
            dst_path=ticket["dst_path"],
            revision=ticket["revision"],
            sha256=ticket["bundle_sha256"],
        )
        self.assertEqual(applied["state"], "applied")
        self.assertTrue(applied["active_ticket"]["applied"])

        # Cancel & Rollback keep V2 OFF
        cancelled = self.mgr.cancel(role="user", reason="voice_preemption")
        self.assertEqual(cancelled["state"], "cancelled")
        rb = self.mgr.rollback(role="admin", reason="test_rollback")
        self.assertEqual(rb["state"], "rolled_back")
        self.assertEqual(rb["default_runtime_v2"], "OFF")
        self.assertIsNone(rb["applied_revision"])

    def test_http_endpoints(self) -> None:
        class DummyUdp:
            def __init__(self) -> None:
                self.packets: list[bytes] = []

            def send(self, payload: bytes) -> int:
                self.packets.append(payload)
                return len(payload)

        udp = DummyUdp()
        srv = studio_server.ThreadingHTTPServer(("127.0.0.1", 0), studio_server.make_handler(udp, self.catalog, self.mgr))
        port = srv.server_address[1]
        t = threading.Thread(target=srv.serve_forever, daemon=True)
        t.start()
        try:
            with urllib.request.urlopen(f"http://127.0.0.1:{port}/api/v2/catalog") as r:
                self.assertEqual(r.status, 200)
                data = json.loads(r.read().decode("utf-8"))
                self.assertEqual(len(data["props"]), 100)
                self.assertEqual(len(data["animations"]), 40)

            req = urllib.request.Request(
                f"http://127.0.0.1:{port}/api/v2/staging/draft",
                data=json.dumps({"device_id": "deskbot-01", "anim_ids": ["s01_morning_coffee"]}).encode("utf-8"),
                headers={"Content-Type": "application/json", "X-Studio-Role": "user"},
                method="POST",
            )
            with self.assertRaises(urllib.error.HTTPError) as err:
                urllib.request.urlopen(req)
            self.assertEqual(err.exception.code, 403)
            err.exception.close()
        finally:
            srv.shutdown()
            srv.server_close()

    def test_p7_ui_locks_and_mock_ack_gate(self) -> None:
        html = (STUDIO_DIR / "static" / "index.html").read_text(encoding="utf-8")
        self.assertIn('id="v2PublishBtn"', html)
        self.assertIn('id="v2MockAckToggle"', html)
        self.assertIn("Mock/Test ACK (dev only)", html)
        self.assertIn("Publish locked:", html)


if __name__ == "__main__":
    unittest.main()
