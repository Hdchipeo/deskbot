import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { DatabaseSync } from "node:sqlite";
import test from "node:test";
import { handleNemoApiRequest } from "../src/nemo_api.mjs";
import { signAccessJwt } from "../src/nemo_auth.mjs";
import {
  deriveDeviceVoiceToken,
  handleInternalGatewayAuthorize,
  handleInternalVoiceApplied,
} from "../src/nemo_voice_api.mjs";
import {
  isDeviceAllowedForVoiceStudio,
  isDeviceIdAllowedForVoiceStudio,
  isGraphicsV2ApiEnabled,
  isOwnerAllowedForVoiceStudio,
  isVoiceStudioEnabled,
  parseVoiceStudioAllowlist,
} from "../src/voice_studio_beta_gate.mjs";
import { ZEPHYR_PROFILE } from "../src/voice_studio.mjs";

const JWT = "beta-gate-jwt-secret-0123456789abcdef";
const GW_SECRET = "beta-gate-gw-secret-0123456789abcdef";
const ADMIN_KEY = "beta-gate-admin-key-0123456789abcdef";

const migrationsDir = new URL("../migrations/", import.meta.url);
const migrationFiles = readdirSync(migrationsDir).filter((f) => f.endsWith(".sql")).sort();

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
        for (const st of statements) results.push(await st.all());
        sqlite.exec("COMMIT");
        return results;
      } catch (err) {
        sqlite.exec("ROLLBACK");
        throw err;
      }
    },
  };
}

function makeFixture(t, extraEnv = {}) {
  const sqlite = new DatabaseSync(":memory:");
  t.after(() => sqlite.close());
  for (const file of migrationFiles) {
    sqlite.exec(readFileSync(new URL(file, migrationsDir), "utf8"));
  }
  sqlite.exec(`
    INSERT INTO users(id,email,password_hash,created_at,updated_at) VALUES
      ('owner-bro','bro@example.test','x',0,0),
      ('owner-other','other@example.test','x',0,0);
    INSERT INTO devices(device_id,owner_user_id,device_secret_hash,ownership_version,created_at) VALUES
      ('deskbot-01','owner-bro','s1',1,0),
      ('deskbot-04','owner-other','s4',1,0);
    INSERT INTO device_voice_configs(device_id,mode,preset,provider,voice,model,language,config_version,token_version) VALUES
      ('deskbot-01','nemo_pilot','vi_general','gemini','Aoede','gemini-live-1','vi-VN',20,1),
      ('deskbot-04','xiaozhi','vi_general','gemini','','gemini-live-1','vi-VN',2,1);
    INSERT INTO voice_studio_presets(id,label,draft_json,version,active_revision,publication_epoch) VALUES
      ('zephyr-b','Nemo Thân Thiện','{"label":"Nemo Thân Thiện","voice":"Zephyr","model":"gemini-live-1","language":"vi-VN","persona":"nemo_youthful_v1","dsp_profile":"${ZEPHYR_PROFILE}"}',2,1,1);
    INSERT INTO voice_studio_revisions(preset_id,revision,config_json,raw_key) VALUES
      ('zephyr-b',1,'{"label":"Nemo Thân Thiện","voice":"Zephyr","model":"gemini-live-1","language":"vi-VN","persona":"nemo_youthful_v1","dsp_profile":"${ZEPHYR_PROFILE}"}',NULL);
  `);
  const env = {
    NEMO_DB: sqliteD1(sqlite),
    NEMO_JWT_SECRET: JWT,
    VOICE_GATEWAY_SHARED_SECRET: GW_SECRET,
    DASHBOARD_ADMIN_KEY: ADMIN_KEY,
    ...extraEnv,
  };
  return { sqlite, env };
}

const mkReq = (path, method = "GET", body = null, headers = {}) =>
  new Request(`https://deskbot-api.chotdiy.store${path}`, {
    method,
    headers: { ...(body ? { "Content-Type": "application/json" } : {}), ...headers },
    ...(body ? { body: JSON.stringify(body) } : {}),
  });

test("Beta gate defaults strictly OFF and rejects wildcard '*' outside staging", () => {
  assert.equal(isVoiceStudioEnabled({}), false);
  assert.equal(isVoiceStudioEnabled({ VOICE_STUDIO_ENABLED: "false" }), false);
  assert.equal(isGraphicsV2ApiEnabled({}), false);
  assert.equal(isGraphicsV2ApiEnabled({ GRAPHICS_V2_ENABLED: "false" }), false);

  const prodWild = parseVoiceStudioAllowlist({
    FLEET_ENV: "production",
    VOICE_STUDIO_BETA_ENABLE: "true",
    VOICE_STUDIO_BETA_ALLOWLIST: "*",
  });
  assert.equal(prodWild.wildcard, false);
  assert.equal(prodWild.entries.length, 0);

  const stgWild = parseVoiceStudioAllowlist({
    FLEET_ENV: "staging",
    VOICE_STUDIO_ENABLED: "true",
    VOICE_STUDIO_ALLOWLIST: "*",
  });
  assert.equal(stgWild.wildcard, true);

  assert.equal(
    isDeviceAllowedForVoiceStudio(
      { VOICE_STUDIO_BETA_ENABLE: "true", VOICE_STUDIO_BETA_ALLOWLIST: "*" },
      { device_id: "deskbot-01", owner_user_id: "owner-bro", ownership_version: 1 },
    ),
    false,
  );
});

test("Default-OFF blocks all Voice Studio & Graphics V2 endpoints while preserving legacy voice-config", async (t) => {
  const { env } = makeFixture(t);
  const broTok = { Authorization: `Bearer ${await signAccessJwt(JWT, { sub: "owner-bro" })}` };
  const otherTok = { Authorization: `Bearer ${await signAccessJwt(JWT, { sub: "owner-other" })}` };
  const adminHdr = { "X-Admin-Key": ADMIN_KEY };

  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/voice/presets", "GET", null, broTok), env)).status, 404);
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-01/voice-config/studio", "GET", null, broTok), env)).status, 404);
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-01/voice-config/studio/preview", "POST", {}, broTok), env)).status, 404);
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-01/graphics-v2/catalog", "GET", null, broTok), env)).status, 404);
  assert.equal(await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, "deskbot-01"), false);
  const workerSrc = readFileSync(new URL("../src/worker.mjs", import.meta.url), "utf8");
  assert.match(workerSrc, /if \(!isVoiceStudioEnabled\(env\)\)\s*\{\s*return voiceStudioUnavailableResp\(\);/);
  assert.match(workerSrc, /if \(!await isDeviceIdAllowedForVoiceStudio\(env, env\.NEMO_DB, studioDevice\[1\]\)\)\s*\{\s*return voiceStudioUnavailableResp\(\);/);
  assert.equal(
    (await handleInternalVoiceApplied(
      mkReq("/api/internal/voice-applied", "POST", { device_id: "deskbot-01", ownership_epoch: 1 }, { "X-Voice-Gateway-Secret": GW_SECRET }),
      env,
    )).status,
    404,
  );

  // Legacy endpoints continue working untouched for existing clients
  const legacyOther = await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-04/voice-config", "GET", null, otherTok), env);
  assert.equal(legacyOther.status, 200);
  const tok4 = await deriveDeviceVoiceToken(GW_SECRET, "deskbot-04", 1);
  const auth4 = await handleInternalGatewayAuthorize(
    mkReq("/authorize", "POST", { device_id: "deskbot-04", token: tok4, session_id: "sess_legacy_01", snapshot_version: 1 }, { "X-Voice-Gateway-Secret": GW_SECRET }),
    env,
  );
  // deskbot-04 has mode='xiaozhi' in fixture, so legacy authorize enforces device_mode_disabled (403) without issuing a Studio snapshot
  assert.equal(auth4.status, 403);
  const auth4Json = await auth4.json();
  assert.equal(auth4Json.reason, "device_mode_disabled");
  assert.equal(auth4Json.snapshot, undefined);
});

test("Exact owner+device+ownership_version allowlist isolates DB-001 from DB-004 and revokes on ownership bump", async (t) => {
  const { sqlite, env } = makeFixture(t, {
    VOICE_STUDIO_ENABLED: "false",
    VOICE_STUDIO_BETA_ENABLE: "true",
    VOICE_STUDIO_BETA_ALLOWLIST: "owner-bro:deskbot-01:1,malformed:entry",
    GRAPHICS_V2_ENABLED: "false",
  });
  const broTok = { Authorization: `Bearer ${await signAccessJwt(JWT, { sub: "owner-bro" })}` };
  const otherTok = { Authorization: `Bearer ${await signAccessJwt(JWT, { sub: "owner-other" })}` };
  const adminHdr = { "X-Admin-Key": ADMIN_KEY };

  // DB-001 / owner-bro allowed
  assert.equal(await isOwnerAllowedForVoiceStudio(env, env.NEMO_DB, "owner-bro"), true);
  assert.equal(await isOwnerAllowedForVoiceStudio(env, env.NEMO_DB, "owner-other"), false);
  assert.equal(await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, "deskbot-01", 1), true);
  assert.equal(await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, "deskbot-01", 2), false);
  assert.equal(await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, "deskbot-04", 1), false);

  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/voice/presets", "GET", null, broTok), env)).status, 200);
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-01/voice-config/studio", "GET", null, broTok), env)).status, 200);
  assert.equal(await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, "deskbot-01"), true);

  // DB-004 / owner-other strictly fail-closed (even for admin & internal secret!)
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/voice/presets", "GET", null, otherTok), env)).status, 404);
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-04/voice-config/studio", "GET", null, otherTok), env)).status, 404);
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-04/voice-config/studio/preview", "POST", {}, otherTok), env)).status, 404);
  assert.equal(await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, "deskbot-04"), false);
  assert.equal(
    (await handleInternalVoiceApplied(
      mkReq("/api/internal/voice-applied", "POST", { device_id: "deskbot-04", ownership_epoch: 1 }, { "X-Voice-Gateway-Secret": GW_SECRET }),
      env,
    )).status,
    404,
  );

  // DB-001 internal authorize issues snapshot; DB-004 stays legacy (no snapshot)
  const tok1 = await deriveDeviceVoiceToken(GW_SECRET, "deskbot-01", 1);
  const auth1 = await (await handleInternalGatewayAuthorize(
    mkReq("/authorize", "POST", { device_id: "deskbot-01", token: tok1, session_id: "sess_beta_0001", snapshot_version: 1 }, { "X-Voice-Gateway-Secret": GW_SECRET }),
    env,
  )).json();
  assert.equal(auth1.allowed, true);
  assert.equal(auth1.snapshot?.device_id, "deskbot-01");

  // Switch deskbot-04 temporarily to nemo_pilot in SQLite to prove legacy authorize works WITHOUT issuing a Studio snapshot
  sqlite.exec("UPDATE device_voice_configs SET mode='nemo_pilot' WHERE device_id='deskbot-04'");
  const tok4 = await deriveDeviceVoiceToken(GW_SECRET, "deskbot-04", 1);
  const auth4 = await (await handleInternalGatewayAuthorize(
    mkReq("/authorize", "POST", { device_id: "deskbot-04", token: tok4, session_id: "sess_beta_0004", snapshot_version: 1 }, { "X-Voice-Gateway-Secret": GW_SECRET }),
    env,
  )).json();
  assert.equal(auth4.allowed, true);
  assert.equal(auth4.snapshot, undefined);
  sqlite.exec("UPDATE device_voice_configs SET mode='xiaozhi' WHERE device_id='deskbot-04'");

  // Graphics V2 remains OFF even when Voice Studio beta is ON
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-01/graphics-v2/catalog", "GET", null, broTok), env)).status, 404);

  // Bumping ownership_version revokes DB-001 allowlist entry immediately
  sqlite.exec("UPDATE devices SET ownership_version=2 WHERE device_id='deskbot-01'");
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/voice/presets", "GET", null, broTok), env)).status, 404);
  assert.equal((await handleNemoApiRequest(mkReq("/api/v1/devices/deskbot-01/voice-config/studio", "GET", null, broTok), env)).status, 404);
  assert.equal(await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, "deskbot-01"), false);
});
