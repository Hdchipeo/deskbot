import { isQuickStartDevice, isQuickStartEnabled } from "./quick_start_beta_gate.mjs";
import {
  isQuickStartDeskbot, matchesQuickStartTrial, quickStartOwner, quickStartVoiceEvidence,
  QUICK_START_TRIAL_MS, recordQuickStartVoice,
} from "./nemo_quick_start.mjs";
import { handleAdminStudioDevice, handleAdminStudioPresets } from "./voice_studio.mjs";
import { handleAdminStudioPreview } from "./voice_studio_preview.mjs";
import {
  isDeviceIdAllowedForVoiceStudio,
  isVoiceStudioEnabled,
  voiceStudioUnavailableResp,
} from "./voice_studio_beta_gate.mjs";
import {privacyPage} from "./privacy.mjs";
import {MusicLookup} from "./music_lookup.mjs";
import {enrollHub} from "./hub_enrollment.mjs";
import { inspectFleet } from "./fleet_check.mjs";
import { DurableObject } from "cloudflare:workers";
import { DASHBOARD_HTML } from "./dashboard_ui.mjs";
import { serveStaticAsset, serveNemoWebApp } from "./static_assets.mjs";
import { liveDeviceSockets, DEVICE_HEARTBEAT_TTL_MS } from "./session_health.mjs";
import { handleDeviceOta, reportOtaProgress } from "./nemo_ota_api.mjs";
import {
  handleAudioCatalogManifest,
  handleAudioCatalogStage,
  isProtectedR2Key,
} from "./audio_catalog.mjs";
import {
  listStudioDevices, projectStudioPresence, sameStudioRegistration, studioCapabilities, studioDevice,
} from "./studio_devices.mjs";
import { authenticateUser, handleNemoApiRequest, verifyNemoWsAuth, releaseDeviceTransfer } from "./nemo_api.mjs";
import {
  buildVoiceGatewayRpcParams,
  handleAdminDeviceVoiceConfig,
  handleOwnerVoiceUsage,
  handleAdminVoicePolicy,
  handleAdminVoiceOverview,
  handleInternalGatewayAuthorize,
  handleInternalVoiceApplied,
  handleInternalGatewayUsage,
  handleInternalGatewayTranscript,
  ingestDeviceVoiceTranscript,
  handleOwnerVoiceTranscripts,
  handleOwnerVoiceChat,
} from "./nemo_voice_api.mjs";

const MAX_STAGE_BYTES = 8 * 1024 * 1024;
const MAX_STAGE_BYTES_R2 = 32 * 1024 * 1024;
const CHUNK_BYTES = 64 * 1024;
const STAGE_TTL_MS = 30 * 60 * 1000;
const SESSION_COOKIE = "deskbot_session";
const JWKS_TTL_MS = 5 * 60 * 1000;
const JWKS_CACHE = new Map();

function logEvent(level, event, extra = {}) {
  console.log(JSON.stringify({ ts: new Date().toISOString(), level, event, ...extra }));
}

function jsonResp(data, status = 200, headers = {}) {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "Cache-Control": "no-store",
      ...headers,
    },
  });
}

import { activeKey, isValidDeviceId, verifyDeviceAuth } from "./device_auth.mjs";

function stageKey(env, id, file) {
  if (!isValidDeviceId(id) || !isValidFileId(file)) throw Error("Invalid staging destination");
  return `staged/${env.FLEET_ENV || "production"}/${id}/${file}`;
}

function isValidFileId(id) {
  return typeof id === "string" && /^[a-zA-Z0-9]{8,32}$/.test(id);
}

function sanitizeSdPath(raw) {
  if (typeof raw !== "string") return null;
  let p = raw.trim().replace(/\\/g, "/").replace(/^\/+/, "");
  if (!p || p.length > 96 || p.includes("..") || /[\0\r\n"']/.test(p)) return null;
  return p;
}

async function sha256Bytes(buf) {
  const digest = await crypto.subtle.digest("SHA-256", buf);
  return new Uint8Array(digest);
}

async function sha256Hex(buf) {
  const bytes = await sha256Bytes(buf);
  return Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
}

async function timingSafeStringEqual(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || !a || !b) return false;
  const enc = new TextEncoder();
  const [ha, hb] = await Promise.all([sha256Bytes(enc.encode(a)), sha256Bytes(enc.encode(b))]);
  return crypto.subtle.timingSafeEqual(ha, hb);
}

async function signSessionToken(secret, email, expSec) {
  const enc = new TextEncoder();
  const key = await crypto.subtle.importKey(
    "raw",
    enc.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    ["sign"],
  );
  const payload = btoa(JSON.stringify({ email, exp: expSec })).replace(/=+$/, "");
  const sigBuf = await crypto.subtle.sign("HMAC", key, enc.encode(payload));
  const sig = Array.from(new Uint8Array(sigBuf), (b) => b.toString(16).padStart(2, "0")).join("");
  return `${payload}.${sig}`;
}

async function verifySessionToken(secret, token) {
  if (!secret || typeof token !== "string") return null;
  const dot = token.indexOf(".");
  if (dot <= 0) return null;
  const payload = token.slice(0, dot);
  const sigHex = token.slice(dot + 1);
  if (!/^[0-9a-f]{64}$/i.test(sigHex)) return null;
  const enc = new TextEncoder();
  const key = await crypto.subtle.importKey(
    "raw",
    enc.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    ["sign"],
  );
  const expectedBuf = await crypto.subtle.sign("HMAC", key, enc.encode(payload));
  const expectedHex = Array.from(new Uint8Array(expectedBuf), (b) => b.toString(16).padStart(2, "0")).join("");
  if (!(await timingSafeStringEqual(sigHex.toLowerCase(), expectedHex))) return null;
  try {
    const parsed = JSON.parse(atob(payload));
    if (!parsed || typeof parsed.exp !== "number" || Date.now() / 1000 > parsed.exp) return null;
    return parsed;
  } catch {
    return null;
  }
}

function getCookie(request, name) {
  const raw = request.headers.get("Cookie") || "";
  for (const part of raw.split(";")) {
    const idx = part.indexOf("=");
    if (idx > 0 && part.slice(0, idx).trim() === name) {
      return decodeURIComponent(part.slice(idx + 1).trim());
    }
  }
  return "";
}

function base64UrlToBytes(b64url) {
  const pad = "=".repeat((4 - (b64url.length % 4)) % 4);
  const b64 = (b64url + pad).replace(/-/g, "+").replace(/_/g, "/");
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

async function getAccessJwksKeys(teamDomain, forceRefresh = false) {
  const now = Date.now();
  const cached = JWKS_CACHE.get(teamDomain);
  if (!forceRefresh && cached && now - cached.fetchedAt < JWKS_TTL_MS) {
    return cached.keysByKid;
  }
  const resp = await fetch(`https://${teamDomain}/cdn-cgi/access/certs`, {
    headers: { Accept: "application/json" },
  });
  if (!resp.ok) {
    throw new Error(`Access certs HTTP ${resp.status}`);
  }
  const data = await resp.json();
  const keysByKid = new Map();
  for (const jwk of data?.keys || []) {
    if (!jwk?.kid || jwk.kty !== "RSA") continue;
    try {
      const cryptoKey = await crypto.subtle.importKey(
        "jwk",
        jwk,
        { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" },
        false,
        ["verify"],
      );
      keysByKid.set(jwk.kid, cryptoKey);
    } catch {
      // Skip unsupported JWK entries cleanly.
    }
  }
  JWKS_CACHE.set(teamDomain, { fetchedAt: now, keysByKid });
  return keysByKid;
}

async function verifyCfAccessJwt(token, env) {
  if (!token || !env.CF_ACCESS_AUD || !env.CF_ACCESS_TEAM_DOMAIN) return null;
  const parts = String(token).trim().split(".");
  if (parts.length !== 3) return null;

  let header = null;
  let payload = null;
  try {
    const dec = new TextDecoder();
    header = JSON.parse(dec.decode(base64UrlToBytes(parts[0])));
    payload = JSON.parse(dec.decode(base64UrlToBytes(parts[1])));
  } catch {
    return null;
  }

  if (!header || header.alg !== "RS256" || typeof header.kid !== "string" || !header.kid) {
    return null;
  }
  const nowSec = Date.now() / 1000;
  if (!payload || typeof payload.exp !== "number" || nowSec >= payload.exp) {
    return null;
  }
  if (typeof payload.nbf === "number" && nowSec + 60 < payload.nbf) {
    return null;
  }
  const expectedIss = `https://${env.CF_ACCESS_TEAM_DOMAIN}`;
  if (payload.iss !== expectedIss) {
    return null;
  }
  const audMatch = Array.isArray(payload.aud)
    ? payload.aud.includes(env.CF_ACCESS_AUD)
    : payload.aud === env.CF_ACCESS_AUD;
  if (!audMatch) {
    return null;
  }

  try {
    let keysByKid = await getAccessJwksKeys(env.CF_ACCESS_TEAM_DOMAIN, false);
    let key = keysByKid.get(header.kid);
    if (!key) {
      keysByKid = await getAccessJwksKeys(env.CF_ACCESS_TEAM_DOMAIN, true);
      key = keysByKid.get(header.kid);
    }
    if (!key) return null;

    const sig = base64UrlToBytes(parts[2]);
    const signedData = new TextEncoder().encode(`${parts[0]}.${parts[1]}`);
    const valid = await crypto.subtle.verify("RSASSA-PKCS1-v1_5", key, sig, signedData);
    if (!valid) return null;

    return { ok: true, email: payload.email || payload.common_name || "access-user", expires: payload.exp };
  } catch (err) {
    logEvent("warn", "cf_access_jwt_verify_error", { error: String(err?.message || err) });
    return null;
  }
}

async function verifyDashboardAuth(request, env) {
  if (env.CF_ACCESS_AUD && env.CF_ACCESS_TEAM_DOMAIN) {
    const jwt = request.headers.get("Cf-Access-Jwt-Assertion") || getCookie(request, "CF_Authorization");
    if (jwt) {
      const cf = await verifyCfAccessJwt(jwt, env);
      if (cf) {
        return { ok: true, mode: "cf_access", email: cf.email, expires: cf.expires };
      }
    }
  }
  const token = getCookie(request, SESSION_COOKIE);
  if (token && env.DASHBOARD_ADMIN_KEY) {
    const verified = await verifySessionToken(env.DASHBOARD_ADMIN_KEY, token);
    if (verified) {
      return { ok: true, mode: "session", email: verified.email || "admin@deskbot", expires: verified.exp };
    }
  }
  return { ok: false, mode: "none", email: "" };
}

export function splitTranslateClauses(rawText, maxClauses = 6) {
  const clean = String(rawText || "").trim().replace(/\s+/g, " ");
  if (!clean) return [];
  const hasCjk = /[\u3040-\u30ff\u3400-\u4dbf\u4e00-\u9fff\uac00-\ud7af]/.test(clean);
  if (clean.length <= (hasCjk ? 24 : 56)) return [clean];

  const rawParts = clean
    .split(/(?<=[.!?;:。！？；])\s+|(?<=[,、，])\s+|(?<=[。！？；、，])|\s+[—-]\s+/)
    .map((s) => s.trim())
    .filter(Boolean);

  const minFrag = hasCjk ? 8 : 18;
  const merged = [];
  for (const part of rawParts) {
    if (merged.length > 0 && (part.length < minFrag || merged[merged.length - 1].length < minFrag)) {
      const prev = merged[merged.length - 1];
      const needsSpace = /[\x20-\x7e]$/.test(prev) || /^[\x20-\x7e]/.test(part);
      merged[merged.length - 1] = needsSpace ? `${prev} ${part}` : `${prev}${part}`;
    } else {
      merged.push(part);
    }
  }

  const expanded = [];
  for (const clause of merged) {
    if (clause.length > 110 && clause.includes(" ")) {
      const lo = Math.floor(clause.length * 0.3);
      const hi = Math.ceil(clause.length * 0.7);
      const mid = Math.floor(clause.length / 2);
      let bestIdx = -1;
      let bestDist = Infinity;
      for (let i = lo; i <= hi; i++) {
        if (clause[i] === " " && Math.abs(i - mid) < bestDist) {
          bestDist = Math.abs(i - mid);
          bestIdx = i;
        }
      }
      if (bestIdx > 0) {
        expanded.push(clause.slice(0, bestIdx).trim(), clause.slice(bestIdx + 1).trim());
        continue;
      }
    }
    expanded.push(clause);
  }

  const limit = Math.max(1, Number(maxClauses) || 6);
  if (expanded.length > limit) {
    const head = expanded.slice(0, limit - 1);
    head.push(expanded.slice(limit - 1).join(" "));
    return head.filter(Boolean);
  }
  return expanded.length ? expanded : [clean];
}

export class DeskbotSessionDO extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this._translateCache = new Map();
    this._latestTranslateReqId = 0;
    this.ctx.blockConcurrencyWhile(async () => {
      this.ctx.storage.sql.exec(`
        CREATE TABLE IF NOT EXISTS staged_files (
          id TEXT PRIMARY KEY,
          dst_path TEXT NOT NULL,
          sha256 TEXT NOT NULL,
          size INTEGER NOT NULL,
          created_at INTEGER NOT NULL,
          use_r2 INTEGER NOT NULL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS staged_chunks (
          file_id TEXT NOT NULL,
          seq INTEGER NOT NULL,
          data BLOB NOT NULL,
          PRIMARY KEY (file_id, seq)
        );
        CREATE TABLE IF NOT EXISTS rpc_routes (
          wire_id TEXT PRIMARY KEY, client TEXT NOT NULL, request_id TEXT NOT NULL,
          expires INTEGER NOT NULL, file_id TEXT UNIQUE, dst TEXT
        );
        CREATE TABLE IF NOT EXISTS device_meta (
          key TEXT PRIMARY KEY,
          value TEXT NOT NULL
        );
      `);
      const cols = this.ctx.storage.sql.exec("PRAGMA table_info(staged_files)").toArray();
      if (!cols.some(c => c.name === "object_key")) {
        this.ctx.storage.sql.exec("ALTER TABLE staged_files ADD COLUMN object_key TEXT");
      }
    });
  }

  _deviceSockets() {
    return this.ctx.getWebSockets("device").filter(ws => ws.readyState === 1);
  }

  _activeDeviceSockets() {
    const sockets = this._deviceSockets();
    const live = liveDeviceSockets(sockets, this._getMeta("last_seen", ""));
    if (sockets.length && !live.length) {
      for (const ws of sockets) { try { ws.close(1001, "Device heartbeat expired; reconnect"); } catch {} }
      this.ctx.waitUntil(this._broadcastClients({ type: "presence", online: false, ts: Date.now(), reason: "heartbeat_expired" }));
    }
    return live;
  }

  async _scheduleAlarm(deadline) {
    const scheduled = await this.ctx.storage.getAlarm();
    if (scheduled === null || deadline < scheduled) await this.ctx.storage.setAlarm(deadline);
  }

  async disconnectClients() {
    for (const socket of this._clientSockets()) socket.close(1008, "Ownership changed");
  }

  async broadcastClientEvent(event) {
    if (typeof event?.type === "string" && event.type.startsWith("quick_start_")) return { ok: false };
    if (Number.isInteger(event.ownership_epoch)) {
      const current = await this.env.NEMO_DB.prepare("SELECT ownership_version FROM devices WHERE device_id=?")
        .bind(event.device_id).first();
      if (current?.ownership_version !== event.ownership_epoch) return { ok: true };
      for (const socket of this._clientSockets()) {
        const proof = socket.deserializeAttachment();
        if (proof && (!proof.user || proof.epoch === event.ownership_epoch) && await this._authorizedClient(socket)) {
          try { socket.send(JSON.stringify(event)); } catch { /* socket closed */ }
        }
      }
    } else {
      await this._broadcastClients(event);
    }
    return { ok: true };
  }

  async quickStartDeskbotOnline() {
    if (!isQuickStartEnabled(this.env)) return false;
    const session = this._getMeta("session");
    const socket = this._activeDeviceSockets().at(-1);
    return Boolean(socket && this._getMeta("quick_start_profile_session") === session &&
      await this._authorizedSocket(socket) && session === this._getMeta("session"));
  }

  async notifyQuickStartChanged(ownerUserIdOrEpoch, maybeEpoch) {
    if (!isQuickStartEnabled(this.env)) return;
    const id = this._getMeta("device_id");
    let ownerUserId = ownerUserIdOrEpoch;
    let epoch = maybeEpoch;
    if (epoch === undefined) {
      epoch = ownerUserIdOrEpoch;
      const current = await quickStartOwner(this.env.NEMO_DB, id);
      if (!current || current.ownership_version !== epoch || !isQuickStartDevice(this.env, current)) return;
      ownerUserId = current.owner_user_id;
    }
    if (typeof ownerUserId !== "string" || !ownerUserId || !Number.isSafeInteger(epoch) || epoch < 1) return;
    for (const client of this._clientSockets()) {
      const proof = client.deserializeAttachment();
      if (proof?.user === ownerUserId && proof.id === id && !proof.studioKeyVersion &&
          proof.epoch === epoch && await this._authorizedClient(client)) {
        try {
          client.send(JSON.stringify({ type: "quick_start_changed", device_id: id, ownership_version: epoch }));
        } catch { /* Socket closed. */ }
      }
    }
  }

  async quickStartRobotVoice(evidence, source) {
    if (!isQuickStartEnabled(this.env)) return;
    const id = this._getMeta("device_id");
    const session = this._getMeta("session");
    const db = this.env.NEMO_DB;
    const device = await quickStartOwner(db, id);
    if (!isQuickStartDevice(this.env, device) ||
        (source.robotSession ? source.robotSession !== this._getMeta("session") :
      source.epoch !== device.ownership_version)) return;
    if (device.claimed_at != null && evidence.at < (device.claimed_at + 1) * 1000) return;

    const matches = [];
    if (evidence.role === "user" && await this.quickStartDeskbotOnline() && session === this._getMeta("session")) {
      for (const client of this._clientSockets()) {
        const proof = client.deserializeAttachment();
        if (proof?.user === device.owner_user_id && proof.id === id && !proof.studioKeyVersion &&
            proof.epoch === device.ownership_version && proof.expires > Date.now() / 1000 && client.readyState === 1 &&
            matchesQuickStartTrial(proof.quickStart, evidence, session, Date.now())) {
          matches.push([client, proof.quickStart.id]);
        }
      }
    }
    const changed = await recordQuickStartVoice(db, device, evidence, matches.length > 0);
    if (session === this._getMeta("session")) {
      for (const [client, trialId] of matches) {
        if (!await this._authorizedClient(client)) continue;
        const proof = client.deserializeAttachment();
        if (proof.quickStart?.id !== trialId || session !== this._getMeta("session") ||
            !matchesQuickStartTrial(proof.quickStart, evidence, session, Date.now())) continue;
        client.serializeAttachment({ ...proof, quickStart: null });
        try {
          client.send(JSON.stringify({ type: "quick_start_confirmed", device_id: id,
            ownership_version: device.ownership_version, trial_id: trialId }));
        } catch { /* Socket closed. */ }
      }
    }
    if (changed) await this.notifyQuickStartChanged(device.owner_user_id, device.ownership_version);
  }

  async pushDeviceRpc(cmd, params) {
    const sockets = this._activeDeviceSockets();
    if (!sockets.length) {
      return { pushed: false };
    }
    const payload = JSON.stringify({
      type: "rpc",
      cmd,
      params,
      device_id: this._getMeta("device_id"),
      req_id: crypto.randomUUID(),
    });
    let sent = 0;
    for (const ws of sockets) {
      try {
        if (await this._authorizedSocket(ws)) {
          ws.send(payload);
          sent++;
        }
      } catch {
        // Ignore dead socket; close handler will clean up.
      }
    }
    return { pushed: sent > 0 };
  }

  _clientSockets() {
    return this.ctx.getWebSockets("client");
  }

  async _broadcastClients(event, scope) {
    const text = JSON.stringify({ ...event, device_id: event.device_id || this._getMeta("device_id") });
    for (const ws of this._clientSockets()) {
      const studio = Boolean(ws.deserializeAttachment()?.studioKeyVersion);
      if (scope && (scope === "studio") !== studio) continue;
      if (await this._authorizedClient(ws)) {
        try { ws.send(text); } catch { /* closed */ }
      }
    }
  }

  _setMeta(key, value) {
    this.ctx.storage.sql.exec(
      "INSERT OR REPLACE INTO device_meta (key, value) VALUES (?, ?)",
      key,
      String(value),
    );
  }

  _getMeta(key, fallback = "") {
    const rows = this.ctx.storage.sql
      .exec("SELECT value FROM device_meta WHERE key = ?", key)
      .toArray();
    return rows.length > 0 ? rows[0].value : fallback;
  }

  async getStatus() {
    const online = this._activeDeviceSockets().length > 0;
    let telemetry = null;
    try {
      const raw = this._getMeta("last_telemetry", "");
      telemetry = raw ? JSON.parse(raw) : null;
    } catch {
      telemetry = null;
    }
    let voiceRouteSyncAck = null;
    try {
      const rawAck = this._getMeta("last_voice_route_ack", "");
      voiceRouteSyncAck = rawAck ? JSON.parse(rawAck) : null;
    } catch {
      voiceRouteSyncAck = null;
    }
    return {
      device_id: this._getMeta("device_id"),
      online,
      last_seen: this._getMeta("last_seen", ""),
      client_count: this._clientSockets().length,
      storage_mode: this.env.SD_STAGING ? "r2" : "do_sqlite",
      telemetry,
      voice_route_sync_ack: voiceRouteSyncAck,
    };
  }

  async _syncDeviceVoiceRouteIfNeeded(ws, session) {
    if (this._getMeta("voice_route_sync_session") === session) return;
    this._setMeta("voice_route_sync_session", session);
    if (!this.env.NEMO_DB) return;
    const deviceId = this._getMeta("device_id");
    if (!deviceId) return;
    try {
      const cfg = await this.env.NEMO_DB
        .prepare("SELECT * FROM device_voice_configs WHERE device_id=?")
        .bind(deviceId)
        .first();
      if (!cfg || cfg.mode !== "nemo_pilot" || typeof cfg.ws_url_override !== "string" || !cfg.ws_url_override) {
        return;
      }
      const { rpcParams } = await buildVoiceGatewayRpcParams(this.env, this.env.NEMO_DB, deviceId, cfg);
      if (!rpcParams || session !== this._getMeta("session") || !(await this._authorizedSocket(ws))) {
        return;
      }
      const reqId = "vrs_" + crypto.randomUUID();
      this._setMeta("voice_route_sync_req_id", reqId);
      ws.send(JSON.stringify({
        type: "rpc",
        cmd: "voice_gateway_config",
        params: rpcParams,
        device_id: deviceId,
        req_id: reqId,
      }));
      logEvent("info", "voice_route_sync_sent", {
        deviceId,
        reqId,
        url: rpcParams.url,
        secondary_url: rpcParams.secondary_url || "",
      });
    } catch (err) {
      logEvent("warn", "voice_route_sync_failed", {
        deviceId,
        error: String(err?.message || err),
      });
    }
  }

  async getStudioPresence(keyVersion, includeTelemetry = false) {
    const status = await this.getStatus();
    const sameKey = Number(this._getMeta("device_key_version")) === keyVersion;
    const live = sameKey && this._deviceSockets()
      .some(socket => socket.deserializeAttachment()?.version === keyVersion);
    const heartbeat = this._getMeta("studio_heartbeat");
    const online = live && liveDeviceSockets(this._deviceSockets(), heartbeat).length > 0;
    const telemetry = sameKey ? status.telemetry : null;
    const version = telemetry?.firmware_version ?? telemetry?.fw_version;
    return {
      key_version: keyVersion,
      online,
      last_seen: sameKey ? heartbeat : null,
      firmware: typeof version === "string" ? version.slice(0, 64) : null,
      capabilities: studioCapabilities(telemetry),
      ...(includeTelemetry ? { telemetry } : {}),
    };
  }

  async stageFile(dstPath, sha256, buffer, explicitId = "") {
    const id = isValidFileId(explicitId)
      ? explicitId
      : crypto.randomUUID().replace(/-/g, "").slice(0, 16);
    const bytes = new Uint8Array(buffer);
    const now = Date.now();
    const useR2 = Boolean(this.env.SD_STAGING);

    if (useR2) {
      await this.env.SD_STAGING.put(stageKey(this.env, this._getMeta("device_id"), id), bytes, {
        customMetadata: { dstPath, sha256 },
      });
    } else {
      this.ctx.storage.sql.exec("DELETE FROM staged_chunks WHERE file_id = ?", id);
      for (let off = 0, seq = 0; off < bytes.byteLength; off += CHUNK_BYTES, seq++) {
        const slice = bytes.subarray(off, Math.min(bytes.byteLength, off + CHUNK_BYTES));
        this.ctx.storage.sql.exec(
          "INSERT INTO staged_chunks (file_id, seq, data) VALUES (?, ?, ?)",
          id,
          seq,
          slice,
        );
      }
    }

    this.ctx.storage.sql.exec(
      "INSERT OR REPLACE INTO staged_files (id, dst_path, sha256, size, created_at, use_r2, object_key) VALUES (?, ?, ?, ?, ?, ?, ?)",
      id,
      dstPath,
      sha256,
      bytes.byteLength,
      now,
      useR2 ? 1 : 0,
      useR2 ? stageKey(this.env, this._getMeta("device_id"), id) : null,
    );
    await this._scheduleAlarm(now + STAGE_TTL_MS + 1);
    return { file_id: id, dst_path: dstPath, sha256, size: bytes.byteLength };
  }

  async registerR2StagedFile(fileId, dstPath, sha256, size, deviceId, customObjectKey = "") {
    const now = Date.now();
    const objectKey =
      typeof customObjectKey === "string" && customObjectKey.length > 0
        ? customObjectKey
        : stageKey(this.env, deviceId, fileId);
    this.ctx.storage.sql.exec(
      "INSERT OR REPLACE INTO staged_files (id, dst_path, sha256, size, created_at, use_r2, object_key) VALUES (?, ?, ?, ?, ?, 1, ?)",
      fileId,
      dstPath,
      sha256,
      size,
      now,
      objectKey,
    );
    await this._scheduleAlarm(now + STAGE_TTL_MS + 1);
    return { file_id: fileId, dst_path: dstPath, sha256, size };
  }

  async getStagedMeta(fileId) {
    const rows = this.ctx.storage.sql
      .exec("SELECT id, dst_path, sha256, size, use_r2, object_key FROM staged_files WHERE id = ?", fileId)
      .toArray();
    return rows.length > 0 ? rows[0] : null;
  }

  async getStagedFile(fileId) {
    const rows = this.ctx.storage.sql
      .exec("SELECT id, dst_path, sha256, size, use_r2, object_key FROM staged_files WHERE id = ?", fileId)
      .toArray();
    if (rows.length === 0) return null;
    const meta = rows[0];
    if (meta.use_r2 && this.env.SD_STAGING) {
      const obj = await this.env.SD_STAGING.get(meta.object_key || `staged/${fileId}`);
      if (!obj) return null;
      return { meta, bytes: new Uint8Array(await obj.arrayBuffer()) };
    }
    const chunks = this.ctx.storage.sql
      .exec("SELECT data FROM staged_chunks WHERE file_id = ? ORDER BY seq ASC", fileId)
      .toArray();
    const out = new Uint8Array(meta.size);
    let pos = 0;
    for (const row of chunks) {
      const u8 = new Uint8Array(row.data);
      out.set(u8, pos);
      pos += u8.byteLength;
    }
    return { meta, bytes: out };
  }

  async deleteStagedFile(fileId) {
    const rows = this.ctx.storage.sql
      .exec("SELECT use_r2, object_key FROM staged_files WHERE id = ?", fileId)
      .toArray();
    if (rows.length > 0 && rows[0].use_r2 && this.env.SD_STAGING) {
      const objKey = rows[0].object_key || `staged/${fileId}`;
      if (!isProtectedR2Key(objKey)) {
        await this.env.SD_STAGING.delete(objKey);
      }
    }
    this.ctx.storage.sql.exec("DELETE FROM staged_chunks WHERE file_id = ?", fileId);
    this.ctx.storage.sql.exec("DELETE FROM staged_files WHERE id = ?", fileId);
  }

  async alarm() {
    const cutoff = Date.now() - STAGE_TTL_MS;
    const expired = this.ctx.storage.sql
      .exec("SELECT id FROM staged_files WHERE created_at < ?", cutoff)
      .toArray();
    for (const row of expired) {
      await this.deleteStagedFile(row.id);
    }
    const deadlines = [];
    if (this._activeDeviceSockets().length) {
      deadlines.push(Date.parse(this._getMeta("last_seen")) + DEVICE_HEARTBEAT_TTL_MS);
    }
    const remaining = this.ctx.storage.sql.exec("SELECT MIN(created_at) AS oldest FROM staged_files").toArray();
    if (remaining[0]?.oldest != null) deadlines.push(Number(remaining[0].oldest) + STAGE_TTL_MS + 1);
    if (deadlines.length) await this.ctx.storage.setAlarm(Math.max(Date.now() + 1, Math.min(...deadlines)));
  }

  async fetch(request) {
    const url = new URL(request.url);
    if (request.headers.get("Upgrade") !== "websocket") {
      return new Response("Upgrade required", { status: 426 });
    }
    const role = url.searchParams.get("role") === "device" ? "device" : "client";
    const pair = new WebSocketPair();
    const [client, server] = Object.values(pair);

    if (role === "device") {
      for (const old of this._deviceSockets()) {
        try {
          old.close(1000, "Replaced by newer device session");
        } catch {}
      }
      this.ctx.acceptWebSocket(server, ["device"]);
      const session = crypto.randomUUID();
      this.ctx.storage.sql.exec("DELETE FROM rpc_routes");
      this._setMeta("session", session);
      this._setMeta("device_id", url.searchParams.get("device"));
      const version = Number(url.searchParams.get("version"));
      if (Number(this._getMeta("device_key_version")) !== version) this._setMeta("last_telemetry", "");
      this._setMeta("device_key_version", version);
      this._setMeta("studio_heartbeat", "");
      server.serializeAttachment({ session, version });
      this._setMeta("last_seen", new Date().toISOString());
      await this._scheduleAlarm(Date.now() + DEVICE_HEARTBEAT_TTL_MS);
      await this._broadcastClients({ type: "presence", online: true, ts: Date.now() }, "legacy");
      await this._broadcastClients({ type: "presence", online: null, ts: Date.now() }, "studio");
      logEvent("info", "device_ws_connected", { clients: this._clientSockets().length });
    } else {
      const id = url.searchParams.get("device");
      const clientTag = crypto.randomUUID();
      this.ctx.acceptWebSocket(server, ["client",clientTag]);
      server.serializeAttachment({ id, user:url.searchParams.get("owner"),
        epoch:Number(url.searchParams.get("epoch")), expires:Number(url.searchParams.get("expires")),
        studioKeyVersion: Number(url.searchParams.get("studio_key_version")),
        studioEpoch: url.searchParams.get("studio_epoch") });
      if (!(await this._authorizedClient(server))) return new Response("Forbidden",{status:403});
      const proof = server.deserializeAttachment();
      const snapshot = proof.studioKeyVersion
        ? await this.getStudioPresence(proof.studioKeyVersion, true) : await this.getStatus();
      if (proof.studioKeyVersion && !snapshot.last_seen) snapshot.online = null;
      if (!(await this._authorizedClient(server))) return new Response("Forbidden", { status: 403 });
      server.send(JSON.stringify({ type: "status_snapshot", ...snapshot, device_id: id }));
    }

    const wsProtoHeader = request.headers.get("Sec-WebSocket-Protocol") || "";
    const selectedProto = wsProtoHeader
      .split(",")
      .map(p => p.trim())
      .find(p => p.startsWith("bearer.") && p.length > 7);
    const respHeaders = selectedProto ? { "Sec-WebSocket-Protocol": selectedProto } : undefined;
    return new Response(null, { status: 101, webSocket: client, headers: respHeaders });
  }

  _detectSourceLang(text) {
    if (/[\u3040-\u30ff]/.test(text)) return "ja";
    if (/[\uac00-\ud7af]/.test(text)) return "ko";
    if (/[\u4e00-\u9fff]/.test(text)) return "zh";
    if (/[\u0400-\u04ff]/.test(text)) return "ru";
    if (/[\u0e00-\u0e7f]/.test(text)) return "th";
    return "en";
  }

  _cacheTranslate(key, value) {
    if (!key || !value) return;
    if (this._translateCache.has(key)) {
      this._translateCache.delete(key);
    } else if (this._translateCache.size >= 128) {
      const oldestKey = this._translateCache.keys().next().value;
      this._translateCache.delete(oldestKey);
    }
    this._translateCache.set(key, value);
  }

  async _translateSingleClause(clause, sourceLang, target) {
    const key = `${target}:${clause}`;
    if (this._translateCache.has(key)) {
      const cached = this._translateCache.get(key);
      this._cacheTranslate(key, cached);
      return cached;
    }
    const result = await this.env.AI.run("@cf/meta/m2m100-1.2b", {
      text: clause,
      source_lang: sourceLang,
      target_lang: target,
    });
    const translated = (result && typeof result.translated_text === "string")
      ? result.translated_text.trim()
      : "";
    if (translated) {
      this._cacheTranslate(key, translated);
    }
    return translated;
  }

  async _handleTranslateRequest(ws, parsed) {
    const reqId = Number(parsed.req_id);
    const rawText = typeof parsed.text === "string" ? parsed.text.trim().slice(0, 512) : "";
    const target = typeof parsed.target === "string" && parsed.target ? parsed.target.slice(0, 8) : "vi";
    if (!Number.isFinite(reqId) || !rawText) {
      return;
    }
    this._latestTranslateReqId = reqId;
    const cacheKey = `${target}:${rawText}`;
    if (this._translateCache.has(cacheKey)) {
      const cached = this._translateCache.get(cacheKey);
      this._cacheTranslate(cacheKey, cached);
      ws.send(JSON.stringify({
        type: "translate_res",
        req_id: reqId,
        ok: true,
        text: cached,
        partial: false,
        chunk: 1,
        total: 1,
        cached: true,
      }));
      return;
    }
    if (!this.env.AI || typeof this.env.AI.run !== "function") {
      ws.send(JSON.stringify({ type: "translate_res", req_id: reqId, ok: false, error: "AI binding unavailable" }));
      return;
    }
    try {
      const sourceLang = this._detectSourceLang(rawText);
      const clauses = splitTranslateClauses(rawText);
      const promises = clauses.map((c) => this._translateSingleClause(c, sourceLang, target));
      let accumulated = "";
      for (let i = 0; i < promises.length; i++) {
        const piece = await promises[i];
        if (this._latestTranslateReqId !== reqId || ws.readyState !== 1) {
          return;
        }
        if (piece) {
          accumulated = accumulated ? `${accumulated} ${piece}` : piece;
        }
        const isLast = i === promises.length - 1;
        if (accumulated) {
          ws.send(JSON.stringify({
            type: "translate_res",
            req_id: reqId,
            ok: true,
            text: accumulated,
            partial: !isLast,
            chunk: i + 1,
            total: promises.length,
            source_lang: sourceLang,
          }));
        } else if (isLast) {
          ws.send(JSON.stringify({ type: "translate_res", req_id: reqId, ok: false }));
        }
      }
      if (accumulated) {
        this._cacheTranslate(cacheKey, accumulated);
      }
    } catch (err) {
      logEvent("warn", "translate_failed", { error: String(err?.message || err) });
      if (this._latestTranslateReqId === reqId && ws.readyState === 1) {
        ws.send(JSON.stringify({ type: "translate_res", req_id: reqId, ok: false }));
      }
    }
  }

  async _authorizedSocket(socket) {
    const proof = socket.deserializeAttachment();
    const id = this._getMeta("device_id");
    const row = proof && await activeKey(this.env, id);
    if (row && row.key_version === proof.version && proof.session === this._getMeta("session")
        && socket.readyState === 1) return true;
    try { socket.close(1008, "Reauthenticate"); } catch {}
    return false;
  }

  async _authorizedClient(socket) {
    const proof = socket.deserializeAttachment();
    if (proof && socket.readyState === 1) {
      if (proof.studioKeyVersion) {
        const registration = proof.expires > Date.now()/1000 &&
          await studioDevice(this.env, proof.id, proof.user || null);
        if (registration?.key_version !== proof.studioKeyVersion || socket.readyState !== 1 ||
            String(registration.ownership_version ?? "") !== proof.studioEpoch) {
          try { socket.close(1008, "Reauthenticate"); } catch {}
          return false;
        }
        return true;
      }
      if (!proof.user) return true;
      const row = await this.env.NEMO_DB.prepare(
        "SELECT owner_user_id, ownership_version FROM devices WHERE device_id = ?"
      ).bind(proof.id).first();
      if (row?.owner_user_id === proof.user && row.ownership_version === proof.epoch &&
          proof.expires > Date.now()/1000 && socket.readyState === 1) return true;
    }
    try { socket.close(1008,"Reauthenticate"); } catch {}
    return false;
  }

  async _routeReply(frame) {
    const ack = frame.type === "sd_pull_ack";
    const key = ack ? frame.file_id : frame.req_id;
    if (typeof key !== "string") return;
    if (!ack && frame.type === "rpc_reply" && key === this._getMeta("voice_route_sync_req_id")) {
      let data = frame.data;
      if (typeof data === "string") {
        try { data = JSON.parse(data); } catch { data = null; }
      }
      const safe = data && typeof data === "object" ? data : {};
      const summary = {
        ok: Boolean(frame.ok),
        url: typeof safe.url === "string" ? safe.url : null,
        secondary_url: typeof safe.secondary_url === "string" ? safe.secondary_url : null,
        has_token: Boolean(safe.has_token),
        active_route: typeof safe.active_route === "string" ? safe.active_route : null,
        active_transport: typeof safe.active_transport === "string" ? safe.active_transport : null,
        secondary_failover_count: Number.isFinite(safe.secondary_failover_count) ? safe.secondary_failover_count : null,
        fallback_count: Number.isFinite(safe.fallback_count) ? safe.fallback_count : null,
        error: frame.error || null,
        ts: new Date().toISOString(),
      };
      this._setMeta("last_voice_route_ack", JSON.stringify(summary));
      logEvent("info", "voice_route_sync_ack", {
        deviceId: this._getMeta("device_id"),
        ...summary,
      });
      return;
    }
    const sql = this.ctx.storage.sql;
    const route = sql.exec(ack ?
      "SELECT * FROM rpc_routes WHERE file_id=? AND expires>?" :
      "SELECT * FROM rpc_routes WHERE wire_id=? AND expires>?",key,Date.now()).toArray()[0];
    if (!route || (ack && frame.dst_path !== route.dst)) return;
    if (ack) {
      sql.exec("UPDATE rpc_routes SET file_id=NULL WHERE wire_id=?",route.wire_id);
      if (frame.ok === true) await this.deleteStagedFile(key);
    } else {
      sql.exec("DELETE FROM rpc_routes WHERE wire_id=?",key);
    }
    const socket = this.ctx.getWebSockets(route.client)[0];
    if (!socket || !(await this._authorizedClient(socket))) return;
    socket.send(JSON.stringify({...frame,req_id:route.request_id,device_id:this._getMeta("device_id")}));
  }

  async webSocketMessage(ws, message) {
    const tags = this.ctx.getTags(ws);
    const role = tags[0] || "client";
    const text = typeof message === "string" ? message : new TextDecoder().decode(message);
    let parsed = null;
    try {
      parsed = JSON.parse(text);
    } catch {
      return;
    }

    if (!parsed || typeof parsed !== "object" ||
        (typeof parsed.type === "string" && parsed.type.startsWith("quick_start_")) ||
        (parsed.device_id !== undefined && parsed.device_id !== this._getMeta("device_id"))) return;
    if (role === "device") {
      const receivedAt = Date.now();
      if (!(await this._authorizedSocket(ws))) return;
      const session = this._getMeta("session");
      const quickStart = isQuickStartEnabled(this.env);
      const seen = new Date().toISOString();
      const firstHeartbeat = !this._getMeta("studio_heartbeat");
      this._setMeta("device_key_version", ws.deserializeAttachment().version);
      this._setMeta("last_seen", seen);
      this._setMeta("studio_heartbeat", seen);
      await this._scheduleAlarm(Date.now() + DEVICE_HEARTBEAT_TTL_MS);
      if (session !== this._getMeta("session")) return;
      if (firstHeartbeat && parsed.type !== "telemetry" && parsed.type !== "hello") {
        await this._broadcastClients({ type: "presence", online: true, ts: Date.now() }, "studio");
        if (session !== this._getMeta("session")) return;
      }
      if (parsed.type === "device_event" && parsed.event === "ota_progress") {
        await reportOtaProgress(this.env,this._getMeta("device_id"),parsed.params);
        return;
      }
      if (parsed.type === "device_event" && parsed.event === "voice_transcript") {
        await ingestDeviceVoiceTranscript(
          this.env,
          this._getMeta("device_id"),
          parsed.params,
          (ev) => {
            const evidence = quickStartVoiceEvidence(ev.message, parsed.params?.created_at, receivedAt);
            if (quickStart && evidence) {
              // Xiaozhi transcript session IDs are day buckets. Scope the two turns
              // to this authenticated robot WebSocket as well.
              evidence.voiceSession = session;
              this.ctx.waitUntil(this.quickStartRobotVoice(evidence, { robotSession: session })
                .catch(() => logEvent("warn", "quick_start_voice_write_failed")));
            }
            return this.broadcastClientEvent(ev);
          },
        );
        return;
      }
      if (parsed.type === "music_lookup") {
        if (this.musicSession !== session || !this.musicLookup) {
          this.musicSession = session;
          this.musicLookup = new MusicLookup();
        }
        const service = this.musicLookup;
        this.ctx.waitUntil(service.deliver(parsed, async params => {
          if (service !== this.musicLookup || session !== this._getMeta("session") ||
              !(await this._authorizedSocket(ws)) || service.current !== parsed) return;
          ws.send(JSON.stringify({type:"rpc", cmd:"lyrics_config", params,
            device_id:this._getMeta("device_id"), req_id:crypto.randomUUID()}));
        }).catch(() => {}));
        return;
      }
      if (parsed.type === "translate_req") {
        await this._handleTranslateRequest(ws, parsed);
        return;
      }
      if (parsed.type === "telemetry" || parsed.type === "hello") {
        this._setMeta("last_telemetry", JSON.stringify(parsed));
        if (quickStart && parsed.type === "telemetry") {
          this._setMeta("quick_start_profile_session", isQuickStartDeskbot(parsed) ? session : "");
        }
        // Only firmware advertising support receives this internal RPC.
        if (typeof parsed.app_presence === "boolean") {
          let online = false;
          for (const client of this._clientSockets()) {
            // Nemo access tokens carry an authenticated owner; dashboard sessions do not.
            if (client.deserializeAttachment()?.user && await this._authorizedClient(client)) {
              online = true;
              break;
            }
          }
          if (online !== parsed.app_presence && session === this._getMeta("session") &&
              await this._authorizedSocket(ws)) {
            try {
              ws.send(JSON.stringify({type:"rpc",cmd:"app_presence",params:{online},
                device_id:this._getMeta("device_id"),req_id:crypto.randomUUID()}));
            } catch {}
          }
        }
        await this._syncDeviceVoiceRouteIfNeeded(ws, session);
      }
      if (parsed.type === "rpc_reply" || parsed.type === "sd_pull_ack") {
        return this._routeReply(parsed);
      }
      for (const client of this._clientSockets()) {
        if (await this._authorizedClient(client) && session === this._getMeta("session")) {
          try { client.send(JSON.stringify({...parsed,device_id:this._getMeta("device_id")})); } catch {}
        }
      }
      return;
    }

    if (!(await this._authorizedClient(ws))) return;
    if (parsed.type === "ping") {
      try {
        ws.send(JSON.stringify({ type: "pong", ts: parsed.ts || Date.now() }));
      } catch {}
      return;
    }

    if (parsed.type !== "rpc" || typeof parsed.cmd !== "string" ||
        typeof parsed.req_id !== "string" || !parsed.req_id || parsed.req_id.length > 128) return;
    const id = this._getMeta("device_id");
    const reject = error => ws.send(JSON.stringify({type:"rpc_reply",req_id:parsed.req_id,
      device_id:id,ok:false,error}));
    if (parsed.cmd === "quick_start_trial") {
      if (!isQuickStartEnabled(this.env)) return reject("Quick Start unavailable");
      const proof = ws.deserializeAttachment();
      if (proof?.id !== id || typeof proof.user !== "string" || !proof.user ||
          proof.studioKeyVersion || !Number.isSafeInteger(proof.epoch)) {
        return reject("Quick Start unavailable");
      }
      const { trial_id: trialId, action, ownership_version: epoch } = parsed.params ?? {};
      const device = await quickStartOwner(this.env.NEMO_DB, id);
      if (!device || device.owner_user_id !== proof.user || device.ownership_version !== proof.epoch ||
          !isQuickStartDevice(this.env, device)) {
        return reject("Quick Start unavailable");
      }
      if (epoch !== device.ownership_version ||
          typeof trialId !== "string" || !/^[a-z0-9]{1,40}$/.test(trialId)) {
        return reject("Invalid Quick Start trial");
      }
      if (action === "cancel") {
        ws.serializeAttachment({ ...proof, cancelledQuickStart: trialId,
          quickStart: proof.quickStart?.id === trialId ? null : proof.quickStart });
      } else {
        const robotSession = this._getMeta("session");
        if (action !== "start" || !await this.quickStartDeskbotOnline() ||
            !await this._authorizedClient(ws) || robotSession !== this._getMeta("session")) {
          return reject("Quick Start unavailable");
        }
        const currentProof = ws.deserializeAttachment();
        if (currentProof.cancelledQuickStart === trialId) return reject("Quick Start cancelled");
        const startedAt = Date.now();
        ws.serializeAttachment({ ...currentProof, quickStart: { id: trialId, robotSession,
          startedAt, expiresAt: startedAt + QUICK_START_TRIAL_MS } });
      }
      ws.send(JSON.stringify({ type: "rpc_reply", req_id: parsed.req_id, device_id: id,
        ok: true, data: { timeout_ms: QUICK_START_TRIAL_MS } }));
      return;
    }
    if (parsed.cmd === "app_presence" ||
        (parsed.cmd === "voice_gateway_config" && parsed.params?.action !== "get")) {
      return reject("Reserved command");
    }
    const device = this._activeDeviceSockets().at(-1);
    if (!device || !(await this._authorizedSocket(device))) return reject("Deskbot offline");
    const session = this._getMeta("session");
    const pull = parsed.cmd === "sd_pull" || parsed.cmd === "sd_pull_bundle";
    const params = parsed.params || {};
    if (pull) {
      const meta = isValidFileId(params.file_id) && await this.getStagedMeta(params.file_id);
      if (!meta || meta.dst_path !== params.dst_path || meta.sha256 !== params.sha256 ||
          meta.size !== params.size) return reject("Staged file mismatch");
    }
    if (session !== this._getMeta("session") || ws.readyState !== 1 || device.readyState !== 1) return;
    if (ws.deserializeAttachment()?.studioKeyVersion && !(await this._authorizedClient(ws))) return;
    if (session !== this._getMeta("session") || device.readyState !== 1) return;
    const sql = this.ctx.storage.sql;
    sql.exec("DELETE FROM rpc_routes WHERE expires<=?",Date.now());
    if (pull && sql.exec("SELECT 1 FROM rpc_routes WHERE file_id IS NOT NULL").toArray().length) {
      return reject("SD write in progress");
    }
    const wire = crypto.randomUUID();
    sql.exec("INSERT INTO rpc_routes VALUES (?,?,?,?,?,?)",wire,tags[1],parsed.req_id,
      Date.now()+120000,pull ? params.file_id : null,pull ? params.dst_path : null);
    try {
      device.send(JSON.stringify({...parsed,req_id:wire,device_id:id}));
    } catch {
      sql.exec("DELETE FROM rpc_routes WHERE wire_id=?",wire);
      reject("Device session closed");
    }
  }

  async webSocketClose(ws) {
    const tags = this.ctx.getTags(ws);
    if (tags[0] === "client" && tags[1]) {
      this.ctx.storage.sql.exec("DELETE FROM rpc_routes WHERE client=?",tags[1]);
    }
    if (tags[0] === "device" && !this._deviceSockets().some(socket => socket !== ws)) {
      await this._broadcastClients({ type: "presence", online: false, ts: Date.now() });
      logEvent("info", "device_ws_disconnected");
    }
  }

  async webSocketError(ws) {
    await this.webSocketClose(ws);
  }
}

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);
    const path = url.pathname;

    if (path === "/privacy" || path === "/delete-account" || path === "/privacy/contact") {
      const page = await privacyPage(request,env);
      if (page) return page;
    }
    const assetResponse = await serveStaticAsset(request, env);
    if (assetResponse) return assetResponse;

    const isNemoHost =
      url.hostname === "nemo.chotdiy.store" ||
      (env.FLEET_ENV === "staging" && url.hostname === "staging-nemo.chotdiy.store");
    if (isNemoHost && (path === "/" || path === "/index.html")) {
      return Response.redirect(`${url.origin}/app/${url.search}`, 302);
    }
    const webAppResponse = await serveNemoWebApp(request, env);
    if (webAppResponse) return webAppResponse;

    if (path === "/health") {
      return jsonResp({
        ok: true,
        service: "deskbot-cloud",
        env: env.FLEET_ENV || "production",
        storage: env.SD_STAGING ? "r2" : "do_sqlite",
        cf_access_configured: Boolean(env.CF_ACCESS_AUD && env.CF_ACCESS_TEAM_DOMAIN),
        ts: new Date().toISOString(),
      });
    }

    // ---------------- Device Endpoints (api.deskbot.chotdiy.store) ----------------
    if (path === "/ws/device") {
      const deviceId = request.headers.get("X-Device-Id") || url.searchParams.get("device") || "";
      if (!isValidDeviceId(deviceId)) {
        return jsonResp({ ok: false, error: "Invalid device_id" }, 400);
      }
      const version = await verifyDeviceAuth(request, env, deviceId);
      if (!version) {
        logEvent("warn", "device_auth_failed", { deviceId });
        return jsonResp({ ok: false, error: "Unauthorized device" }, 401);
      }
      const stub = env.DESKBOT_DO.getByName(deviceId);
      const doUrl = new URL(request.url);
      doUrl.searchParams.set("role", "device");
      doUrl.searchParams.set("device", deviceId);
      doUrl.searchParams.set("version", String(version));
      return stub.fetch(new Request(doUrl.toString(), request));
    }

    const otaMatch = path.match(/^\/device\/ota\/([a-z0-9][a-z0-9-]{2,22})\/(poll|report|artifact)(?:\/([a-z0-9-]{1,64}))?$/);
    if (otaMatch) {
      const [,deviceId,operation,jobId] = otaMatch;
      if (!env.NEMO_DB || !env.SD_STAGING) return jsonResp({ok:false,error:"OTA unavailable"},503);
      if ((operation === "poll") === Boolean(jobId)) return jsonResp({ok:false,error:"Invalid OTA route"},400);
      return handleDeviceOta(request,env,deviceId,operation,jobId,verifyDeviceAuth);
    }
    const pullMatch = path.match(/^\/device\/pull\/([a-z0-9][a-z0-9-]{2,22})\/([a-zA-Z0-9]{8,32})$/);
    if (pullMatch && request.method === "GET") {
      const [, deviceId, fileId] = pullMatch;
      if (!(await verifyDeviceAuth(request, env, deviceId))) {
        return jsonResp({ ok: false, error: "Unauthorized device" }, 401);
      }
      const stub = env.DESKBOT_DO.getByName(deviceId);
      const meta = await stub.getStagedMeta(fileId);
      if (!meta) {
        return jsonResp({ ok: false, error: "Staged file not found or expired" }, 404);
      }
      if (meta.use_r2 && env.SD_STAGING) {
        const obj = await env.SD_STAGING.get(meta.object_key || `staged/${fileId}`);
        if (!obj) {
          return jsonResp({ ok: false, error: "Staged R2 object not found or expired" }, 404);
        }
        return new Response(obj.body, {
          status: 200,
          headers: {
            "Content-Type": "application/octet-stream",
            "Content-Length": String(meta.size),
            "X-File-Sha256": meta.sha256,
            "X-Dst-Path": meta.dst_path,
            "Cache-Control": "no-store",
          },
        });
      }
      const file = await stub.getStagedFile(fileId);
      if (!file) {
        return jsonResp({ ok: false, error: "Staged file not found or expired" }, 404);
      }
      return new Response(file.bytes, {
        status: 200,
        headers: {
          "Content-Type": "application/octet-stream",
          "Content-Length": String(file.bytes.byteLength),
          "X-File-Sha256": file.meta.sha256,
          "X-Dst-Path": file.meta.dst_path,
          "Cache-Control": "no-store",
        },
      });
    }

    const pushMatch = path.match(/^\/device\/push\/([a-z0-9][a-z0-9-]{2,22})\/([a-zA-Z0-9]{8,32})$/);
    if (pushMatch && request.method === "POST") {
      const [, deviceId, fileId] = pushMatch;
      if (!(await verifyDeviceAuth(request, env, deviceId))) {
        return jsonResp({ ok: false, error: "Unauthorized device" }, 401);
      }
      const srcPath = sanitizeSdPath(request.headers.get("X-Src-Path") || "") || `recordings/${fileId}.wav`;
      const useR2 = Boolean(env.SD_STAGING);
      const maxBytes = useR2 ? MAX_STAGE_BYTES_R2 : MAX_STAGE_BYTES;
      const limitMb = Math.round(maxBytes / (1024 * 1024));
      const contentLen = Number(request.headers.get("Content-Length") || "0");
      if (contentLen > maxBytes) {
        return jsonResp({ ok: false, error: `File exceeds ${limitMb} MB staging limit` }, 413);
      }
      const buf = await request.arrayBuffer();
      if (buf.byteLength === 0 || buf.byteLength > maxBytes) {
        return jsonResp({ ok: false, error: `Empty or oversized payload (max ${limitMb} MB)` }, 413);
      }
      const sha = await sha256Hex(buf);
      const stub = env.DESKBOT_DO.getByName(deviceId);
      let res = null;
      if (useR2) {
        await env.SD_STAGING.put(stageKey(env, deviceId, fileId), buf, {
          customMetadata: { dstPath: srcPath, sha256: sha },
        });
        res = await stub.registerR2StagedFile(fileId, srcPath, sha, buf.byteLength, deviceId);
      } else {
        res = await stub.stageFile(srcPath, sha, buf, fileId);
      }
      logEvent("info", "device_pushed_sd_file", {
        deviceId,
        fileId,
        srcPath,
        bytes: buf.byteLength,
        storage: useR2 ? "r2" : "do_sqlite",
      });
      return jsonResp({
        ok: true,
        file_id: fileId,
        src_path: srcPath,
        size: res.size,
        sha256: sha,
      });
    }

    // ---------------- Internal Nemo Voice Gateway Control Plane ----------------
    if (path === "/api/internal/voice-gateway/authorize") {
      return handleInternalGatewayAuthorize(request, env);
    }
    if (path === "/api/internal/voice-gateway/applied") {
      return handleInternalVoiceApplied(request, env);
    }
    if (path === "/api/internal/voice-gateway/usage") {
      return handleInternalGatewayUsage(request, env);
    }
    if (path === "/api/internal/voice-gateway/transcript") {
      const receivedAt = Date.now();
      return handleInternalGatewayTranscript(request, env, (ev, sourceTimestamp) => {
        const hub = env.DESKBOT_DO?.getByName(ev.device_id);
        const evidence = quickStartVoiceEvidence(ev.message, sourceTimestamp, receivedAt);
        if (hub && evidence && isQuickStartEnabled(env) &&
            Number.isSafeInteger(ev.ownership_epoch) && ev.ownership_epoch >= 1) {
          ctx.waitUntil(hub.quickStartRobotVoice(evidence, { epoch: ev.ownership_epoch })
            .catch(() => logEvent("warn", "quick_start_voice_write_failed")));
        }
        return hub?.broadcastClientEvent(ev);
      });
    }

    // ---------------- App Nemo v1 API & Pairing Code ----------------
    if (path === "/device/pairing-code" || path.startsWith("/api/v1/")) {
      const nemoResp = await handleNemoApiRequest(request, env, {
        isValidDeviceId,
        verifyDeviceAuth,
        logEvent,
      });
      if (nemoResp) return nemoResp;
    }

    // ---------------- Dashboard Auth API ----------------
    if (path === "/api/auth/me" && request.method === "GET") {
      const auth = await verifyDashboardAuth(request, env);
      return jsonResp({
        authenticated: auth.ok,
        mode: auth.mode,
        email: auth.email,
        session_login_available: Boolean(env.DASHBOARD_ADMIN_KEY),
      });
    }

    if (path === "/api/auth/login" && request.method === "POST") {
      if (!env.DASHBOARD_ADMIN_KEY) {
        return jsonResp({ ok: false, error: "DASHBOARD_ADMIN_KEY secret is not configured" }, 503);
      }
      let body = null;
      try {
        body = await request.json();
      } catch {
        return jsonResp({ ok: false, error: "Invalid JSON" }, 400);
      }
      const ok = await timingSafeStringEqual(String(body?.key || ""), env.DASHBOARD_ADMIN_KEY);
      if (!ok) {
        logEvent("warn", "dashboard_login_failed");
        return jsonResp({ ok: false, error: "Invalid access key" }, 401);
      }
      const exp = Math.floor(Date.now() / 1000) + 7 * 86400;
      const tok = await signSessionToken(env.DASHBOARD_ADMIN_KEY, "admin@deskbot.chotdiy.store", exp);
      return jsonResp(
        { ok: true, email: "admin@deskbot.chotdiy.store" },
        200,
        {
          "Set-Cookie": `${SESSION_COOKIE}=${encodeURIComponent(tok)}; Path=/; HttpOnly; Secure; SameSite=Strict; Max-Age=${7 * 86400}`,
        },
      );
    }

    if (path === "/api/auth/logout" && request.method === "POST") {
      return jsonResp(
        { ok: true },
        200,
        {
          "Set-Cookie": `${SESSION_COOKIE}=; Path=/; HttpOnly; Secure; SameSite=Strict; Max-Age=0`,
        },
      );
    }

    if (path === "/api/fleet/enroll" && request.method === "POST" && env.FLEET_APPROVAL?.length === 64) {
      const auth=await verifyDashboardAuth(request,env);
      if (!auth.ok || auth.mode!=="session") return jsonResp({ok:false},403);
      try {
        const result=await enrollHub(request,env);
        return jsonResp(result,result.ok?200:409,{"Cache-Control":"no-store"});
      } catch { return jsonResp({ok:false,reason:"enrollment_failed"},502); }
    }
    if (path === "/api/fleet/mcp-check" && request.method === "GET") {
      const auth = await verifyDashboardAuth(request,env);
      if (!auth.ok || auth.mode !== "session") return jsonResp({ok:false},403);
      const report = await inspectFleet(env);
      return jsonResp(report,report.ok ? 200 : 502,{"Cache-Control":"private, no-store"});
    }

    const studioStatus = path.match(/^\/api\/studio\/devices\/([^/]+)\/status$/);
    if (request.method === "GET" && (path === "/api/studio/devices" || studioStatus)) {
      const ownerRequest = request.headers.has("Authorization");
      if (ownerRequest && !env.NEMO_JWT_SECRET) return jsonResp({ ok: false }, 503);
      const auth = ownerRequest ? await authenticateUser(request, env) : await verifyDashboardAuth(request, env);
      if (!auth.ok) return jsonResp({ ok: false, error: "Authentication required" }, 401);
      if (!env.NEMO_DB) return jsonResp({ ok: false, error: "Registry unavailable" }, 503);
      const owner = auth.userId || null;
      if (!studioStatus) {
        try { return jsonResp({ ok: true, devices: await listStudioDevices(env, owner) }); }
        catch { return jsonResp({ ok: false, error: "Registry unavailable" }, 503); }
      }
      const id = studioStatus[1];
      if (!isValidDeviceId(id)) return jsonResp({ ok: false, error: "Invalid device ID" }, 400);
      const unknown = () => jsonResp({ ok: false, error: "Device unavailable" }, ownerRequest ? 403 : 404);
      const device = await studioDevice(env, id, owner);
      if (!device) return unknown();
      if (!env.DESKBOT_DO) return jsonResp({ ok: false, error: "Presence unavailable" }, 503);
      let status;
      try {
        status = await env.DESKBOT_DO.getByName(id).getStudioPresence(device.key_version, true);
      } catch {
        return jsonResp({ ok: false, error: "Presence unavailable" }, 503);
      }
      if (!sameStudioRegistration(device, await studioDevice(env, id, owner))) return unknown();
      const summary = projectStudioPresence(device, status);
      return jsonResp({ ...summary, telemetry: summary.presence === "online" ? status.telemetry : null });
    }

    // ---------------- Protected Browser Dashboard & Mobile WS Routes ----------------
    if (path === "/ws/client") {
      const deviceId = url.searchParams.get("device") || "";
      if (!isValidDeviceId(deviceId) || url.searchParams.getAll("device").length !== 1 ||
          [request.headers.get("X-Device-Id"),...url.searchParams.getAll("device_id")].some(v=>v!==null && v!==deviceId)) {
        return jsonResp({ ok: false, error: "Invalid device_id" }, 400);
      }
      if (url.searchParams.get("scope") === "studio") {
        const origin = request.headers.get("Origin");
        if (origin && origin !== url.origin) return jsonResp({ ok: false, error: "Wrong Origin" }, 403);
        const ownerAuth = await verifyNemoWsAuth(request, env, deviceId);
        if (ownerAuth === null && request.headers.has("Authorization")) return jsonResp({ ok: false }, 401);
        const auth = ownerAuth ?? await verifyDashboardAuth(request, env);
        if (!auth.ok) return jsonResp({ ok: false, error: "Authentication required" }, auth.status ?? 401);
        if (!env.NEMO_DB || !env.DESKBOT_DO) return jsonResp({ ok: false, error: "Registry unavailable" }, 503);
        const device = await studioDevice(env, deviceId, auth.userId || null);
        if (!device || (auth.userId && device.ownership_version !== auth.version)) {
          return jsonResp({ ok: false, error: "Device unavailable" }, ownerAuth ? 403 : 404);
        }
        const doUrl = new URL(request.url);
        doUrl.search = "";
        doUrl.searchParams.set("device", deviceId);
        doUrl.searchParams.set("role", "client");
        doUrl.searchParams.set("studio_key_version", String(device.key_version));
        doUrl.searchParams.set("studio_epoch", String(device.ownership_version ?? ""));
        doUrl.searchParams.set("expires", String(auth.expires));
        if (auth.userId) {
          doUrl.searchParams.set("owner", auth.userId);
          doUrl.searchParams.set("epoch", String(auth.version));
        }
        return env.DESKBOT_DO.getByName(deviceId).fetch(new Request(doUrl, request));
      }
      const nemoWsAuth = await verifyNemoWsAuth(request, env, deviceId);
      if (nemoWsAuth) {
        if (!nemoWsAuth.ok) {
          return jsonResp({ ok: false, error: nemoWsAuth.error }, nemoWsAuth.status);
        }
        const stub = env.DESKBOT_DO.getByName(deviceId);
        const doUrl = new URL(request.url);
        doUrl.search = "";
        doUrl.searchParams.set("device", deviceId);
        doUrl.searchParams.set("role", "client");
        doUrl.searchParams.set("owner",nemoWsAuth.userId);
        doUrl.searchParams.set("epoch",String(nemoWsAuth.version));
        doUrl.searchParams.set("expires",String(nemoWsAuth.expires));
        return stub.fetch(new Request(doUrl.toString(), request));
      }
    }

    if (path === "/ws/client" || path.startsWith("/api/device/") || path.startsWith("/api/admin/voice-gateway/")) {
      const auth = await verifyDashboardAuth(request, env);
      if (!auth.ok) {
        return jsonResp({ ok: false, error: "Authentication required" }, 401);
      }

      if (path === "/api/admin/voice-gateway/presets" || path.startsWith("/api/admin/voice-gateway/presets/")) {
        if (!isVoiceStudioEnabled(env)) {
          return voiceStudioUnavailableResp();
        }
        const preview = path.match(/^\/api\/admin\/voice-gateway\/presets\/([^/]+)\/(draft-raw|draft-preview|preview-pair)$/);
        return preview
          ? handleAdminStudioPreview(request, env, preview[1], preview[2])
          : handleAdminStudioPresets(request, env, path);
      }
      if (path === "/api/admin/voice-gateway/policy") {
        return handleAdminVoicePolicy(request, env);
      }
      if (path === "/api/admin/voice-gateway/overview") {
        return handleAdminVoiceOverview(request, env);
      }

      if (path === "/ws/client") {
        const deviceId = url.searchParams.get("device") || "";
        if (!isValidDeviceId(deviceId)) {
          return jsonResp({ ok: false, error: "Invalid device_id" }, 400);
        }
        const stub = env.DESKBOT_DO.getByName(deviceId);
        const doUrl = new URL(request.url);
        doUrl.search = "";
        doUrl.searchParams.set("device", deviceId);
        doUrl.searchParams.set("role", "client");
        return stub.fetch(new Request(doUrl.toString(), request));
      }

      const statusMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/status$/);
      if (statusMatch && request.method === "GET") {
        const stub = env.DESKBOT_DO.getByName(statusMatch[1]);
        return jsonResp(await stub.getStatus());
      }

      const releaseMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/release-transfer$/);
      if (releaseMatch && request.method === "POST") {
        const deviceId = releaseMatch[1];
        if (!env.NEMO_DB) {
          return jsonResp({ ok: false, error: "NEMO_DB binding missing" }, 503);
        }
        await releaseDeviceTransfer(env, deviceId);
        logEvent("info", "device_transfer_released", { deviceId, user: auth.email });
        return jsonResp({ ok: true, device_id: deviceId, transfer_released: true });
      }

      const studioDevice = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/voice-config\/studio$/);
      if (studioDevice) {
        if (!await isDeviceIdAllowedForVoiceStudio(env, env.NEMO_DB, studioDevice[1])) {
          return voiceStudioUnavailableResp();
        }
        return handleAdminStudioDevice(request, env, studioDevice[1]);
      }

      const voiceCfgMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/voice-config$/);
      if (voiceCfgMatch) {
        const deviceId = voiceCfgMatch[1];
        const stub = env.DESKBOT_DO.getByName(deviceId);
        return handleAdminDeviceVoiceConfig(request, env, deviceId, (cmd, params) =>
          stub.pushDeviceRpc(cmd, params),
        );
      }

      const voiceUsageMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/voice-usage$/);
      if (voiceUsageMatch) {
        return handleOwnerVoiceUsage(request, env, { device_id: voiceUsageMatch[1] });
      }

      const voiceTxMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/voice-transcripts$/);
      if (voiceTxMatch) {
        const deviceId = voiceTxMatch[1];
        const stub = env.DESKBOT_DO.getByName(deviceId);
        return handleOwnerVoiceTranscripts(request, env, { device_id: deviceId }, (ev) =>
          stub.broadcastClientEvent(ev),
        );
      }

      const voiceChatMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/voice-chat$/);
      if (voiceChatMatch) {
        const deviceId = voiceChatMatch[1];
        const stub = env.DESKBOT_DO.getByName(deviceId);
        return handleOwnerVoiceChat(
          request,
          env,
          { device_id: deviceId },
          (ev) => stub.broadcastClientEvent(ev),
          (cmd, params) => stub.pushDeviceRpc(cmd, params),
        );
      }

      const audioCatalogMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/audio-catalog\/(manifest|stage)$/);
      if (audioCatalogMatch) {
        const [, deviceId, op] = audioCatalogMatch;
        return op === "manifest"
          ? handleAudioCatalogManifest(request, env)
          : handleAudioCatalogStage(request, env, deviceId);
      }

      const stageMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/stage$/);
      if (stageMatch && request.method === "POST") {
        const deviceId = stageMatch[1];
        const dstPath = sanitizeSdPath(url.searchParams.get("dst") || "");
        if (!dstPath) {
          return jsonResp({ ok: false, error: "Invalid dst path" }, 400);
        }
        const useR2 = Boolean(env.SD_STAGING);
        const maxBytes = useR2 ? MAX_STAGE_BYTES_R2 : MAX_STAGE_BYTES;
        const limitMb = Math.round(maxBytes / (1024 * 1024));
        const contentLen = Number(request.headers.get("Content-Length") || "0");
        if (contentLen > maxBytes) {
          return jsonResp({ ok: false, error: `File exceeds ${limitMb} MB staging limit` }, 413);
        }
        const buf = await request.arrayBuffer();
        if (buf.byteLength === 0 || buf.byteLength > maxBytes) {
          return jsonResp({ ok: false, error: `Empty or oversized payload (max ${limitMb} MB)` }, 413);
        }
        const sha = await sha256Hex(buf);
        const stub = env.DESKBOT_DO.getByName(deviceId);
        let res = null;
        if (useR2) {
          const fileId = crypto.randomUUID().replace(/-/g, "").slice(0, 16);
          await env.SD_STAGING.put(stageKey(env, deviceId, fileId), buf, {
            customMetadata: { dstPath, sha256: sha },
          });
          res = await stub.registerR2StagedFile(fileId, dstPath, sha, buf.byteLength, deviceId);
        } else {
          res = await stub.stageFile(dstPath, sha, buf);
        }
        logEvent("info", "staged_file_for_sd", {
          deviceId,
          dstPath,
          bytes: buf.byteLength,
          storage: useR2 ? "r2" : "do_sqlite",
          user: auth.email,
        });
        return jsonResp({ ok: true, ...res });
      }

      const dlMatch = path.match(/^\/api\/device\/([a-z0-9][a-z0-9-]{2,22})\/download\/([a-zA-Z0-9]{8,32})$/);
      if (dlMatch && request.method === "GET") {
        const [, deviceId, fileId] = dlMatch;
        const stub = env.DESKBOT_DO.getByName(deviceId);
        const meta = await stub.getStagedMeta(fileId);
        if (!meta) {
          return jsonResp({ ok: false, error: "Staged file not found or expired" }, 404);
        }
        const lowerPath = String(meta.dst_path || "").toLowerCase();
        const contentType = lowerPath.endsWith(".wav")
          ? "audio/wav"
          : (lowerPath.endsWith(".ogg") ? "audio/ogg" : "application/octet-stream");
        const baseName = (String(meta.dst_path || "").split("/").pop() || `${fileId}.wav`)
          .replace(/[^a-zA-Z0-9._-]/g, "_");
        const asAttachment = url.searchParams.get("dl") === "1";
        const disp = `${asAttachment ? "attachment" : "inline"}; filename="${baseName}"`;

        if (meta.use_r2 && env.SD_STAGING) {
          const obj = await env.SD_STAGING.get(meta.object_key || `staged/${fileId}`);
          if (!obj) {
            return jsonResp({ ok: false, error: "Staged R2 object not found or expired" }, 404);
          }
          return new Response(obj.body, {
            status: 200,
            headers: {
              "Content-Type": contentType,
              "Content-Length": String(meta.size),
              "Content-Disposition": disp,
              "Cache-Control": "no-store",
            },
          });
        }
        const file = await stub.getStagedFile(fileId);
        if (!file) {
          return jsonResp({ ok: false, error: "Staged file not found or expired" }, 404);
        }
        return new Response(file.bytes, {
          status: 200,
          headers: {
            "Content-Type": contentType,
            "Content-Length": String(file.bytes.byteLength),
            "Content-Disposition": disp,
            "Cache-Control": "no-store",
          },
        });
      }

      return jsonResp({ ok: false, error: "Not found" }, 404);
    }

    // ---------------- Dashboard SPA Entry ----------------
    if (path === "/" || path === "/index.html") {
      return new Response(DASHBOARD_HTML, {
        status: 200,
        headers: {
          "Content-Type": "text/html; charset=utf-8",
          "Cache-Control": "no-store",
        },
      });
    }

    return jsonResp({ ok: false, error: "Not found" }, 404);
  },
};
