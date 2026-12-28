import test from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, readFileSync, readdirSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { DatabaseSync } from "node:sqlite";

import { signAccessJwt } from "../src/nemo_auth.mjs";
import { handleNemoApiRequest } from "../src/nemo_api.mjs";
import { quickStartBetaScope } from "../src/quick_start_beta_gate.mjs";
import { quickStartOwner, readQuickStart } from "../src/nemo_quick_start.mjs";

// Use the Worker and Durable Object handlers with only the platform transport stubbed.
const workerUrl = new URL("../src/worker.mjs", import.meta.url);
const source = readFileSync(workerUrl, "utf8")
  .replace('import { DurableObject } from "cloudflare:workers";', "class DurableObject {}")
  .replaceAll(/from "(\.\/[^"]+)"/g, (_, path) => `from "${new URL(path, workerUrl).href}"`);
const { default: worker, DeskbotSessionDO } =
  await import(`data:text/javascript;base64,${Buffer.from(source).toString("base64")}`);

const ownerId = "owner-a";
const robotId = "deskbot-01";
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
      ('owner-a','a@fixture.test','unused',0,0),('owner-b','b@fixture.test','unused',0,0);
    INSERT INTO devices(device_id,owner_user_id,device_secret_hash,claimed_at,created_at) VALUES
      ('${robotId}','owner-a','unused',0,0),('${otherId}','owner-a','unused',0,0);
  `);
  const db = {
    prepare(sql) {
      const stmt = sqlite.prepare(sql);
      return {
        bind(...args) {
          return {
            first: async () => stmt.get(...args) ?? null,
            run: async () => ({ meta: { changes: Number(stmt.run(...args).changes) } }),
          };
        },
      };
    },
  };
  const session = "fixture-robot-session";
  const robot = socket({ session, version: 1 }, "device");
  robot.readyState = 3;
  const ownerSocket = () => socket({
    id: robotId, user: ownerId, epoch: 1, expires: Date.now() / 1000 + 900,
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
  async function api(userId, deviceId, method = "GET", body) {
    const token = userId && await signAccessJwt(jwtSecret, { sub: userId }, 900, Math.floor(Date.now() / 1000));
    return handleNemoApiRequest(new Request(`https://fixture.test/api/v1/devices/${deviceId}/quick-start`, {
      method,
      headers: { ...(token && { Authorization: `Bearer ${token}` }), "Content-Type": "application/json" },
      body: body && JSON.stringify(body),
    }), env);
  }
  function telemetry() {
    robot.readyState = 1;
    return deviceEvent({
      type: "telemetry", rig_registry_version: 1, app_presence: true, sd_transfer_protocol: 2, calendar_protocol: 1,
    });
  }
  async function trial(ws, trialId, action = "start") {
    await hub.webSocketMessage(ws, JSON.stringify({
      type: "rpc", cmd: "quick_start_trial", req_id: trialId,
      params: { action, trial_id: trialId, ownership_version: 1 },
    }));
    return ws.sent.findLast(frame => frame.req_id === trialId);
  }
  async function transcript(role, params = {}) {
    return deviceEvent({ type: "device_event", event: "voice_transcript", params: {
      id: `fixture_${crypto.randomUUID()}`, role, text: "Fixture transcript",
      final: true, created_at: Date.now(), ...params,
    } });
  }
  return { sqlite, db, app, web, admin, api, trial, transcript, telemetry, robot, meta, hub, env, tasks };
}

test("Quick Start grant fails closed independently of Voice Studio", async t => {
  const f = fixture(t);
  f.env.VOICE_STUDIO_BETA_ENABLE = "true";
  f.env.VOICE_STUDIO_BETA_ALLOWLIST = `${ownerId}:${robotId}:1`;
  for (const badGrant of ["*", "owner-a:deskbot-04:1", "owner-a:deskbot-01:2",
    "owner-a:deskbot-01:01", "owner-a:deskbot-01:1\n", "owner-a:deskbot-01:1,owner-b:deskbot-04:1"]) {
    f.env.QUICK_START_BETA_ALLOWLIST = badGrant;
    assert.equal((await f.api(ownerId, robotId)).status, 404);
    assert.equal((await f.trial(f.app, "bad1")).ok, false);
  }
  f.env.QUICK_START_BETA_ALLOWLIST = `${ownerId}:${robotId}:1`;
  assert.equal(quickStartBetaScope({ ...f.env, FLEET_ENV: "staging" }, robotId), null);
  f.env.QUICK_START_BETA_ENABLE = "false";
  await f.telemetry();
  await f.transcript("user");
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 1 })).status, 404);
  assert.equal((await f.trial(f.app, "off1")).ok, false);
  assert.equal(f.sqlite.prepare("SELECT COUNT(*) AS n FROM nemo_quick_start").get().n, 0);
});

test("0013 preserves existing owner data and a pre-migration backup restores in isolation", async t => {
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
  f.sqlite.prepare("VACUUM INTO ?").run(backupPath);
  f.sqlite.exec(migrationSql(quickStartMigration));
  assert.deepEqual(legacyRows(f.sqlite), before);
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 1 })).status, 200);
  assert.equal((await (await f.api(ownerId, robotId)).json()).hidden, true);
  assert.equal((await f.api("owner-b", robotId)).status, 404);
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

test("Web and App share persisted steps and preferences; transfer and account deletion clear old scope", async t => {
  const f = fixture(t);
  assert.equal((await f.api(null, robotId)).status, 401);
  assert.equal((await f.api("owner-b", robotId)).status, 404);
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
  assert.equal((await f.api(ownerId, otherId)).status, 404);
  await f.api(ownerId, robotId, "PATCH", { hidden: false, ownership_version: 1 });
  assert.equal((await (await f.api(ownerId, robotId)).json()).hidden, false);
  const old = await quickStartOwner(f.db, robotId);
  f.sqlite.exec(`UPDATE devices SET owner_user_id='owner-b' WHERE device_id='${robotId}'`);
  assert.equal(await readQuickStart(f.db, old), null);
  assert.equal((await f.api(ownerId, robotId, "PATCH", { hidden: true, ownership_version: 1 })).status, 404);
  assert.equal((await f.api("owner-b", robotId)).status, 404);
  await f.transcript("user");
  assert.equal(f.sqlite.prepare("SELECT COUNT(*) AS n FROM nemo_quick_start").get().n, 0);

  // An explicit, new grant does not inherit the previous scope's progress.
  f.env.QUICK_START_BETA_ALLOWLIST = `owner-b:${robotId}:2`;
  f.robot.readyState = 3;
  assert.deepEqual((await (await f.api("owner-b", robotId)).json()).steps,
    { paired: true, wifi: false, conversation: false, voice: false, explored: false });
  await f.api("owner-b", robotId, "PATCH", { hidden: true, ownership_version: 2 });
  f.sqlite.exec("UPDATE devices SET owner_user_id=NULL WHERE owner_user_id='owner-b'; DELETE FROM users WHERE id='owner-b'");
  assert.equal(f.sqlite.prepare("SELECT COUNT(*) AS n FROM nemo_quick_start").get().n, 0);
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
