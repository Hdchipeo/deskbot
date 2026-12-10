import { DurableObject } from "cloudflare:workers";
import { DASHBOARD_HTML } from "./dashboard_ui.mjs";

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

function isValidDeviceId(id) {
  return typeof id === "string" && /^[a-zA-Z0-9_-]{3,24}$/.test(id);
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

    return { ok: true, email: payload.email || payload.common_name || "access-user" };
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
        return { ok: true, mode: "cf_access", email: cf.email };
      }
    }
  }
  const token = getCookie(request, SESSION_COOKIE);
  if (token && env.DASHBOARD_ADMIN_KEY) {
    const verified = await verifySessionToken(env.DASHBOARD_ADMIN_KEY, token);
    if (verified) {
      return { ok: true, mode: "session", email: verified.email || "admin@deskbot" };
    }
  }
  return { ok: false, mode: "none", email: "" };
}

async function verifyDeviceAuth(request, env) {
  if (!env.DEVICE_PAIR_SECRET) return false;
  const auth = request.headers.get("Authorization") || "";
  const xSec = request.headers.get("X-Device-Secret") || "";
  const candidate = auth.startsWith("Bearer ") ? auth.slice(7).trim() : xSec.trim();
  return timingSafeStringEqual(candidate, env.DEVICE_PAIR_SECRET);
}

export class DeskbotSessionDO extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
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
        CREATE TABLE IF NOT EXISTS device_meta (
          key TEXT PRIMARY KEY,
          value TEXT NOT NULL
        );
      `);
    });
  }

  _deviceSockets() {
    return this.ctx.getWebSockets("device");
  }

  _clientSockets() {
    return this.ctx.getWebSockets("client");
  }

  _broadcastClients(obj) {
    const text = typeof obj === "string" ? obj : JSON.stringify(obj);
    for (const ws of this._clientSockets()) {
      try {
        ws.send(text);
      } catch {
        // Ignore dead client socket; close handler will clean up.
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
    const online = this._deviceSockets().length > 0;
    let telemetry = null;
    try {
      const raw = this._getMeta("last_telemetry", "");
      telemetry = raw ? JSON.parse(raw) : null;
    } catch {
      telemetry = null;
    }
    return {
      online,
      last_seen: this._getMeta("last_seen", ""),
      client_count: this._clientSockets().length,
      storage_mode: this.env.SD_STAGING ? "r2" : "do_sqlite",
      telemetry,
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
      await this.env.SD_STAGING.put(`staged/${id}`, bytes, {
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
      "INSERT OR REPLACE INTO staged_files (id, dst_path, sha256, size, created_at, use_r2) VALUES (?, ?, ?, ?, ?, ?)",
      id,
      dstPath,
      sha256,
      bytes.byteLength,
      now,
      useR2 ? 1 : 0,
    );
    await this.ctx.storage.setAlarm(now + STAGE_TTL_MS);
    return { file_id: id, dst_path: dstPath, sha256, size: bytes.byteLength };
  }

  async registerR2StagedFile(fileId, dstPath, sha256, size) {
    const now = Date.now();
    this.ctx.storage.sql.exec(
      "INSERT OR REPLACE INTO staged_files (id, dst_path, sha256, size, created_at, use_r2) VALUES (?, ?, ?, ?, ?, 1)",
      fileId,
      dstPath,
      sha256,
      size,
      now,
    );
    await this.ctx.storage.setAlarm(now + STAGE_TTL_MS);
    return { file_id: fileId, dst_path: dstPath, sha256, size };
  }

  async getStagedMeta(fileId) {
    const rows = this.ctx.storage.sql
      .exec("SELECT id, dst_path, sha256, size, use_r2 FROM staged_files WHERE id = ?", fileId)
      .toArray();
    return rows.length > 0 ? rows[0] : null;
  }

  async getStagedFile(fileId) {
    const rows = this.ctx.storage.sql
      .exec("SELECT id, dst_path, sha256, size, use_r2 FROM staged_files WHERE id = ?", fileId)
      .toArray();
    if (rows.length === 0) return null;
    const meta = rows[0];
    if (meta.use_r2 && this.env.SD_STAGING) {
      const obj = await this.env.SD_STAGING.get(`staged/${fileId}`);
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
      .exec("SELECT use_r2 FROM staged_files WHERE id = ?", fileId)
      .toArray();
    if (rows.length > 0 && rows[0].use_r2 && this.env.SD_STAGING) {
      await this.env.SD_STAGING.delete(`staged/${fileId}`);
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
      this._setMeta("last_seen", new Date().toISOString());
      this._broadcastClients({ type: "presence", online: true, ts: Date.now() });
      logEvent("info", "device_ws_connected", { clients: this._clientSockets().length });
    } else {
      this.ctx.acceptWebSocket(server, ["client"]);
      const status = await this.getStatus();
      server.send(JSON.stringify({ type: "status_snapshot", ...status }));
    }

    return new Response(null, { status: 101, webSocket: client });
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

    if (role === "device") {
      this._setMeta("last_seen", new Date().toISOString());
      if (parsed.type === "telemetry" || parsed.type === "hello") {
        this._setMeta("last_telemetry", JSON.stringify(parsed));
      }
      if (parsed.type === "sd_pull_ack" && parsed.file_id) {
        await this.deleteStagedFile(String(parsed.file_id));
      }
      this._broadcastClients(text);
      return;
    }

    // Client -> forward RPC to active ESP32-S3 device
    const devs = this._deviceSockets();
    if (devs.length === 0) {
      ws.send(
        JSON.stringify({
          type: "rpc_reply",
          req_id: parsed.req_id || "",
          ok: false,
          error: "Deskbot-2 is currently offline (WebSocket not connected)",
        }),
      );
      return;
    }
    try {
      devs[0].send(text);
    } catch {
      ws.send(
        JSON.stringify({
          type: "rpc_reply",
          req_id: parsed.req_id || "",
          ok: false,
          error: "Failed to forward command to Deskbot-2",
        }),
      );
    }
  }

  async webSocketClose(ws) {
    const tags = this.ctx.getTags(ws);
    if (tags[0] === "device" && this._deviceSockets().length <= 1) {
      this._broadcastClients({ type: "presence", online: false, ts: Date.now() });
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

    if (path === "/health") {
      return jsonResp({
        ok: true,
        service: "deskbot-cloud",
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
      if (!(await verifyDeviceAuth(request, env))) {
        logEvent("warn", "device_auth_failed", { deviceId });
        return jsonResp({ ok: false, error: "Unauthorized device" }, 401);
      }
      const stub = env.DESKBOT_DO.getByName(deviceId);
      const doUrl = new URL(request.url);
      doUrl.searchParams.set("role", "device");
      return stub.fetch(new Request(doUrl.toString(), request));
    }

    const pullMatch = path.match(/^\/device\/pull\/([a-zA-Z0-9_-]{3,24})\/([a-zA-Z0-9]{8,32})$/);
    if (pullMatch && request.method === "GET") {
      const [, deviceId, fileId] = pullMatch;
      if (!(await verifyDeviceAuth(request, env))) {
        return jsonResp({ ok: false, error: "Unauthorized device" }, 401);
      }
      const stub = env.DESKBOT_DO.getByName(deviceId);
      const meta = await stub.getStagedMeta(fileId);
      if (!meta) {
        return jsonResp({ ok: false, error: "Staged file not found or expired" }, 404);
      }
      if (meta.use_r2 && env.SD_STAGING) {
        const obj = await env.SD_STAGING.get(`staged/${fileId}`);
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

    const pushMatch = path.match(/^\/device\/push\/([a-zA-Z0-9_-]{3,24})\/([a-zA-Z0-9]{8,32})$/);
    if (pushMatch && request.method === "POST") {
      const [, deviceId, fileId] = pushMatch;
      if (!(await verifyDeviceAuth(request, env))) {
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
        await env.SD_STAGING.put(`staged/${fileId}`, buf, {
          customMetadata: { dstPath: srcPath, sha256: sha },
        });
        res = await stub.registerR2StagedFile(fileId, srcPath, sha, buf.byteLength);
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

    // ---------------- Protected Browser Dashboard Routes ----------------
    if (path === "/ws/client" || path.startsWith("/api/device/")) {
      const auth = await verifyDashboardAuth(request, env);
      if (!auth.ok) {
        return jsonResp({ ok: false, error: "Authentication required" }, 401);
      }

      if (path === "/ws/client") {
        const deviceId = url.searchParams.get("device") || "deskbot-01";
        if (!isValidDeviceId(deviceId)) {
          return jsonResp({ ok: false, error: "Invalid device_id" }, 400);
        }
        const stub = env.DESKBOT_DO.getByName(deviceId);
        const doUrl = new URL(request.url);
        doUrl.searchParams.set("role", "client");
        return stub.fetch(new Request(doUrl.toString(), request));
      }

      const statusMatch = path.match(/^\/api\/device\/([a-zA-Z0-9_-]{3,24})\/status$/);
      if (statusMatch && request.method === "GET") {
        const stub = env.DESKBOT_DO.getByName(statusMatch[1]);
        return jsonResp(await stub.getStatus());
      }

      const stageMatch = path.match(/^\/api\/device\/([a-zA-Z0-9_-]{3,24})\/stage$/);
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
          await env.SD_STAGING.put(`staged/${fileId}`, buf, {
            customMetadata: { dstPath, sha256: sha },
          });
          res = await stub.registerR2StagedFile(fileId, dstPath, sha, buf.byteLength);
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

      const dlMatch = path.match(/^\/api\/device\/([a-zA-Z0-9_-]{3,24})\/download\/([a-zA-Z0-9]{8,32})$/);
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
          const obj = await env.SD_STAGING.get(`staged/${fileId}`);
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
