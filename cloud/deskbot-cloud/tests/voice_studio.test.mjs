import { createHash } from "node:crypto";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { DatabaseSync } from "node:sqlite";
import test from "node:test";
import { handleNemoApiRequest } from "../src/nemo_api.mjs";
import { signAccessJwt } from "../src/nemo_auth.mjs";
import {
  deriveDeviceVoiceToken, handleInternalGatewayAuthorize, handleInternalGatewayTranscript, handleInternalVoiceApplied,
} from "../src/nemo_voice_api.mjs";
import { handleAdminStudioPresets, ZEPHYR_PROFILE } from "../src/voice_studio.mjs";
import { handleAdminStudioPreview, handleOwnerStudioPreview } from "../src/voice_studio_preview.mjs";

const ADMIN = "/api/admin/voice-gateway/presets";
const A = "studio-bot-a", B = "studio-bot-b";
const JWT = "local-test-jwt-secret-0123456789";
const SECRET = "local-test-gateway-secret-0123456789";
const INTERNAL = { "X-Voice-Gateway-Secret": SECRET };
const studio = device => `/api/v1/devices/${device}/voice-config/studio`;
const draft = { id: "zephyr-b", label: "Zephyr B", voice: "Zephyr", dsp_profile: ZEPHYR_PROFILE };
const draftPath = action => `${ADMIN}/${draft.id}/${action}`;

const migrations = new URL("../migrations/", import.meta.url);
const migrationFiles = readdirSync(migrations).filter(file => file.endsWith(".sql")).sort();

function sqliteD1(sqlite) {
  const prepare = (sql, params = []) => ({
    bind: (...args) => prepare(sql, args),
    first: async () => sqlite.prepare(sql).get(...params) ?? null,
    all: async () => ({ results: sqlite.prepare(sql).all(...params) }),
    run: async () => ({ meta: { changes: sqlite.prepare(sql).run(...params).changes } }),
  });
  return {
    prepare,
    async batch(statements) {
      sqlite.exec("BEGIN");
      try {
        const results = [];
        for (const statement of statements) results.push(await statement.all());
        sqlite.exec("COMMIT");
        return results;
      } catch (error) {
        sqlite.exec("ROLLBACK");
        throw error;
      }
    },
  };
}

async function fixture(t) {
  const sqlite = new DatabaseSync(":memory:");
  t.after(() => sqlite.close());
  const migration = file => sqlite.exec(readFileSync(new URL(file, migrations), "utf8"));
  migrationFiles.slice(0, -1).forEach(migration);
  sqlite.exec(`
    INSERT INTO users(id,email,password_hash,created_at,updated_at) VALUES
      ('owner-a','a@example.test','test',0,0), ('owner-b','b@example.test','test',0,0);
    INSERT INTO devices(device_id,owner_user_id,device_secret_hash,created_at) VALUES
      ('${A}','owner-a','test',0), ('${B}','owner-b','test',0);
    INSERT INTO device_voice_configs(device_id,mode,voice,custom_prompt) VALUES
      ('${A}','nemo_pilot','Zephyr','riêng chủ A'), ('${B}','nemo_pilot','Sadachbia','riêng chủ B');
  `);
  migration(migrationFiles.at(-1));
  const objects = new Map();
  const env = {
    FLEET_ENV: "staging",
    VOICE_STUDIO_ENABLED: "true",
    VOICE_STUDIO_ALLOWLIST: "*",
    NEMO_DB: sqliteD1(sqlite), NEMO_JWT_SECRET: JWT, VOICE_GATEWAY_SHARED_SECRET: SECRET,
    SD_STAGING: {
      async put(key, bytes) { objects.set(key, bytes.slice()); },
      async get(key) {
        const bytes = objects.get(key);
        return typeof bytes === "string" ? { json: async () => JSON.parse(bytes) } :
          bytes ? { body: bytes.slice(), arrayBuffer: async () => bytes.slice().buffer } : null;
      },
    },
  };
  const auth = async owner => ({ Authorization: `Bearer ${await signAccessJwt(JWT, { sub: owner })}` });
  const a = await auth("owner-a"), b = await auth("owner-b");
  const owner = (headers, path, method = "GET", body) => handleNemoApiRequest(request(path, method, body, headers), env);
  const admin = (path, method = "GET", body) => handleAdminStudioPresets(request(path, method, body), env, path);
  const authorize = async (device, session, version = 1) => handleInternalGatewayAuthorize(request("/authorize", "POST", {
    device_id: device, token: await deriveDeviceVoiceToken(SECRET, device, version),
    ...(session ? { session_id: session, snapshot_version: 1 } : {}),
  }, INTERNAL), env);
  const ack = (snapshot, session, fields = {}) => handleInternalVoiceApplied(request("/applied", "POST", {
    device_id: snapshot.device_id, session_id: session, snapshot_hash: snapshot.snapshot_hash,
    revision: snapshot.revision, ownership_epoch: snapshot.ownership_epoch,
    status: "applied", actual_dsp: snapshot.dsp_profile ?? "bypass", ...fields,
  }, INTERNAL), env);
  return { sqlite, objects, env, a, b, owner, admin, authorize, ack };
}

function request(path, method = "GET", body, headers) {
  return new Request(`https://local.test${path}`, {
    method, headers: { "Content-Type": "application/json", ...headers },
    body: body instanceof Uint8Array ? body : body === undefined ? undefined : JSON.stringify(body),
  });
}

async function check(response, status = 200) {
  const result = await response;
  const payload = await result.json();
  assert.equal(result.status, status, JSON.stringify(payload));
  return payload;
}

async function publish(f, version = 1) {
  return (await check(f.admin(draftPath("publish"), "POST", { expected_version: version }))).preset;
}

test("additive migration preserves legacy rows and API; published presets and owner CAS stay scoped", async t => {
  const f = await fixture(t);
  const catalog = "/api/v1/voice/presets";
  const legacyA = studio(A).replace(/\/studio$/, "");
  const before = await check(f.owner(f.a, legacyA));
  assert.equal(before.config.custom_prompt, "riêng chủ A");
  assert.equal(before.config.config_version, 1);
  assert.equal((await check(f.authorize(B))).snapshot, undefined);
  await check(f.owner(f.a, studio(B)), 403);
  await check(f.owner(f.b, studio(A), "PATCH", { expected_config_version: 1, dsp_override: "bypass" }), 403);
  await check(f.owner({}, studio(A)), 401);

  await check(f.admin(ADMIN, "POST", draft), 201);
  await check(f.admin(ADMIN, "POST", { id: "sad-six", label: "Sadachbia 06", voice: "Sadachbia", dsp_profile: ZEPHYR_PROFILE }), 400);
  assert.deepEqual((await check(f.owner(f.a, catalog))).presets, []);
  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 1, sound_preset_id: draft.id }), 409);
  await check(f.admin(`${ADMIN}/default`, "PUT", { expected_version: 1, preset_id: draft.id }), 409);
  assert.equal((await publish(f)).active_revision, 1);
  assert.equal((await check(f.owner(f.b, catalog))).presets[0].id, draft.id);

  const competing = await Promise.all([
    f.owner(f.a, studio(A), "PATCH", { expected_config_version: 1, sound_preset_id: draft.id, pinned_revision: 1 }),
    f.owner(f.a, studio(A), "PATCH", { expected_config_version: 1, sound_preset_id: draft.id, pinned_revision: 1 }),
  ]);
  assert.deepEqual(competing.map(res => res.status).sort(), [200, 409]);
  const saved = await check(f.owner(f.a, studio(A)));
  assert.equal(saved.pinned_revision, 1);
  assert.equal(saved.desired.dsp_profile, ZEPHYR_PROFILE);
  assert.equal((await check(f.owner(f.b, studio(B)))).desired.preset_id, null);
  await check(f.owner(f.a, legacyA, "PUT", { idle_seconds: 47 }));
  assert.equal((await check(f.owner(f.a, legacyA))).config.idle_seconds, 47);
  assert.equal((await check(f.owner(f.a, studio(A)))).pinned_revision, 1);
  await check(f.owner(f.a, legacyA, "PATCH", { expected_config_version: 2, idle_seconds: 42 }), 409);
  const sad = await check(f.owner(f.b, studio(B), "PATCH", { expected_config_version: 1, dsp_override: ZEPHYR_PROFILE }));
  assert.equal(sad.config_version, 2);
  assert.equal((await check(f.authorize(B, "studio_b1"))).snapshot.dsp_profile, "bypass");
  assert.equal((await check(f.authorize(A))).config.voice, "Zephyr");
});

test("publish/rollback, default revision, stale hash/epoch and reconnect ACK use a single session snapshot", async t => {
  const f = await fixture(t);
  await check(f.admin(ADMIN, "POST", draft), 201);
  await publish(f);
  await check(f.admin(`${ADMIN}/default`, "PUT", { expected_version: 1, preset_id: draft.id }));
  const first = (await check(f.authorize(A, "studio_a1"))).snapshot;
  assert.equal(first.revision, 1);
  assert.equal(first.voice_persona, "nemo_youthful_v1");
  assert.deepEqual((await check(f.authorize(A, "studio_a1"))).snapshot, first);
  await check(f.ack(first, "studio_a1", { snapshot_hash: "0".repeat(64) }), 409);
  await check(f.ack(first, "studio_a1", { revision: 2 }), 409);
  await check(f.ack(first, "studio_a1", { ownership_epoch: first.ownership_epoch + 1 }), 409);
  await check(f.ack(first, "studio_a1", { device_id: B }), 409);
  await check(f.ack(first, "studio_a1", { actual_dsp: "bypass" }), 409);
  await check(f.ack(first, "studio_a1"));
  assert.equal((await check(f.owner(f.a, studio(A)))).applied.is_current, true);
  await check(f.ack(first, "studio_a1", { status: "degraded", actual_dsp: "bypass" }));
  await check(f.ack(first, "studio_a1"), 409);

  await check(f.admin(draftPath("draft"), "PATCH", { ...draft, expected_version: 2, label: "Sadachbia 06", voice: "Sadachbia", dsp_profile: "bypass" }));
  assert.equal((await check(f.owner(f.a, studio(A)))).desired.snapshot_hash, first.snapshot_hash);
  await check(f.admin(draftPath("publish"), "POST", { expected_version: 2 }), 409);
  assert.equal((await publish(f, 3)).active_revision, 3);
  assert.throws(() => f.sqlite.exec("UPDATE voice_studio_revisions SET revision=9"), /immutable/);
  assert.equal((await check(f.owner(f.a, studio(A)))).applied.is_current, false);
  await check(f.ack(first, "studio_a1"), 409);
  const second = (await check(f.authorize(A, "studio_a2"))).snapshot;
  assert.equal(second.voice, "Sadachbia");
  assert.equal(second.dsp_profile, "bypass");
  await check(f.ack(second, "studio_a2"));

  await check(f.admin(draftPath("rollback"), "POST", { expected_version: 4, revision: 1 }));
  await check(f.admin(draftPath("rollback"), "POST", { expected_version: 4, revision: 3 }), 409);
  assert.deepEqual((await check(f.admin(draftPath("revisions")))).revisions.map(row => row.revision), [3, 1]);
  const restored = (await check(f.authorize(A, "studio_a3"))).snapshot;
  assert.equal(restored.revision, 1);
  assert.notEqual(restored.snapshot_hash, first.snapshot_hash);
  await check(f.ack(second, "studio_a2"), 409);
  const reconnect = (await check(f.authorize(A, "studio_a4"))).snapshot;
  assert.deepEqual(reconnect, restored);
  await check(f.ack(restored, "studio_a3"), 409);
  await check(f.ack(reconnect, "studio_a4"));
});

test("ownership transfer clears overrides and transcripts and rejects the old owner, token and ACK", async t => {
  const f = await fixture(t);
  await check(f.admin(ADMIN, "POST", draft), 201);
  await publish(f);
  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 1, sound_preset_id: draft.id, dsp_override: "bypass" }));
  const snapshot = (await check(f.authorize(A, "studio_a1"))).snapshot;
  await check(f.ack(snapshot, "studio_a1"));
  const transcript = (body = {}) => handleInternalGatewayTranscript(request("/transcript", "POST", {
    id: "studio_text_01", device_id: A, session_id: "studio_a1", text: "riêng chủ A", role: "user",
    ownership_epoch: snapshot.ownership_epoch, ...body,
  }, INTERNAL), f.env);
  await check(transcript());
  const previous = `/api/v1/devices/${A}/voice-transcripts`;
  assert.equal((await check(f.owner(f.a, previous))).messages.length, 1);
  f.sqlite.prepare("UPDATE devices SET owner_user_id='owner-b' WHERE device_id=?").run(A);
  await check(f.owner(f.a, studio(A)), 403);
  await check(f.owner(f.a, previous), 403);
  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 2, dsp_override: ZEPHYR_PROFILE }), 403);
  await check(f.authorize(A, "studio_a2"), 403);
  await check(f.ack(snapshot, "studio_a1"), 409);
  await check(transcript(), 409);
  await check(transcript({ ownership_epoch: undefined }), 409);
  const next = await check(f.owner(f.b, studio(A)));
  assert.equal(next.sound_preset_id, null);
  assert.equal(next.dsp_override, null);
  assert.equal(next.applied, null);
  assert.ok(next.desired.ownership_epoch > snapshot.ownership_epoch);
  assert.deepEqual((await check(f.owner(f.b, previous))).messages, []);
  const legacy = studio(A).replace(/\/studio$/, "");
  assert.equal((await check(f.owner(f.b, legacy))).config.mode, "xiaozhi");
  await check(f.owner(f.b, legacy, "PUT", { mode: "nemo_pilot" }));
  await check(f.authorize(A, "studio_a2"), 401);
  const current = (await check(f.authorize(A, "studio_a3", 2))).snapshot;
  await check(transcript({ id: "studio_text_02", session_id: "studio_a3", ownership_epoch: current.ownership_epoch, text: "mới" }));
  assert.equal((await check(f.owner(f.b, previous))).messages[0].text, "mới");
});

test("legacy chat finishing after transfer cannot persist or return the old owner's reply", async t => {
  const f = await fixture(t);
  f.env.AI = { async run() {
    f.sqlite.prepare("UPDATE devices SET owner_user_id='owner-b' WHERE device_id=?").run(A);
    return { response: "riêng chủ A" };
  } };
  await check(f.owner(f.a, `/api/v1/devices/${A}/voice-chat`, "POST", { text: "riêng chủ A" }), 403);
  assert.deepEqual((await check(f.owner(f.b, `/api/v1/devices/${A}/voice-transcripts`))).messages, []);
});

function wav(sample = 1024, frames = 2400) {
  const data = Buffer.alloc(44 + frames * 2);
  data.write("RIFF");
  data.writeUInt32LE(data.length - 8, 4);
  data.write("WAVEfmt ", 8);
  data.writeUInt32LE(16, 16);
  data.writeUInt16LE(1, 20);
  data.writeUInt16LE(1, 22);
  data.writeUInt32LE(24000, 24);
  data.writeUInt32LE(48000, 28);
  data.writeUInt16LE(2, 32);
  data.writeUInt16LE(16, 34);
  data.write("data", 36);
  data.writeUInt32LE(data.length - 44, 40);
  data.writeInt16LE(sample, 44);
  return new Uint8Array(data);
}

const sha = bytes => createHash("sha256").update(bytes).digest("hex");

function pairRequest({ revision = 2, raw = wav(1024, 12000), processed = wav(2048, 12000),
    voice = "Zephyr", source = sha(raw) } = {}) {
  const manifest = {
    preset_id: draft.id, provider: "gemini_live", model: "gemini-live-1",
    voice, language: "vi-VN", persona: "nemo_youthful_v1",
    profile: ZEPHYR_PROFILE, source_sha256: source, dsp_worker_sha256: "a".repeat(64),
    raw: { sha256: sha(raw), frames: 12000, peak_pcm16: 1024, clipped_samples: 0 },
    processed: { sha256: sha(processed), frames: 12000, peak_pcm16: 2048, clipped_samples: 0 },
  };
  const body = new FormData();
  body.set("manifest", JSON.stringify(manifest));
  body.set("raw", new Blob([raw], {type:"audio/wav"}), "raw.wav");
  body.set("processed", new Blob([processed], {type:"audio/wav"}), "processed.wav");
  return new Request("https://test.example" + draftPath("preview-pair"), {
    method:"PUT", headers:{"If-Match":String(revision)}, body,
  });
}

test("unverified WAVs stay admin-only; cache import validates provenance, checksums and clipping", async t => {
  const f = await fixture(t);
  const adminPreview = (method, action, body, headers, deps) => handleAdminStudioPreview(
    request(draftPath(action), method, body, headers), f.env, draft.id, action, deps);
  const upload = options => handleAdminStudioPreview(pairRequest(options), f.env, draft.id, "preview-pair");
  const rawHeader = { "If-Match":"1", "X-Voice-Sample-Version":"old-local-tts" };
  const audition = (headers, body) => f.owner(headers, studio(A)+"/preview", "POST", body);
  const selected = { preset_id:draft.id, revision:2 };
  await check(f.admin(ADMIN, "POST", draft), 201);
  await check(adminPreview("PUT", "draft-raw", wav(), rawHeader));
  await check(adminPreview("PUT", "draft-raw", wav(), rawHeader), 409);
  await publish(f, 2);
  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version:1, sound_preset_id:draft.id }));
  assert.equal((await check(f.owner(f.a, "/api/v1/voice/presets"))).presets[0].has_preview, false);
  await check(audition(f.a, selected), 404);
  await check(upload({revision:1}), 409);
  await check(upload({voice:"Sadachbia"}), 400);
  await check(upload({source:"a".repeat(64)}), 400);
  await check(upload({raw:wav(-32768, 12000)}), 400);
  await check(upload());
  const preset = (await check(f.owner(f.a, "/api/v1/voice/presets"))).presets[0];
  assert.equal(preset.has_preview, true);
  assert.match(preset.preview_version, /^[a-f0-9]{64}$/);
  await check(audition(f.b, selected), 403);
  await check(audition(f.a, {...selected, revision:1}), 409);
  await check(audition(f.a, {...selected, pitch:3}), 400);
  for (const [body, expected] of [
    [{...selected, pitch:0, formant:1}, wav(1024, 12000)],
    [{...selected, variant:"processed"}, wav(2048, 12000)],
    [{}, wav(2048, 12000)],
  ]) {
    const response = await audition(f.a, body);
    assert.equal(response.status, 200);
    assert.equal(response.headers.get("Cache-Control"), "private, no-store");
    assert.equal(response.headers.get("X-Voice-Sample-SHA256"), sha(expected));
    assert.deepEqual(new Uint8Array(await response.arrayBuffer()), expected);
  }
  assert.equal(f.sqlite.prepare("SELECT count(*) AS n FROM voice_studio_preview_quota WHERE actor LIKE 'owner:%'").get().n, 0);
  const key = [...f.objects.keys()].find(key => key.includes(sha(wav(2048,12000))));
  f.objects.set(key, wav(1024,12000));
  await check(audition(f.a, selected), 404);
});

test("admin draft DSP keeps its quota and does not use the published owner A/B pair", async t => {
  const f = await fixture(t);
  await check(f.admin(ADMIN, "POST", draft), 201);
  const preview = (action, method, body, headers, deps) => handleAdminStudioPreview(
    request(draftPath(action), method, body, headers), f.env, draft.id, action, deps);
  await check(preview("draft-raw", "PUT", wav(), {"If-Match":"1", "X-Voice-Sample-Version":"admin-audition"}));
  let entered, release, runs = 0;
  const started = new Promise(resolve => { entered = resolve; });
  const hold = new Promise(resolve => { release = resolve; });
  const render = async (_env, input, params) => {
    assert.deepEqual(input, wav());
    assert.deepEqual(params, {pitch:2, formant:1.03});
    runs++;
    entered();
    await hold;
    return wav(2048);
  };
  const first = preview("draft-preview", "POST", {expected_version:2}, undefined, {render});
  await started;
  await check(preview("draft-preview", "POST", {expected_version:2}, undefined, {render}), 202);
  release();
  assert.equal((await first).status, 200);
  const ready = await preview("draft-preview", "POST", {expected_version:2}, undefined, {render});
  assert.equal(ready.status, 200);
  assert.deepEqual(new Uint8Array(await ready.arrayBuffer()), wav(2048));
  assert.equal(runs, 1);
  f.sqlite.exec("UPDATE voice_studio_preview_quota SET used=120 WHERE actor='admin:processed'");
  await check(preview("draft-preview", "POST", {expected_version:2, pitch:3}, undefined, {render}), 429);
});

test("admin audition settings are versioned while the live profile stays approved", async t => {
  const f = await fixture(t);
  const catalog = (await check(f.admin(ADMIN))).catalog;
  assert.deepEqual(catalog.voices, ["Zephyr", "Sadachbia"]);
  const preview = { pitch: 3, formant: 1.06, eq_low: -2, eq_high: 3 };
  await check(f.admin(ADMIN, "POST", { ...draft, language: "en-US", preview }), 400);
  await check(f.admin(ADMIN, "POST", { ...draft, voice: "Sadachbia", dsp_profile: "bypass", preview }), 400);
  await check(f.admin(ADMIN, "POST", { ...draft, preview: { ...preview, eq_high: 7 } }), 400);
  await check(f.admin(ADMIN, "POST", { ...draft, preview }), 201);
  assert.deepEqual((await check(f.admin(ADMIN))).presets[0].draft.preview, preview);
  await publish(f);
  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 1, sound_preset_id: draft.id }));
  const old = (await check(f.authorize(A, "studio_a01"))).snapshot;
  assert.equal(old.dsp_profile, ZEPHYR_PROFILE);
  assert.equal(old.preview, undefined);

  f.sqlite.prepare("UPDATE voice_studio_presets SET draft_raw_key=? WHERE id=?").run("test-raw", draft.id);
  await check(f.admin(draftPath("draft"), "PATCH", { ...draft, expected_version: 2, preview: {...preview, pitch: 2.1} }));
  assert.equal((await check(f.admin(ADMIN))).presets[0].draft_has_raw, true);
  await check(f.admin(draftPath("draft"), "PATCH", {
    ...draft, expected_version: 3, language: "en-US", persona: catalog.personas[1], dsp_profile: "bypass", preview,
  }));
  assert.equal((await check(f.admin(ADMIN))).presets[0].draft_has_raw, false);
  await publish(f, 4);
  const next = (await check(f.authorize(A, "studio_a02"))).snapshot;
  assert.equal(next.language, "en-US");
  assert.equal(next.voice_persona, catalog.personas[1]);
  assert.equal(next.dsp_profile, "bypass");
});

test("owner preview reauthorizes after a cached read", async t => {
  const f = await fixture(t);
  const path = studio(A)+"/preview";
  await check(f.admin(ADMIN, "POST", draft), 201);
  await check(f.owner(f.a, path, "POST", {preset_id:draft.id, revision:1}), 409);
  await publish(f, 1);
  await check(handleAdminStudioPreview(pairRequest({revision:1}), f.env, draft.id, "preview-pair"));
  const get = f.env.SD_STAGING.get;
  f.env.SD_STAGING.get = async key => {
    const result = await get(key);
    if (key.endsWith(".wav")) {
      f.sqlite.prepare("UPDATE devices SET owner_user_id='owner-b' WHERE device_id=?").run(A);
    }
    return result;
  };
  await check(handleOwnerStudioPreview(request(path, "POST", {preset_id:draft.id, revision:1}), f.env,
    {device_id:A, owner_user_id:"owner-a", ownership_version:1}), 403);
});

test("single Studio write applies conversation while a stale legacy full form preserves it and the voice", async t => {
  const f = await fixture(t);
  await check(f.admin(ADMIN, "POST", draft), 201);
  await publish(f);
  const legacy = `/api/v1/devices/${A}/voice-config`;
  await check(f.owner(f.a, studio(A), "PATCH", {expected_config_version:1, sound_preset_id:draft.id,
    conversation:{role:"english_practice", language:"vi-VN", personality:"gần gũi"}}));
  await check(f.owner(f.a, studio(A), "PATCH", {expected_config_version:1,
    conversation:{role:"vi_general", language:"vi-VN", personality:""}}), 409);
  await check(f.owner(f.a, legacy, "PUT", {
    mode:"xiaozhi", preset:"vi_general", language:"vi-VN", voice:"Sadachbia", custom_prompt:"stale",
  }));
  const settings = await check(f.owner(f.a, studio(A)));
  assert.equal(settings.config_version, 2);
  assert.equal(settings.desired.voice, "Zephyr");
  assert.equal(settings.desired.language, "en-US");
  assert.equal(settings.desired.dsp_profile, "bypass");
  assert.equal(settings.mode, "nemo_pilot");
  assert.deepEqual(settings.conversation, {role:"english_practice", language:"vi-VN", personality:"gần gũi"});
  assert.equal(settings.applied, null);
  const old = await check(f.owner(f.a, legacy));
  assert.equal(old.config.voice, "Zephyr");
  assert.equal(old.config.preset, "english_practice");
});

test("wake_greeting_enabled syncs through revision/ACK snapshot hash and resets on owner transfer", async t => {
  const f = await fixture(t);
  await check(f.admin(ADMIN, "POST", draft), 201);
  await publish(f, 1);

  const initial = await check(f.owner(f.a, studio(A)));
  assert.equal(initial.wake_greeting_enabled, false);
  assert.equal(initial.desired.wake_greeting_enabled, false);
  const authOff = await check(f.authorize(A, "studio_wg01"));
  assert.equal(authOff.config.wake_greeting_enabled, false);
  assert.equal(authOff.snapshot.wake_greeting_enabled, false);
  await check(f.ack(authOff.snapshot, "studio_wg01"));
  assert.equal((await check(f.owner(f.a, studio(A)))).applied.is_current, true);

  // Reject non-boolean values and stale versions.
  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 1, wake_greeting_enabled: 1 }), 400);
  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 99, wake_greeting_enabled: true }), 409);

  // Enable wake greeting -> changes snapshot_hash so prior ACK is no longer current.
  const patched = await check(f.owner(f.a, studio(A), "PATCH", {
    expected_config_version: 1, wake_greeting_enabled: true, sound_preset_id: draft.id,
    conversation: { role: "vi_general", language: "vi-VN", personality: "Gần gũi" },
  }));
  assert.equal(patched.wake_greeting_enabled, true);
  assert.equal(patched.config_version, 2);

  const pending = await check(f.owner(f.a, studio(A)));
  assert.equal(pending.wake_greeting_enabled, true);
  assert.equal(pending.desired.wake_greeting_enabled, true);
  assert.notEqual(pending.desired.snapshot_hash, authOff.snapshot.snapshot_hash);
  assert.equal(pending.applied.is_current, false);

  // Re-authorize + ACK makes the updated revision current again.
  const authOn = await check(f.authorize(A, "studio_wg02"));
  assert.equal(authOn.config.wake_greeting_enabled, true);
  assert.equal(authOn.snapshot.wake_greeting_enabled, true);
  await check(f.ack(authOn.snapshot, "studio_wg02"));
  assert.equal((await check(f.owner(f.a, studio(A)))).applied.is_current, true);

  const oldPath = `/api/v1/devices/${A}/voice-config`;
  await check(f.owner(f.a, oldPath, "PUT", { wake_greeting_enabled: false, voice:"Sadachbia" }));
  assert.equal((await check(f.owner(f.a, studio(A)))).wake_greeting_enabled, true);

  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 2, wake_greeting_enabled: false }));
  const off = await check(f.owner(f.a, studio(A)));
  assert.equal(off.applied.is_current, false);
  assert.equal(off.sound_preset_id, draft.id);
  assert.equal(off.conversation.personality, "Gần gũi");
  await check(f.ack(authOn.snapshot, "studio_wg02"), 409);
  const authOffAgain = await check(f.authorize(A, "studio_wg03"));
  assert.equal(authOffAgain.snapshot.wake_greeting_enabled, false);
  await check(f.ack(authOffAgain.snapshot, "studio_wg03"));
  assert.equal((await check(f.owner(f.a, studio(A)))).applied.is_current, true);

  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 3, wake_greeting_enabled: true }));
  // Ownership transfer resets wake_greeting_enabled back to OFF (0).
  f.sqlite.prepare("UPDATE devices SET owner_user_id='owner-b', ownership_version=2 WHERE device_id=?").run(A);
  const afterTransfer = await check(f.owner(f.b, studio(A)));
  assert.equal(afterTransfer.wake_greeting_enabled, false);
  assert.equal(afterTransfer.desired.wake_greeting_enabled, false);
});

test("explicit XiaoZhi mode switch uses CAS, pushes RPC, and suppresses stale Gemini ACK", async t => {
  const f = await fixture(t);
  await check(f.admin(ADMIN, "POST", draft), 201);
  await publish(f, 1);

  const auth = await check(f.authorize(A, "studio_xz01"));
  await check(f.ack(auth.snapshot, "studio_xz01"));
  assert.equal((await check(f.owner(f.a, studio(A)))).applied.is_current, true);

  const pushes = [];
  const pushRpc = async (cmd, params) => { pushes.push({ cmd, params }); return { pushed: true }; };
  const { handleDeviceStudioConfig } = await import("../src/voice_studio.mjs");
  const { buildVoiceGatewayRpcParams } = await import("../src/nemo_voice_api.mjs");
  const device = { device_id: A, owner_user_id: "owner-a", ownership_version: 1 };

  // Reject invalid mode and stale config version.
  const bad = await handleDeviceStudioConfig(
    request(studio(A), "PATCH", { expected_config_version: 1, mode: "unknown" }, f.a),
    f.env, device, pushRpc, buildVoiceGatewayRpcParams,
  );
  assert.equal(bad.status, 400);
  const stale = await handleDeviceStudioConfig(
    request(studio(A), "PATCH", { expected_config_version: 99, mode: "xiaozhi" }, f.a),
    f.env, device, pushRpc, buildVoiceGatewayRpcParams,
  );
  assert.equal(stale.status, 409);

  // Switch to explicit XiaoZhi while preserving conversation & wake greeting.
  const toXz = await check(handleDeviceStudioConfig(
    request(studio(A), "PATCH", { expected_config_version: 1, mode: "xiaozhi" }, f.a),
    f.env, device, pushRpc, buildVoiceGatewayRpcParams,
  ));
  assert.equal(toXz.mode, "xiaozhi");
  assert.equal(toXz.config_version, 2);
  assert.equal(pushes.length, 1);
  assert.equal(pushes[0].cmd, "voice_gateway_config");
  assert.equal(pushes[0].params.mode, "xiaozhi");

  const viewXz = await check(f.owner(f.a, studio(A)));
  assert.equal(viewXz.mode, "xiaozhi");
  assert.equal(viewXz.applied.is_current, false);
  assert.equal(viewXz.conversation.personality, "riêng chủ A");

  // Switch back to Gemini (nemo_pilot) pushes full signed gateway RPC params.
  const toGemini = await check(handleDeviceStudioConfig(
    request(studio(A), "PATCH", { expected_config_version: 2, mode: "nemo_pilot", sound_preset_id: draft.id }, f.a),
    f.env, device, pushRpc, buildVoiceGatewayRpcParams,
  ));
  assert.equal(toGemini.mode, "nemo_pilot");
  assert.equal(toGemini.sound_preset_id, draft.id);
  assert.equal(toGemini.config_version, 3);
  assert.equal(pushes.length, 2);
  assert.equal(pushes[1].params.mode, "nemo_pilot");
  assert.equal(pushes[1].params.protocol_version, 2);
  assert.equal(pushes[1].params.fallback_to_xiaozhi, true);
  assert.match(pushes[1].params.token, /^nv1\.studio-bot-a\.1\./);
});

test("Voice Studio wake greeting toggle pushes Direct primary + Tunnel secondary override", async t => {
  const f = await fixture(t);
  f.sqlite.exec(`
    UPDATE device_voice_configs
    SET ws_url_override='wss://voice-direct.chotdiy.store:8444/voice',
        secondary_ws_url='wss://voice.chotdiy.store/voice'
    WHERE device_id='${A}';
  `);
  const pushes = [];
  const pushRpc = async (cmd, params) => { pushes.push({ cmd, params }); return { pushed: true }; };
  const { handleDeviceStudioConfig } = await import("../src/voice_studio.mjs");
  const { buildVoiceGatewayRpcParams } = await import("../src/nemo_voice_api.mjs");
  const device = { device_id: A, owner_user_id: "owner-a", ownership_version: 1 };

  const res = await check(handleDeviceStudioConfig(
    request(studio(A), "PATCH", { expected_config_version: 1, wake_greeting_enabled: true }, f.a),
    f.env, device, pushRpc, buildVoiceGatewayRpcParams,
  ));
  assert.equal(res.wake_greeting_enabled, true);
  assert.equal(pushes.length, 1);
  assert.equal(pushes[0].cmd, "voice_gateway_config");
  assert.equal(pushes[0].params.url, "wss://voice-direct.chotdiy.store:8444/voice");
  assert.equal(pushes[0].params.secondary_url, "wss://voice.chotdiy.store/voice");
  assert.equal(pushes[0].params.wake_greeting_enabled, true);
  assert.match(pushes[0].params.token, /^nv1\.studio-bot-a\.1\./);
});

test("versioned PATCH /voice-config honors explicit voice change, clears conflicting Studio preset, and exposes sync_status", async t => {
  const f = await fixture(t);
  await check(f.admin(ADMIN, "POST", draft), 201);
  await publish(f, 1);
  await check(f.owner(f.a, studio(A), "PATCH", {
    expected_config_version: 1, sound_preset_id: draft.id,
  }));

  const legacyPath = `/api/v1/devices/${A}/voice-config`;
  const before = await check(f.owner(f.a, legacyPath));
  assert.equal(before.config.voice, "Zephyr");
  assert.deepEqual(before.config.sync_status, { status: "pending", applied_version: null, route_synced: false });

  // Non-voice versioned PATCH preserves the active Studio preset.
  const idlePatch = await check(f.owner(f.a, legacyPath, "PATCH", {
    expected_config_version: 2, idle_seconds: 30,
  }));
  assert.equal(idlePatch.config.idle_seconds, 30);
  const stillStudio = await check(f.owner(f.a, studio(A)));
  assert.equal(stillStudio.sound_preset_id, draft.id);

  // Explicit voice change clears sound_preset_id/pinned_revision/dsp_override atomically
  // and pushes RPC so no silent Studio override remains.
  const { handleOwnerVoiceConfig } = await import("../src/nemo_voice_api.mjs");
  const pushes = [];
  const res = await check(handleOwnerVoiceConfig(
    request(legacyPath, "PATCH", { expected_config_version: 3, voice: "Leda" }, f.a),
    f.env,
    { device_id: A, owner_user_id: "owner-a", ownership_version: 1 },
    async (cmd, params) => { pushes.push({ cmd, params }); return { pushed: true }; },
  ));
  assert.equal(res.config.voice, "Leda");
  assert.equal(res.pushed, true);
  assert.equal(pushes.length, 1);
  assert.equal(pushes[0].cmd, "voice_gateway_config");
  const row = f.sqlite.prepare("SELECT voice, sound_preset_id, pinned_revision, dsp_override FROM device_voice_configs WHERE device_id=?").get(A);
  assert.equal(row.voice, "Leda");
  assert.equal(row.sound_preset_id, null);
  assert.equal(row.pinned_revision, null);
  assert.equal(row.dsp_override, null);
  // sync_status must never expose internal tokens or hashes.
  assert.deepEqual(Object.keys(res.config.sync_status).sort(), ["applied_version", "route_synced", "status"]);
});
