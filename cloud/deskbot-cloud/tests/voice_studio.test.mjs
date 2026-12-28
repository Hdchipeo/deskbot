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
        return bytes ? { body: bytes.slice(), arrayBuffer: async () => bytes.slice().buffer } : null;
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

function wav(sample = 1024) {
  const data = Buffer.alloc(44 + 4800);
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

test("preview isolates draft WAVs, coalesces cache misses, caps quota and rechecks ownership", async t => {
  const f = await fixture(t);
  const adminPreview = (method, action, body, headers) => handleAdminStudioPreview(
    request(draftPath(action), method, body, headers), f.env, draft.id, action);
  const ownerPreview = (params, deps, device = { device_id: A, owner_user_id: "owner-a", ownership_version: 1 }) =>
    handleOwnerStudioPreview(request(studio(A) + "/preview", "POST", params), f.env, device, deps);
  const rawHeader = version => ({ "If-Match": String(version), "X-Voice-Sample-Version": "p1a-fixture-01" });
  const wavBytes = async response => {
    assert.equal(response.status, 200);
    assert.equal(response.headers.get("Cache-Control"), "private, no-store");
    return new Uint8Array(await response.arrayBuffer());
  };

  await check(f.admin(ADMIN, "POST", draft), 201);
  await check(adminPreview("PUT", "draft-raw", new Uint8Array([1, 2]), rawHeader(1)), 400);
  await check(adminPreview("PUT", "draft-raw", wav(), rawHeader(1)));
  await check(adminPreview("PUT", "draft-raw", wav(), rawHeader(1)), 409);
  assert.deepEqual(await wavBytes(await adminPreview("POST", "draft-preview", { expected_version: 2, pitch: 0, formant: 1 })), wav());
  await check(f.owner(f.b, studio(A) + "/preview", "POST", {}), 403);
  await check(f.owner(f.a, studio(A) + "/preview", "POST", { pitch: 0 }), 404);
  await publish(f, 2);
  await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 1, sound_preset_id: draft.id }));
  assert.deepEqual(await wavBytes(await f.owner(f.a, studio(A) + "/preview", "POST", { pitch: 0, formant: 1 })), wav());
  await check(adminPreview("PUT", "draft-raw", wav(2048), rawHeader(3)));
  assert.deepEqual(await wavBytes(await f.owner(f.a, studio(A) + "/preview", "POST", { pitch: 0, formant: 1 })), wav());
  await check(f.owner(f.a, studio(A) + "/preview", "POST", { raw_key: [...f.objects.keys()].at(-1) }), 400);
  await check(f.owner(f.b, studio(B) + "/preview", "POST", {}), 404);

  let runs = 0;
  let start, release;
  const entered = new Promise(resolve => { start = resolve; });
  const hold = new Promise(resolve => { release = resolve; });
  const render = async (_env, input, params) => {
    runs++;
    assert.deepEqual(input, wav());
    assert.deepEqual(params, { pitch: 2, formant: 1.03 });
    start();
    await hold;
    return wav(3072);
  };
  const first = ownerPreview({}, { render });
  await entered;
  await check(ownerPreview({}, { render }), 202);
  release();
  assert.deepEqual(await wavBytes(await first), wav(3072));
  assert.deepEqual(await wavBytes(await ownerPreview({}, { render })), wav(3072));
  assert.equal(runs, 1);

  f.sqlite.exec("UPDATE voice_studio_preview_quota SET used=60 WHERE actor='owner:owner-a'");
  await check(ownerPreview({ pitch: 3 }, { render }), 429);
  assert.deepEqual(await wavBytes(await ownerPreview({}, { render })), wav(3072));
  assert.equal(runs, 1);
  f.sqlite.exec("DELETE FROM voice_studio_preview_quota WHERE actor='owner:owner-a'");
  await check(ownerPreview({ pitch: 3 }, { render: async () => { throw Error("renderer down"); } }), 503);
  assert.equal([...f.objects.keys()].filter(key => key.includes("/processed/")).length, 1);
  await check(ownerPreview({ pitch: 3 }, { render: async () => {
    f.sqlite.prepare("UPDATE devices SET owner_user_id='owner-b' WHERE device_id=?").run(A);
    return wav(4096);
  } }), 403);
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

test("owner audition requires an exact active publication and reauthorizes after rendering", async t => {
  const f = await fixture(t);
  const path = studio(A) + "/preview";
  await check(f.admin(ADMIN, "POST", draft), 201);
  await check(handleAdminStudioPreview(request(draftPath("draft-raw"), "PUT", wav(),
    { "If-Match": "1", "X-Voice-Sample-Version": "p3-fixture" }), f.env, draft.id, "draft-raw"));
  const input = { preset_id: draft.id, revision: 2, pitch: 0, formant: 1 };
  await check(f.owner(f.a, path, "POST", input), 409);
  await publish(f, 2);
  await check(f.owner(f.b, path, "POST", input), 403);
  const raw = await f.owner(f.a, path, "POST", input);
  assert.equal(raw.status, 200);
  assert.deepEqual(new Uint8Array(await raw.arrayBuffer()), wav());
  await check(f.owner(f.a, path, "POST", { ...input, revision: 1 }), 409);
  await check(f.owner(f.a, path, "POST", { ...input, revision: null }), 400);
  const response = await handleOwnerStudioPreview(
    request(path, "POST", { preset_id: draft.id, revision: 2 }), f.env,
    { device_id: A, owner_user_id: "owner-a", ownership_version: 1 },
    { render: async () => {
      f.sqlite.prepare("UPDATE devices SET owner_user_id='owner-b' WHERE device_id=?").run(A);
      return wav(2048);
    } },
  );
  await check(response, 403);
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
  const patched = await check(f.owner(f.a, studio(A), "PATCH", { expected_config_version: 1, wake_greeting_enabled: true }));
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

  // Ownership transfer resets wake_greeting_enabled back to OFF (0).
  f.sqlite.prepare("UPDATE devices SET owner_user_id='owner-b', ownership_version=2 WHERE device_id=?").run(A);
  const afterTransfer = await check(f.owner(f.b, studio(A)));
  assert.equal(afterTransfer.wake_greeting_enabled, false);
  assert.equal(afterTransfer.desired.wake_greeting_enabled, false);
});
