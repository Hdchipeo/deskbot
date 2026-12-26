import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

import {
  handleOwnerGraphicsV2,
  resetGraphicsV2StateForTests,
} from "../src/nemo_graphics_v2_api.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));

const ADMIN_ENV = { DASHBOARD_ADMIN_KEY: "test-admin-secret-key" };
const DEV_A = { device_id: "deskbot-01", owner_user_id: "u1" };
const DEV_B = { device_id: "deskbot-02", owner_user_id: "u2" };
const USER_AUTH = { userId: "u1", role: "user" };

function req(path, method = "GET", body = null, headers = {}) {
  const init = { method, headers: { ...headers } };
  if (body !== null) {
    init.headers["Content-Type"] = "application/json";
    init.body = JSON.stringify(body);
  }
  return new Request(`https://deskbot.chotdiy.store${path}`, init);
}

test("graphics V2 catalog exposes 100/40/80, default OFF, and per-device prefs", async () => {
  resetGraphicsV2StateForTests();
  const r = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/catalog"),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/catalog",
  });
  assert.equal(r.status, 200);
  const data = await r.json();
  assert.equal(data.bundle_id, "nemo-graphics-v2-p5f-rc1");
  assert.equal(data.props.length, 100);
  assert.equal(data.animations.length, 40);
  assert.equal(data.foley_summary.total, 80);
  assert.equal(data.staging.default_runtime_v2, "OFF");
  assert.equal(data.device_hardware_fps_gate, "FAIL_HELD_TO_P7");
  assert.equal(data.role, "user");

  // User can update prefs on their own device without affecting DEV_B
  const p = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/prefs", "PATCH", {
      enabled_scenarios: ["s01_morning_coffee", "s17_workout", "non_existent"],
      voice_duck_db: -18,
      mixer: { ambience: -12 },
    }),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/prefs",
  });
  assert.equal(p.status, 200);
  const pd = await p.json();
  assert.deepEqual(pd.device_prefs.enabled_scenarios, ["s01_morning_coffee", "s17_workout"]);
  assert.equal(pd.device_prefs.voice_duck_db, -18);

  // DEV_B remains isolated
  const b = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-02/graphics-v2/catalog"),
    env: ADMIN_ENV,
    auth: { userId: "u2", role: "user" },
    device: DEV_B,
    subPath: "/graphics-v2/catalog",
  });
  const bd = await b.json();
  assert.deepEqual(bd.device_prefs.enabled_scenarios, ["s01_morning_coffee"]);
  assert.equal(bd.device_prefs.voice_duck_db, -12);
});

test("RBAC blocks regular user from admin staging draft/validate/publish/rollback", async () => {
  resetGraphicsV2StateForTests();
  for (const op of ["draft", "validate", "publish", "rollback"]) {
    const r = await handleOwnerGraphicsV2({
      request: req(`/api/v1/devices/deskbot-01/graphics-v2/staging/${op}`, "POST", { anim_ids: ["s01_morning_coffee"] }),
      env: ADMIN_ENV,
      auth: USER_AUTH,
      device: DEV_A,
      subPath: `/graphics-v2/staging/${op}`,
    });
    assert.equal(r.status, 403, `${op} must reject regular user with 403`);
  }
});

test("approved-only guard blocks review_required scenes with HTTP 422", async () => {
  resetGraphicsV2StateForTests();
  const hdr = { "X-Nemo-Admin-Key": ADMIN_ENV.DASHBOARD_ADMIN_KEY };
  const d = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/draft", "POST", { anim_ids: ["s13_plant_care"] }, hdr),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/draft",
  });
  assert.equal(d.status, 200);
  const v = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/validate", "POST", {}, hdr),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/validate",
  });
  const vd = await v.json();
  assert.equal(vd.staging.last_validation.approved_only_ok, false);
  const p = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/publish", "POST", {}, hdr),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/publish",
  });
  assert.equal(p.status, 422);
  const pd = await p.json();
  assert.equal(pd.code, "unapproved_asset_blocked");
});

test("full draft -> validate -> 409 conflict -> publish -> bad ACK 409 -> exact ACK -> rollback", async () => {
  resetGraphicsV2StateForTests();
  const hdr = { "X-Nemo-Admin-Key": ADMIN_ENV.DASHBOARD_ADMIN_KEY };

  const d = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/draft", "POST", { anim_ids: ["s01_morning_coffee"] }, hdr),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/draft",
  });
  const dd = await d.json();
  const rev = dd.staging.revision;
  assert.equal(dd.staging.state, "draft");

  // Stale revision conflict
  const stale = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/validate", "POST", { expected_revision: rev + 5 }, hdr),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/validate",
  });
  assert.equal(stale.status, 409);

  // Valid validate & publish
  await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/validate", "POST", { expected_revision: rev }, hdr),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/validate",
  });
  const pub = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/publish", "POST", { expected_revision: rev }, hdr),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/publish",
  });
  const pubd = await pub.json();
  assert.equal(pubd.staging.state, "staging_published_awaiting_ack");
  const ticket = pubd.staging.active_ticket;
  assert.equal(ticket.applied, false);

  // Mismatched ACK rejected (stays awaiting ACK)
  const badAck = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/ack", "POST", {
      device_id: "deskbot-99",
      file_id: ticket.file_id,
      dst_path: ticket.dst_path,
      revision: ticket.revision,
      sha256: ticket.bundle_sha256,
    }),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/ack",
  });
  assert.equal(badAck.status, 409);

  // Exact matching ACK marks applied
  const okAck = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/ack", "POST", {
      device_id: ticket.device_id,
      file_id: ticket.file_id,
      dst_path: ticket.dst_path,
      revision: ticket.revision,
      sha256: ticket.bundle_sha256,
    }),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/ack",
  });
  const okd = await okAck.json();
  assert.equal(okd.staging.state, "applied");
  assert.equal(okd.staging.applied_revision, rev);

  // Cancel (user allowed for voice preemption) & Admin Rollback keep V2 OFF
  const can = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/cancel", "POST", { reason: "voice_preempt" }),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/cancel",
  });
  assert.equal((await can.json()).staging.state, "cancelled");

  const rb = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/rollback", "POST", {}, hdr),
    env: ADMIN_ENV,
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/staging/rollback",
  });
  const rbd = await rb.json();
  assert.equal(rbd.staging.state, "rolled_back");
  assert.equal(rbd.staging.default_runtime_v2, "OFF");
  assert.equal(rbd.staging.applied_revision, null);
});

test("P7 UI polish removes raw undefined auth badge and locks client publish button", () => {
  const html = fs.readFileSync(path.join(__dirname, "..", "public", "index.html"), "utf8");
  const studioJs = fs.readFileSync(path.join(__dirname, "..", "public", "assets", "studio.js"), "utf8");
  assert.equal(html.includes("${d.mode}: ${d.email}"), false, "authBadge must not interpolate raw mode/email");
  assert.equal(html.includes("id=\"gv2PublishBtn\""), true, "gv2PublishBtn must exist for client lock");
  assert.equal(studioJs.includes("updateGv2PublishLock"), true, "studio.js must lock review_required publish");
  assert.equal(studioJs.includes("Đã khóa publish"), true, "client lock message must be visible");
});
