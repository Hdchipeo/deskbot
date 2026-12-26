// Shared Cloudflare R2 Audio Catalog + zero-copy sd_pull staging for Deskbot Nemo.
// Objects live under catalog/audio/v1/ and are never deleted on sd_pull_ack.

export const AUDIO_CATALOG_PREFIX = "catalog/audio/v1/";
export const AUDIO_CATALOG_MANIFEST_KEY = "catalog/audio/v1/manifest.json";

const CATALOG_CACHE_TTL_MS = 30 * 1000;
const CATALOG_CACHE = new WeakMap();
const VALID_SHA256_RE = /^[a-f0-9]{64}$/;
const SAFE_DST_PATH_RE = /^sounds\/[a-zA-Z0-9._\-/]+\.(?:ogg|tar)$/;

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

export function isProtectedR2Key(key) {
  return typeof key === "string" && key.startsWith("catalog/");
}

function isValidCatalogEntry(entry) {
  if (!entry || typeof entry !== "object") return false;
  if (typeof entry.dst_path !== "string" || !SAFE_DST_PATH_RE.test(entry.dst_path) || entry.dst_path.includes("..")) {
    return false;
  }
  if (
    typeof entry.r2_key !== "string" ||
    !entry.r2_key.startsWith(AUDIO_CATALOG_PREFIX) ||
    entry.r2_key.includes("..")
  ) {
    return false;
  }
  if (typeof entry.sha256 !== "string" || !VALID_SHA256_RE.test(entry.sha256)) {
    return false;
  }
  if (typeof entry.size !== "number" || !Number.isInteger(entry.size) || entry.size <= 0 || entry.size > 16 * 1024 * 1024) {
    return false;
  }
  return true;
}

export async function loadAudioCatalogManifest(env) {
  if (!env?.SD_STAGING) {
    return { error: "R2 storage unavailable", status: 503 };
  }
  const now = Date.now();
  const cached = CATALOG_CACHE.get(env.SD_STAGING);
  if (cached && now - cached.fetchedAt < CATALOG_CACHE_TTL_MS) {
    return { manifest: cached.manifest, index: cached.index };
  }

  const obj = await env.SD_STAGING.get(AUDIO_CATALOG_MANIFEST_KEY);
  if (!obj) {
    return { error: "Audio catalog manifest not published yet", status: 404 };
  }

  let parsed = null;
  try {
    parsed = JSON.parse(await obj.text());
  } catch {
    return { error: "Audio catalog manifest is corrupted", status: 500 };
  }
  if (!parsed || typeof parsed !== "object" || !parsed.groups || typeof parsed.groups !== "object") {
    return { error: "Invalid audio catalog manifest format", status: 500 };
  }

  const index = new Map();
  for (const entries of Object.values(parsed.groups)) {
    if (!Array.isArray(entries)) continue;
    for (const entry of entries) {
      if (isValidCatalogEntry(entry) && !index.has(entry.dst_path)) {
        index.set(entry.dst_path, entry);
      }
    }
  }
  if (parsed.bundles && typeof parsed.bundles === "object") {
    for (const entry of Object.values(parsed.bundles)) {
      if (isValidCatalogEntry(entry) && !index.has(entry.dst_path)) {
        index.set(entry.dst_path, entry);
      }
    }
  }

  CATALOG_CACHE.set(env.SD_STAGING, { fetchedAt: now, manifest: parsed, index });
  return { manifest: parsed, index };
}

export async function handleAudioCatalogManifest(request, env, extraHeaders = {}) {
  if (request.method !== "GET") {
    return jsonResp({ ok: false, error: "Method not allowed" }, 405, extraHeaders);
  }
  const loaded = await loadAudioCatalogManifest(env);
  if (loaded.error) {
    return jsonResp({ ok: false, error: loaded.error }, loaded.status, extraHeaders);
  }
  return jsonResp({ ok: true, ...loaded.manifest }, 200, extraHeaders);
}

export async function handleAudioCatalogStage(request, env, deviceId, extraHeaders = {}) {
  if (request.method !== "POST") {
    return jsonResp({ ok: false, error: "Method not allowed" }, 405, extraHeaders);
  }
  if (!env?.SD_STAGING || !env?.DESKBOT_DO) {
    return jsonResp({ ok: false, error: "Staging service unavailable" }, 503, extraHeaders);
  }

  let body = null;
  try {
    body = await request.json();
  } catch {
    return jsonResp({ ok: false, error: "Invalid JSON body" }, 400, extraHeaders);
  }
  const dstPath = typeof body?.dst_path === "string" ? body.dst_path.trim() : "";
  if (!dstPath || !SAFE_DST_PATH_RE.test(dstPath) || dstPath.includes("..")) {
    return jsonResp({ ok: false, error: "Invalid dst_path" }, 400, extraHeaders);
  }

  const loaded = await loadAudioCatalogManifest(env);
  if (loaded.error) {
    return jsonResp({ ok: false, error: loaded.error }, loaded.status, extraHeaders);
  }
  const entry = loaded.index.get(dstPath);
  if (!entry) {
    return jsonResp({ ok: false, error: "Audio file not found in catalog" }, 404, extraHeaders);
  }

  const fileId = crypto.randomUUID().replace(/-/g, "").slice(0, 16);
  const stub = env.DESKBOT_DO.getByName(deviceId);
  const res = await stub.registerR2StagedFile(
    fileId,
    entry.dst_path,
    entry.sha256,
    entry.size,
    deviceId,
    entry.r2_key,
  );
  return jsonResp({ ok: true, ...res, storage: "r2_catalog" }, 200, extraHeaders);
}
