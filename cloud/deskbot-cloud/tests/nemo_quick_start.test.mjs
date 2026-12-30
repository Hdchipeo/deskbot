import test from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, readFileSync, readdirSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { DatabaseSync } from "node:sqlite";

import { signAccessJwt } from "../src/nemo_auth.mjs";
import { handleNemoApiRequest } from "../src/nemo_api.mjs";
import { isQuickStartEnabled, quickStartBetaScope } from "../src/quick_start_beta_gate.mjs";
import { quickStartOwner, readQuickStart } from "../src/nemo_quick_start.mjs";

// Use the Worker and Durable Object handlers with only the platform transport stubbed.
const workerUrl = new URL("../src/worker.mjs", import.meta.url);
const source = readFileSync(workerUrl, "utf8")
  .replace('import { DurableObject } from "cloudflare:workers";', "class DurableObject {}")
  .replaceAll(/from "(\.\/[^"]+)"/g, (_, path) => `from "${new URL(path, workerUrl).href}"`);
const { default: worker, DeskbotSessionDO } =
  await import(`data:text/javascript;base64,${Buffer.from(source).toString("base64")}`);

const ownerId = "owner-a";
const ownerB = "owner-b";
const robotId = "deskbot-01";
const unclaimedId = "deskbot-02";
const legacyId = "deskbot-03";
const otherId = "deskbot-04";
const jwtSecret = "quick-start-local-fixture-secret";
const voiceSecret = "quick-start-gateway-fixture-secret";

function socket(attachment, role = "client") {
  return {
    role, readyState: 1, sent: [],
    send(text) { this.sent.push(JSON.parse(text)); },
    deserializeAttachment() { return attachment; },
    serializeAttachment(value) { attachment = value; },
    close() { this.readyState = 3; },
  };
}

const migrations = new URL("../migrations/", import.meta.url);
const quickStartMigration = "0013_nemo_quick_start.sql";
const migrationSql = name => readFileSync(new URL(name, migrations), "utf8");

function fixture(t, { beforeQuickStart = false } = {}) {
  const sqlite = new DatabaseSync(":memory:");
  t.after(() => sqlite.close());
  const migrationFiles = readdirSync(migrations).filter(name => name.endsWith(".sql")).sort();
  for (const migration of migrationFiles) {
    if (beforeQuickStart && migration >= quickStartMigration) break;
    sqlite.exec(migrationSql(migration));
  }
  sqlite.exec(`
    INSERT INTO users(id,email,password_hash,created_at,updated_at) VALUES
      ('${ownerId}','a@fixture.test','unused',0,0),('${ownerB}','b@fixture.test','unused',0,0);
    INSERT INTO devices(device_id,owner_user_id,device_secret_hash,ownership_version,claimed_at,created_at) VALUES
      ('${robotId}','${ownerId}','unused',1,0,0),
      ('${unclaimedId}',NULL,'unused',3,NULL,0),
      ('${legacyId}','${ownerB}','unused',3,0,0),
      ('${otherId}','${ownerId}','unused',3,0,0);
  `);
  const db = {
    prepare(sql) {
      const stmt = sqlite.prepare(sql);
      return {
        bind(...args) {
          return {
            first: async () => stmt.get(...args) ?? null,
            all: async () => ({ results: stmt.all(...args) }),
            run: async () => ({ meta: { changes: Number(stmt.run(...args).changes) } }),
          };
        },
        first: async () => stmt.get() ?? null,
        all: async () => ({ results: stmt.all() }),
        run: async () => ({ meta: { changes: Number(stmt.run().changes) } }),
      };
    },
  };
  const session = "fixture-robot-session";
  const robot = socket({ session, version: 1 }, "device");
  robot.readyState = 3;
  const ownerSocket = (dev = robotId, user = ownerId, epoch = 1) => socket({
    id: dev, user, epoch, expires: Date.now() / 1000 + 900,
  });
  const app = ownerSocket();
  const web = ownerSocket();
  const admin = socket({ id: robotId, user: null });
  const clients = [app, web, admin];
  const meta = { device_id: robotId, session };
  const tasks = [];
  const hub = Object.create(DeskbotSessionDO.prototype);
  const env = {
    NEMO_DB: db, NEMO_JWT_SECRET: jwtSecret, VOICE_GATEWAY_SHARED_SECRET: voiceSecret,
    QUICK_START_BETA_ENABLE: "true", QUICK_START_BETA_ALLOWLIST: `${ownerId}:${robotId}:1`,
    DESKBOT_DO: { getByName: id => id === robotId ? hub : undefined },
  };
  hub.env = env;
  hub.ctx = {
    getTags: ws => [ws.role],
    getWebSockets: role => role === "device" ? [robot] : clients,
    waitUntil: task => tasks.push(task),
    storage: { getAlarm: async () => null, setAlarm: async () => {} },
  };
  hub._getMeta = (key, fallback = "") => meta[key] ?? fallback;
  hub._setMeta = (key, value) => { meta[key] = value; };
  hub._authorizedSocket = async ws =>
    ws === robot && ws.readyState === 1 && ws.deserializeAttachment().session === meta.session;
  async function deviceEvent(frame) {
    await hub.webSocketMessage(robot, JSON.stringify(frame));
    await Promise.all(tasks.splice(0));
  }
  async function rawApi(userId, path, method = "GET", body) {
    const token = userId && await signAccessJwt(jwtSecret, { sub: userId }, 900, Math.floor(Date.now() / 1000));
    return handleNemoApiRequest(new Request(`https://fixture.test${path}`, {
      method,
      headers: { ...(token && { Authorization: `Bearer ${token}` }), "Content-Type": "application/json" },
      body: body && JSON.stringify(body),
    }), env);
  }
  const api = (userId, deviceId, method = "GET", body) =>
    rawApi(userId, `/api/v1/devices/${deviceId}/quick-start`, method, body);
  function telemetry(overrides = {}) {
    robot.readyState = 1;
    return deviceEvent({
      type: "telemetry", rig_registry_version: 1, app_presence: true, sd_transfer_protocol: 2, calendar_protocol: 1,
      ...overrides,
    });
  }
  async function trial(ws, trialId, action = "start", epoch = 1) {
    await hub.webSocketMessage(ws, JSON.stringify({
      type: "rpc", cmd: "quick_start_trial", req_id: trialId,
      params: { action, trial_id: trialId, ownership_version: epoch },
    }));
    return ws.sent.findLast(frame => frame.req_id === trialId);
  }
  async function transcript(role, params = {}) {
    return deviceEvent({ type: "device_event", event: "voice_transcript", params: {
      id: `fixture_${crypto.randomUUID()}`, role, text: "Fixture transcript",
      final: true, created_at: Date.now(), ...params,
    } });
  }
  return { sqlite, db, app, web, admin, api, rawApi, ownerSocket, clients, trial, transcript, telemetry, robot, meta, hub, env, tasks };
}

test("Quick Start owned-device policy covers fleet safely and fails closed when disabled or in staging", async t => {
  const f = fixture(t);
  // Production owned-device policy grants both DB-001 (epoch 1) and DB-004 (epoch 3) to owner-a,
  // and DB-003 (epoch 3) to owner-b, while denying unclaimed DB-002 and cross-owner access.
  const listA = await (await f.rawApi(ownerId, "/api/v1/devices")).json();
  const byIdA = Object.fromEntries(listA.devices.map(d => [d.device_id, d]));
  assert.equal(byIdA[robotId].quick_start_enabled, true);
  assert.equal(byIdA[otherId].quick_start_enabled, true);
  assert.equal(byIdA[legacyId], undefined);
  assert.equal(byIdA[unclaimedId], undefined);

  const db04 = await f.api(ownerId, otherId);
  assert.equal(db04.status, 200);
  const db04Body = await db04.json();
  assert.equal(db04Body.device_id, otherId);
  assert.equal(db04Body.ownership_version, 3);
  assert.equal((await f.api(ownerB, otherId)).status, 404);
  assert.equal((await f.api(ownerId, unclaimedId)).status, 404);
  assert.equal((await f.api(ownerB, unclaimedId)).status, 404);
  assert.equal((await f.api(ownerB, legacyId)).status, 200);
  assert.equal((await f.api(ownerId, legacyId)).status, 404);

  // Explicit beta_allowlist rollback policy still rejects wildcard and ungranted devices/epochs.
  f.env.QUICK_START_POLICY = "beta_allowlist";
  for (const badGrant of ["*", "owner-a:deskbot-04:1", "owner-a:deskbot-01:2",
    "owner-a:deskbot-01:01", "owner-a:deskbot-01:1\ninjected", "owner-b:deskbot-01:1"]) {
    f.env.QUICK_START_BETA_ALLOWLIST = badGrant;
    assert.equal((await f.api(ownerId, robotId)).status, 404);
    assert.equal((await f.trial(f.app, "bad1")).ok, false);
  }
  f.env.QUICK_START_BETA_ALLOWLIST = `${ownerId}:${robotId}:1`;
  assert.equal((await f.api(ownerId, robotId)).status, 200);
  assert.equal((await f.api(ownerId, otherId)).status, 404);
  assert.equal(quickStartBetaScope({ ...f.env, FLEET_ENV: "staging" }, robotId), null);
  assert.equal(isQuickStartEnabled({ ...f.env, FLEET_ENV: "staging" }), false);

  // Global OFF disables Quick Start cleanly without mutating Voice Studio.
  delete f.env.QUICK_START_POLICY;
  f.env.QUICK_START_BETA_ENABLE = "false";
  f.env.VOICE_STUDIO_BETA_ENABLE = "true";
  f.env.VOICE_STUDIO_BETA_ALLOWLIST = `${ownerId}:${robotId}:1`;
  await f.telemetry();
  await f.transcript("user");
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 1 })).status, 404);
  assert.equal((await f.trial(f.app, "off1")).ok, false);
  assert.equal(f.sqlite.prepare("SELECT COUNT(*) AS n FROM nemo_quick_start").get().n, 0);
});

test("Voice Studio stays strictly allowlisted and rejects wildcard '*' in production even with Quick Start ON", async t => {
  const f = fixture(t);
  f.env.VOICE_STUDIO_BETA_ENABLE = "true";
  f.env.VOICE_STUDIO_BETA_ALLOWLIST = `${ownerId}:${robotId}:1`;

  // DB-004 gets Quick Start (200) + legacy voice-config (200), but Studio stays 404.
  assert.equal((await f.api(ownerId, otherId)).status, 200);
  const studioDb04 = await f.rawApi(ownerId, `/api/v1/devices/${otherId}/voice-config/studio`);
  assert.equal(studioDb04.status, 404);
  assert.equal((await studioDb04.json()).error, "voice_studio_unavailable");
  const legacyVoiceDb04 = await f.rawApi(ownerId, `/api/v1/devices/${otherId}/voice-config`);
  assert.equal(legacyVoiceDb04.status, 200);
  assert.equal((await legacyVoiceDb04.json()).config.device_id, otherId);

  // Wildcard '*' on Voice Studio fails closed in production.
  f.env.VOICE_STUDIO_BETA_ALLOWLIST = "*";
  const studioWildcard = await f.rawApi(ownerId, `/api/v1/devices/${robotId}/voice-config/studio`);
  assert.equal(studioWildcard.status, 404);
});

test("0013 preserves existing owner data; pre-0013 DB degrades gracefully to 404 without quick_start_enabled", async t => {
  const f = fixture(t, { beforeQuickStart: true });
  const backupDir = mkdtempSync(join(tmpdir(), "nemo-quick-start-backup-"));
  const backupPath = join(backupDir, "staging-before-0013.sqlite");
  t.after(() => rmSync(backupDir, { recursive: true, force: true }));
  f.sqlite.prepare(`
    INSERT INTO schedules (id,device_id,kind,title,payload_json,updated_at,user_id)
    VALUES ('fixture-alarm',?,'alarm','Fixture alarm','{}',1,?)
  `).run(robotId, ownerId);
  const legacyRows = db => ({
    devices: db.prepare("SELECT device_id,owner_user_id,ownership_version FROM devices ORDER BY device_id").all(),
    schedules: db.prepare("SELECT device_id,user_id,title FROM schedules").all(),
  });
  const before = legacyRows(f.sqlite);
  const quickStartTable = db => db.prepare(
    "SELECT name FROM sqlite_master WHERE type='table' AND name='nemo_quick_start'",
  ).get();
  assert.equal(quickStartTable(f.sqlite), undefined);

  // Pre-0013 migration compatibility: no 500s, flag omitted from /devices.
  const preList = await (await f.rawApi(ownerId, "/api/v1/devices")).json();
  assert.ok(preList.devices.every(d => d.quick_start_enabled === undefined));
  assert.equal((await f.api(ownerId, robotId)).status, 404);
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 1 })).status, 404);

  f.sqlite.prepare("VACUUM INTO ?").run(backupPath);
  f.sqlite.exec(migrationSql(quickStartMigration));
  assert.deepEqual(legacyRows(f.sqlite), before);
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 1 })).status, 200);
  assert.equal((await (await f.api(ownerId, robotId)).json()).hidden, true);
  assert.equal((await f.api(ownerB, robotId)).status, 404);
  assert.deepEqual(legacyRows(f.sqlite), before);

  const restored = new DatabaseSync(backupPath, { readOnly: true });
  try {
    assert.equal(restored.prepare("PRAGMA integrity_check").get().integrity_check, "ok");
    assert.equal(quickStartTable(restored), undefined);
    assert.deepEqual(legacyRows(restored), before);
  } finally {
    restored.close();
  }
});

test("Web and App share persisted steps; transfer and account deletion clear old scope and epoch", async t => {
  const f = fixture(t);
  assert.equal((await f.api(null, robotId)).status, 401);
  assert.equal((await f.api(ownerB, robotId)).status, 404);
  assert.equal((await (await f.api(ownerId, robotId)).json()).steps.wifi, false);
  await f.telemetry();
  assert.deepEqual((await (await f.api(ownerId, robotId)).json()).steps,
    { paired: true, wifi: true, conversation: false, voice: false, explored: false });
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 2 })).status, 400);
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: "yes", ownership_version: 1 })).status, 400);
  const hide = await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 1 });
  assert.equal((await hide.json()).hidden, true);
  assert.equal(f.web.sent.at(-1).type, "quick_start_changed");
  assert.ok(!f.admin.sent.some(x => x.type === "quick_start_changed"));
  assert.equal((await (await f.api(ownerId, robotId)).json()).hidden, true);
  // DB-004 is independently owned by owner-a at epoch 3 and unaffected by DB-001's hidden flag.
  assert.equal((await (await f.api(ownerId, otherId)).json()).hidden, false);
  await f.api(ownerId, robotId, "PATCH", { hidden: false, ownership_version: 1 });
  assert.equal((await (await f.api(ownerId, robotId)).json()).hidden, false);

  const old = await quickStartOwner(f.db, robotId);
  f.sqlite.exec(`UPDATE devices SET owner_user_id='${ownerB}' WHERE device_id='${robotId}'`);
  assert.equal(await readQuickStart(f.db, old), null);
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 1 })).status, 404);
  // Old owner socket at epoch 1 is rejected/dropped after transfer without arming a trial.
  const oldReply = await f.trial(f.app, "oldowner1", "start", 1);
  assert.ok(oldReply === undefined || oldReply.ok === false);
  assert.ok(!f.app.deserializeAttachment()?.quickStart);
  assert.equal(f.sqlite.prepare("SELECT COUNT(*) AS n FROM nemo_quick_start WHERE device_id=?").get(robotId).n, 0);

  // New owner starts clean at epoch 2 without inheriting previous owner's progress.
  f.robot.readyState = 3;
  const fresh = await (await f.api(ownerB, robotId)).json();
  assert.equal(fresh.ownership_version, 2);
  assert.deepEqual(fresh.steps,
    { paired: true, wifi: false, conversation: false, voice: false, explored: false });
  await f.api(ownerB, robotId, "PATCH", { hidden: true, ownership_version: 2 });
  f.sqlite.exec(`UPDATE devices SET owner_user_id=NULL WHERE device_id='${robotId}'`);
  assert.equal(f.sqlite.prepare("SELECT COUNT(*) AS n FROM nemo_quick_start WHERE device_id=?").get(robotId).n, 0);
});

test("Legacy firmware telemetry (.17/.18) never enables live voice trial or sets deskbot profile", async t => {
  const f = fixture(t);
  await f.telemetry({ rig_registry_version: undefined, sd_transfer_protocol: 1, calendar_protocol: undefined });
  const body = await (await f.api(ownerId, robotId)).json();
  assert.equal(body.profile, null);
  assert.equal(body.steps.wifi, false);
  assert.equal((await f.trial(f.app, "legacy1")).ok, false);
});

test("only fresh final robot speech in an armed socket is confirmed; two turns advance conversation", async t => {
  const f = fixture(t);
  const confirmations = ws => ws.sent.filter(x => x.type === "quick_start_confirmed");
  assert.equal((await f.trial(f.app, "offline1")).ok, false);
  await f.telemetry();
  assert.equal((await f.trial(f.admin, "admin1")).ok, false);
  assert.equal((await f.trial(f.app, "trial1")).ok, true);
  // Reserved server frames cannot be injected even by a connected board.
  await f.hub.webSocketMessage(f.robot, JSON.stringify({ type: "quick_start_confirmed",
    device_id: robotId, ownership_version: 1, trial_id: "trial1" }));
  assert.equal(confirmations(f.app).length, 0);
  const armed = f.app.deserializeAttachment().quickStart;
  await f.transcript("user", { final: false });
  await f.transcript("user", { created_at: armed.startedAt - 1000 });
  assert.equal((await (await f.api(ownerId, robotId)).json()).steps.conversation, false);
  await f.transcript("assistant", { interrupted: true });
  assert.equal(confirmations(f.app).length, 0);

  await f.transcript("user");
  assert.equal(confirmations(f.app).length, 1);
  assert.equal(confirmations(f.app)[0].trial_id, "trial1");
  assert.equal(confirmations(f.web).length, 0);
  await f.transcript("assistant");
  assert.deepEqual((await (await f.api(ownerId, robotId)).json()).steps,
    { paired: true, wifi: true, conversation: true, voice: true, explored: true });

  for (const mode of ["expired", "cancelled", "replacement"]) {
    assert.equal((await f.trial(f.app, mode)).ok, true);
    const proof = f.app.deserializeAttachment();
    if (mode === "expired") proof.quickStart.expiresAt = Date.now();
    if (mode === "cancelled") await f.trial(f.app, mode, "cancel");
    if (mode === "replacement") {
      f.meta.session = "reconnected";
      f.meta.quick_start_profile_session = "reconnected";
      f.robot.serializeAttachment({ session: "reconnected", version: 1 });
    }
    await f.transcript("user");
    assert.equal(confirmations(f.app).length, 1);
  }
});

test("Gateway needs its validated ownership lease and owner text chat cannot arm a trial", async t => {
  const f = fixture(t);
  await f.telemetry();
  await f.trial(f.app, "gateway1");
  await f.hub.broadcastClientEvent({ type: "voice_transcript", device_id: robotId,
    ownership_epoch: 1, message: { role: "user", text: "Typed in App", partial: false } });
  const now = Date.now();
  const post = data => worker.fetch(new Request("https://fixture.test/api/internal/voice-gateway/transcript", {
    method: "POST", headers: { "Content-Type": "application/json", "X-Voice-Gateway-Secret": voiceSecret },
    body: JSON.stringify({
      id: `fixture_${crypto.randomUUID()}`, device_id: robotId, session_id: "fixture_voice_session",
      role: "user", text: "Fixture only", final: true, created_at: now, ...data,
    }),
  }), f.env, { waitUntil: job => f.tasks.push(job) });
  assert.equal((await post({ ownership_epoch: 9 })).status, 409);
  assert.equal((await post({})).status, 200);
  await Promise.all(f.tasks.splice(0));
  assert.ok(!f.app.sent.some(x => x.type === "quick_start_confirmed"));
  const deadline = Math.floor(now / 1000) + 60;
  f.sqlite.exec(`INSERT INTO voice_studio_sessions
    (device_id,session_id,ownership_epoch,config_version,preset_id,revision,publication_epoch,default_epoch,snapshot_hash,expires_at)
    VALUES ('${robotId}','fixture_voice_session',1,1,'fixture',1,1,1,'fixture',${deadline})`);
  assert.equal((await post({ ownership_epoch: 1 })).status, 200);
  await Promise.all(f.tasks.splice(0));
  assert.ok(f.app.sent.some(x => x.type === "quick_start_confirmed" && x.trial_id === "gateway1"));
});
