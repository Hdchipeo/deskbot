// Nemo Voice Gateway Control Plane (D1-backed config, HMAC device tokens, dev quotas, metadata usage).
// Never returns provider API keys or device tokens in HTTP responses.
import { issueVoiceSnapshot, acknowledgeVoiceSnapshot, findOwnedDesired, notifyVoiceConfig } from "./voice_studio.mjs";
import { MAX_CUSTOM_PROMPT_CHARS, sanitizeCustomPrompt } from "./voice_conversation.mjs";
import { isDeviceAllowedForVoiceStudio, isDeviceIdAllowedForVoiceStudio, voiceStudioUnavailableResp } from "./voice_studio_beta_gate.mjs";

const DEVICE_ID_RE = /^[a-z0-9][a-z0-9-]{2,22}$/;
const LANG_RE = /^[a-z]{2,3}-[A-Z]{2}$/;
const VOICE_RE = /^[A-Za-z0-9_-]{0,32}$/;
const MODEL_RE = /^[A-Za-z0-9._-]{1,64}$/;
const TOKEN_RE = /^nv1\.([a-z0-9][a-z0-9-]{2,22})\.([1-9][0-9]{0,8})\.([a-f0-9]{32})$/;
const SESSION_ID_RE = /^[a-zA-Z0-9_-]{8,64}$/;
const TRANSCRIPT_ID_RE = /^[a-zA-Z0-9_.:-]{8,96}$/;
const MAX_TRANSCRIPTS_PER_DEVICE = 200;
const MAX_CHAT_INPUT_CHARS = 1000;
const MAX_CHAT_DAILY_MESSAGES = 100;

const VOICE_CATALOG = {
  version: 1,
  voices: ["", "Puck", "Aoede", "Kore", "Charon", "Fenrir", "Leda", "Zephyr", "Autonoe", "Sadachbia"],
  trial_voices: ["Leda", "Zephyr", "Autonoe", "Sadachbia"],
};
const PREVIEW_LANGS = new Set(["vi-VN", "en-US"]);
const CHAT_AI_MODELS = [
  "@cf/meta/llama-3.3-70b-instruct-fp8-fast",
  "@cf/meta/llama-3.1-8b-instruct",
];
const PRESETS = new Set(["vi_general", "english_practice"]);
const MODES = new Set(["xiaozhi", "nemo_pilot"]);
const PROVIDERS = new Set(["gemini"]);

const json = (body, status = 200) =>
  new Response(JSON.stringify(body), {
    status,
    headers: { "Content-Type": "application/json", "Cache-Control": "no-store" },
  });

const errResp = (message, status, extra = {}) =>
  json({ ok: false, error: message, ...extra }, status);

const nowSec = () => Math.floor(Date.now() / 1000);
// Use Asia/Ho_Chi_Minh (UTC+7) day boundary so daily quotas match user/developer expectations.
export function currentDayKey(nowMs = Date.now()) {
  return new Date(nowMs + 7 * 3600 * 1000).toISOString().slice(0, 10);
}

function timingSafeEqualStr(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) {
    diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  }
  return diff === 0;
}

function bytesToHex(buf) {
  return Array.from(new Uint8Array(buf), (b) => b.toString(16).padStart(2, "0")).join("");
}

export async function deriveDeviceVoiceToken(secret, deviceId, tokenVersion) {
  if (!secret || secret.length < 24) throw new Error("VOICE_GATEWAY_SHARED_SECRET missing");
  if (!DEVICE_ID_RE.test(deviceId)) throw new Error("Invalid device_id");
  const ver = Number(tokenVersion);
  if (!Number.isInteger(ver) || ver < 1) throw new Error("Invalid token_version");
  const enc = new TextEncoder();
  const key = await crypto.subtle.importKey(
    "raw",
    enc.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    ["sign"],
  );
  const sig = await crypto.subtle.sign("HMAC", key, enc.encode(`nv1:${deviceId}:${ver}`));
  const hex32 = bytesToHex(sig).slice(0, 32);
  return `nv1.${deviceId}.${ver}.${hex32}`;
}

export async function verifyDeviceVoiceToken(secret, token) {
  if (typeof token !== "string") return null;
  const match = TOKEN_RE.exec(token);
  if (!match) return null;
  const deviceId = match[1];
  const tokenVersion = Number(match[2]);
  const expected = await deriveDeviceVoiceToken(secret, deviceId, tokenVersion);
  if (!timingSafeEqualStr(token, expected)) return null;
  return { deviceId, tokenVersion };
}

function isAllowedWsUrl(raw) {
  if (typeof raw !== "string" || raw.length > 120) return false;
  let u;
  try {
    u = new URL(raw);
  } catch {
    return false;
  }
  if (u.username || u.password) return false;
  if (u.protocol === "wss:") return Boolean(u.hostname);
  if (u.protocol === "ws:") {
    const h = u.hostname.toLowerCase();
    return (
      h === "localhost" ||
      h === "127.0.0.1" ||
      h.endsWith(".local") ||
      /^10\.\d{1,3}\.\d{1,3}\.\d{1,3}$/.test(h) ||
      /^192\.168\.\d{1,3}\.\d{1,3}$/.test(h) ||
      /^172\.(1[6-9]|2\d|3[01])\.\d{1,3}\.\d{1,3}$/.test(h)
    );
  }
  return false;
}

function verifyInternalSecret(request, env) {
  const configured = env.VOICE_GATEWAY_SHARED_SECRET || "";
  if (configured.length < 24) {
    return errResp("VOICE_GATEWAY_SHARED_SECRET is not configured", 503);
  }
  const provided = request.headers.get("X-Voice-Gateway-Secret") || "";
  if (!timingSafeEqualStr(provided, configured)) {
    return errResp("Unauthorized gateway", 401);
  }
  return null;
}

async function readJson(request) {
  try {
    const body = await request.json();
    return body && typeof body === "object" && !Array.isArray(body) ? body : null;
  } catch {
    return null;
  }
}

function stagingGatewayWsUrl(env) {
  const raw = env?.VOICE_STUDIO_PREVIEW_URL;
  if (!raw) return "";
  try {
    const u = new URL(raw);
    if (u.protocol !== "https:" && u.protocol !== "http:") return "";
    u.protocol = u.protocol === "https:" ? "wss:" : "ws:";
    u.pathname = "/voice";
    u.search = "";
    return u.toString();
  } catch {
    return "";
  }
}

async function loadPolicy(db, env) {
  const row = await db.prepare("SELECT * FROM voice_gateway_policy WHERE id=1").first();
  if (row) return row;
  const defaultWsUrl = env?.FLEET_ENV === "staging"
    ? stagingGatewayWsUrl(env)
    : "wss://voice.chotdiy.store/voice";
  return {
    id: 1,
    enabled: 1,
    public_ws_url: defaultWsUrl,
    default_device_daily_minutes: 30,
    fleet_daily_minutes: 120,
    max_concurrent_sessions: 5,
    updated_at: nowSec(),
  };
}

function defaultDeviceConfig(deviceId) {
  return {
    device_id: deviceId,
    mode: "xiaozhi",
    provider: "gemini",
    model: "gemini-live-1",
    language: "vi-VN",
    voice: "",
    preset: "vi_general",
    custom_prompt: "",
    idle_seconds: 20,
    max_seconds: 300,
    wake_greeting_enabled: 0,
    daily_minutes_override: null,
    ws_url_override: null,
    secondary_ws_url: null,
    token_version: 1,
    config_version: 1,
    updated_at: nowSec(),
  };
}

async function loadDeviceConfig(db, deviceId) {
  const row = await db
    .prepare("SELECT * FROM device_voice_configs WHERE device_id=?")
    .bind(deviceId)
    .first();
  return row || defaultDeviceConfig(deviceId);
}

async function loadTodayUsage(db, day, deviceId) {
  const row = await db
    .prepare(
      "SELECT sessions,duration_sec,input_tokens,output_tokens,barge_in_count FROM voice_usage_daily WHERE day=? AND device_id=?",
    )
    .bind(day, deviceId)
    .first();
  return (
    row || {
      sessions: 0,
      duration_sec: 0,
      input_tokens: 0,
      output_tokens: 0,
      barge_in_count: 0,
    }
  );
}

async function loadFleetTodayUsage(db, day) {
  const row = await db
    .prepare(
      "SELECT COALESCE(SUM(sessions),0) AS sessions, COALESCE(SUM(duration_sec),0) AS duration_sec, COALESCE(SUM(input_tokens),0) AS input_tokens, COALESCE(SUM(output_tokens),0) AS output_tokens, COALESCE(SUM(barge_in_count),0) AS barge_in_count, COUNT(*) AS active_devices_today FROM voice_usage_daily WHERE day=?",
    )
    .bind(day)
    .first();
  return (
    row || {
      sessions: 0,
      duration_sec: 0,
      input_tokens: 0,
      output_tokens: 0,
      barge_in_count: 0,
      active_devices_today: 0,
    }
  );
}

function resolveEffectiveDeviceUrls(cfg, policy) {
  const override = typeof cfg.ws_url_override === "string" && cfg.ws_url_override ? cfg.ws_url_override : null;
  const secondary = override
    ? (typeof cfg.secondary_ws_url === "string" && cfg.secondary_ws_url ? cfg.secondary_ws_url : policy.public_ws_url)
    : "";
  return {
    primaryUrl: override || policy.public_ws_url,
    secondaryUrl: secondary && secondary !== (override || policy.public_ws_url) ? secondary : "",
    override,
  };
}

function sanitizeConfig(cfg, policy, usage, syncStatus = null) {
  const limitMin = cfg.daily_minutes_override ?? policy.default_device_daily_minutes;
  const limitSec = limitMin * 60;
  const usedSec = Number(usage.duration_sec || 0);
  const urls = resolveEffectiveDeviceUrls(cfg, policy);
  return {
    device_id: cfg.device_id,
    mode: cfg.mode,
    provider: cfg.provider,
    model: cfg.model,
    language: cfg.language,
    voice: cfg.voice,
    voice_catalog: VOICE_CATALOG,
    preset: cfg.preset,
    custom_prompt: sanitizeCustomPrompt(cfg.custom_prompt || ""),
    idle_seconds: cfg.idle_seconds,
    max_seconds: cfg.max_seconds,
    wake_greeting_enabled: Boolean(cfg.wake_greeting_enabled),
    daily_minutes_limit: limitMin,
    daily_minutes_override: cfg.daily_minutes_override,
    config_version: cfg.config_version,
    gateway_enabled: Boolean(policy.enabled),
    ws_url: urls.primaryUrl,
    ws_url_override: cfg.ws_url_override ?? null,
    secondary_ws_url: cfg.secondary_ws_url ?? null,
    effective_secondary_ws_url: urls.secondaryUrl || null,
    ...(syncStatus ? { sync_status: syncStatus } : {}),
    updated_at: cfg.updated_at,
    usage_today: {
      sessions: Number(usage.sessions || 0),
      used_sec: usedSec,
      limit_sec: limitSec,
      remaining_sec: Math.max(0, limitSec - usedSec),
      input_tokens: Number(usage.input_tokens || 0),
      output_tokens: Number(usage.output_tokens || 0),
      barge_in_count: Number(usage.barge_in_count || 0),
    },
  };
}

async function loadVoiceSyncStatus(env, db, device, cfg, studioEnabled) {
  if (!cfg || cfg.mode !== "nemo_pilot") {
    return { status: "xiaozhi", applied_version: null, route_synced: false };
  }
  let routeSynced = false;
  if (env?.DESKBOT_DO) {
    try {
      const st = await env.DESKBOT_DO.getByName(cfg.device_id).getStatus();
      routeSynced = Boolean(st?.voice_route_sync_ack?.ok);
    } catch {
      routeSynced = false;
    }
  }
  if (studioEnabled && device?.ownership_version != null) {
    try {
      const applied = await db
        .prepare(
          "SELECT status, config_version FROM voice_studio_applied WHERE device_id=? AND ownership_epoch=?",
        )
        .bind(cfg.device_id, device.ownership_version)
        .first();
      if (applied) {
        const appliedVer = Number.isInteger(applied.config_version) ? applied.config_version : null;
        if (appliedVer === cfg.config_version && applied.status === "applied") {
          return { status: "applied", applied_version: appliedVer, route_synced: routeSynced };
        }
        if (appliedVer === cfg.config_version && applied.status === "degraded") {
          return { status: "degraded", applied_version: appliedVer, route_synced: routeSynced };
        }
        return { status: "pending", applied_version: appliedVer, route_synced: routeSynced };
      }
    } catch {
      // Pre-0011 schema fallback: rely on routeSynced only.
    }
  }
  return {
    status: routeSynced ? "applied" : "pending",
    applied_version: routeSynced ? cfg.config_version : null,
    route_synced: routeSynced,
  };
}

function validateIntRange(value, min, max) {
  return Number.isInteger(value) && value >= min && value <= max;
}

export async function buildVoiceGatewayRpcParams(env, db, deviceId, next) {
  if (next.mode === "nemo_pilot") {
    const policy = await loadPolicy(db, env);
    if (!env.VOICE_GATEWAY_SHARED_SECRET || env.VOICE_GATEWAY_SHARED_SECRET.length < 24) {
      return { rpcParams: null, pushError: "VOICE_GATEWAY_SHARED_SECRET not configured" };
    }
    const token = await deriveDeviceVoiceToken(
      env.VOICE_GATEWAY_SHARED_SECRET,
      deviceId,
      next.token_version ?? 1,
    );
    let effective = next;
    if (!Object.hasOwn(next, "ws_url_override") || !Object.hasOwn(next, "secondary_ws_url")) {
      try {
        const routeRow = await db
          .prepare("SELECT ws_url_override, secondary_ws_url FROM device_voice_configs WHERE device_id=?")
          .bind(deviceId)
          .first();
        if (routeRow) {
          effective = {
            ...next,
            ws_url_override: routeRow.ws_url_override ?? null,
            secondary_ws_url: routeRow.secondary_ws_url ?? null,
          };
        }
      } catch {
        // Pre-0015 schema fallback: keep global policy URL.
      }
    }
    const urls = resolveEffectiveDeviceUrls(effective, policy);
    return {
      rpcParams: {
        action: "set",
        mode: "nemo_pilot",
        url: urls.primaryUrl,
        secondary_url: urls.secondaryUrl,
        failover_threshold: 2,
        recovery_probe_sec: 180,
        stable_hold_sec: 60,
        token,
        protocol_version: 2,
        fallback_to_xiaozhi: true,
        hello_timeout_ms: urls.primaryUrl.startsWith("wss://") ? 6000 : 3000,
        cooldown_sec: 30,
        wake_greeting_enabled: Boolean(next.wake_greeting_enabled),
      },
      pushError: "",
    };
  }
  return {
    rpcParams: {
      action: "set",
      mode: "xiaozhi",
      wake_greeting_enabled: Boolean(next.wake_greeting_enabled),
    },
    pushError: "",
  };
}

export function handleOwnerVoiceConfig(request, env, device, pushDeviceRpc = null) {
  if (!device.owner_user_id || !Number.isInteger(device.ownership_version)) {
    return errResp("Device not found or forbidden", 403);
  }
  return handleVoiceConfig(request, env, device, pushDeviceRpc, false);
}

export function handleAdminDeviceVoiceConfig(request, env, deviceId, pushDeviceRpc = null) {
  return handleVoiceConfig(request, env, { device_id: deviceId }, pushDeviceRpc, true);
}

function voiceOwnerStillCurrent(db, device) {
  return db.prepare("SELECT 1 AS owned FROM devices WHERE device_id=? AND owner_user_id=? AND ownership_version=?")
    .bind(device.device_id, device.owner_user_id, device.ownership_version).first();
}

async function handleVoiceConfig(request, env, device, pushDeviceRpc, admin) {
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);
  const deviceId = device.device_id;
  if (!DEVICE_ID_RE.test(deviceId)) return errResp("Invalid device_id", 400);

  const day = currentDayKey();
  const policy = await loadPolicy(db, env);
  let current = await loadDeviceConfig(db, deviceId);
  const studioEnabled = !admin && isDeviceAllowedForVoiceStudio(env, device);
  const studioVoice = async () => {
    if (!studioEnabled) return null;
    const desired = await findOwnedDesired(db, device);
    return desired?.config_json ? JSON.parse(desired.config_json).voice : null;
  };
  const legacyView = (config, voice) => voice ? { ...config, voice } : config;

  if (request.method === "GET") {
    const usage = await loadTodayUsage(db, day, deviceId);
    const voice = await studioVoice();
    if (!admin && !await voiceOwnerStillCurrent(db, device)) return errResp("Device not found or forbidden", 403);
    const viewCfg = legacyView(current, voice);
    const syncStatus = await loadVoiceSyncStatus(env, db, device, current, studioEnabled);
    return json({ ok: true, day, config: sanitizeConfig(viewCfg, policy, usage, syncStatus) });
  }

  if (!["PUT", "PATCH"].includes(request.method)) {
    return errResp("Method not allowed", 405);
  }

  const body = await readJson(request);
  if (!body) return errResp("Invalid JSON body", 400);
  const expected = body.expected_config_version;
  if ((request.method === "PATCH" || expected !== undefined) &&
      (!Number.isSafeInteger(expected) || expected < 1)) {
    return errResp("expected_config_version must be a positive integer", 400);
  }
  if (!admin && ["provider", "model", "max_seconds", "daily_minutes_override", "rotate_token", "sync_transport", "ws_url_override", "secondary_ws_url"]
      .some((field) => Object.hasOwn(body, field))) {
    return errResp("Field requires admin access", 403);
  }

  const changes = {};
  if (body.mode !== undefined) {
    if (!MODES.has(body.mode)) return errResp("mode must be xiaozhi or nemo_pilot", 400);
    changes.mode = body.mode;
  }
  if (body.provider !== undefined) {
    if (!PROVIDERS.has(body.provider)) return errResp("Unsupported provider", 400);
    changes.provider = body.provider;
  }
  if (body.model !== undefined) {
    if (typeof body.model !== "string" || !MODEL_RE.test(body.model)) {
      return errResp("Invalid model", 400);
    }
    changes.model = body.model;
  }
  if (body.language !== undefined) {
    if (typeof body.language !== "string" || !LANG_RE.test(body.language)) {
      return errResp("Invalid language tag", 400);
    }
    changes.language = body.language;
  }
  if (body.voice !== undefined) {
    if (typeof body.voice !== "string" || !VOICE_RE.test(body.voice)) {
      return errResp("Invalid voice", 400);
    }
    // Keep a previously configured voice even when an older catalog lacks it.
    if (!admin && !VOICE_CATALOG.voices.includes(body.voice) && body.voice !== current.voice) {
      return errResp("Unsupported voice", 400);
    }
    if (VOICE_CATALOG.voices.includes(body.voice) || admin) changes.voice = body.voice;
  }
  if (body.preset !== undefined) {
    if (!PRESETS.has(body.preset)) return errResp("Invalid preset", 400);
    changes.preset = body.preset;
  }
  if (body.custom_prompt !== undefined) {
    if (typeof body.custom_prompt !== "string") {
      return errResp("custom_prompt must be a string", 400);
    }
    if (body.custom_prompt.length > MAX_CUSTOM_PROMPT_CHARS) {
      return errResp(`custom_prompt max ${MAX_CUSTOM_PROMPT_CHARS} chars`, 400);
    }
    changes.custom_prompt = sanitizeCustomPrompt(body.custom_prompt);
  }
  if (body.idle_seconds !== undefined) {
    if (!validateIntRange(body.idle_seconds, 5, 60)) {
      return errResp("idle_seconds must be integer 5..60", 400);
    }
    changes.idle_seconds = body.idle_seconds;
  }
  if (body.wake_greeting_enabled !== undefined) {
    if (typeof body.wake_greeting_enabled !== "boolean") {
      return errResp("wake_greeting_enabled must be boolean", 400);
    }
    changes.wake_greeting_enabled = body.wake_greeting_enabled ? 1 : 0;
  }
  if (body.max_seconds !== undefined) {
    if (!validateIntRange(body.max_seconds, 30, 300)) {
      return errResp("max_seconds must be integer 30..300", 400);
    }
    changes.max_seconds = body.max_seconds;
  }
  if (body.daily_minutes_override !== undefined) {
    if (
      body.daily_minutes_override !== null &&
      !validateIntRange(body.daily_minutes_override, 1, 1440)
    ) {
      return errResp("daily_minutes_override must be null or integer 1..1440", 400);
    }
    changes.daily_minutes_override = body.daily_minutes_override;
  }
  if (body.ws_url_override !== undefined) {
    if (body.ws_url_override !== null && !isAllowedWsUrl(body.ws_url_override)) {
      return errResp("ws_url_override must be null or allowed wss:// / local ws:// URL", 400);
    }
    changes.ws_url_override = body.ws_url_override;
  }
  if (body.secondary_ws_url !== undefined) {
    if (body.secondary_ws_url !== null && !isAllowedWsUrl(body.secondary_ws_url)) {
      return errResp("secondary_ws_url must be null or allowed wss:// / local ws:// URL", 400);
    }
    changes.secondary_ws_url = body.secondary_ws_url;
  }

  const rotateToken = body.rotate_token === true;
  const checkOwner = admin ? "" : `AND EXISTS (
    SELECT 1 FROM devices WHERE device_id=? AND owner_user_id=? AND ownership_version=?
  )`;
  const ownerScope = admin ? [] : [deviceId, device.owner_user_id, device.ownership_version];
  let next;
  let clearStudioPreset = false;
  for (let attempt = 0; attempt < 3; attempt++) {
    if (expected !== undefined && current.config_version !== expected) break;
    const value = { ...current, ...changes };
    const managedVoice = await studioVoice();
    clearStudioPreset = false;
    if (managedVoice) {
      // Versioned PATCH with an explicit voice choice overrides the Studio preset
      // atomically so no silent preset rollback occurs; unversioned legacy PUT
      // continues preserving Studio-managed fields.
      if (expected === undefined) {
        value.voice = current.voice;
        value.mode = current.mode;
        value.language = current.language;
        value.preset = current.preset;
        value.custom_prompt = current.custom_prompt;
        value.wake_greeting_enabled = current.wake_greeting_enabled;
      } else if (Object.hasOwn(changes, "voice")) {
        value.voice = changes.voice;
        if (changes.voice !== managedVoice) {
          clearStudioPreset = true;
        }
      } else {
        value.voice = current.voice;
      }
    }
    // Old apps display unknown voices as Default and send that value on unrelated saves.
    if (!admin && expected === undefined && changes.voice === "" &&
        VOICE_CATALOG.trial_voices.includes(current.voice)) {
      value.voice = current.voice;
    }
    if (managedVoice && !rotateToken && !clearStudioPreset &&
        Object.keys(changes).every(field => value[field] === current[field])) {
      next = current;
      break;
    }
    const studioClearClause = clearStudioPreset
      ? ", sound_preset_id=NULL, pinned_revision=NULL, dsp_override=NULL"
      : "";
    const hasRouteCols = Object.hasOwn(value, "ws_url_override") || Object.hasOwn(changes, "ws_url_override") || Object.hasOwn(changes, "secondary_ws_url");
    if (hasRouteCols) {
      next = await db.prepare(
        `INSERT INTO device_voice_configs
          (device_id,mode,provider,model,language,voice,preset,custom_prompt,idle_seconds,max_seconds,wake_greeting_enabled,daily_minutes_override,ws_url_override,secondary_ws_url,token_version,config_version,updated_at)
         SELECT ?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?
         WHERE ( ? = 1 OR EXISTS (SELECT 1 FROM device_voice_configs WHERE device_id=?) )
           ${checkOwner}
         ON CONFLICT(device_id) DO UPDATE SET
           mode=excluded.mode, provider=excluded.provider, model=excluded.model,
           language=excluded.language, voice=excluded.voice, preset=excluded.preset,
           custom_prompt=excluded.custom_prompt, idle_seconds=excluded.idle_seconds,
           max_seconds=excluded.max_seconds, wake_greeting_enabled=excluded.wake_greeting_enabled,
           daily_minutes_override=excluded.daily_minutes_override,
           ws_url_override=excluded.ws_url_override,
           secondary_ws_url=excluded.secondary_ws_url,
           token_version=excluded.token_version, config_version=excluded.config_version, updated_at=excluded.updated_at${studioClearClause}
         WHERE device_voice_configs.config_version=?
         RETURNING *`,
      ).bind(
        deviceId, value.mode, value.provider, value.model, value.language, value.voice,
        value.preset, sanitizeCustomPrompt(value.custom_prompt || ""), value.idle_seconds,
        value.max_seconds, value.wake_greeting_enabled ? 1 : 0, value.daily_minutes_override,
        value.ws_url_override ?? null, value.secondary_ws_url ?? null,
        current.token_version + Number(rotateToken),
        current.config_version + 1, nowSec(), current.config_version, deviceId, ...ownerScope, current.config_version,
      ).first();
    } else {
      next = await db.prepare(
        `INSERT INTO device_voice_configs
          (device_id,mode,provider,model,language,voice,preset,custom_prompt,idle_seconds,max_seconds,wake_greeting_enabled,daily_minutes_override,token_version,config_version,updated_at)
         SELECT ?,?,?,?,?,?,?,?,?,?,?,?,?,?,?
         WHERE ( ? = 1 OR EXISTS (SELECT 1 FROM device_voice_configs WHERE device_id=?) )
           ${checkOwner}
         ON CONFLICT(device_id) DO UPDATE SET
           mode=excluded.mode, provider=excluded.provider, model=excluded.model,
           language=excluded.language, voice=excluded.voice, preset=excluded.preset,
           custom_prompt=excluded.custom_prompt, idle_seconds=excluded.idle_seconds,
           max_seconds=excluded.max_seconds, wake_greeting_enabled=excluded.wake_greeting_enabled,
           daily_minutes_override=excluded.daily_minutes_override,
           token_version=excluded.token_version, config_version=excluded.config_version, updated_at=excluded.updated_at${studioClearClause}
         WHERE device_voice_configs.config_version=?
         RETURNING *`,
      ).bind(
        deviceId, value.mode, value.provider, value.model, value.language, value.voice,
        value.preset, sanitizeCustomPrompt(value.custom_prompt || ""), value.idle_seconds,
        value.max_seconds, value.wake_greeting_enabled ? 1 : 0, value.daily_minutes_override, current.token_version + Number(rotateToken),
        current.config_version + 1, nowSec(), current.config_version, deviceId, ...ownerScope, current.config_version,
      ).first();
    }
    if (next) break;
    current = await loadDeviceConfig(db, deviceId);
  }
  if (!next) {
    if (!admin && !await db.prepare(`SELECT 1 AS owned WHERE 1=1 ${checkOwner}`).bind(...ownerScope).first()) {
      return errResp("Device not found or forbidden", 403);
    }
    return errResp("Voice configuration changed", 409, { config_version: current.config_version });
  }

  let pushed = false;
  let pushError = "";
  const routeChanged = (current.ws_url_override ?? null) !== (next.ws_url_override ?? null) ||
    (current.secondary_ws_url ?? null) !== (next.secondary_ws_url ?? null);
  const transportChanged = current.mode !== next.mode || rotateToken || routeChanged || (admin && body.sync_transport === true);
  const greetingChanged = Boolean(current.wake_greeting_enabled) !== Boolean(next.wake_greeting_enabled);
  const voiceClearedStudioPreset = !admin && next.mode === "nemo_pilot" && clearStudioPreset;
  const stillCurrent = `SELECT 1 AS current FROM device_voice_configs
    WHERE device_id=? AND mode=? AND token_version=? ${checkOwner}`;
  if ((transportChanged || greetingChanged || voiceClearedStudioPreset) && typeof pushDeviceRpc === "function" &&
      await db.prepare(stillCurrent).bind(deviceId, next.mode, next.token_version, ...ownerScope).first()) {
    try {
      let rpcParams;
      if (next.mode === "nemo_pilot") {
        if (!env.VOICE_GATEWAY_SHARED_SECRET || env.VOICE_GATEWAY_SHARED_SECRET.length < 24) {
          pushError = "VOICE_GATEWAY_SHARED_SECRET not configured";
        } else {
          const token = await deriveDeviceVoiceToken(
            env.VOICE_GATEWAY_SHARED_SECRET,
            deviceId,
            next.token_version,
          );
          const urls = resolveEffectiveDeviceUrls(next, policy);
          rpcParams = {
            action: "set",
            mode: "nemo_pilot",
            url: urls.primaryUrl,
            secondary_url: urls.secondaryUrl,
            failover_threshold: 2,
            recovery_probe_sec: 180,
            stable_hold_sec: 60,
            token,
            protocol_version: 2,
            fallback_to_xiaozhi: true,
            hello_timeout_ms: urls.primaryUrl.startsWith("wss://") ? 6000 : 3000,
            cooldown_sec: 30,
            wake_greeting_enabled: Boolean(next.wake_greeting_enabled),
          };
        }
      } else {
        rpcParams = {
          action: "set",
          mode: "xiaozhi",
          wake_greeting_enabled: Boolean(next.wake_greeting_enabled),
        };
      }
      if (rpcParams) {
        const res = await pushDeviceRpc("voice_gateway_config", rpcParams);
        pushed = Boolean(res?.pushed);
      }
    } catch (err) {
      pushError = String(err?.message || "rpc_push_failed");
    }
  }

  const usage = await loadTodayUsage(db, day, deviceId);
  const effectiveVoice = await studioVoice();
  if (!admin && !await voiceOwnerStillCurrent(db, device)) return errResp("Device not found or forbidden", 403);
  if (!admin && next !== current) await notifyVoiceConfig(env, deviceId, device.ownership_version);
  const syncStatus = await loadVoiceSyncStatus(env, db, device, next, studioEnabled);
  return json({
    ok: true,
    day,
    pushed,
    ...(pushError ? { push_error: pushError } : {}),
    config: sanitizeConfig(legacyView(next, effectiveVoice), policy, usage, syncStatus),
  });
}

export async function handleOwnerVoiceUsage(request, env, device) {
  if (request.method !== "GET") return errResp("Method not allowed", 405);
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);
  const day = currentDayKey();
  const policy = await loadPolicy(db, env);
  const cfg = await loadDeviceConfig(db, device.device_id);
  const today = await loadTodayUsage(db, day, device.device_id);
  const history = await db
    .prepare(
      `SELECT day,sessions,duration_sec,input_tokens,output_tokens,barge_in_count
       FROM voice_usage_daily WHERE device_id=? ORDER BY day DESC LIMIT 7`,
    )
    .bind(device.device_id)
    .all();
  const limitSec = (cfg.daily_minutes_override ?? policy.default_device_daily_minutes) * 60;
  return json({
    ok: true,
    day,
    today: {
      ...today,
      limit_sec: limitSec,
      remaining_sec: Math.max(0, limitSec - Number(today.duration_sec || 0)),
    },
    history: history.results || [],
  });
}

export async function handleAdminVoicePolicy(request, env) {
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);
  const day = currentDayKey();

  if (request.method === "GET") {
    const policy = await loadPolicy(db, env);
    const fleet = await loadFleetTodayUsage(db, day);
    const fleetLimitSec = Number(policy.fleet_daily_minutes) * 60;
    const fleetUsedSec = Number(fleet.duration_sec || 0);
    return json({
      ok: true,
      day,
      policy: {
        ...policy,
        enabled: Boolean(policy.enabled),
      },
      fleet_today: {
        ...fleet,
        fleet_used_sec: fleetUsedSec,
        fleet_limit_sec: fleetLimitSec,
        fleet_remaining_sec: Math.max(0, fleetLimitSec - fleetUsedSec),
      },
    });
  }

  if (request.method !== "PUT") return errResp("Method not allowed", 405);
  const body = await readJson(request);
  if (!body) return errResp("Invalid JSON body", 400);
  const cur = await loadPolicy(db, env);
  const next = { ...cur };

  if (body.enabled !== undefined) {
    if (typeof body.enabled !== "boolean") return errResp("enabled must be boolean", 400);
    next.enabled = body.enabled ? 1 : 0;
  }
  if (body.public_ws_url !== undefined) {
    if (!isAllowedWsUrl(body.public_ws_url)) {
      return errResp("public_ws_url must be wss:// or local RFC1918 ws://", 400);
    }
    next.public_ws_url = body.public_ws_url;
  }
  if (body.default_device_daily_minutes !== undefined) {
    if (!validateIntRange(body.default_device_daily_minutes, 1, 1440)) {
      return errResp("default_device_daily_minutes must be 1..1440", 400);
    }
    next.default_device_daily_minutes = body.default_device_daily_minutes;
  }
  if (body.fleet_daily_minutes !== undefined) {
    if (!validateIntRange(body.fleet_daily_minutes, 1, 14400)) {
      return errResp("fleet_daily_minutes must be 1..14400", 400);
    }
    next.fleet_daily_minutes = body.fleet_daily_minutes;
  }
  if (body.max_concurrent_sessions !== undefined) {
    if (!validateIntRange(body.max_concurrent_sessions, 1, 100)) {
      return errResp("max_concurrent_sessions must be 1..100", 400);
    }
    next.max_concurrent_sessions = body.max_concurrent_sessions;
  }
  next.updated_at = nowSec();

  await db
    .prepare(
      `INSERT INTO voice_gateway_policy
         (id,enabled,public_ws_url,default_device_daily_minutes,fleet_daily_minutes,max_concurrent_sessions,updated_at)
       VALUES (1,?,?,?,?,?,?)
       ON CONFLICT(id) DO UPDATE SET
         enabled=excluded.enabled,
         public_ws_url=excluded.public_ws_url,
         default_device_daily_minutes=excluded.default_device_daily_minutes,
         fleet_daily_minutes=excluded.fleet_daily_minutes,
         max_concurrent_sessions=excluded.max_concurrent_sessions,
         updated_at=excluded.updated_at`,
    )
    .bind(
      next.enabled,
      next.public_ws_url,
      next.default_device_daily_minutes,
      next.fleet_daily_minutes,
      next.max_concurrent_sessions,
      next.updated_at,
    )
    .run();

  const fleet = await loadFleetTodayUsage(db, day);
  const fleetLimitSec = Number(next.fleet_daily_minutes) * 60;
  return json({
    ok: true,
    day,
    policy: { ...next, enabled: Boolean(next.enabled) },
    fleet_today: {
      ...fleet,
      fleet_used_sec: Number(fleet.duration_sec || 0),
      fleet_limit_sec: fleetLimitSec,
      fleet_remaining_sec: Math.max(0, fleetLimitSec - Number(fleet.duration_sec || 0)),
    },
  });
}

export async function handleAdminVoiceOverview(request, env) {
  if (request.method !== "GET") return errResp("Method not allowed", 405);
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);
  const day = currentDayKey();
  const policy = await loadPolicy(db, env);
  const fleet = await loadFleetTodayUsage(db, day);
  const configsRes = await db
    .prepare(
      `SELECT c.*, COALESCE(u.sessions,0) AS sessions, COALESCE(u.duration_sec,0) AS duration_sec,
              COALESCE(u.input_tokens,0) AS input_tokens, COALESCE(u.output_tokens,0) AS output_tokens,
              COALESCE(u.barge_in_count,0) AS barge_in_count
       FROM device_voice_configs c
       LEFT JOIN voice_usage_daily u ON u.device_id=c.device_id AND u.day=?
       ORDER BY c.device_id ASC`,
    )
    .bind(day)
    .all();
  const recentRes = await db
    .prepare(
      `SELECT session_id,day,device_id,provider,model,duration_sec,input_tokens,output_tokens,barge_in_count,underruns,close_reason,created_at
       FROM voice_sessions_log ORDER BY created_at DESC LIMIT 20`,
    )
    .all();
  const fleetLimitSec = Number(policy.fleet_daily_minutes) * 60;
  return json({
    ok: true,
    day,
    policy: { ...policy, enabled: Boolean(policy.enabled) },
    fleet_today: {
      ...fleet,
      fleet_used_sec: Number(fleet.duration_sec || 0),
      fleet_limit_sec: fleetLimitSec,
      fleet_remaining_sec: Math.max(0, fleetLimitSec - Number(fleet.duration_sec || 0)),
    },
    devices: (configsRes.results || []).map((row) =>
      sanitizeConfig(row, policy, row),
    ),
    recent_sessions: recentRes.results || [],
  });
}

export async function handleInternalGatewayAuthorize(request, env) {
  if (request.method !== "POST") return errResp("Method not allowed", 405);
  const authErr = verifyInternalSecret(request, env);
  if (authErr) return authErr;
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);

  const body = await readJson(request);
  if (!body || typeof body.token !== "string") {
    return errResp("Missing token", 400, { allowed: false, reason: "missing_token" });
  }
  const verified = await verifyDeviceVoiceToken(env.VOICE_GATEWAY_SHARED_SECRET, body.token);
  if (!verified) {
    return errResp("Invalid token", 401, { allowed: false, reason: "invalid_token" });
  }
  const headerDeviceId = typeof body.device_id === "string" ? body.device_id.trim() : "";
  if (headerDeviceId && headerDeviceId !== verified.deviceId) {
    return errResp("Device ID mismatch", 403, { allowed: false, reason: "device_mismatch" });
  }

  const policy = await loadPolicy(db, env);
  if (!policy.enabled) {
    return errResp("Voice gateway disabled", 503, {
      allowed: false,
      reason: "gateway_disabled",
    });
  }

  const cfg = await db
    .prepare("SELECT * FROM device_voice_configs WHERE device_id=?")
    .bind(verified.deviceId)
    .first();
  if (!cfg || cfg.mode !== "nemo_pilot") {
    return errResp("Device not enabled for Nemo Voice", 403, {
      allowed: false,
      reason: "device_mode_disabled",
    });
  }
  if (cfg.token_version !== verified.tokenVersion) {
    return errResp("Token revoked", 401, { allowed: false, reason: "token_revoked" });
  }

  const day = currentDayKey();
  const deviceUsage = await loadTodayUsage(db, day, verified.deviceId);
  const fleetUsage = await loadFleetTodayUsage(db, day);
  const deviceLimitSec = (cfg.daily_minutes_override ?? policy.default_device_daily_minutes) * 60;
  const fleetLimitSec = Number(policy.fleet_daily_minutes) * 60;
  const remainingDeviceSec = Math.max(0, deviceLimitSec - Number(deviceUsage.duration_sec || 0));
  const remainingFleetSec = Math.max(0, fleetLimitSec - Number(fleetUsage.duration_sec || 0));

  if (remainingDeviceSec <= 0) {
    return errResp("Device daily quota exceeded", 429, {
      allowed: false,
      reason: "device_quota_exceeded",
    });
  }
  if (remainingFleetSec <= 0) {
    return errResp("Fleet daily quota exceeded", 429, {
      allowed: false,
      reason: "fleet_quota_exceeded",
    });
  }

  let issued;
  if (body.snapshot_version === 1 && await isDeviceIdAllowedForVoiceStudio(env, db, verified.deviceId)) {
    issued = await issueVoiceSnapshot(db, verified.deviceId, verified.tokenVersion, body.session_id);
    if (!issued) {
      return errResp("Voice configuration changed during authorization", 409, {
        allowed: false, reason: "snapshot_conflict",
      });
    }
  }

  const resolved = issued?.config ?? cfg;
  return json({
    ok: true,
    allowed: true,
    day,
    device_id: verified.deviceId,
    require_fresh_snapshot: true,
    ...(issued ? { snapshot: issued.snapshot } : {}),
    config: {
      config_version: resolved.config_version,
      provider: resolved.provider,
      model: resolved.model,
      language: resolved.language,
      voice: resolved.voice,
      voice_persona: VOICE_CATALOG.trial_voices.includes(resolved.voice) ? "nemo_youthful_v1" : "",
      preset: resolved.preset,
      custom_prompt: sanitizeCustomPrompt(resolved.custom_prompt || ""),
      idle_seconds: resolved.idle_seconds,
      max_seconds: resolved.max_seconds,
      wake_greeting_enabled: Boolean(resolved.wake_greeting_enabled),
    },
    remaining_device_sec: remainingDeviceSec,
    remaining_fleet_sec: remainingFleetSec,
  });
}

export async function handleInternalVoiceApplied(request, env) {
  if (request.method !== "POST") return errResp("Method not allowed", 405);
  const authErr = verifyInternalSecret(request, env);
  if (authErr) return authErr;
  if (!env.NEMO_DB) return errResp("D1 database not configured", 503);
  const body = await readJson(request);
  if (!await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, body?.device_id)) {
    return voiceStudioUnavailableResp();
  }
  const response = await acknowledgeVoiceSnapshot(env.NEMO_DB, body);
  if (response.ok) await notifyVoiceConfig(env, body.device_id, body.ownership_epoch);
  return response;
}

const clampNonNegInt = (v) => {
  const n = Math.floor(Number(v) || 0);
  return n < 0 ? 0 : Math.min(n, 1000000000);
};

export async function handleInternalGatewayUsage(request, env) {
  if (request.method !== "POST") return errResp("Method not allowed", 405);
  const authErr = verifyInternalSecret(request, env);
  if (authErr) return authErr;
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);

  const body = await readJson(request);
  if (!body || typeof body.session_id !== "string" || !SESSION_ID_RE.test(body.session_id)) {
    return errResp("Invalid session_id", 400);
  }
  if (typeof body.device_id !== "string" || !DEVICE_ID_RE.test(body.device_id)) {
    return errResp("Invalid device_id", 400);
  }
  const day = currentDayKey();
  const provider = PROVIDERS.has(body.provider) ? body.provider : "gemini";
  const model = typeof body.model === "string" && MODEL_RE.test(body.model) ? body.model : "gemini-live-1";
  const durationSec = Math.min(3600, clampNonNegInt(body.duration_sec));
  const inputTokens = clampNonNegInt(body.input_tokens);
  const outputTokens = clampNonNegInt(body.output_tokens);
  const bargeInCount = clampNonNegInt(body.barge_in_count);
  const underruns = clampNonNegInt(body.underruns);
  const closeReason = typeof body.close_reason === "string" ? body.close_reason.slice(0, 64) : "";
  const ts = nowSec();

  const ins = await db
    .prepare(
      `INSERT OR IGNORE INTO voice_sessions_log
         (session_id,day,device_id,provider,model,duration_sec,input_tokens,output_tokens,barge_in_count,underruns,close_reason,created_at)
       VALUES (?,?,?,?,?,?,?,?,?,?,?,?)`,
    )
    .bind(
      body.session_id,
      day,
      body.device_id,
      provider,
      model,
      durationSec,
      inputTokens,
      outputTokens,
      bargeInCount,
      underruns,
      closeReason,
      ts,
    )
    .run();

  const recorded = Number(ins?.meta?.changes || 0) > 0;
  if (recorded) {
    await db
      .prepare(
        `INSERT INTO voice_usage_daily
           (day,device_id,sessions,duration_sec,input_tokens,output_tokens,barge_in_count,updated_at)
         VALUES (?,?,1,?,?,?,?,?)
         ON CONFLICT(day,device_id) DO UPDATE SET
           sessions=sessions+1,
           duration_sec=duration_sec+excluded.duration_sec,
           input_tokens=input_tokens+excluded.input_tokens,
           output_tokens=output_tokens+excluded.output_tokens,
           barge_in_count=barge_in_count+excluded.barge_in_count,
           updated_at=excluded.updated_at`,
      )
      .bind(day, body.device_id, durationSec, inputTokens, outputTokens, bargeInCount, ts)
      .run();
  }

  return json({ ok: true, recorded, day });
}

export async function clearDeviceVoiceTranscripts(db, deviceId) {
  if (!db || !DEVICE_ID_RE.test(deviceId)) return;
  try {
    await db.prepare("DELETE FROM voice_transcripts WHERE device_id=?").bind(deviceId).run();
  } catch (err) {
    // Legacy tests/environments may not have applied migration 0007 yet.
    if (!String(err?.message || "").includes("no such table")) {
      throw err;
    }
  }
}

export async function handleInternalGatewayTranscript(request, env, broadcastEvent = null) {
  if (request.method !== "POST") return errResp("Method not allowed", 405);
  const authErr = verifyInternalSecret(request, env);
  if (authErr) return authErr;
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);

  const body = await readJson(request);
  if (!body || typeof body.id !== "string" || !TRANSCRIPT_ID_RE.test(body.id)) {
    return errResp("Invalid transcript id", 400);
  }
  if (typeof body.device_id !== "string" || !DEVICE_ID_RE.test(body.device_id)) {
    return errResp("Invalid device_id", 400);
  }
  if (typeof body.session_id !== "string" || !SESSION_ID_RE.test(body.session_id)) {
    return errResp("Invalid session_id", 400);
  }
  if (body.role !== "user" && body.role !== "assistant") {
    return errResp("role must be user or assistant", 400);
  }
  if (typeof body.text !== "string") {
    return errResp("text must be string", 400);
  }
  const text = body.text.trim().slice(0, 2000);
  if (!text) return errResp("text cannot be empty", 400);

  const epoch = body.ownership_epoch;
  if (epoch !== undefined && (!Number.isSafeInteger(epoch) || epoch < 1)) {
    return errResp("Invalid ownership epoch", 400);
  }
  // Transferred devices require a session lease. Old Gateways without this field
  // can still provide voice and usage, but cannot attach text to a new owner.
  const guarded = epoch === undefined
    ? "NOT EXISTS (SELECT 1 FROM voice_studio_owner_transfers WHERE device_id=?)"
    : `EXISTS (SELECT 1 FROM voice_studio_sessions s JOIN devices d ON d.device_id=s.device_id
       WHERE s.device_id=? AND s.session_id=? AND s.ownership_epoch=?
       AND d.ownership_version=s.ownership_epoch AND s.expires_at>=unixepoch())`;
  const ownershipArgs = epoch === undefined ? [body.device_id] : [body.device_id, body.session_id, epoch];
  const access = await db.prepare(`SELECT
    (SELECT ownership_version FROM devices WHERE device_id=?) AS epoch
    WHERE ${guarded}`).bind(body.device_id, ...ownershipArgs).first();
  if (!access) return errResp("Stale transcript session", 409);

  const interrupted = body.interrupted === true ? 1 : 0;
  const isFinal = body.final !== false;
  const rawCreated = Number(body.created_at);
  const createdAt = Number.isInteger(rawCreated) && rawCreated > 0 ? rawCreated : Date.now();

  const message = {
    id: body.id,
    device_id: body.device_id,
    session_id: body.session_id,
    role: body.role,
    text,
    interrupted: Boolean(interrupted),
    partial: !isFinal,
    created_at: createdAt,
  };

  if (!isFinal) {
    if (typeof broadcastEvent === "function") {
      try {
        await broadcastEvent({
          type: "voice_transcript",
          device_id: body.device_id,
          ...(access.epoch ? { ownership_epoch: access.epoch } : {}),
          message,
        });
      } catch {
        // Non-fatal during live streaming.
      }
    }
    return json({ ok: true, recorded: false, partial: true, message });
  }

  const ins = await db
    .prepare(
      `INSERT INTO voice_transcripts
         (id,device_id,session_id,role,text,interrupted,created_at)
       SELECT ?,?,?,?,?,?,? WHERE ${guarded}
       ON CONFLICT(id) DO UPDATE SET
         text=excluded.text,
         interrupted=excluded.interrupted
       WHERE voice_transcripts.device_id=excluded.device_id AND voice_transcripts.session_id=excluded.session_id`,
    )
    .bind(body.id, body.device_id, body.session_id, body.role, text, interrupted, createdAt, ...ownershipArgs)
    .run();

  const recorded = Number(ins?.meta?.changes || 0) > 0;

  if (recorded) {
    await db
      .prepare(
        `DELETE FROM voice_transcripts
         WHERE device_id=? AND id NOT IN (
           SELECT id FROM voice_transcripts
           WHERE device_id=?
           ORDER BY created_at DESC, id DESC
           LIMIT ?
         )`,
      )
      .bind(body.device_id, body.device_id, MAX_TRANSCRIPTS_PER_DEVICE)
      .run();

    if (typeof broadcastEvent === "function") {
      try {
        await broadcastEvent({
          type: "voice_transcript",
          device_id: body.device_id,
          ...(access.epoch ? { ownership_epoch: access.epoch } : {}),
          message,
        }, epoch === undefined ? null : body.created_at);
      } catch {
        // Live push failure must not fail transcript persistence.
      }
    }
  }

  return json({ ok: true, recorded, partial: false, message });
}

export async function ingestDeviceVoiceTranscript(env, deviceId, params, broadcastEvent = null) {
  const db = env?.NEMO_DB;
  if (!db || !DEVICE_ID_RE.test(String(deviceId || "")) || !params || typeof params !== "object") {
    return { ok: false, reason: "invalid_input" };
  }
  const role = params.role === "user" ? "user" : (params.role === "assistant" ? "assistant" : "");
  if (!role || typeof params.text !== "string") {
    return { ok: false, reason: "invalid_role_or_text" };
  }
  const text = params.text.trim().slice(0, 2000);
  if (!text) return { ok: false, reason: "empty_text" };

  const uidShort = crypto.randomUUID().replace(/-/g, "").slice(0, 12);
  const rawId = typeof params.id === "string" ? params.id.trim() : "";
  const id = TRANSCRIPT_ID_RE.test(rawId) ? rawId : `dev_${uidShort}_${role[0]}`;
  const sessionId = `xz_${currentDayKey()}`;
  const isFinal = params.final !== false;
  const rawCreated = Number(params.created_at);
  const createdAt = Number.isInteger(rawCreated) && rawCreated > 0 ? rawCreated : Date.now();
  const message = {
    id,
    device_id: deviceId,
    session_id: sessionId,
    role,
    text,
    interrupted: params.interrupted === true,
    partial: !isFinal,
    created_at: createdAt,
  };

  if (isFinal) {
    try {
      await db
        .prepare(
          `INSERT INTO voice_transcripts
             (id,device_id,session_id,role,text,interrupted,created_at)
           VALUES (?,?,?,?,?,?,?)
           ON CONFLICT(id) DO UPDATE SET
             text=excluded.text,
             interrupted=excluded.interrupted`,
        )
        .bind(id, deviceId, sessionId, role, text, message.interrupted ? 1 : 0, createdAt)
        .run();
      await db
        .prepare(
          `DELETE FROM voice_transcripts
           WHERE device_id=? AND id NOT IN (
             SELECT id FROM voice_transcripts
             WHERE device_id=?
             ORDER BY created_at DESC, id DESC
             LIMIT ?
           )`,
        )
        .bind(deviceId, deviceId, MAX_TRANSCRIPTS_PER_DEVICE)
        .run();
    } catch {
      return { ok: false, reason: "db_error" };
    }
  }

  if (typeof broadcastEvent === "function") {
    try {
      await broadcastEvent({
        type: "voice_transcript",
        device_id: deviceId,
        message,
      });
    } catch {
      // Non-fatal.
    }
  }
  return { ok: true, partial: !isFinal, message };
}

export async function handleOwnerVoiceTranscripts(request, env, device, broadcastEvent = null) {
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);
  const deviceId = device.device_id;
  if (!DEVICE_ID_RE.test(deviceId)) return errResp("Invalid device_id", 400);

  if (request.method === "GET") {
    const url = new URL(request.url);
    const rawLimit = Number(url.searchParams.get("limit") || "60");
    const limit = Number.isFinite(rawLimit) ? Math.max(1, Math.min(100, Math.floor(rawLimit))) : 60;
    const beforeParam = url.searchParams.get("before");
    const beforeMs = beforeParam !== null && beforeParam !== "" ? Number(beforeParam) : null;

    let rows;
    if (beforeMs !== null && Number.isFinite(beforeMs) && beforeMs > 0) {
      rows = await db
        .prepare(
          `SELECT id,device_id,session_id,role,text,interrupted,created_at
           FROM voice_transcripts
           WHERE device_id=? AND created_at < ?
           ORDER BY created_at DESC, id DESC
           LIMIT ?`,
        )
        .bind(deviceId, Math.floor(beforeMs), limit + 1)
        .all();
    } else {
      rows = await db
        .prepare(
          `SELECT id,device_id,session_id,role,text,interrupted,created_at
           FROM voice_transcripts
           WHERE device_id=?
           ORDER BY created_at DESC, id DESC
           LIMIT ?`,
        )
        .bind(deviceId, limit + 1)
        .all();
    }

    const list = rows.results || [];
    const hasMore = list.length > limit;
    const page = list.slice(0, limit).reverse().map((r) => ({
      id: r.id,
      device_id: r.device_id,
      session_id: r.session_id,
      role: r.role,
      text: r.text,
      interrupted: Boolean(r.interrupted),
      created_at: Number(r.created_at),
    }));
    if (device.owner_user_id && !await voiceOwnerStillCurrent(db, device)) return errResp("Device not found or forbidden", 403);
    return json({ ok: true, device_id: deviceId, messages: page, has_more: hasMore });
  }

  if (request.method === "DELETE") {
    if (device.owner_user_id) {
      await db.prepare(`DELETE FROM voice_transcripts WHERE device_id=? AND EXISTS (
        SELECT 1 FROM devices WHERE device_id=? AND owner_user_id=? AND ownership_version=?
      )`).bind(deviceId, deviceId, device.owner_user_id, device.ownership_version).run();
      if (!await voiceOwnerStillCurrent(db, device)) return errResp("Device not found or forbidden", 403);
    } else {
      await clearDeviceVoiceTranscripts(db, deviceId);
    }
    if (typeof broadcastEvent === "function") {
      try {
        await broadcastEvent({
          type: "voice_transcripts_cleared",
          device_id: deviceId,
          ...(device.ownership_version ? { ownership_epoch: device.ownership_version } : {}),
        });
      } catch {
        // Ignore broadcast errors after D1 delete succeeded.
      }
    }
    return json({ ok: true, cleared: true });
  }

  return errResp("Method not allowed", 405);
}

function currentDayStartMs(nowMs = Date.now()) {
  const dayKey = currentDayKey(nowMs);
  return Date.parse(`${dayKey}T00:00:00+07:00`);
}

function extractAiReply(result) {
  if (!result) return "";
  if (typeof result.response === "string") return result.response.trim();
  const choiceContent = result.choices?.[0]?.message?.content;
  if (typeof choiceContent === "string") return choiceContent.trim();
  return "";
}

async function loadDeviceMemoriesForPrompt(db, deviceId) {
  if (!db) return [];
  try {
    const rows = await db
      .prepare(
        "SELECT category,content FROM user_memories WHERE device_id=? AND enabled=1 ORDER BY updated_at DESC LIMIT 12",
      )
      .bind(deviceId)
      .all();
    return rows.results || [];
  } catch (err) {
    if (String(err?.message || "").includes("no such table")) return [];
    return [];
  }
}

function buildNemoChatSystemPrompt(cfg, deviceName, memories) {
  const name = (typeof deviceName === "string" && deviceName.trim()) ? deviceName.trim().slice(0, 48) : "Nemo";
  let base = cfg.preset === "english_practice"
    ? `You are ${name}, a friendly desk robot helping the user practice English over chat. Reply naturally in clear, concise English (1-4 short sentences). Gently correct grammar only if asked. You cannot directly execute physical hardware actions from text chat, so do not claim you turned something on or moved.`
    : `Bạn là ${name}, một chú robot để bàn thân thiện và thông minh. Hãy trò chuyện tự nhiên, ấm áp bằng tiếng Việt (hoặc đổi ngôn ngữ nếu người dùng yêu cầu), trả lời ngắn gọn 1-4 câu như nhắn tin. Bạn không trực tiếp điều khiển phần cứng qua khung chat này nên đừng tự nhận đã bật/tắt thiết bị vật lý.`;

  const customPrompt = sanitizeCustomPrompt(cfg?.custom_prompt || "");
  if (customPrompt) {
    base = `${base}\n\nVai trò và phong cách do người dùng tùy chỉnh:\n${customPrompt}`;
  }

  if (!memories.length) return base;
  const lines = memories
    .map((m) => `- [${String(m.category || "note")}] ${String(m.content || "").trim().slice(0, 200)}`)
    .filter((l) => l.length > 6);
  if (!lines.length) return base;
  return `${base}\n\nGhi nhớ người dùng (chỉ dùng để cá nhân hóa câu trả lời):\n${lines.join("\n")}`;
}

export async function handleOwnerVoicePreview(request, env, deps = {}) {
  if (request.method !== "GET") return errResp("Method not allowed", 405);
  const url = new URL(request.url);
  const voice = (url.searchParams.get("voice") || "").trim();
  const language = (url.searchParams.get("language") || "vi-VN").trim();

  if (!VOICE_CATALOG.voices.includes(voice)) {
    return errResp("Unsupported voice", 400);
  }
  if (!PREVIEW_LANGS.has(language)) {
    return errResp("Unsupported language", 400);
  }

  const trial = VOICE_CATALOG.trial_voices.includes(voice);
  // Version legacy assets separately so old Gateways do not poison the trial cache.
  const prefix = trial ? "trial-v1" : "v1";
  const r2Key = `voice_previews/${prefix}/${voice || "default"}_${language}.wav`;
  const r2 = env.SD_STAGING;
  if (r2 && typeof r2.get === "function") {
    try {
      const cached = await r2.get(r2Key);
      if (cached && cached.body) {
        return new Response(cached.body, {
          status: 200,
          headers: {
            "Content-Type": "audio/wav",
            "Cache-Control": trial ? "private, no-store" : "public, max-age=86400",
            "X-Preview-Cache": "r2",
          },
        });
      }
    } catch {
      // Fall through to gateway synthesis.
    }
  }

  if (trial) return errResp("preview_not_ready", 404);

  if (!env.VOICE_GATEWAY_SHARED_SECRET || env.VOICE_GATEWAY_SHARED_SECRET.length < 24) {
    return errResp("preview_unavailable", 503);
  }

  const isStaging = env?.FLEET_ENV === "staging";
  let gatewayHttpBase = isStaging ? (env?.VOICE_STUDIO_PREVIEW_URL || "") : "https://voice.chotdiy.store";
  try {
    const policy = env.NEMO_DB ? await loadPolicy(env.NEMO_DB, env) : null;
    if (policy?.public_ws_url) {
      const u = new URL(policy.public_ws_url);
      u.protocol = u.protocol === "wss:" ? "https:" : "http:";
      u.pathname = "/internal/preview-voice";
      u.search = "";
      u.searchParams.set("voice", voice);
      u.searchParams.set("language", language);
      gatewayHttpBase = u.toString();
    } else if (!gatewayHttpBase) {
      return errResp("preview_unavailable", 503);
    } else {
      const u = new URL("/internal/preview-voice", gatewayHttpBase);
      u.searchParams.set("voice", voice);
      u.searchParams.set("language", language);
      gatewayHttpBase = u.toString();
    }
  } catch {
    return errResp("preview_unavailable", 503);
  }

  const fetchImpl = deps.fetchImpl || fetch;
  try {
    const resp = await fetchImpl(gatewayHttpBase, {
      method: "GET",
      headers: {
        "X-Voice-Gateway-Secret": env.VOICE_GATEWAY_SHARED_SECRET,
        "User-Agent": "DeskbotCloudPreview/1.0",
      },
      redirect: "error",
      signal: AbortSignal.timeout(12000),
    });

    if (resp.status !== 200) {
      let code = "preview_unavailable";
      try {
        const payload = await resp.json();
        if (typeof payload?.error === "string" && /^[a-z0-9_]{3,48}$/.test(payload.error)) {
          code = payload.error;
        }
      } catch {
        // Keep generic error code.
      }
      return errResp(code, 503);
    }

    const buf = new Uint8Array(await resp.arrayBuffer());
    const isWav =
      buf.byteLength >= 44 &&
      buf[0] === 0x52 &&
      buf[1] === 0x49 &&
      buf[2] === 0x46 &&
      buf[3] === 0x46;
    if (!isWav) {
      return errResp("preview_invalid_audio", 503);
    }

    if (r2 && typeof r2.put === "function") {
      try {
        await r2.put(r2Key, buf, { httpMetadata: { contentType: "audio/wav" } });
      } catch {
        // Cache write is best-effort.
      }
    }

    return new Response(buf, {
      status: 200,
      headers: {
        "Content-Type": "audio/wav",
        "Cache-Control": "public, max-age=86400",
        "X-Preview-Cache": "gateway",
      },
    });
  } catch {
    return errResp("preview_unavailable", 503);
  }
}

async function insertAndPruneTranscript(db, msg, device) {
  const scope = device.owner_user_id ? `AND EXISTS (
    SELECT 1 FROM devices WHERE device_id=? AND owner_user_id=? AND ownership_version=?
  )` : "";
  const args = device.owner_user_id ? [device.device_id, device.owner_user_id, device.ownership_version] : [];
  const ins = await db
    .prepare(
      `INSERT OR IGNORE INTO voice_transcripts
         (id,device_id,session_id,role,text,interrupted,created_at)
       SELECT ?,?,?,?,?,?,? WHERE 1=1 ${scope}`,
    )
    .bind(
      msg.id,
      msg.device_id,
      msg.session_id,
      msg.role,
      msg.text,
      msg.interrupted ? 1 : 0,
      msg.created_at,
      ...args,
    )
    .run();
  const recorded = Number(ins?.meta?.changes || 0) > 0;
  if (recorded) {
    await db
      .prepare(
        `DELETE FROM voice_transcripts
         WHERE device_id=? ${scope} AND id NOT IN (
           SELECT id FROM voice_transcripts
           WHERE device_id=?
           ORDER BY created_at DESC, id DESC
           LIMIT ?
         )`,
      )
      .bind(msg.device_id, ...args, msg.device_id, MAX_TRANSCRIPTS_PER_DEVICE)
      .run();
  }
  return recorded;
}

export async function handleOwnerVoiceChat(
  request,
  env,
  device,
  broadcastEvent = null,
  pushDeviceRpc = null,
) {
  if (request.method !== "POST") return errResp("Method not allowed", 405);
  const db = env.NEMO_DB;
  if (!db) return errResp("D1 database not configured", 503);
  if (!env.AI || typeof env.AI.run !== "function") {
    return errResp("Workers AI binding unavailable", 503);
  }
  const deviceId = device.device_id;
  if (!DEVICE_ID_RE.test(deviceId)) return errResp("Invalid device_id", 400);
  const checkAccess = () => device.owner_user_id ? voiceOwnerStillCurrent(db, device) : true;
  const eventScope = device.ownership_version ? { ownership_epoch: device.ownership_version } : {};

  const body = await readJson(request);
  if (!body || typeof body.text !== "string") {
    return errResp("text must be string", 400);
  }
  const text = body.text.trim();
  if (!text) return errResp("Tin nhắn không được để trống", 400);
  if (text.length > MAX_CHAT_INPUT_CHARS) {
    return errResp(`Tin nhắn tối đa ${MAX_CHAT_INPUT_CHARS} ký tự`, 400);
  }

  const showOnRobot = body.show_on_robot === true;
  const rawClientId = typeof body.client_msg_id === "string" ? body.client_msg_id.trim() : "";
  const uidShort = crypto.randomUUID().replace(/-/g, "").slice(0, 16);
  const userMsgId = TRANSCRIPT_ID_RE.test(rawClientId) ? rawClientId : `chat_${uidShort}_u`;
  const sessionId = `chat_${currentDayKey()}`;
  const dayStart = currentDayStartMs();

  const countRow = await db
    .prepare(
      `SELECT COUNT(*) AS cnt FROM voice_transcripts
       WHERE device_id=? AND role='user' AND session_id LIKE 'chat_%' AND created_at >= ?`,
    )
    .bind(deviceId, dayStart)
    .first();
  if (Number(countRow?.cnt || 0) >= MAX_CHAT_DAILY_MESSAGES) {
    return errResp(`Đã đạt giới hạn ${MAX_CHAT_DAILY_MESSAGES} tin nhắn hôm nay cho robot này`, 429);
  }

  const [cfg, historyRes, memories] = await Promise.all([
    loadDeviceConfig(db, deviceId),
    db
      .prepare(
        `SELECT role,text FROM voice_transcripts
         WHERE device_id=?
         ORDER BY created_at DESC, id DESC
         LIMIT 16`,
      )
      .bind(deviceId)
      .all(),
    loadDeviceMemoriesForPrompt(db, deviceId),
  ]);

  const userTs = Date.now();
  const userMessage = {
    id: userMsgId,
    device_id: deviceId,
    session_id: sessionId,
    role: "user",
    text,
    interrupted: false,
    created_at: userTs,
  };

  if (!await checkAccess()) return errResp("Device not found or forbidden", 403);
  const userRecorded = await insertAndPruneTranscript(db, userMessage, device);
  if (userRecorded && typeof broadcastEvent === "function") {
    try {
      await broadcastEvent({ type: "voice_transcript", device_id: deviceId, message: userMessage, ...eventScope });
    } catch {
      // Non-fatal: message is already persisted in D1.
    }
  }

  const priorRows = (historyRes.results || []).slice().reverse();
  const messages = [
    { role: "system", content: buildNemoChatSystemPrompt(cfg, device.name, memories) },
    ...priorRows.map((r) => ({
      role: r.role === "user" ? "user" : "assistant",
      content: String(r.text || "").slice(0, 1200),
    })),
    { role: "user", content: text },
  ];

  let reply = "";
  let usedModel = "";
  for (const model of CHAT_AI_MODELS) {
    if (!await checkAccess()) return errResp("Device not found or forbidden", 403);
    try {
      const res = await env.AI.run(model, {
        messages,
        max_tokens: 320,
        temperature: 0.7,
      });
      const extracted = extractAiReply(res).slice(0, 2000);
      if (extracted) {
        reply = extracted;
        usedModel = model;
        break;
      }
    } catch {
      // Fall through to backup Workers AI model.
    }
  }

  if (!reply) {
    return errResp("Nemo tạm thời chưa trả lời được. Vui lòng thử lại sau.", 502);
  }

  const assistantMessage = {
    id: `chat_${uidShort}_a`,
    device_id: deviceId,
    session_id: sessionId,
    role: "assistant",
    text: reply,
    interrupted: false,
    created_at: Math.max(Date.now(), userTs + 1),
  };

  if (!await checkAccess()) return errResp("Device not found or forbidden", 403);
  const assistantRecorded = await insertAndPruneTranscript(db, assistantMessage, device);
  if (assistantRecorded && typeof broadcastEvent === "function") {
    try {
      await broadcastEvent({ type: "voice_transcript", device_id: deviceId, message: assistantMessage, ...eventScope });
    } catch {
      // Non-fatal.
    }
  }

  let shownOnRobot = false;
  if (!await checkAccess()) return errResp("Device not found or forbidden", 403);
  if (showOnRobot && typeof pushDeviceRpc === "function") {
    try {
      const res = await pushDeviceRpc("subtitle_config", {
        action: "preview",
        text: reply.slice(0, 220),
        duration_ms: 8000,
      });
      shownOnRobot = Boolean(res?.pushed);
    } catch {
      shownOnRobot = false;
    }
  }

  if (!await checkAccess()) return errResp("Device not found or forbidden", 403);
  return json({
    ok: true,
    model: usedModel,
    user_message: userMessage,
    assistant_message: assistantMessage,
    shown_on_robot: shownOnRobot,
  });
}
