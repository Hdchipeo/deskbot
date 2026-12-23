import test from "node:test";
import assert from "node:assert/strict";
import { DatabaseSync } from "node:sqlite";
import { readFileSync } from "node:fs";
import {
  deriveDeviceVoiceToken,
  verifyDeviceVoiceToken,
  handleOwnerVoiceConfig,
  handleOwnerVoiceUsage,
  handleAdminVoicePolicy,
  handleAdminVoiceOverview,
  handleInternalGatewayAuthorize,
  handleInternalGatewayUsage,
  handleInternalGatewayTranscript,
  handleOwnerVoiceTranscripts,
} from "../src/nemo_voice_api.mjs";

const SECRET = "test-voice-gateway-shared-secret-32chars!";

function makeEnv() {
  const sqlite = new DatabaseSync(":memory:");
  sqlite.exec(readFileSync(new URL("../migrations/0006_nemo_voice_gateway.sql", import.meta.url), "utf8"));
  sqlite.exec(readFileSync(new URL("../migrations/0007_voice_transcripts.sql", import.meta.url), "utf8"));
  const db = {
    prepare(sql) {
      const stmt = sqlite.prepare(sql);
      return {
        bind(...args) {
          return {
            first: async () => stmt.get(...args) ?? null,
            all: async () => ({ results: stmt.all(...args) }),
            run: async () => {
              const info = stmt.run(...args);
              return { meta: { changes: Number(info.changes || 0) } };
            },
          };
        },
        first: async () => stmt.get() ?? null,
        all: async () => ({ results: stmt.all() }),
        run: async () => {
          const info = stmt.run();
          return { meta: { changes: Number(info.changes || 0) } };
        },
      };
    },
  };
  return { sqlite, env: { NEMO_DB: db, VOICE_GATEWAY_SHARED_SECRET: SECRET } };
}

const mkReq = (method, body, headers = {}) =>
  new Request("https://local/test", {
    method,
    headers: { "Content-Type": "application/json", ...headers },
    ...(body === undefined ? {} : { body: JSON.stringify(body) }),
  });

test("derive and verify HMAC device voice token fits firmware NVS limit", async () => {
  const tok = await deriveDeviceVoiceToken(SECRET, "deskbot-01", 1);
  assert.ok(tok.length >= 24 && tok.length <= 95, `unexpected len ${tok.length}`);
  assert.deepEqual(await verifyDeviceVoiceToken(SECRET, tok), {
    deviceId: "deskbot-01",
    tokenVersion: 1,
  });
  assert.equal(await verifyDeviceVoiceToken(SECRET, tok.slice(0, -1) + (tok.endsWith("0") ? "1" : "0")), null);
  assert.equal(await verifyDeviceVoiceToken("wrong-secret-padding-0000000000", tok), null);
});

test("owner config update pushes RPC without leaking token, authorizes, and rotates", async () => {
  const { env } = makeEnv();
  let lastRpc = null;
  const push = async (cmd, params) => {
    lastRpc = { cmd, params };
    return { pushed: true };
  };

  const putRes = await handleOwnerVoiceConfig(
    mkReq("PUT", {
      mode: "nemo_pilot",
      language: "en-US",
      preset: "english_practice",
      idle_seconds: 20,
      max_seconds: 240,
    }),
    env,
    { device_id: "deskbot-01" },
    push,
  );
  assert.equal(putRes.status, 200);
  const putBody = await putRes.json();
  assert.equal(putBody.pushed, true);
  assert.equal(lastRpc.cmd, "voice_gateway_config");
  assert.equal(lastRpc.params.url, "wss://voice.chotdiy.store/voice");
  assert.equal(lastRpc.params.hello_timeout_ms, 6000);
  assert.ok(lastRpc.params.token.startsWith("nv1.deskbot-01.1."));
  // HTTP response must NEVER expose the token.
  assert.ok(!JSON.stringify(putBody).includes(lastRpc.params.token));

  const tokV1 = lastRpc.params.token;

  // Missing internal secret -> 401
  const badAuth = await handleInternalGatewayAuthorize(
    mkReq("POST", { token: tokV1, device_id: "deskbot-01" }),
    env,
  );
  assert.equal(badAuth.status, 401);

  // Device mismatch -> 403
  const mismatch = await handleInternalGatewayAuthorize(
    mkReq("POST", { token: tokV1, device_id: "deskbot-02" }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  );
  assert.equal(mismatch.status, 403);

  // Valid authorize returns dynamic config and remaining quotas
  const okAuth = await handleInternalGatewayAuthorize(
    mkReq("POST", { token: tokV1, device_id: "deskbot-01" }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  );
  assert.equal(okAuth.status, 200);
  const okBody = await okAuth.json();
  assert.equal(okBody.allowed, true);
  assert.equal(okBody.config.preset, "english_practice");
  assert.equal(okBody.config.language, "en-US");
  assert.equal(okBody.remaining_device_sec, 30 * 60);
  assert.equal(okBody.remaining_fleet_sec, 120 * 60);

  // Rotate token revokes v1 immediately
  await handleOwnerVoiceConfig(
    mkReq("PUT", { rotate_token: true }),
    env,
    { device_id: "deskbot-01" },
    push,
  );
  const revoked = await handleInternalGatewayAuthorize(
    mkReq("POST", { token: tokV1, device_id: "deskbot-01" }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  );
  assert.equal(revoked.status, 401);
});

test("kill switch, per-device quota, fleet quota, and idempotent usage ingestion", async () => {
  const { env } = makeEnv();
  const tok1 = await deriveDeviceVoiceToken(SECRET, "deskbot-01", 1);
  const tok2 = await deriveDeviceVoiceToken(SECRET, "deskbot-02", 1);
  await handleOwnerVoiceConfig(mkReq("PUT", { mode: "nemo_pilot" }), env, { device_id: "deskbot-01" });
  await handleOwnerVoiceConfig(mkReq("PUT", { mode: "nemo_pilot" }), env, { device_id: "deskbot-02" });

  // Lower policy to 2 min/device, 3 min fleet for test
  const polPut = await handleAdminVoicePolicy(
    mkReq("PUT", { default_device_daily_minutes: 2, fleet_daily_minutes: 3 }),
    env,
  );
  assert.equal(polPut.status, 200);

  // Record 120s for deskbot-01 twice with same session_id (must not double-count!)
  const usagePayload = {
    session_id: "sess_00000001",
    device_id: "deskbot-01",
    provider: "gemini",
    model: "gemini-live-1",
    duration_sec: 120,
    input_tokens: 1000,
    output_tokens: 500,
    barge_in_count: 2,
    underruns: 1,
    close_reason: "idle_timeout",
  };
  const r1 = await (await handleInternalGatewayUsage(
    mkReq("POST", usagePayload, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  )).json();
  const r2 = await (await handleInternalGatewayUsage(
    mkReq("POST", usagePayload, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  )).json();
  assert.equal(r1.recorded, true);
  assert.equal(r2.recorded, false);

  const u1 = await (await handleOwnerVoiceUsage(mkReq("GET"), env, { device_id: "deskbot-01" })).json();
  assert.equal(u1.today.sessions, 1);
  assert.equal(u1.today.duration_sec, 120);
  assert.equal(u1.today.remaining_sec, 0);

  // deskbot-01 is now quota-blocked (429 fail-closed)
  const deniedDev = await handleInternalGatewayAuthorize(
    mkReq("POST", { token: tok1, device_id: "deskbot-01" }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  );
  assert.equal(deniedDev.status, 429);

  // deskbot-02 consumes remaining 60s of fleet quota
  await handleInternalGatewayUsage(
    mkReq("POST", { ...usagePayload, session_id: "sess_00000002", device_id: "deskbot-02", duration_sec: 60 }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  );
  const deniedFleet = await handleInternalGatewayAuthorize(
    mkReq("POST", { token: tok2, device_id: "deskbot-02" }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  );
  assert.equal(deniedFleet.status, 429);
  assert.equal((await deniedFleet.json()).reason, "fleet_quota_exceeded");

  // Kill switch returns 503 even if fleet quota raised
  await handleAdminVoicePolicy(
    mkReq("PUT", { enabled: false, fleet_daily_minutes: 120 }),
    env,
  );
  const killed = await handleInternalGatewayAuthorize(
    mkReq("POST", { token: tok2, device_id: "deskbot-02" }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  );
  assert.equal(killed.status, 503);
  assert.equal((await killed.json()).reason, "gateway_disabled");

  const overview = await (await handleAdminVoiceOverview(mkReq("GET"), env)).json();
  assert.equal(overview.fleet_today.sessions, 2);
  assert.equal(overview.fleet_today.fleet_used_sec, 180);
  assert.equal(overview.devices.length, 2);
  assert.equal(overview.recent_sessions.length, 2);
});

test("voice transcripts ingestion, dedup, live broadcast, pagination, isolation and clear", async () => {
  const { env } = makeEnv();
  const events = [];
  const broadcast = async (ev) => events.push(ev);

  // Missing secret -> 401
  const unauth = await handleInternalGatewayTranscript(
    mkReq("POST", { id: "sess1_1_user", session_id: "sess_0001", device_id: "deskbot-01", role: "user", text: "Chào Nemo" }),
    env,
    broadcast,
  );
  assert.equal(unauth.status, 401);

  const m1 = { id: "sess1_1_user", session_id: "sess_0001", device_id: "deskbot-01", role: "user", text: "Chào Nemo", created_at: 1000 };
  const m2 = { id: "sess1_2_assistant", session_id: "sess_0001", device_id: "deskbot-01", role: "assistant", text: "Xin chào bạn!", interrupted: true, created_at: 2000 };
  const m3 = { id: "sess2_1_user", session_id: "sess_0002", device_id: "deskbot-02", role: "user", text: "Tin nhắn thiết bị khác", created_at: 3000 };

  const r1 = await (await handleInternalGatewayTranscript(mkReq("POST", m1, { "X-Voice-Gateway-Secret": SECRET }), env, broadcast)).json();
  const r1Dup = await (await handleInternalGatewayTranscript(mkReq("POST", m1, { "X-Voice-Gateway-Secret": SECRET }), env, broadcast)).json();
  await handleInternalGatewayTranscript(mkReq("POST", m2, { "X-Voice-Gateway-Secret": SECRET }), env, broadcast);
  await handleInternalGatewayTranscript(mkReq("POST", m3, { "X-Voice-Gateway-Secret": SECRET }), env, broadcast);

  assert.equal(r1.recorded, true);
  assert.equal(r1Dup.recorded, false);
  assert.equal(events.length, 3);
  assert.equal(events[0].type, "voice_transcript");
  assert.equal(events[1].message.interrupted, true);

  // Chronological GET isolated per device
  const get1 = await (await handleOwnerVoiceTranscripts(
    new Request("https://local/api/v1/devices/deskbot-01/voice-transcripts?limit=10", { method: "GET" }),
    env,
    { device_id: "deskbot-01" },
  )).json();
  assert.equal(get1.messages.length, 2);
  assert.equal(get1.messages[0].role, "user");
  assert.equal(get1.messages[1].role, "assistant");
  assert.equal(get1.messages[1].interrupted, true);
  assert.equal(get1.has_more, false);

  // Pagination before=2000 returns only m1
  const page = await (await handleOwnerVoiceTranscripts(
    new Request("https://local/api/v1/devices/deskbot-01/voice-transcripts?limit=10&before=2000", { method: "GET" }),
    env,
    { device_id: "deskbot-01" },
  )).json();
  assert.equal(page.messages.length, 1);
  assert.equal(page.messages[0].id, "sess1_1_user");

  // DELETE deskbot-01 clears only deskbot-01 and emits cleared event
  const del = await (await handleOwnerVoiceTranscripts(
    new Request("https://local/api/v1/devices/deskbot-01/voice-transcripts", { method: "DELETE" }),
    env,
    { device_id: "deskbot-01" },
    broadcast,
  )).json();
  assert.equal(del.cleared, true);
  assert.equal(events.at(-1).type, "voice_transcripts_cleared");
  assert.equal(events.at(-1).device_id, "deskbot-01");

  const after1 = await (await handleOwnerVoiceTranscripts(
    new Request("https://local/api/v1/devices/deskbot-01/voice-transcripts", { method: "GET" }),
    env,
    { device_id: "deskbot-01" },
  )).json();
  const after2 = await (await handleOwnerVoiceTranscripts(
    new Request("https://local/api/v1/devices/deskbot-02/voice-transcripts", { method: "GET" }),
    env,
    { device_id: "deskbot-02" },
  )).json();
  assert.equal(after1.messages.length, 0);
  assert.equal(after2.messages.length, 1);
});
