import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { DatabaseSync } from "node:sqlite";
import { fileURLToPath } from "node:url";

import {
  handleOwnerGraphicsV2,
  resetGraphicsV2StateForTests,
  resolveUnifiedFeatureFlags,
} from "../src/nemo_graphics_v2_api.mjs";
import { handleNemoApiRequest } from "../src/nemo_api.mjs";
import { signAccessJwt } from "../src/nemo_auth.mjs";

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

function createSqliteD1(sqlite) {
  const prepare = (sql, params = []) => ({
    bind: (...args) => prepare(sql, args),
    first: async () => sqlite.prepare(sql).get(...params) ?? null,
    all: async () => ({ results: sqlite.prepare(sql).all(...params) }),
    run: async () => ({ meta: { changes: sqlite.prepare(sql).run(...params).changes } }),
  });
  return { prepare };
}

test("U1 D1 migration 0012 persists staging, enforces anti-replay, rejects mock ACK, clears on owner transfer, and broadcasts via DESKBOT_DO", async (t) => {
  const sqlite = new DatabaseSync(":memory:");
  t.after(() => sqlite.close());
  const migDir = path.join(__dirname, "..", "migrations");
  for (const f of fs.readdirSync(migDir).filter((x) => x.endsWith(".sql")).sort()) {
    sqlite.exec(fs.readFileSync(path.join(migDir, f), "utf8"));
  }
  sqlite.exec(`
    INSERT INTO users(id,email,password_hash,created_at,updated_at) VALUES
      ('owner-a','a@example.test','x',0,0),
      ('owner-b','b@example.test','x',0,0);
    INSERT INTO devices(device_id,owner_user_id,ownership_version,device_secret_hash,created_at) VALUES
      ('deskbot-01','owner-a',1,'x',0);
  `);

  const events = [];
  const jwtSecret = "u1-test-jwt-secret-0123456789abcdef";
  const env = {
    GRAPHICS_V2_ENABLED: "true",
    NEMO_DB: createSqliteD1(sqlite),
    NEMO_JWT_SECRET: jwtSecret,
    DASHBOARD_ADMIN_KEY: ADMIN_ENV.DASHBOARD_ADMIN_KEY,
    DESKBOT_DO: {
      getByName: () => ({
        broadcastClientEvent: (ev) => events.push(ev),
      }),
    },
  };
  const ownerAToken = await signAccessJwt(jwtSecret, { sub: "owner-a" });
  const ownerBToken = await signAccessJwt(jwtSecret, { sub: "owner-b" });
  const adminHdr = {
    Authorization: `Bearer ${ownerAToken}`,
    "X-Nemo-Admin-Key": ADMIN_ENV.DASHBOARD_ADMIN_KEY,
  };
  const callApi = (sub, method = "GET", body = null, headers = adminHdr) =>
    handleNemoApiRequest(req(`/api/v1/devices/deskbot-01${sub}`, method, body, headers), env, {});

  // Owner B cannot access Owner A's device
  const forbid = await callApi("/graphics-v2/catalog", "GET", null, { Authorization: `Bearer ${ownerBToken}` });
  assert.equal(forbid.status, 403);

  // Create draft, validate, publish with D1 persistence (clear memory map between calls to prove D1 backing!)
  resetGraphicsV2StateForTests();
  const dr = await (await callApi("/graphics-v2/staging/draft", "POST", { anim_ids: ["s01_morning_coffee"] })).json();
  assert.equal(dr.persistence, "d1_0012");
  const rev = dr.staging.revision;
  resetGraphicsV2StateForTests();
  const vl = await (await callApi("/graphics-v2/staging/validate", "POST", { expected_revision: rev })).json();
  assert.equal(vl.staging.state, "validated");
  const pb = await (await callApi("/graphics-v2/staging/publish", "POST", { expected_revision: rev })).json();
  const ticket = pb.staging.active_ticket;
  assert.equal(events.at(-1)?.event, "staging_published");

  // Reject mock / preview ACK outright on real endpoint
  const mockAck = await callApi("/graphics-v2/staging/ack", "POST", {
    ...ticket,
    sha256: ticket.bundle_sha256,
    mock: true,
  });
  assert.equal(mockAck.status, 400);
  assert.equal((await mockAck.json()).code, "mock_ack_rejected");

  // Reject stale ownership_epoch ACK
  const staleEpoch = await callApi("/graphics-v2/staging/ack", "POST", {
    device_id: ticket.device_id,
    file_id: ticket.file_id,
    dst_path: ticket.dst_path,
    revision: ticket.revision,
    sha256: ticket.bundle_sha256,
    ownership_epoch: 0,
  });
  assert.equal(staleEpoch.status, 409);
  assert.equal((await staleEpoch.json()).code, "ownership_epoch_mismatch");

  // Exact ACK accepted & broadcast via DESKBOT_DO
  const okAck = await callApi("/graphics-v2/staging/ack", "POST", {
    device_id: ticket.device_id,
    file_id: ticket.file_id,
    dst_path: ticket.dst_path,
    revision: ticket.revision,
    sha256: ticket.bundle_sha256,
    ownership_epoch: 1,
  });
  assert.equal(okAck.status, 200);
  assert.equal((await okAck.json()).staging.state, "applied");
  assert.equal(events.at(-1)?.event, "ack_accepted");

  // Replayed ACK rejected with 409 ack_replay
  const replay = await callApi("/graphics-v2/staging/ack", "POST", {
    device_id: ticket.device_id,
    file_id: ticket.file_id,
    dst_path: ticket.dst_path,
    revision: ticket.revision,
    sha256: ticket.bundle_sha256,
    ownership_epoch: 1,
  });
  assert.equal(replay.status, 409);
  assert.equal((await replay.json()).code, "ack_replay");

  // Reconnect sync returns persisted applied revision
  resetGraphicsV2StateForTests();
  const status = await (await callApi("/graphics-v2/staging/status", "GET", null, { Authorization: `Bearer ${ownerAToken}` })).json();
  assert.equal(status.persistence, "d1_0012");
  assert.equal(status.reconnect_sync, true);
  assert.equal(status.staging.applied_revision, rev);

  // Ownership transfer trigger clears prior owner's prefs, staging state & ACK nonces
  // Note: existing Voice trigger automatically increments ownership_version on owner_user_id change.
  sqlite.exec("UPDATE devices SET owner_user_id='owner-b' WHERE device_id='deskbot-01'");
  const bCat = await (await callApi("/graphics-v2/catalog", "GET", null, { Authorization: `Bearer ${ownerBToken}` })).json();
  assert.equal(bCat.staging.revision, 0);
  assert.equal(bCat.staging.state, "idle");
  assert.equal(bCat.staging.applied_revision, null);
  assert.equal(bCat.ownership_epoch, 2);
});

test("U1 verifies all 4 Voice/Graphics feature-flag combinations keep V2 OFF by default", () => {
  const combos = [
    ["false", "false", false, false],
    ["true", "false", true, false],
    ["false", "true", false, true],
    ["true", "true", true, true],
  ];
  for (const [vEnv, gEnv, expV, expG] of combos) {
    const flags = resolveUnifiedFeatureFlags({
      VOICE_GATEWAY_ENABLED: vEnv,
      GRAPHICS_V2_ENABLED: gEnv,
    });
    assert.equal(flags.voice_gateway_enabled, expV);
    assert.equal(flags.graphics_v2_enabled, expG);
    assert.equal(flags.default_runtime_v2, "OFF");
  }
  const defaults = resolveUnifiedFeatureFlags({});
  assert.equal(defaults.voice_gateway_enabled, false);
  assert.equal(defaults.graphics_v2_enabled, false);
  assert.equal(defaults.default_runtime_v2, "OFF");
});

test("U2 production fails closed (503) without D1 0012 and enforces live behavior for all 4 Voice/Graphics flag combos", async () => {
  resetGraphicsV2StateForTests();
  const prodNoD1 = await handleOwnerGraphicsV2({
    request: req("/api/v1/devices/deskbot-01/graphics-v2/catalog"),
    env: { ...ADMIN_ENV, ENVIRONMENT: "production" },
    auth: USER_AUTH,
    device: DEV_A,
    subPath: "/graphics-v2/catalog",
  });
  assert.equal(prodNoD1.status, 503);
  assert.equal((await prodNoD1.json()).code, "persistence_unavailable");

  const hdr = { "X-Nemo-Admin-Key": ADMIN_ENV.DASHBOARD_ADMIN_KEY };
  for (const [voiceFlag, gfxFlag, expectPublishStatus] of [
    ["false", "false", 403],
    ["true", "false", 403],
    ["false", "true", 200],
    ["true", "true", 200],
  ]) {
    resetGraphicsV2StateForTests();
    const env = {
      ...ADMIN_ENV,
      VOICE_GATEWAY_ENABLED: voiceFlag,
      GRAPHICS_V2_ENABLED: gfxFlag,
    };
    const d = await (await handleOwnerGraphicsV2({
      request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/draft", "POST", { anim_ids: ["s01_morning_coffee"] }, hdr),
      env, auth: USER_AUTH, device: DEV_A, subPath: "/graphics-v2/staging/draft",
    })).json();
    await handleOwnerGraphicsV2({
      request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/validate", "POST", { expected_revision: d.staging.revision }, hdr),
      env, auth: USER_AUTH, device: DEV_A, subPath: "/graphics-v2/staging/validate",
    });
    const pub = await handleOwnerGraphicsV2({
      request: req("/api/v1/devices/deskbot-01/graphics-v2/staging/publish", "POST", { expected_revision: d.staging.revision }, hdr),
      env, auth: USER_AUTH, device: DEV_A, subPath: "/graphics-v2/staging/publish",
    });
    assert.equal(pub.status, expectPublishStatus, `flags=(voice=${voiceFlag},gfx=${gfxFlag})`);
    const body = await pub.json();
    if (expectPublishStatus === 403) {
      assert.equal(body.code, "graphics_v2_disabled");
    } else {
      assert.equal(body.staging.default_runtime_v2, "OFF");
      assert.equal(body.staging.state, "staging_published_awaiting_ack");
    }
  }
});
