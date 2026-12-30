import { isQuickStartDevice, isQuickStartEnabled, quickStartUnavailable } from "./quick_start_beta_gate.mjs";
import { hasQuickStartTable, readQuickStart, recordQuickStartWifi, setQuickStartHidden } from "./nemo_quick_start.mjs";
import { handleDeviceStudioConfig } from "./voice_studio.mjs";
import { handleOwnerStudioPreview, handleStudioCatalog } from "./voice_studio_preview.mjs";
import {
  graphicsV2DisabledResp,
  isDeviceAllowedForVoiceStudio,
  isGraphicsV2ApiEnabled,
  isOwnerAllowedForVoiceStudio,
  voiceStudioUnavailableResp,
} from "./voice_studio_beta_gate.mjs";
// Multi-user Auth, Device Pairing/Claim, and Ownership-Checked Device APIs for App Nemo.
// Uses Web Crypto API via nemo_auth.mjs and Cloudflare D1 (env.NEMO_DB).

import {
  validateEmail,
  validatePassword,
  hashPassword,
  verifyPassword,
  signAccessJwt,
  verifyAccessJwt,
  generateRefreshToken,
  hashOpaqueToken,
} from "./nemo_auth.mjs";
import { DEFAULT_MCP_HUB_BASE_URL, memoryToolIdForDevice } from "./mcp_hub_client.mjs";
import { handleOwnerOta } from "./nemo_ota_api.mjs";
import { handleAudioCatalogManifest, handleAudioCatalogStage } from "./audio_catalog.mjs";
import { handleOwnerGraphicsV2 } from "./nemo_graphics_v2_api.mjs";
import {
  buildVoiceGatewayRpcParams,
  handleOwnerVoiceConfig,
  handleOwnerVoiceUsage,
  handleOwnerVoicePreview,
  handleOwnerVoiceTranscripts,
  handleOwnerVoiceChat,
  clearDeviceVoiceTranscripts,
} from "./nemo_voice_api.mjs";
import { handleNemoPhase2Request } from "./nemo_phase2_api.mjs";
import {
  isGoogleOAuthConfigured,
  isGooglePasswordSentinel,
  handleGoogleAuthStart,
  handleGoogleAuthCallback,
  handleGoogleAuthExchange,
  handleGoogleIdTokenLogin,
} from "./nemo_google_auth.mjs";

const ACCESS_TTL_SEC = 900;
const REFRESH_TTL_SEC = 30 * 24 * 60 * 60;
const PAIRING_CODE_TTL_SEC = 5 * 60;
const PAIRING_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

const ALLOWED_CORS_ORIGINS = new Set([
  "https://deskbot.chotdiy.store",
  "https://nemo.chotdiy.store",
  "https://deskbot-api.chotdiy.store",
]);
const STAGING_CORS_ORIGINS = new Set([
  "https://staging-deskbot.chotdiy.store",
  "https://staging-nemo.chotdiy.store",
  "https://staging-api.chotdiy.store",
]);
const ALLOWED_CORS_ORIGIN_RE = /^https?:\/\/(localhost|127\.0\.0\.1)(:\d+)?$/;

function corsHeaders(request, env) {
  const origin = request.headers.get("Origin") || "";
  const stagingAllowed = env?.FLEET_ENV === "staging" && STAGING_CORS_ORIGINS.has(origin);
  if (ALLOWED_CORS_ORIGINS.has(origin) || stagingAllowed || ALLOWED_CORS_ORIGIN_RE.test(origin)) {
    return {
      "Access-Control-Allow-Origin": origin,
      "Access-Control-Allow-Methods": "GET, POST, PUT, PATCH, DELETE, OPTIONS",
      "Access-Control-Allow-Headers": "Content-Type, Authorization, X-Nemo-Admin-Key",
      "Access-Control-Max-Age": "86400",
      Vary: "Origin",
    };
  }
  return {};
}

function withCors(response, request, env) {
  if (!response) return null;
  const extra = corsHeaders(request, env);
  if (Object.keys(extra).length === 0) return response;
  const headers = new Headers(response.headers);
  for (const [k, v] of Object.entries(extra)) {
    headers.set(k, v);
  }
  return new Response(response.body, {
    status: response.status,
    statusText: response.statusText,
    headers,
  });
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

async function readJsonBody(request) {
  try {
    const body = await request.json();
    return body && typeof body === "object" ? body : null;
  } catch {
    return null;
  }
}

function generateUuid() {
  return crypto.randomUUID();
}

function generatePairingCode(length = 6) {
  const bytes = crypto.getRandomValues(new Uint8Array(length));
  let code = "";
  for (let i = 0; i < length; i++) {
    code += PAIRING_ALPHABET[bytes[i] % PAIRING_ALPHABET.length];
  }
  return code;
}

export function extractBearerToken(request) {
  const auth = request.headers.get("Authorization") || "";
  if (auth.startsWith("Bearer ")) {
    const tok = auth.slice(7).trim();
    if (tok) return tok;
  }
  const wsProto = request.headers.get("Sec-WebSocket-Protocol") || "";
  for (const part of wsProto.split(",")) {
    const trimmed = part.trim();
    if (trimmed.startsWith("bearer.") && trimmed.length > 7) {
      return trimmed.slice(7);
    }
  }
  return "";
}

export async function authenticateUser(request, env) {
  const token = extractBearerToken(request);
  if (!token) {
    return { ok: false, status: 401, error: "Missing Bearer token" };
  }
  const claims = await verifyAccessJwt(env.NEMO_JWT_SECRET, token);
  if (!claims || typeof claims.sub !== "string" || !claims.sub) {
    return { ok: false, status: 401, error: "Invalid or expired access token" };
  }
  return { ok: true, userId: claims.sub, email: claims.email || "" };
}

export async function verifyNemoWsAuth(request, env, deviceId) {
  const token = extractBearerToken(request);
  if (!token) {
    return null;
  }
  if (!env.NEMO_DB || !env.NEMO_JWT_SECRET) {
    return { ok: false, status: 503, error: "Nemo auth backend is not configured" };
  }
  const claims = await verifyAccessJwt(env.NEMO_JWT_SECRET, token);
  if (!claims || typeof claims.sub !== "string" || !claims.sub) {
    return { ok: false, status: 401, error: "Invalid or expired access token" };
  }
  const dev = await env.NEMO_DB.prepare(
    "SELECT owner_user_id, ownership_version FROM devices WHERE device_id = ?",
  )
    .bind(deviceId)
    .first();
  if (!dev || dev.owner_user_id !== claims.sub) {
    return { ok: false, status: 403, error: "Device not owned by user" };
  }
  return { ok: true, mode: "nemo_jwt", expires:claims.exp, version:dev.ownership_version, userId: claims.sub, email: claims.email || "" };
}

async function issueSessionTokens(env, user, deviceLabel = "", nowSec = Math.floor(Date.now() / 1000)) {
  const accessToken = await signAccessJwt(
    env.NEMO_JWT_SECRET,
    { sub: user.id, email: user.email },
    ACCESS_TTL_SEC,
    nowSec,
  );
  const refreshToken = generateRefreshToken();
  const refreshHash = await hashOpaqueToken(refreshToken);
  await env.NEMO_DB.prepare(
    `INSERT INTO refresh_tokens (id, user_id, token_hash, device_label, expires_at, revoked_at, created_at)
     VALUES (?, ?, ?, ?, ?, NULL, ?)`,
  )
    .bind(
      generateUuid(),
      user.id,
      refreshHash,
      String(deviceLabel || "").slice(0, 64),
      nowSec + REFRESH_TTL_SEC,
      nowSec,
    )
    .run();

  return {
    access_token: accessToken,
    refresh_token: refreshToken,
    expires_in: ACCESS_TTL_SEC,
  };
}

async function requireOwnedDevice(env, userId, deviceId) {
  const dev = await env.NEMO_DB.prepare(
    `SELECT device_id, owner_user_id, name, mcp_device_id, ownership_version, claimed_at, last_seen_at, created_at
     FROM devices WHERE device_id = ?`,
  )
    .bind(deviceId)
    .first();
  if (!dev || dev.owner_user_id !== userId) {
    return null;
  }
  return dev;
}

// Serialize memory publication and unlink for one device, including across isolates.
async function exclusiveDeviceOperation(env, device, operation) {
  const ticket = crypto.randomUUID();
  const lock = await env.NEMO_DB.prepare(
    `INSERT INTO device_operations(device_id,ticket,expires_at)
     SELECT device_id,?,unixepoch()+90 FROM devices
     WHERE device_id=? AND owner_user_id=? AND ownership_version=?
     ON CONFLICT(device_id) DO UPDATE SET ticket=excluded.ticket,expires_at=excluded.expires_at
     WHERE device_operations.expires_at<unixepoch() RETURNING ticket`
  ).bind(ticket,device.device_id,device.owner_user_id,device.ownership_version).first();
  if (!lock) return jsonResp({ok:false,error:"Device busy or binding changed"},409);
  try {
    return await operation();
  } finally {
    await env.NEMO_DB.prepare("DELETE FROM device_operations WHERE device_id=? AND ticket=?")
      .bind(device.device_id,ticket).run();
  }
}

async function disableMemoryTool(env,device,deps) {
  if (!device.mcp_device_id) return true;
  if (!env.MCP_HUB_API_KEY) return false;
  const base = (env.MCP_HUB_BASE_URL || DEFAULT_MCP_HUB_BASE_URL).replace(/\/+$/, "");
  const hubId = encodeURIComponent(device.mcp_device_id);
  const toolId = memoryToolIdForDevice(device.device_id);
  try {
    const response = await (deps.fetchImpl || fetch)(`${base}/api/devices/${hubId}/tools/${toolId}`,{
      method:"POST",redirect:"manual",signal:AbortSignal.timeout(10000),
      headers:{"Content-Type":"application/json","X-API-Key":env.MCP_HUB_API_KEY},
      body:JSON.stringify({is_enabled:false})
    });
    return response.ok;
  } catch { return false; }
}

export async function releaseDeviceTransfer(env, deviceId) {
  await env.NEMO_DB.prepare("DELETE FROM released_devices WHERE device_id = ?")
    .bind(deviceId)
    .run();
}

export async function handleNemoApiRequest(request, env, deps = {}) {
  const url = new URL(request.url);
  const path = url.pathname;
  const isPairingCodeRoute = path === "/device/pairing-code";
  const isV1Route = path.startsWith("/api/v1/");

  if (!isPairingCodeRoute && !isV1Route) {
    return null;
  }

  if (isV1Route && request.method === "OPTIONS") {
    return new Response(null, { status: 204, headers: corsHeaders(request, env) });
  }

  const resp = await handleNemoApiRequestInner(request, env, deps, {
    url,
    path,
    isPairingCodeRoute,
  });
  return isV1Route ? withCors(resp, request, env) : resp;
}

async function handleNemoApiRequestInner(request, env, deps, { url, path, isPairingCodeRoute }) {
  if (!env.NEMO_DB || (!isPairingCodeRoute && !env.NEMO_JWT_SECRET)) {
    return jsonResp({ ok: false, error: "Nemo database or JWT secret not configured" }, 503);
  }

  const nowSec = Math.floor(Date.now() / 1000);

  // ---------------- Device-Authenticated Pairing Code ----------------
  if (isPairingCodeRoute && request.method === "POST") {
    const body = await readJsonBody(request);
    const deviceId = body?.device_id;
    if (typeof deps.isValidDeviceId === "function" ? !deps.isValidDeviceId(deviceId) : !deviceId) {
      return jsonResp({ ok: false, error: "Invalid device_id" }, 400);
    }
    if (typeof deps.verifyDeviceAuth !== "function" || !(await deps.verifyDeviceAuth(request, env, deviceId))) {
      return jsonResp({ ok: false, error: "Unauthorized device" }, 401);
    }
    const expiresAt = nowSec + PAIRING_CODE_TTL_SEC;
    let code;
    for (let n=0; n<5; n++) {
      code = generatePairingCode(6);
      try {
        await env.NEMO_DB.prepare(
          `INSERT INTO pairing_codes (code, device_id, expires_at, claimed_by_user_id, claimed_at, created_at)
           VALUES (?, ?, ?, NULL, NULL, ?)`
        ).bind(code, deviceId, expiresAt, nowSec).run();
        break;
      } catch (error) {
        if (!String(error).includes("UNIQUE constraint failed: pairing_codes.code")) throw error;
        if (n === 4) return jsonResp({ ok:false, error:"Try again" },503);
      }
    }

    deps.logEvent?.("info", "pairing_code_issued", { deviceId, expiresAt });
    return jsonResp({ ok: true, code, device_id: deviceId, expires_at: expiresAt });
  }

  // ---------------- Auth Routes ----------------
  if (path === "/api/v1/auth/providers" && request.method === "GET") {
    return jsonResp({
      ok: true,
      email_password: true,
      google: { enabled: isGoogleOAuthConfigured(env) },
    });
  }

  if (path === "/api/v1/auth/google/start" && request.method === "GET") {
    return handleGoogleAuthStart(request, env);
  }

  if (path === "/api/v1/auth/google/callback" && request.method === "GET") {
    return handleGoogleAuthCallback(request, env, deps);
  }

  if (path === "/api/v1/auth/google/exchange" && request.method === "POST") {
    return handleGoogleAuthExchange(request, env, issueSessionTokens);
  }

  if (path === "/api/v1/auth/google/id-token" && request.method === "POST") {
    return handleGoogleIdTokenLogin(request, env, issueSessionTokens, deps);
  }

  if (path === "/api/v1/auth/register" && request.method === "POST") {
    const body = await readJsonBody(request);
    if (!body) return jsonResp({ ok: false, error: "Invalid JSON" }, 400);

    const emailCheck = validateEmail(body.email);
    if (!emailCheck.ok) return jsonResp({ ok: false, error: emailCheck.error }, 400);

    const pwCheck = validatePassword(body.password);
    if (!pwCheck.ok) return jsonResp({ ok: false, error: pwCheck.error }, 400);

    const existing = await env.NEMO_DB.prepare("SELECT id FROM users WHERE email = ?")
      .bind(emailCheck.email)
      .first();
    if (existing) {
      return jsonResp({ ok: false, error: "Email is already registered" }, 409);
    }

    const userId = generateUuid();
    const displayName = String(body.display_name || emailCheck.email.split("@")[0]).trim().slice(0, 64);
    const pwHash = await hashPassword(body.password);

    await env.NEMO_DB.prepare(
      `INSERT INTO users (id, email, password_hash, display_name, created_at, updated_at)
       VALUES (?, ?, ?, ?, ?, ?)`,
    )
      .bind(userId, emailCheck.email, pwHash, displayName, nowSec, nowSec)
      .run();

    const user = { id: userId, email: emailCheck.email, display_name: displayName, created_at: nowSec };
    const tokens = await issueSessionTokens(env, user, body.device_label || "", nowSec);
    deps.logEvent?.("info", "nemo_user_registered", { userId });
    return jsonResp({ ok: true, user, ...tokens }, 201);
  }

  if (path === "/api/v1/auth/login" && request.method === "POST") {
    const body = await readJsonBody(request);
    if (!body) return jsonResp({ ok: false, error: "Invalid JSON" }, 400);

    const emailCheck = validateEmail(body.email);
    if (!emailCheck.ok || typeof body.password !== "string") {
      return jsonResp({ ok: false, error: "Invalid email or password" }, 401);
    }

    const row = await env.NEMO_DB.prepare(
      "SELECT id, email, password_hash, display_name, created_at FROM users WHERE email = ?",
    )
      .bind(emailCheck.email)
      .first();
    if (!row || !(await verifyPassword(body.password, row.password_hash))) {
      return jsonResp({ ok: false, error: "Invalid email or password" }, 401);
    }

    const user = {
      id: row.id,
      email: row.email,
      display_name: row.display_name,
      created_at: row.created_at,
    };
    const tokens = await issueSessionTokens(env, user, body.device_label || "", nowSec);
    return jsonResp({ ok: true, user, ...tokens });
  }

  if (path === "/api/v1/auth/refresh" && request.method === "POST") {
    const body = await readJsonBody(request);
    const refreshToken = String(body?.refresh_token || "").trim();
    if (!refreshToken) {
      return jsonResp({ ok: false, error: "refresh_token is required" }, 400);
    }

    const tokenHash = await hashOpaqueToken(refreshToken);
    const row = await env.NEMO_DB.prepare(
      `SELECT rt.id AS rt_id, rt.user_id, rt.device_label, rt.expires_at, rt.revoked_at,
              u.email, u.display_name
       FROM refresh_tokens rt
       JOIN users u ON u.id = rt.user_id
       WHERE rt.token_hash = ?`,
    )
      .bind(tokenHash)
      .first();

    if (!row || row.revoked_at !== null || row.expires_at <= nowSec) {
      return jsonResp({ ok: false, error: "Invalid or expired refresh token" }, 401);
    }

    await env.NEMO_DB.prepare("UPDATE refresh_tokens SET revoked_at = ? WHERE id = ?")
      .bind(nowSec, row.rt_id)
      .run();

    const tokens = await issueSessionTokens(
      env,
      { id: row.user_id, email: row.email },
      row.device_label || "",
      nowSec,
    );
    return jsonResp({ ok: true, ...tokens });
  }

  if (path === "/api/v1/auth/logout" && request.method === "POST") {
    const body = await readJsonBody(request);
    const refreshToken = String(body?.refresh_token || "").trim();
    if (refreshToken) {
      const tokenHash = await hashOpaqueToken(refreshToken);
      await env.NEMO_DB.prepare(
        "UPDATE refresh_tokens SET revoked_at = ? WHERE token_hash = ? AND revoked_at IS NULL",
      )
        .bind(nowSec, tokenHash)
        .run();
    }
    return jsonResp({ ok: true });
  }

  // ---------------- Protected User & Device Routes ----------------
  const auth = await authenticateUser(request, env);
  if (!auth.ok) {
    return jsonResp({ ok: false, error: auth.error }, auth.status);
  }

  if (path === "/api/v1/account/delete" && request.method === "POST") {
    const body = await readJsonBody(request);
    const db = env.NEMO_DB;
    const uid = auth.userId;
    const user = await db.prepare("SELECT email, password_hash FROM users WHERE id=?").bind(uid).first();
    const isGoogleOnly = user && isGooglePasswordSentinel(user.password_hash);
    const verified = isGoogleOnly
      ? body?.confirm === "DELETE" &&
        String(body?.email || "").trim().toLowerCase() === String(user.email || "").toLowerCase()
      : user &&
        body?.confirm === "DELETE" &&
        typeof body.password === "string" &&
        (await verifyPassword(body.password, user.password_hash));
    if (!verified) {
      return jsonResp({ ok: false, error: "Confirmation failed" }, 403);
    }
    const {results: devices} = await db.prepare(
      "SELECT device_id,owner_user_id,ownership_version,mcp_device_id FROM devices WHERE owner_user_id=? ORDER BY device_id"
    ).bind(uid).all();
    async function remove(index) {
      if (index < devices.length) {
        return exclusiveDeviceOperation(env,devices[index],()=>remove(index+1));
      }
      const disabled = await Promise.all(devices.map(d=>disableMemoryTool(env,d,deps)));
      if (disabled.includes(false)) return jsonResp({ok:false,error:"Hub unavailable"},503);
      const sql = query=>db.prepare(query).bind(uid);
      // Abort the entire D1 transaction if the device set changed while awaiting the Hub.
      await db.batch([
        db.prepare(`SELECT CASE WHEN (SELECT count(*) FROM devices WHERE owner_user_id=?)=?
          AND EXISTS(SELECT 1 FROM users WHERE id=?) THEN 1 ELSE json('changed') END`)
          .bind(uid,devices.length,uid),
        ...devices.map(d=>db.prepare(`SELECT CASE WHEN EXISTS(SELECT 1 FROM devices WHERE
          device_id=? AND owner_user_id=? AND ownership_version=?) THEN 1 ELSE json('changed') END`)
          .bind(d.device_id,uid,d.ownership_version)),
        sql("DELETE FROM pairing_codes WHERE claimed_by_user_id=?"),
        sql("DELETE FROM schedules WHERE user_id=?"),
        sql("DELETE FROM user_memories WHERE user_id=?"),
        sql("DELETE FROM refresh_tokens WHERE user_id=?"),
        sql("DELETE FROM claim_rate WHERE user_id=?"),
        sql("UPDATE devices SET owner_user_id=NULL,name='Nemo',claimed_at=NULL,mcp_device_id=NULL,mcp_endpoint_url=NULL WHERE owner_user_id=?"),
        // Preserve the physical reset barrier without keeping a former user's ID.
        sql("UPDATE released_devices SET prior_owner='reset-required' WHERE prior_owner=?"),
        sql("DELETE FROM users WHERE id=?")
      ]);
      await Promise.allSettled(devices.map(async (d) => {
        await clearDeviceVoiceTranscripts(db, d.device_id);
        await env.DESKBOT_DO?.getByName(d.device_id).disconnectClients();
      }));
      return jsonResp({ok:true});
    }
    return remove(0);
  }

  if (path === "/api/v1/auth/me" && request.method === "GET") {
    let user = null;
    try {
      user = await env.NEMO_DB.prepare(
        "SELECT id, email, display_name, avatar_url, auth_provider, created_at FROM users WHERE id = ?",
      )
        .bind(auth.userId)
        .first();
    } catch {
      user = await env.NEMO_DB.prepare(
        "SELECT id, email, display_name, created_at FROM users WHERE id = ?",
      )
        .bind(auth.userId)
        .first();
    }
    if (!user) return jsonResp({ ok: false, error: "User not found" }, 404);
    return jsonResp({ ok: true, user });
  }

  if (path === "/api/v1/devices" && request.method === "GET") {
    const result = await env.NEMO_DB.prepare(
      `SELECT device_id, name, mcp_device_id, ownership_version, claimed_at, last_seen_at, created_at
       FROM devices WHERE owner_user_id = ? ORDER BY claimed_at DESC, device_id ASC`,
    )
      .bind(auth.userId)
      .all();
    const rows = result?.results || [];
    const quickStartReady = isQuickStartEnabled(env) && await hasQuickStartTable(env.NEMO_DB);
    const enriched = await Promise.all(
      rows.map(async (dev) => {
        let online = false;
        let lastSeenAt = dev.last_seen_at ?? null;
        if (env.DESKBOT_DO) {
          try {
            const st = await env.DESKBOT_DO.getByName(dev.device_id).getStatus();
            online = Boolean(st?.online);
            if (st?.last_seen && Number.isFinite(Date.parse(st.last_seen))) {
              lastSeenAt = Math.floor(Date.parse(st.last_seen)/1000);
            } else if (typeof st?.lastSeen === "number") {
              lastSeenAt = st.lastSeen;
            }
          } catch {
            // Keep offline fallback when DO status lookup fails.
          }
        }
        const quickStart = quickStartReady && isQuickStartDevice(env, { ...dev, owner_user_id: auth.userId });
        return { ...dev, online, last_seen_at: lastSeenAt, ...(quickStart && { quick_start_enabled: true }) };
      }),
    );
    return jsonResp({ ok: true, devices: enriched });
  }

  if (path === "/api/v1/devices/claim" && request.method === "POST") {
    const body = await readJsonBody(request);
    const code = String(body?.code || "").trim().toUpperCase();
    if (!/^[A-Z0-9]{6}$/.test(code)) {
      return jsonResp({ ok: false, error: "Invalid pairing code format" }, 400);
    }

    const rate = await env.NEMO_DB.prepare(
      `INSERT INTO claim_rate VALUES (?, ?, 1)
       ON CONFLICT(user_id) DO UPDATE SET minute=excluded.minute,
       attempts=CASE WHEN minute=excluded.minute THEN attempts+1 ELSE 1 END RETURNING attempts`
    ).bind(auth.userId, Math.floor(nowSec/60)).first();
    if (rate.attempts > 10) return jsonResp({ ok:false, error:"Too many attempts" },429);

    const pairing = await env.NEMO_DB.prepare(
      "SELECT code, device_id, expires_at, claimed_at FROM pairing_codes WHERE code = ?",
    )
      .bind(code)
      .first();
    if (!pairing || pairing.claimed_at !== null || pairing.expires_at <= nowSec) {
      return jsonResp({ ok: false, error: "Pairing code is invalid or expired" }, 404);
    }

    const customName = String(body?.name || "").trim().slice(0, 48);
    const claimed = await env.NEMO_DB.prepare(
      `UPDATE pairing_codes SET claimed_by_user_id = ?, claimed_at = ?, requested_name = ?
       WHERE code = ? AND device_id = ? AND claimed_at IS NULL AND expires_at > unixepoch()
       AND EXISTS (SELECT 1 FROM device_credentials c WHERE c.device_id=pairing_codes.device_id
         AND c.state='active' AND (c.expires_at IS NULL OR c.expires_at>unixepoch()))
       AND NOT EXISTS (SELECT 1 FROM devices d WHERE d.device_id=pairing_codes.device_id
         AND d.owner_user_id IS NOT NULL AND d.owner_user_id<>?)
       AND NOT EXISTS (SELECT 1 FROM released_devices r WHERE r.device_id=pairing_codes.device_id
         AND r.prior_owner<>?) RETURNING device_id`
    ).bind(auth.userId, nowSec, customName || null, code, pairing.device_id, auth.userId, auth.userId).first();
    if (!claimed) {
      let codeKey = "cannot_claim";
      let errorMsg = "Không thể ghép nối thiết bị lúc này. Vui lòng tạo mã mới trên robot và thử lại.";
      try {
        const cred = await env.NEMO_DB.prepare(
          "SELECT state FROM device_credentials WHERE device_id = ? AND state = 'active' AND (expires_at IS NULL OR expires_at > unixepoch())",
        )
          .bind(pairing.device_id)
          .first();
        if (!cred) {
          codeKey = "credential_inactive";
          errorMsg = "Thiết bị chưa được kích hoạt khóa cloud. Vui lòng liên hệ quản trị viên.";
        } else {
          const curDev = await env.NEMO_DB.prepare(
            "SELECT owner_user_id FROM devices WHERE device_id = ?",
          )
            .bind(pairing.device_id)
            .first();
          if (curDev?.owner_user_id && curDev.owner_user_id !== auth.userId) {
            codeKey = "already_claimed";
            errorMsg = "Thiết bị đang liên kết với tài khoản khác. Chủ cũ cần hủy liên kết trước khi ghép nối.";
          } else {
            const rel = await env.NEMO_DB.prepare(
              "SELECT prior_owner FROM released_devices WHERE device_id = ?",
            )
              .bind(pairing.device_id)
              .first();
            if (rel?.prior_owner && rel.prior_owner !== auth.userId) {
              codeKey = "transfer_locked";
              errorMsg = "Thiết bị đang khóa chuyển nhượng từ chủ cũ. Chủ cũ cần chọn cho phép chuyển nhượng khi hủy liên kết hoặc nhờ quản trị viên mở khóa.";
            }
          }
        }
      } catch {
        // Keep generic 409 fallback when diagnostic query is unavailable.
      }
      return jsonResp({ ok: false, code: codeKey, error: errorMsg }, 409);
    }

    const device = await requireOwnedDevice(env, auth.userId, pairing.device_id);
    deps.logEvent?.("info", "device_claimed", { deviceId: pairing.device_id, userId: auth.userId });
    return jsonResp({ ok: true, device });
  }

  const otaMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})\/ota$/);
  if (otaMatch) {
    const owned = await requireOwnedDevice(env, auth.userId, otaMatch[1]);
    return owned ? handleOwnerOta(request,env,owned) : jsonResp({ok:false,error:"Device not found or forbidden"},403);
  }

  if (path === "/api/v1/voice/presets") {
    if (!await isOwnerAllowedForVoiceStudio(env, env.NEMO_DB, auth.userId)) {
      return voiceStudioUnavailableResp();
    }
    return handleStudioCatalog(request, env);
  }

  const studioMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})\/voice-config\/studio(\/preview)?$/);
  if (studioMatch) {
    const owned = await requireOwnedDevice(env, auth.userId, studioMatch[1]);
    if (!owned) return jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
    if (!isDeviceAllowedForVoiceStudio(env, owned)) {
      return voiceStudioUnavailableResp();
    }
    const pushRpc = env.DESKBOT_DO
      ? (cmd, params) => env.DESKBOT_DO.getByName(owned.device_id).pushDeviceRpc(cmd, params)
      : null;
    return studioMatch[2]
      ? handleOwnerStudioPreview(request, env, owned)
      : handleDeviceStudioConfig(request, env, owned, pushRpc, buildVoiceGatewayRpcParams);
  }

  if (path === "/api/v1/voice/preview") {
    return handleOwnerVoicePreview(request, env);
  }

  const audioCatalogMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})\/audio-catalog\/(manifest|stage)$/);
  if (audioCatalogMatch) {
    const [, deviceId, op] = audioCatalogMatch;
    const owned = await requireOwnedDevice(env, auth.userId, deviceId);
    if (!owned) return jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
    const cors = corsHeaders(request, env);
    return op === "manifest"
      ? handleAudioCatalogManifest(request, env, cors)
      : handleAudioCatalogStage(request, env, owned.device_id, cors);
  }

  const graphicsV2Match = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})(\/graphics-v2\/.+)$/);
  if (graphicsV2Match) {
    if (!isGraphicsV2ApiEnabled(env)) {
      return graphicsV2DisabledResp();
    }
    const [, deviceId, subPath] = graphicsV2Match;
    const owned = await requireOwnedDevice(env, auth.userId, deviceId);
    if (!owned) return jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
    const broadcast = env.DESKBOT_DO
      ? (ev) => env.DESKBOT_DO.getByName(owned.device_id).broadcastClientEvent(ev)
      : null;
    return handleOwnerGraphicsV2({ request, env, auth, device: owned, subPath, broadcast });
  }

  const quickStartMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})\/quick-start$/);
  if (quickStartMatch) {
    const id = quickStartMatch[1];
    if (!isQuickStartEnabled(env)) return quickStartUnavailable();
    const device = await requireOwnedDevice(env, auth.userId, id);
    if (!device || !isQuickStartDevice(env, device)) return quickStartUnavailable();
    if (!["GET", "PATCH"].includes(request.method)) {
      return jsonResp({ ok: false, error: "Method not allowed" }, 405);
    }
    const db = env.NEMO_DB;
    const hub = env.DESKBOT_DO?.getByName(device.device_id);
    let progress = await readQuickStart(db, device);
    if (!progress) return quickStartUnavailable();
    if (request.method === "PATCH") {
      const body = await readJsonBody(request);
      if (typeof body?.hidden !== "boolean" || body.ownership_version !== device.ownership_version) {
        return jsonResp({ ok: false, error: "Invalid preference or changed ownership" }, 400);
      }
      await setQuickStartHidden(db, device, body.hidden);
      progress = await readQuickStart(db, device);
      if (!progress) return quickStartUnavailable();
      try { await hub?.notifyQuickStartChanged(device.owner_user_id, device.ownership_version); } catch { /* Next read syncs. */ }
    } else if (!progress.steps.wifi && hub) {
      let connected = false;
      try { connected = await hub.quickStartDeskbotOnline(); } catch { /* Offline fallback. */ }
      if (connected) await recordQuickStartWifi(db, device);
      progress = await readQuickStart(db, device);
    }
    return progress ? jsonResp(progress) : quickStartUnavailable();
  }

  const voiceCfgMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})\/voice-config$/);
  if (voiceCfgMatch) {
    const owned = await requireOwnedDevice(env, auth.userId, voiceCfgMatch[1]);
    if (!owned) return jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
    const pushRpc = env.DESKBOT_DO
      ? (cmd, params) => env.DESKBOT_DO.getByName(owned.device_id).pushDeviceRpc(cmd, params)
      : null;
    return handleOwnerVoiceConfig(request, env, owned, pushRpc);
  }

  const voiceUsageMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})\/voice-usage$/);
  if (voiceUsageMatch) {
    const owned = await requireOwnedDevice(env, auth.userId, voiceUsageMatch[1]);
    return owned
      ? handleOwnerVoiceUsage(request, env, owned)
      : jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
  }

  const voiceTxMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})\/voice-transcripts$/);
  if (voiceTxMatch) {
    const owned = await requireOwnedDevice(env, auth.userId, voiceTxMatch[1]);
    if (!owned) return jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
    const broadcast = env.DESKBOT_DO
      ? (ev) => env.DESKBOT_DO.getByName(owned.device_id).broadcastClientEvent(ev)
      : null;
    return handleOwnerVoiceTranscripts(request, env, owned, broadcast);
  }

  const voiceChatMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})\/voice-chat$/);
  if (voiceChatMatch) {
    const owned = await requireOwnedDevice(env, auth.userId, voiceChatMatch[1]);
    if (!owned) return jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
    const broadcast = env.DESKBOT_DO
      ? (ev) => env.DESKBOT_DO.getByName(owned.device_id).broadcastClientEvent(ev)
      : null;
    const pushRpc = env.DESKBOT_DO
      ? (cmd, params) => env.DESKBOT_DO.getByName(owned.device_id).pushDeviceRpc(cmd, params)
      : null;
    return handleOwnerVoiceChat(request, env, owned, broadcast, pushRpc);
  }

  const devSubMatch = path.match(
    /^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})(\/(?:schedules|memories).*)$/,
  );
  if (devSubMatch) {
    const [, deviceId, subPath] = devSubMatch;
    const owned = await requireOwnedDevice(env, auth.userId, deviceId);
    if (!owned) {
      return jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
    }
    const run = () => handleNemoPhase2Request({ request, env, auth, device: owned, subPath, deps });
    return subPath.startsWith("/memories") && request.method !== "GET"
      ? exclusiveDeviceOperation(env,owned,run) : run();
  }

  const devMatch = path.match(/^\/api\/v1\/devices\/([a-z0-9][a-z0-9-]{2,22})(?:\/(status))?$/);
  if (devMatch) {
    const [, deviceId, subRoute] = devMatch;
    const owned = await requireOwnedDevice(env, auth.userId, deviceId);
    if (!owned) {
      return jsonResp({ ok: false, error: "Device not found or forbidden" }, 403);
    }

    if (subRoute === "status" && request.method === "GET") {
      if (!env.DESKBOT_DO) {
        return jsonResp({ ok: false, error: "DESKBOT_DO binding missing" }, 503);
      }
      const st = await env.DESKBOT_DO.getByName(deviceId).getStatus();
      return jsonResp({ ok: true, ...st });
    }

    if (!subRoute && request.method === "PATCH") {
      const body = await readJsonBody(request);
      if (!body) return jsonResp({ ok: false, error: "Invalid JSON" }, 400);
      const nextName = body.name !== undefined ? String(body.name).trim().slice(0, 48) || owned.name : owned.name;
      if (body.mcp_device_id !== undefined || body.mcp_endpoint_url !== undefined) {
        return jsonResp({ ok:false, error:"MCP linking requires operator verification" },403);
      }
      await env.NEMO_DB.prepare("UPDATE devices SET name = ? WHERE device_id = ? AND owner_user_id = ?")
        .bind(nextName, deviceId, auth.userId).run();

      const updated = await requireOwnedDevice(env, auth.userId, deviceId);
      return jsonResp({ ok: true, device: updated });
    }

    if (!subRoute && request.method === "DELETE") {
      const allowTransferParam = (url.searchParams.get("allow_transfer") || "").toLowerCase();
      const allowTransfer = allowTransferParam === "1" || allowTransferParam === "true";
      return exclusiveDeviceOperation(env,owned,async () => {
        if (!(await disableMemoryTool(env,owned,deps))) {
          return jsonResp({ok:false,error:"Cannot disable MCP memory tool. Device remains linked."},502);
        }
        await env.NEMO_DB.prepare(
          "UPDATE devices SET owner_user_id = NULL, claimed_at = NULL, mcp_device_id=NULL, mcp_endpoint_url=NULL WHERE device_id = ? AND owner_user_id = ? AND ownership_version=?"
        ).bind(deviceId,auth.userId,owned.ownership_version).run();
        if (allowTransfer) {
          await releaseDeviceTransfer(env, deviceId);
        }
        await clearDeviceVoiceTranscripts(env.NEMO_DB, deviceId);
        await env.DESKBOT_DO?.getByName(deviceId).disconnectClients();
        return jsonResp({ok:true, transfer_released: allowTransfer});
      });
    }
  }

  return jsonResp({ ok: false, error: "Not found" }, 404);
}
