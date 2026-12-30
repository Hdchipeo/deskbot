import test from "node:test";
import assert from "node:assert/strict";
import { DatabaseSync } from "node:sqlite";
import { readFileSync } from "node:fs";
import {
  deriveDeviceVoiceToken,
  verifyDeviceVoiceToken,
  handleOwnerVoiceConfig,
  handleAdminDeviceVoiceConfig,
  handleOwnerVoiceUsage,
  handleOwnerVoicePreview,
  handleAdminVoicePolicy,
  handleAdminVoiceOverview,
  handleInternalGatewayAuthorize,
  handleInternalGatewayUsage,
  handleInternalGatewayTranscript,
  ingestDeviceVoiceTranscript,
  handleOwnerVoiceTranscripts,
  handleOwnerVoiceChat,
} from "../src/nemo_voice_api.mjs";

const SECRET = "test-voice-gateway-shared-secret-32chars!";
const OWNER_DEVICE = { device_id: "deskbot-01", owner_user_id: "owner-a", ownership_version: 1 };
const OWNER_DEVICE_2 = { ...OWNER_DEVICE, device_id: "deskbot-02" };

function makeEnv() {
  const sqlite = new DatabaseSync(":memory:");
  sqlite.exec(readFileSync(new URL("../migrations/0006_nemo_voice_gateway.sql", import.meta.url), "utf8"));
  sqlite.exec(readFileSync(new URL("../migrations/0007_voice_transcripts.sql", import.meta.url), "utf8"));
  sqlite.exec(readFileSync(new URL("../migrations/0008_voice_custom_prompt.sql", import.meta.url), "utf8"));
  for (const file of ["0001_init_nemo_app", "0003_owner_scope", "0010_voice_owner_scope", "0011_voice_studio", "0014_wake_greeting", "0015_voice_direct_route"]) {
    sqlite.exec(readFileSync(new URL(`../migrations/${file}.sql`, import.meta.url), "utf8"));
  }
  sqlite.exec(`
    INSERT INTO users(id,email,password_hash,created_at,updated_at)
      VALUES ('owner-a','owner@example.test','test',0,0);
    INSERT INTO devices(device_id,owner_user_id,device_secret_hash,created_at)
      VALUES ('deskbot-01','owner-a','test',0), ('deskbot-02','owner-a','test',0);
  `);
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
    }),
    env,
    OWNER_DEVICE,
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
  await handleAdminDeviceVoiceConfig(
    mkReq("PUT", { rotate_token: true }),
    env,
    OWNER_DEVICE.device_id,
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
  await handleOwnerVoiceConfig(mkReq("PUT", { mode: "nemo_pilot" }), env, OWNER_DEVICE);
  await handleOwnerVoiceConfig(mkReq("PUT", { mode: "nemo_pilot" }), env, OWNER_DEVICE_2);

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
  const r1Dup = await (await handleInternalGatewayTranscript(mkReq("POST", { ...m1, text: "Chào Nemo!" }, { "X-Voice-Gateway-Secret": SECRET }), env, broadcast)).json();
  await handleInternalGatewayTranscript(mkReq("POST", m2, { "X-Voice-Gateway-Secret": SECRET }), env, broadcast);
  await handleInternalGatewayTranscript(mkReq("POST", m3, { "X-Voice-Gateway-Secret": SECRET }), env, broadcast);

  // Partial streaming update broadcasts live without persisting into D1.
  const partialRes = await (await handleInternalGatewayTranscript(
    mkReq("POST", { id: "sess1_9_assistant", session_id: "sess_0001", device_id: "deskbot-01", role: "assistant", text: "Đang nói...", final: false, created_at: 2500 }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
    broadcast,
  )).json();
  assert.equal(partialRes.partial, true);
  assert.equal(partialRes.recorded, false);
  assert.equal(events.at(-1).message.partial, true);

  // Firmware DeepSeek/XiaoZhi transcript event persists and broadcasts.
  const devRes = await ingestDeviceVoiceTranscript(
    env,
    "deskbot-02",
    { id: "xz_1_u", role: "user", text: "Hôm nay mấy giờ?", final: true, created_at: 3500 },
    broadcast,
  );
  assert.equal(devRes.ok, true);
  assert.equal(devRes.partial, false);
  assert.equal(events.at(-1).device_id, "deskbot-02");

  assert.equal(r1.recorded, true);
  assert.equal(r1Dup.recorded, true);
  assert.equal(events.length, 6);
  assert.equal(events[0].type, "voice_transcript");
  assert.equal(events[2].message.interrupted, true);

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
  assert.equal(after2.messages.length, 2);
});

test("voice chat persists turns, includes prior context, falls back model, broadcasts, and pushes subtitle preview", async () => {
  const { env } = makeEnv();
  const events = [];
  const rpcs = [];
  const aiCalls = [];
  const broadcast = async (ev) => events.push(ev);
  const pushRpc = async (cmd, params) => {
    rpcs.push({ cmd, params });
    return { pushed: true };
  };

  // Seed a prior voice transcript turn so chat shares context.
  await handleInternalGatewayTranscript(
    mkReq(
      "POST",
      {
        id: "voice_prior_1",
        session_id: "voice_sess_1",
        device_id: "deskbot-01",
        role: "user",
        text: "Mình tên là Minh",
        created_at: Date.now() - 5000,
      },
      { "X-Voice-Gateway-Secret": SECRET },
    ),
    env,
    broadcast,
  );
  events.length = 0;

  // Missing AI binding -> 503
  const noAi = await handleOwnerVoiceChat(
    mkReq("POST", { text: "Chào" }),
    env,
    { device_id: "deskbot-01", name: "Nemo Bàn" },
    broadcast,
    pushRpc,
  );
  assert.equal(noAi.status, 503);

  // Primary model fails -> falls back to secondary model cleanly.
  env.AI = {
    async run(model, opts) {
      aiCalls.push({ model, opts });
      if (aiCalls.length === 1) throw new Error("primary unavailable");
      return { response: "Chào Minh! Mình là Nemo đây." };
    },
  };

  // Empty text -> 400
  const emptyRes = await handleOwnerVoiceChat(
    mkReq("POST", { text: "   " }),
    env,
    { device_id: "deskbot-01", name: "Nemo Bàn" },
    broadcast,
    pushRpc,
  );
  assert.equal(emptyRes.status, 400);

  const chatRes = await handleOwnerVoiceChat(
    mkReq("POST", {
      text: "Mình tên gì nhỉ?",
      client_msg_id: "chat_client_001",
      show_on_robot: true,
    }),
    env,
    { device_id: "deskbot-01", name: "Nemo Bàn" },
    broadcast,
    pushRpc,
  );
  assert.equal(chatRes.status, 200);
  const body = await chatRes.json();
  assert.equal(body.ok, true);
  assert.equal(body.model, "@cf/meta/llama-3.1-8b-instruct");
  assert.equal(body.user_message.id, "chat_client_001");
  assert.equal(body.assistant_message.text, "Chào Minh! Mình là Nemo đây.");
  assert.equal(body.shown_on_robot, true);

  // Context includes prior voice transcript before new user message.
  const sentMsgs = aiCalls[0].opts.messages;
  assert.ok(sentMsgs.some((m) => m.role === "user" && m.content === "Mình tên là Minh"));
  assert.equal(sentMsgs.at(-1).content, "Mình tên gì nhỉ?");

  // Both user + assistant broadcast live and persisted in D1.
  assert.equal(events.length, 2);
  assert.equal(events[0].message.role, "user");
  assert.equal(events[1].message.role, "assistant");
  assert.equal(rpcs.length, 1);
  assert.equal(rpcs[0].cmd, "subtitle_config");
  assert.equal(rpcs[0].params.action, "preview");

  const hist = await (
    await handleOwnerVoiceTranscripts(
      new Request("https://local/api/v1/devices/deskbot-01/voice-transcripts", { method: "GET" }),
      env,
      { device_id: "deskbot-01" },
    )
  ).json();
  assert.equal(hist.messages.length, 3);
  assert.equal(hist.messages[0].id, "voice_prior_1");
  assert.equal(hist.messages[1].id, "chat_client_001");
  assert.equal(hist.messages[2].text, "Chào Minh! Mình là Nemo đây.");
});

test("custom_prompt persists, validates length, propagates to authorize and chat", async () => {
  const { env } = makeEnv();
  const tooLong = await handleOwnerVoiceConfig(
    mkReq("PUT", { custom_prompt: "a".repeat(501) }),
    env,
    OWNER_DEVICE,
  );
  assert.equal(tooLong.status, 400);

  const promptText = "Xưng hô anh em, nói chuyện hài hước và ngắn gọn.";
  const saved = await (await handleOwnerVoiceConfig(
    mkReq("PUT", { mode: "nemo_pilot", custom_prompt: promptText }),
    env,
    OWNER_DEVICE,
  )).json();
  assert.equal(saved.config.custom_prompt, promptText);

  const tok = await deriveDeviceVoiceToken(SECRET, "deskbot-01", 1);
  const authBody = await (await handleInternalGatewayAuthorize(
    mkReq("POST", { token: tok, device_id: "deskbot-01" }, { "X-Voice-Gateway-Secret": SECRET }),
    env,
  )).json();
  assert.equal(authBody.config.custom_prompt, promptText);

  let systemPrompt = "";
  env.AI = {
    async run(_model, opts) {
      systemPrompt = opts.messages[0].content;
      return { response: "Ok anh!" };
    },
  };
  const chat = await handleOwnerVoiceChat(
    mkReq("POST", { text: "Chào" }),
    env,
    { device_id: "deskbot-01", name: "Nemo" },
  );
  assert.equal(chat.status, 200);
  assert.ok(systemPrompt.includes(promptText));
});

test("voice preview fetches WAV from gateway, caches in R2, and surfaces billing error", async () => {
  const { env } = makeEnv();
  const store = new Map();
  env.SD_STAGING = {
    async get(key) {
      if (!store.has(key)) return null;
      return { body: store.get(key) };
    },
    async put(key, value) {
      store.set(key, value);
    },
  };

  const fakeWav = new Uint8Array(48);
  fakeWav.set([0x52, 0x49, 0x46, 0x46], 0); // "RIFF"
  let upstreamCalls = 0;
  const fetchOk = async () => {
    upstreamCalls += 1;
    return new Response(fakeWav, { status: 200, headers: { "Content-Type": "audio/wav" } });
  };

  const r1 = await handleOwnerVoicePreview(
    new Request("https://local/api/v1/voice/preview?voice=Puck&language=vi-VN"),
    env,
    { fetchImpl: fetchOk },
  );
  assert.equal(r1.status, 200);
  assert.equal(r1.headers.get("X-Preview-Cache"), "gateway");
  assert.equal(upstreamCalls, 1);

  const r2 = await handleOwnerVoicePreview(
    new Request("https://local/api/v1/voice/preview?voice=Puck&language=vi-VN"),
    env,
    { fetchImpl: fetchOk },
  );
  assert.equal(r2.status, 200);
  assert.equal(r2.headers.get("X-Preview-Cache"), "r2");
  assert.equal(upstreamCalls, 1);

  const rErr = await handleOwnerVoicePreview(
    new Request("https://local/api/v1/voice/preview?voice=Aoede&language=en-US"),
    env,
    {
      fetchImpl: async () =>
        new Response(JSON.stringify({ ok: false, error: "provider_billing_depleted" }), {
          status: 503,
          headers: { "Content-Type": "application/json" },
        }),
    },
  );
  assert.equal(rErr.status, 503);
  const errBody = await rErr.json();
  assert.equal(errBody.error, "provider_billing_depleted");
});


test("voice changes are atomic, scoped to the current owner and independent of transport", async () => {
  const { env, sqlite } = makeEnv();
  const pushed = [];
  const write = (method, body) =>
    handleOwnerVoiceConfig(mkReq(method, body), env, OWNER_DEVICE, (...args) => {
      pushed.push(args);
      return { pushed: true };
    });

  const denied = await write("PUT", { daily_minutes_override: 500 });
  assert.equal(denied.status, 403);
  assert.equal((await write("PATCH", { voice: "Leda" })).status, 400);
  const first = await write("PUT", { mode: "nemo_pilot" });
  assert.equal(first.status, 200);
  assert.equal(pushed.length, 1);

  const saves = await Promise.all([
    write("PATCH", { expected_config_version: 2, voice: "Leda" }),
    write("PATCH", { expected_config_version: 2, voice: "Zephyr" }),
  ]);
  assert.deepEqual(saves.map((res) => res.status).sort(), [200, 409]);
  const saved = (await saves.find((res) => res.ok).json()).config;
  assert.equal(saved.config_version, 3);
  assert.ok(saved.voice_catalog.trial_voices.includes(saved.voice));
  const legacy = await write("PUT", { voice: "", custom_prompt: "Nói ngắn gọn" });
  assert.equal((await legacy.json()).config.voice, saved.voice);
  assert.equal(pushed.length, 1);

  // An MCP update changes the epoch without changing ownership or personal settings.
  sqlite.exec("UPDATE devices SET mcp_device_id='new-mcp' WHERE device_id='deskbot-01'");
  assert.equal(sqlite.prepare("SELECT voice FROM device_voice_configs WHERE device_id='deskbot-01'").get().voice, saved.voice);
  assert.equal((await write("PATCH", { expected_config_version: 4, voice: "Leda" })).status, 403);

  sqlite.exec("UPDATE devices SET owner_user_id=NULL WHERE device_id='deskbot-01'");
  const config = sqlite.prepare("SELECT * FROM device_voice_configs WHERE device_id='deskbot-01'").get();
  assert.equal(config.custom_prompt, "");
  assert.equal(config.voice, "");
  assert.equal(config.mode, "xiaozhi");
  assert.equal(config.token_version, 2);
});

test("trial previews without an approved WAV never open a provider session", async () => {
  const { env } = makeEnv();
  const response = await handleOwnerVoicePreview(
    new Request("https://local/api/v1/voice/preview?voice=Leda&language=vi-VN"),
    env,
    { fetchImpl: () => assert.fail("Provider must not be called for a trial cache miss") },
  );
  assert.equal(response.status, 404);
  assert.equal((await response.json()).error, "preview_not_ready");
});

test("wake_greeting_enabled defaults OFF, updates with optimistic lock, pushes RPC, and resets on unlink", async () => {
  const { sqlite, env } = makeEnv();
  const pushed = [];
  const pushRpc = async (cmd, params) => {
    pushed.push({ cmd, params });
    return { pushed: true };
  };
  const owner = OWNER_DEVICE_2;
  const getResp = await handleOwnerVoiceConfig(new Request("https://local/api/v1/devices/deskbot-02/voice-config"), env, owner, pushRpc);
  assert.equal((await getResp.json()).config.wake_greeting_enabled, false);

  const badResp = await handleOwnerVoiceConfig(
    new Request("https://local/api/v1/devices/deskbot-02/voice-config", {
      method: "PATCH",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ expected_config_version: 1, wake_greeting_enabled: "yes" }),
    }),
    env, owner, pushRpc,
  );
  assert.equal(badResp.status, 400);

  const onResp = await handleOwnerVoiceConfig(
    new Request("https://local/api/v1/devices/deskbot-02/voice-config", {
      method: "PATCH",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ expected_config_version: 1, wake_greeting_enabled: true }),
    }),
    env, owner, pushRpc,
  );
  assert.equal(onResp.status, 200);
  const onBody = await onResp.json();
  assert.equal(onBody.config.wake_greeting_enabled, true);
  assert.equal(onBody.config.config_version, 2);
  assert.equal(pushed.length, 1);
  assert.equal(pushed[0].cmd, "voice_gateway_config");
  assert.equal(pushed[0].params.wake_greeting_enabled, true);

  // Conflict on stale version.
  const conflictResp = await handleOwnerVoiceConfig(
    new Request("https://local/api/v1/devices/deskbot-02/voice-config", {
      method: "PATCH",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ expected_config_version: 1, wake_greeting_enabled: false }),
    }),
    env, owner, pushRpc,
  );
  assert.equal(conflictResp.status, 409);

  // Ownership transfer resets wake_greeting_enabled back to OFF (0).
  sqlite.exec("UPDATE devices SET owner_user_id=NULL WHERE device_id='deskbot-02'");
  const row = sqlite.prepare("SELECT wake_greeting_enabled FROM device_voice_configs WHERE device_id='deskbot-02'").get();
  assert.equal(row.wake_greeting_enabled, 0);
});

test("0015 per-device direct route override leaves global fleet policy untouched and blocks non-admin", async () => {
  const { sqlite, env } = makeEnv();
  const pushed = [];
  const pushRpc = async (cmd, params) => {
    pushed.push({ cmd, params });
    return { pushed: true };
  };

  // Non-admin owner cannot set ws_url_override or secondary_ws_url.
  const denied = await handleOwnerVoiceConfig(
    new Request("https://local/api/v1/devices/deskbot-01/voice-config", {
      method: "PATCH",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ expected_config_version: 1, ws_url_override: "wss://voice-direct.chotdiy.store:8444/voice" }),
    }),
    env, OWNER_DEVICE, pushRpc,
  );
  assert.equal(denied.status, 403);

  // Admin scopes Direct Primary + Tunnel Secondary strictly to deskbot-01.
  const adm = await handleAdminDeviceVoiceConfig(
    new Request("https://local/api/admin/voice/devices/deskbot-01", {
      method: "PUT",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        mode: "nemo_pilot",
        ws_url_override: "wss://voice-direct.chotdiy.store:8444/voice",
        secondary_ws_url: "wss://voice.chotdiy.store/voice",
      }),
    }),
    env, "deskbot-01", pushRpc,
  );
  assert.equal(adm.status, 200);
  const admBody = await adm.json();
  assert.equal(admBody.config.ws_url, "wss://voice-direct.chotdiy.store:8444/voice");
  assert.equal(admBody.config.effective_secondary_ws_url, "wss://voice.chotdiy.store/voice");
  assert.equal(pushed.at(-1).params.url, "wss://voice-direct.chotdiy.store:8444/voice");
  assert.equal(pushed.at(-1).params.secondary_url, "wss://voice.chotdiy.store/voice");
  assert.equal(pushed.at(-1).params.failover_threshold, 2);

  // Global policy and deskbot-02 stay on the existing stable Tunnel URL.
  const pol = sqlite.prepare("SELECT public_ws_url FROM voice_gateway_policy WHERE id=1").get();
  assert.equal(pol.public_ws_url, "wss://voice.chotdiy.store/voice");
  const d2 = await handleOwnerVoiceConfig(
    new Request("https://local/api/v1/devices/deskbot-02/voice-config"),
    env, OWNER_DEVICE_2, pushRpc,
  );
  const d2Body = await d2.json();
  assert.equal(d2Body.config.ws_url, "wss://voice.chotdiy.store/voice");
  assert.equal(d2Body.config.effective_secondary_ws_url, null);
});

test("buildVoiceGatewayRpcParams resolves D1 route overrides when omitted from next", async () => {
  const { sqlite, env } = makeEnv();
  const { buildVoiceGatewayRpcParams } = await import("../src/nemo_voice_api.mjs");
  sqlite.exec(`
    INSERT INTO device_voice_configs(device_id, mode, token_version, ws_url_override, secondary_ws_url)
    VALUES ('deskbot-01', 'nemo_pilot', 1, 'wss://voice-direct.chotdiy.store:8444/voice', 'wss://voice.chotdiy.store/voice');
  `);
  const { rpcParams } = await buildVoiceGatewayRpcParams(env, env.NEMO_DB, "deskbot-01", {
    mode: "nemo_pilot",
    token_version: 1,
    wake_greeting_enabled: 1,
  });
  assert.equal(rpcParams.url, "wss://voice-direct.chotdiy.store:8444/voice");
  assert.equal(rpcParams.secondary_url, "wss://voice.chotdiy.store/voice");
  assert.equal(rpcParams.wake_greeting_enabled, true);
  assert.equal(rpcParams.failover_threshold, 2);
});
