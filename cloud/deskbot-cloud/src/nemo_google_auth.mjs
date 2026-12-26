// Google OAuth 2.0 (Authorization Code + ID Token verification) for Deskbot Nemo Web & App.
// Zero extra dependencies — uses Cloudflare Workers / Node.js Web Crypto API.

import {
  validateEmail,
  signAccessJwt,
  verifyAccessJwt,
  hashOpaqueToken,
} from "./nemo_auth.mjs";

const GOOGLE_AUTH_URL = "https://accounts.google.com/o/oauth2/v2/auth";
const GOOGLE_TOKEN_URL = "https://oauth2.googleapis.com/token";
const GOOGLE_JWKS_URL = "https://www.googleapis.com/oauth2/v3/certs";
const GOOGLE_ISSUERS = new Set(["https://accounts.google.com", "accounts.google.com"]);
const STATE_COOKIE_NAME = "nemo_oauth_state";
const STATE_TTL_SEC = 600;
const EXCHANGE_CODE_TTL_SEC = 120;
const JWKS_TTL_MS = 5 * 60 * 1000;
const GOOGLE_PASSWORD_SENTINEL = "!oauth:google";

const jwksCache = new Map();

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

function bytesToHex(bytes) {
  return Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
}

function base64UrlToBytes(b64url) {
  if (typeof b64url !== "string" || !b64url) return null;
  const pad = "=".repeat((4 - (b64url.length % 4)) % 4);
  const b64 = (b64url + pad).replace(/-/g, "+").replace(/_/g, "/");
  try {
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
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

async function timingSafeEqualStr(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || !a || !b) return false;
  const enc = new TextEncoder();
  const [ha, hb] = await Promise.all([
    crypto.subtle.digest("SHA-256", enc.encode(a)),
    crypto.subtle.digest("SHA-256", enc.encode(b)),
  ]);
  const ba = new Uint8Array(ha);
  const bb = new Uint8Array(hb);
  if (typeof crypto?.subtle?.timingSafeEqual === "function") {
    return crypto.subtle.timingSafeEqual(ba, bb);
  }
  let diff = 0;
  for (let i = 0; i < ba.length; i++) diff |= ba[i] ^ bb[i];
  return diff === 0;
}

function appendQuery(basePath, key, value) {
  const sep = basePath.includes("?") ? "&" : "?";
  return `${basePath}${sep}${encodeURIComponent(key)}=${encodeURIComponent(value)}`;
}

function stateCookieHeader(value, maxAge, isHttps) {
  const parts = [
    `${STATE_COOKIE_NAME}=${encodeURIComponent(value)}`,
    "Path=/api/v1/auth/google",
    "HttpOnly",
    "SameSite=Lax",
    `Max-Age=${maxAge}`,
  ];
  if (isHttps) parts.push("Secure");
  return parts.join("; ");
}

function redirectWithHeaders(location, headers = {}) {
  return new Response(null, {
    status: 302,
    headers: {
      Location: location,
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

export function isGooglePasswordSentinel(hash) {
  return hash === GOOGLE_PASSWORD_SENTINEL;
}

export function isGoogleOAuthConfigured(env) {
  return Boolean(
    env &&
      typeof env.GOOGLE_CLIENT_ID === "string" &&
      env.GOOGLE_CLIENT_ID.trim() &&
      typeof env.GOOGLE_CLIENT_SECRET === "string" &&
      env.GOOGLE_CLIENT_SECRET.trim(),
  );
}

export function sanitizeReturnTo(raw) {
  if (typeof raw !== "string") return "/app/";
  const trimmed = raw.trim();
  if (!trimmed || !trimmed.startsWith("/app") || trimmed.startsWith("//")) return "/app/";
  if (trimmed.includes("://") || trimmed.includes("\\") || /[\r\n\0]/.test(trimmed)) {
    return "/app/";
  }
  return trimmed === "/app" ? "/app/" : trimmed;
}

async function getGoogleJwks(fetchImpl, forceRefresh = false) {
  const cacheKey = GOOGLE_JWKS_URL;
  const now = Date.now();
  const cached = jwksCache.get(cacheKey);
  if (!forceRefresh && cached && now - cached.fetchedAt < JWKS_TTL_MS) {
    return cached.keysByKid;
  }
  const resp = await fetchImpl(GOOGLE_JWKS_URL, {
    headers: { Accept: "application/json" },
    signal: AbortSignal.timeout(8000),
  });
  if (!resp.ok) {
    throw new Error(`Google JWKS HTTP ${resp.status}`);
  }
  const data = await resp.json();
  const keysByKid = new Map();
  for (const jwk of data?.keys || []) {
    if (!jwk?.kid || jwk.kty !== "RSA") continue;
    try {
      const key = await crypto.subtle.importKey(
        "jwk",
        jwk,
        { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" },
        false,
        ["verify"],
      );
      keysByKid.set(jwk.kid, key);
    } catch {
      // Skip unsupported JWK entries.
    }
  }
  if (!forceRefresh) {
    jwksCache.set(cacheKey, { fetchedAt: now, keysByKid });
  } else {
    jwksCache.set(cacheKey, { fetchedAt: now, keysByKid });
  }
  return keysByKid;
}

export function clearGoogleJwksCache() {
  jwksCache.clear();
}

export async function verifyGoogleIdToken(idToken, clientId, deps = {}) {
  if (typeof idToken !== "string" || !clientId) {
    return { ok: false, error: "Missing id_token or client_id" };
  }
  const parts = idToken.trim().split(".");
  if (parts.length !== 3) {
    return { ok: false, error: "Malformed id_token" };
  }

  let header = null;
  let payload = null;
  try {
    const dec = new TextDecoder();
    const hb = base64UrlToBytes(parts[0]);
    const pb = base64UrlToBytes(parts[1]);
    if (!hb || !pb) return { ok: false, error: "Invalid token encoding" };
    header = JSON.parse(dec.decode(hb));
    payload = JSON.parse(dec.decode(pb));
  } catch {
    return { ok: false, error: "Invalid token JSON" };
  }

  if (!header || header.alg !== "RS256" || typeof header.kid !== "string" || !header.kid) {
    return { ok: false, error: "Unsupported token algorithm" };
  }
  const nowSec = typeof deps.nowSec === "number" ? deps.nowSec : Math.floor(Date.now() / 1000);
  if (!payload || typeof payload.exp !== "number" || nowSec >= payload.exp) {
    return { ok: false, error: "Google token expired" };
  }
  if (typeof payload.nbf === "number" && nowSec + 60 < payload.nbf) {
    return { ok: false, error: "Google token not yet valid" };
  }
  if (!GOOGLE_ISSUERS.has(payload.iss)) {
    return { ok: false, error: "Invalid Google token issuer" };
  }
  const audOk = payload.aud === clientId || (Array.isArray(payload.aud) && payload.aud.includes(clientId));
  if (!audOk) {
    return { ok: false, error: "Invalid Google token audience" };
  }
  if (payload.email_verified !== true) {
    return { ok: false, error: "Google email is not verified" };
  }
  const emailCheck = validateEmail(payload.email);
  if (!emailCheck.ok) {
    return { ok: false, error: "Invalid email in Google token" };
  }
  if (typeof payload.sub !== "string" || !payload.sub.trim() || payload.sub.length > 128) {
    return { ok: false, error: "Invalid Google subject" };
  }

  const sig = base64UrlToBytes(parts[2]);
  if (!sig) return { ok: false, error: "Invalid token signature" };

  try {
    let keys = null;
    if (deps.jwksKeys instanceof Map) {
      keys = deps.jwksKeys;
    } else {
      const fetchImpl = deps.fetchImpl || fetch;
      keys = await getGoogleJwks(fetchImpl, false);
      if (!keys.has(header.kid)) {
        keys = await getGoogleJwks(fetchImpl, true);
      }
    }
    const key = keys.get(header.kid);
    if (!key) {
      return { ok: false, error: "Unknown Google signing key" };
    }
    const valid = await crypto.subtle.verify(
      "RSASSA-PKCS1-v1_5",
      key,
      sig,
      new TextEncoder().encode(`${parts[0]}.${parts[1]}`),
    );
    if (!valid) {
      return { ok: false, error: "Invalid Google token signature" };
    }
  } catch {
    return { ok: false, error: "Failed to verify Google signing key" };
  }

  const rawPicture = typeof payload.picture === "string" ? payload.picture.trim() : "";
  const picture = rawPicture.startsWith("https://") ? rawPicture.slice(0, 320) : "";
  const name = typeof payload.name === "string" ? payload.name.trim().slice(0, 64) : "";

  return {
    ok: true,
    sub: payload.sub.trim(),
    email: emailCheck.email,
    name: name || emailCheck.email.split("@")[0],
    picture,
  };
}

export async function findOrCreateGoogleUser(env, profile, nowSec = Math.floor(Date.now() / 1000)) {
  const db = env.NEMO_DB;
  let existing = await db
    .prepare(
      "SELECT id, email, display_name, avatar_url, auth_provider, created_at FROM users WHERE google_sub = ?",
    )
    .bind(profile.sub)
    .first();

  if (existing) {
    if (profile.picture && existing.avatar_url !== profile.picture) {
      await db
        .prepare("UPDATE users SET avatar_url = ?, updated_at = ? WHERE id = ?")
        .bind(profile.picture, nowSec, existing.id)
        .run();
      existing = { ...existing, avatar_url: profile.picture };
    }
    return existing;
  }

  const byEmail = await db
    .prepare(
      "SELECT id, email, display_name, avatar_url, auth_provider, created_at FROM users WHERE email = ?",
    )
    .bind(profile.email)
    .first();

  if (byEmail) {
    const nextName = byEmail.display_name && byEmail.display_name.trim() ? byEmail.display_name : profile.name;
    const nextAvatar = profile.picture || byEmail.avatar_url || "";
    await db
      .prepare(
        "UPDATE users SET google_sub = ?, display_name = ?, avatar_url = ?, updated_at = ? WHERE id = ?",
      )
      .bind(profile.sub, nextName, nextAvatar, nowSec, byEmail.id)
      .run();
    return {
      ...byEmail,
      display_name: nextName,
      avatar_url: nextAvatar,
    };
  }

  const userId = crypto.randomUUID();
  await db
    .prepare(
      `INSERT INTO users (id, email, password_hash, display_name, google_sub, avatar_url, auth_provider, created_at, updated_at)
       VALUES (?, ?, ?, ?, ?, ?, 'google', ?, ?)`,
    )
    .bind(
      userId,
      profile.email,
      GOOGLE_PASSWORD_SENTINEL,
      profile.name,
      profile.sub,
      profile.picture || "",
      nowSec,
      nowSec,
    )
    .run();

  return {
    id: userId,
    email: profile.email,
    display_name: profile.name,
    avatar_url: profile.picture || "",
    auth_provider: "google",
    created_at: nowSec,
  };
}

export async function createOAuthExchangeCode(
  env,
  userId,
  deviceLabel = "web",
  nowSec = Math.floor(Date.now() / 1000),
) {
  const rawCode = `nemo_oc_${bytesToHex(crypto.getRandomValues(new Uint8Array(32)))}`;
  const codeHash = await hashOpaqueToken(rawCode);
  await env.NEMO_DB.prepare(
    `INSERT INTO oauth_exchange_codes (code_hash, user_id, device_label, expires_at, used_at, created_at)
     VALUES (?, ?, ?, ?, NULL, ?)`,
  )
    .bind(codeHash, userId, String(deviceLabel || "web").slice(0, 64), nowSec + EXCHANGE_CODE_TTL_SEC, nowSec)
    .run();
  return rawCode;
}

export async function consumeOAuthExchangeCode(env, rawCode, nowSec = Math.floor(Date.now() / 1000)) {
  if (typeof rawCode !== "string" || !rawCode.startsWith("nemo_oc_") || rawCode.length < 40) {
    return null;
  }
  const codeHash = await hashOpaqueToken(rawCode.trim());
  const row = await env.NEMO_DB.prepare(
    `UPDATE oauth_exchange_codes
     SET used_at = ?
     WHERE code_hash = ? AND used_at IS NULL AND expires_at > ?
     RETURNING user_id, device_label`,
  )
    .bind(nowSec, codeHash, nowSec)
    .first();
  return row || null;
}

export async function handleGoogleAuthStart(request, env) {
  const url = new URL(request.url);
  const returnTo = sanitizeReturnTo(url.searchParams.get("return_to"));
  if (!isGoogleOAuthConfigured(env)) {
    const accept = request.headers.get("Accept") || "";
    if (accept.includes("text/html")) {
      return redirectWithHeaders(appendQuery(returnTo, "oauth_error", "google_not_configured"));
    }
    return jsonResp({ ok: false, error: "Google Sign-In is not configured" }, 503);
  }

  const nonce = bytesToHex(crypto.getRandomValues(new Uint8Array(16)));
  const stateJwt = await signAccessJwt(
    env.NEMO_JWT_SECRET,
    { typ: "google_oauth_state", nonce, return_to: returnTo },
    STATE_TTL_SEC,
  );
  const redirectUri = `${url.origin}/api/v1/auth/google/callback`;
  const googleUrl = new URL(GOOGLE_AUTH_URL);
  googleUrl.searchParams.set("client_id", env.GOOGLE_CLIENT_ID.trim());
  googleUrl.searchParams.set("redirect_uri", redirectUri);
  googleUrl.searchParams.set("response_type", "code");
  googleUrl.searchParams.set("scope", "openid email profile");
  googleUrl.searchParams.set("prompt", "select_account");
  googleUrl.searchParams.set("state", stateJwt);

  return redirectWithHeaders(googleUrl.toString(), {
    "Set-Cookie": stateCookieHeader(nonce, STATE_TTL_SEC, url.protocol === "https:"),
  });
}

export async function handleGoogleAuthCallback(request, env, deps = {}) {
  const url = new URL(request.url);
  const clearCookie = stateCookieHeader("", 0, url.protocol === "https:");
  const stateJwt = url.searchParams.get("state") || "";
  const stateClaims = await verifyAccessJwt(env.NEMO_JWT_SECRET, stateJwt);
  const returnTo =
    stateClaims && stateClaims.typ === "google_oauth_state"
      ? sanitizeReturnTo(stateClaims.return_to)
      : "/app/";

  const failRedirect = (reason) =>
    redirectWithHeaders(appendQuery(returnTo, "oauth_error", reason), {
      "Set-Cookie": clearCookie,
    });

  if (!isGoogleOAuthConfigured(env)) {
    return failRedirect("google_not_configured");
  }
  if (url.searchParams.get("error")) {
    return failRedirect("cancelled");
  }

  const cookieNonce = getCookie(request, STATE_COOKIE_NAME);
  if (
    !stateClaims ||
    stateClaims.typ !== "google_oauth_state" ||
    typeof stateClaims.nonce !== "string" ||
    !(await timingSafeEqualStr(cookieNonce, stateClaims.nonce))
  ) {
    return failRedirect("invalid_state");
  }

  const authCode = url.searchParams.get("code") || "";
  if (!authCode) {
    return failRedirect("missing_code");
  }

  const fetchImpl = deps.fetchImpl || fetch;
  let tokenJson = null;
  try {
    const tokenResp = await fetchImpl(GOOGLE_TOKEN_URL, {
      method: "POST",
      headers: { "Content-Type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        code: authCode,
        client_id: env.GOOGLE_CLIENT_ID.trim(),
        client_secret: env.GOOGLE_CLIENT_SECRET.trim(),
        redirect_uri: `${url.origin}/api/v1/auth/google/callback`,
        grant_type: "authorization_code",
      }).toString(),
      signal: AbortSignal.timeout(10000),
    });
    if (!tokenResp.ok) {
      deps.logEvent?.("warn", "google_oauth_token_exchange_failed", { status: tokenResp.status });
      return failRedirect("token_exchange_failed");
    }
    tokenJson = await tokenResp.json();
  } catch (err) {
    deps.logEvent?.("warn", "google_oauth_token_exchange_error", { error: String(err?.message || err) });
    return failRedirect("token_exchange_failed");
  }

  const profile = await verifyGoogleIdToken(tokenJson?.id_token, env.GOOGLE_CLIENT_ID.trim(), deps);
  if (!profile.ok) {
    deps.logEvent?.("warn", "google_id_token_rejected", { error: profile.error });
    return failRedirect("invalid_google_token");
  }

  const nowSec = typeof deps.nowSec === "number" ? deps.nowSec : Math.floor(Date.now() / 1000);
  const user = await findOrCreateGoogleUser(env, profile, nowSec);
  const exchangeCode = await createOAuthExchangeCode(env, user.id, "web", nowSec);
  deps.logEvent?.("info", "nemo_google_oauth_success", { userId: user.id });

  return redirectWithHeaders(appendQuery(returnTo, "oauth_code", exchangeCode), {
    "Set-Cookie": clearCookie,
  });
}

export async function handleGoogleAuthExchange(request, env, issueSessionTokens) {
  const body = await readJsonBody(request);
  const rawCode = String(body?.code || "").trim();
  const nowSec = Math.floor(Date.now() / 1000);
  const consumed = await consumeOAuthExchangeCode(env, rawCode, nowSec);
  if (!consumed) {
    return jsonResp({ ok: false, error: "Invalid or expired Google sign-in code" }, 401);
  }
  const user = await env.NEMO_DB.prepare(
    "SELECT id, email, display_name, avatar_url, auth_provider, created_at FROM users WHERE id = ?",
  )
    .bind(consumed.user_id)
    .first();
  if (!user) {
    return jsonResp({ ok: false, error: "User not found" }, 404);
  }
  const tokens = await issueSessionTokens(
    env,
    user,
    body?.device_label || consumed.device_label || "web",
    nowSec,
  );
  return jsonResp({ ok: true, user, ...tokens });
}

export async function handleGoogleIdTokenLogin(request, env, issueSessionTokens, deps = {}) {
  if (!isGoogleOAuthConfigured(env)) {
    return jsonResp({ ok: false, error: "Google Sign-In is not configured" }, 503);
  }
  const body = await readJsonBody(request);
  if (!body || typeof body.id_token !== "string") {
    return jsonResp({ ok: false, error: "id_token is required" }, 400);
  }
  const profile = await verifyGoogleIdToken(body.id_token, env.GOOGLE_CLIENT_ID.trim(), deps);
  if (!profile.ok) {
    return jsonResp({ ok: false, error: profile.error }, 401);
  }
  const nowSec = typeof deps.nowSec === "number" ? deps.nowSec : Math.floor(Date.now() / 1000);
  const user = await findOrCreateGoogleUser(env, profile, nowSec);
  const tokens = await issueSessionTokens(env, user, body.device_label || "mobile", nowSec);
  return jsonResp({ ok: true, user, ...tokens });
}
