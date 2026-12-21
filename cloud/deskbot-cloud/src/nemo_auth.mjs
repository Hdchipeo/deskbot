// Multi-user password hashing (PBKDF2-SHA256) and HS256 JWT helpers for App Nemo.
// Compatible with both Cloudflare Workers and Node.js Web Crypto API.

const PBKDF2_ITERATIONS = 100000;
const SALT_BYTES = 16;
const HASH_BYTES = 32;
const EMAIL_RE = /^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/;

function bytesToHex(bytes) {
  return Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
}

function hexToBytes(hex) {
  if (typeof hex !== "string" || hex.length === 0 || hex.length % 2 !== 0 || !/^[0-9a-f]+$/i.test(hex)) {
    return null;
  }
  const out = new Uint8Array(hex.length / 2);
  for (let i = 0; i < out.length; i++) {
    out[i] = parseInt(hex.slice(i * 2, i * 2 + 2), 16);
  }
  return out;
}

function bytesToBase64Url(bytes) {
  let bin = "";
  for (let i = 0; i < bytes.length; i++) {
    bin += String.fromCharCode(bytes[i]);
  }
  return btoa(bin).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "");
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

export function validateEmail(email) {
  if (typeof email !== "string") return { ok: false, email: "", error: "Email is required" };
  const clean = email.trim().toLowerCase();
  if (!clean || clean.length > 160 || !EMAIL_RE.test(clean)) {
    return { ok: false, email: "", error: "Invalid email address" };
  }
  return { ok: true, email: clean };
}

export function validatePassword(password) {
  if (typeof password !== "string" || password.length < 8) {
    return { ok: false, error: "Password must be at least 8 characters" };
  }
  if (password.length > 128) {
    return { ok: false, error: "Password must be at most 128 characters" };
  }
  return { ok: true };
}

async function derivePbkdf2Bits(password, saltBytes, iterations) {
  const enc = new TextEncoder();
  const baseKey = await crypto.subtle.importKey(
    "raw",
    enc.encode(password),
    { name: "PBKDF2" },
    false,
    ["deriveBits"],
  );
  const bits = await crypto.subtle.deriveBits(
    { name: "PBKDF2", salt: saltBytes, iterations, hash: "SHA-256" },
    baseKey,
    HASH_BYTES * 8,
  );
  return new Uint8Array(bits);
}

export async function hashPassword(password) {
  const check = validatePassword(password);
  if (!check.ok) {
    throw new Error(check.error);
  }
  const salt = crypto.getRandomValues(new Uint8Array(SALT_BYTES));
  const derived = await derivePbkdf2Bits(password, salt, PBKDF2_ITERATIONS);
  return `pbkdf2_sha256$${PBKDF2_ITERATIONS}$${bytesToHex(salt)}$${bytesToHex(derived)}`;
}

function constantTimeBytesEqual(a, b) {
  if (!(a instanceof Uint8Array) || !(b instanceof Uint8Array) || a.length !== b.length) {
    return false;
  }
  if (typeof crypto?.subtle?.timingSafeEqual === "function") {
    return crypto.subtle.timingSafeEqual(a, b);
  }
  let diff = 0;
  for (let i = 0; i < a.length; i++) {
    diff |= a[i] ^ b[i];
  }
  return diff === 0;
}

export async function verifyPassword(password, storedHash) {
  if (typeof password !== "string" || typeof storedHash !== "string") return false;
  const parts = storedHash.split("$");
  if (parts.length !== 4 || parts[0] !== "pbkdf2_sha256") return false;
  const iterations = Number(parts[1]);
  if (!Number.isInteger(iterations) || iterations < 10000 || iterations > 1000000) return false;
  const salt = hexToBytes(parts[2]);
  const expected = hexToBytes(parts[3]);
  if (!salt || !expected || expected.length !== HASH_BYTES) return false;

  const actual = await derivePbkdf2Bits(password, salt, iterations);
  return constantTimeBytesEqual(actual, expected);
}

async function importHmacKey(secret, usages) {
  if (typeof secret !== "string" || secret.length < 16) {
    throw new Error("JWT secret must be at least 16 characters");
  }
  return crypto.subtle.importKey(
    "raw",
    new TextEncoder().encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    usages,
  );
}

export async function signAccessJwt(secret, claims, ttlSec = 900, nowSec = Math.floor(Date.now() / 1000)) {
  const headerBytes = new TextEncoder().encode(JSON.stringify({ alg: "HS256", typ: "JWT" }));
  const body = {
    ...claims,
    iat: nowSec,
    exp: nowSec + ttlSec,
  };
  const payloadBytes = new TextEncoder().encode(JSON.stringify(body));
  const signingInput = `${bytesToBase64Url(headerBytes)}.${bytesToBase64Url(payloadBytes)}`;
  const key = await importHmacKey(secret, ["sign"]);
  const sig = await crypto.subtle.sign("HMAC", key, new TextEncoder().encode(signingInput));
  return `${signingInput}.${bytesToBase64Url(new Uint8Array(sig))}`;
}

export async function verifyAccessJwt(secret, token, nowSec = Math.floor(Date.now() / 1000)) {
  if (typeof secret !== "string" || secret.length < 16 || typeof token !== "string") return null;
  const parts = token.trim().split(".");
  if (parts.length !== 3) return null;

  const headerBytes = base64UrlToBytes(parts[0]);
  const payloadBytes = base64UrlToBytes(parts[1]);
  const sigBytes = base64UrlToBytes(parts[2]);
  if (!headerBytes || !payloadBytes || !sigBytes) return null;

  let header = null;
  let payload = null;
  try {
    const dec = new TextDecoder();
    header = JSON.parse(dec.decode(headerBytes));
    payload = JSON.parse(dec.decode(payloadBytes));
  } catch {
    return null;
  }

  if (!header || header.alg !== "HS256") return null;
  if (!payload || typeof payload.exp !== "number" || nowSec >= payload.exp) return null;

  const key = await importHmacKey(secret, ["verify"]);
  const valid = await crypto.subtle.verify(
    "HMAC",
    key,
    sigBytes,
    new TextEncoder().encode(`${parts[0]}.${parts[1]}`),
  );
  return valid ? payload : null;
}

export function generateRefreshToken() {
  const bytes = crypto.getRandomValues(new Uint8Array(32));
  return `nemo_rt_${bytesToHex(bytes)}`;
}

export async function hashOpaqueToken(token) {
  if (typeof token !== "string" || !token) {
    throw new Error("Token is required");
  }
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(token));
  return bytesToHex(new Uint8Array(digest));
}
