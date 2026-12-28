import { cachedStudioPair, importStudioPair, readVerifiedPreview, studioPreviewBucket } from "./voice_studio_cache.mjs";
import {
  studioJson, studioError, findOwnedDesired, objectBody, digestFields, digestHex, ZEPHYR_PROFILE,
} from "./voice_studio.mjs";

const ROOT = "voice-studio/v1";
const MAX_WAV_BYTES = 512 * 1024;
const WS_CHUNK_BYTES = 8 * 1024;
const PRESET_ID = /^[a-z][a-z0-9_-]{1,39}$/;
const validVersion = (value) => Number.isSafeInteger(value) && value > 0;
const PRIVATE_WAV = { "Content-Type": "audio/wav", "Cache-Control": "private, no-store" };

async function boundedWav(request) {
  const reader = request.body?.getReader();
  if (!reader) return null;
  const parts = [];
  let size = 0;
  try {
    while (true) {
      const { done, value } = await reader.read();
      if (done) break;
      size += value.length;
      if (size > MAX_WAV_BYTES) {
        await reader.cancel();
        return null;
      }
      parts.push(value);
    }
  } finally {
    reader.releaseLock();
  }
  const bytes = new Uint8Array(size);
  let offset = 0;
  for (const part of parts) {
    bytes.set(part, offset);
    offset += part.length;
  }
  return isStudioWav(bytes) ? bytes : null;
}

export function isStudioWav(bytes) {
  if (bytes.length < 46 || bytes.length > MAX_WAV_BYTES) return false;
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (view.getUint32(0) !== 0x52494646 || view.getUint32(4, true) + 8 !== bytes.length ||
      view.getUint32(8) !== 0x57415645) return false;
  let formatted = false;
  let data = false;
  for (let at = 12; at < bytes.length;) {
    if (at + 8 > bytes.length) return false;
    const name = view.getUint32(at);
    const len = view.getUint32(at + 4, true);
    const start = at + 8;
    at = start + len + (len % 2);
    if (at > bytes.length) return false;
    if (name === 0x666d7420) {
      if (formatted || len < 16 || view.getUint16(start, true) !== 1 ||
          view.getUint16(start + 2, true) !== 1 || view.getUint32(start + 4, true) !== 24000 ||
          view.getUint32(start + 8, true) !== 48000 || view.getUint16(start + 12, true) !== 2 ||
          view.getUint16(start + 14, true) !== 16) return false;
      formatted = true;
    } else if (name === 0x64617461) {
      if (data || !formatted || len < 2 || len % 2 || len > 48000 * 10) return false;
      data = true;
    }
  }
  return formatted && data;
}

async function takeQuota(db, actor, limit) {
  return Boolean(await db.prepare(`INSERT INTO voice_studio_preview_quota(actor,hour,used)
    VALUES(?,unixepoch()/3600,1)
    ON CONFLICT(actor) DO UPDATE SET hour=excluded.hour,
      used=CASE WHEN voice_studio_preview_quota.hour=excluded.hour THEN used+1 ELSE 1 END
    WHERE voice_studio_preview_quota.hour<>excluded.hour OR used<?
    RETURNING used`).bind(actor, limit).first());
}

export async function handleAdminStudioPreview(request, env, presetId, action, deps = {}) {
  if (!PRESET_ID.test(presetId)) return studioError("not_found", 404);
  const db = env.NEMO_DB, bucket = env.VOICE_STUDIO_PREVIEWS ?? env.SD_STAGING;
  if (!db || !bucket) return studioError("preview_unavailable", 503);
  const row = await db.prepare("SELECT * FROM voice_studio_presets WHERE id=?").bind(presetId).first();
  if (!row) return studioError("not_found", 404);
  if (action === "preview-pair") return importStudioPair(request, env, presetId, row);
  if (action === "draft-raw" && request.method === "PUT") {
    const version = Number(request.headers.get("If-Match"));
    const sampleVersion = request.headers.get("X-Voice-Sample-Version") ?? "";
    if (!validVersion(version) || !/^[a-zA-Z0-9_-]{1,48}$/.test(sampleVersion)) return studioError("invalid_sample_version", 400);
    if (row.version !== version) return studioError("preset_conflict", 409);
    const pcm = await boundedWav(request);
    if (!pcm) return studioError("invalid_wav", 400);
    if (!await takeQuota(db, "admin:raw", 30)) return studioError("preview_quota", 429);
    const spec = JSON.parse(row.draft_json);
    const hash = await digestFields([spec.model, spec.voice, spec.language, spec.persona, sampleVersion, await digestHex(pcm)]);
    const rawKey = `${ROOT}/raw/${presetId}/${hash}.wav`;
    await bucket.put(rawKey, pcm, { httpMetadata: { contentType: "audio/wav" } });
    const next = await db.prepare(`UPDATE voice_studio_presets SET draft_raw_key=?,version=version+1
      WHERE id=? AND version=? RETURNING version`).bind(rawKey, presetId, version).first();
    return next ? studioJson({ ok: true, version: next.version }) : studioError("preset_conflict", 409);
  }
  if (action !== "draft-preview" || request.method !== "POST") return studioError("method_not_allowed", 405);
  const body = await objectBody(request);
  if (!body || !validVersion(body.expected_version)) return studioError("invalid_preview", 400);
  if (body.expected_version !== row.version) return studioError("preset_conflict", 409);
  return studioPreview(env, bucket, row.draft_raw_key, JSON.parse(row.draft_json), body, "admin:processed", 120, deps);
}

export async function handleStudioCatalog(request, env) {
  if (request.method !== "GET") return studioError("method_not_allowed", 405);
  if (!env.NEMO_DB) return studioError("database_unavailable", 503);
  const result = await env.NEMO_DB.prepare(`SELECT r.preset_id,r.revision,r.config_json
    FROM voice_studio_presets p JOIN voice_studio_revisions r ON r.preset_id=p.id AND r.revision=p.active_revision
    ORDER BY r.preset_id`).all();
  const bucket = studioPreviewBucket(env);
  const presets = await Promise.all(result.results.map(async row => {
    const spec = JSON.parse(row.config_json);
    let pair;
    try { pair = await cachedStudioPair(bucket, row.preset_id, spec); } catch { /* Cache unavailable */ }
    return {
      id: row.preset_id, revision: row.revision, ...spec,
      has_preview: Boolean(pair), preview_version: pair?.version ?? null,
    };
  }));
  return studioJson({ ok: true, presets });
}

export async function handleOwnerStudioPreview(request, env, device) {
  if (request.method !== "POST") return studioError("method_not_allowed", 405);
  const db = env.NEMO_DB, bucket = env.VOICE_STUDIO_PREVIEWS ?? env.SD_STAGING;
  if (!db || !bucket) return studioError("preview_unavailable", 503);
  const body = await objectBody(request);
  if (!body || Object.keys(body).some(key => !["pitch", "formant", "preset_id", "revision", "variant", "sample_version"].includes(key))) {
    return studioError("invalid_preview", 400);
  }
  const selected = Object.hasOwn(body, "preset_id") || Object.hasOwn(body, "revision");
  if (selected && (typeof body.preset_id !== "string" || !PRESET_ID.test(body.preset_id) || !validVersion(body.revision))) {
    return studioError("invalid_preview", 400);
  }
  if (Object.hasOwn(body, "sample_version") &&
      (!selected || !/^[a-f0-9]{64}$/.test(body.sample_version ?? ""))) {
    return studioError("invalid_preview", 400);
  }
  const desired = await findOwnedDesired(db, device);
  if (!desired) return studioError("device_forbidden", 403);
  const lookup = () => db.prepare(`SELECT r.preset_id,r.revision,r.raw_key,r.config_json
    FROM voice_studio_presets p JOIN voice_studio_revisions r ON r.preset_id=p.id AND r.revision=p.active_revision
    WHERE p.id=? AND r.revision=?`).bind(body.preset_id, body.revision).first();
  const source = selected ? await lookup() : desired;
  if (!source?.config_json) return studioError(selected ? "preview_conflict" : "preview_not_ready", selected ? 409 : 404);
  const spec = JSON.parse(source.config_json);
  const explicitVariant = Object.hasOwn(body, "variant");
  const legacyRaw = body.pitch === 0 && body.formant === 1;
  const hasAdjustment = Object.hasOwn(body, "pitch") || Object.hasOwn(body, "formant");
  if ((explicitVariant && (!["raw", "processed"].includes(body.variant) || hasAdjustment)) ||
      (hasAdjustment && !legacyRaw)) return studioError("invalid_preview_adjustment", 400);
  if (!selected && (desired.preset === "english_practice" ||
      (desired.language && desired.language !== spec.language) ||
      (desired.model && desired.model !== spec.model))) return studioError("preview_not_ready", 404);
  let response;
  try {
    const pair = await cachedStudioPair(bucket, source.preset_id, spec);
    const raw = legacyRaw || body.variant === "raw" || (!selected && desired.dsp_override === "bypass");
    response = pair && body.sample_version && pair.version !== body.sample_version
      ? studioError("preview_conflict", 409)
      : await readVerifiedPreview(bucket, pair, raw);
  } catch {
    response = studioError("preview_not_ready", 404);
  }
  const current = await findOwnedDesired(db, device);
  if (!current) return studioError("device_forbidden", 403);
  if (selected ? !(await lookup()) : ["config_version", "preset_id", "revision", "publication_epoch", "default_epoch", "raw_key"]
      .some(key => desired[key] !== current[key])) {
    return studioError("preview_conflict", 409);
  }
  return response;
}

async function studioPreview(env, bucket, rawKey, spec, body, actor, limit, deps, revision = null) {
  const adjusted = spec.voice === "Zephyr" && spec.dsp_profile === ZEPHYR_PROFILE;
  const pitch = body.pitch ?? (adjusted ? 2 : 0);
  const formant = body.formant ?? (adjusted ? 1.03 : 1);
  if (!Number.isFinite(pitch) || pitch < -4 || pitch > 4 ||
      !Number.isFinite(formant) || formant < 0.95 || formant > 1.08 ||
      Math.round(pitch * 10) / 10 !== pitch || Math.round(formant * 100) / 100 !== formant ||
      (spec.voice !== "Zephyr" && (pitch !== 0 || formant !== 1))) {
    return studioError("invalid_preview_adjustment", 400);
  }
  if (!rawKey?.startsWith(ROOT + "/raw/")) return studioError("preview_not_ready", 404);
  if (pitch === 0 && formant === 1) {
    const asset = await bucket.get(rawKey);
    return asset ? new Response(asset.body, { headers: PRIVATE_WAV }) : studioError("preview_not_ready", 404);
  }
  const key = `${ROOT}/processed/${await digestFields([rawKey, ZEPHYR_PROFILE, pitch, formant, revision])}.wav`;
  const cached = await bucket.get(key);
  if (cached) return new Response(cached.body, { headers: PRIVATE_WAV });
  const raw = await bucket.get(rawKey);
  if (!raw) return studioError("preview_not_ready", 404);
  const db = env.NEMO_DB;
  const lease = crypto.randomUUID();
  const acquired = await db.prepare(`INSERT INTO voice_studio_preview_jobs(cache_key,lease_id,expires_at)
    VALUES(?,?,unixepoch()+30) ON CONFLICT(cache_key) DO UPDATE SET
    lease_id=excluded.lease_id,expires_at=excluded.expires_at
    WHERE voice_studio_preview_jobs.expires_at<unixepoch() RETURNING lease_id`).bind(key, lease).first();
  if (!acquired) return studioError("preview_pending", 202);
  try {
    // A different renderer may have published the asset between our lookup and lease.
    const ready = await bucket.get(key);
    if (ready) return new Response(ready.body, { headers: PRIVATE_WAV });
    if (!await takeQuota(db, actor, limit)) return studioError("preview_quota", 429);
    const input = new Uint8Array(await raw.arrayBuffer());
    if (!isStudioWav(input)) return studioError("invalid_wav", 400);
    const render = deps.render ?? renderAtGateway;
    const output = new Uint8Array(await render(env, input, { pitch, formant }));
    if (!isStudioWav(output)) return studioError("preview_invalid_output", 502);
    await bucket.put(key, output, { httpMetadata: { contentType: "audio/wav" } });
    return new Response(output, { headers: PRIVATE_WAV });
  } catch {
    return studioError("preview_renderer_unavailable", 503);
  } finally {
    await db.prepare("DELETE FROM voice_studio_preview_jobs WHERE cache_key=? AND lease_id=?").bind(key, lease).run();
  }
}

async function renderAtGateway(env, wav, options) {
  const secret = env.VOICE_GATEWAY_SHARED_SECRET;
  if (!secret || secret.length < 24) throw Error("preview authorization unavailable");
  if (!env.VOICE_STUDIO_PREVIEW_URL) throw Error("preview origin unavailable");
  const url = new URL(env.VOICE_STUDIO_PREVIEW_URL);
  if (url.protocol !== "wss:" && !(url.protocol === "ws:" && ["127.0.0.1","localhost","[::1]"].includes(url.hostname))) {
    throw Error("untrusted preview origin");
  }
  url.protocol = url.protocol === "wss:" ? "https:" : "http:";
  url.pathname = "/internal/voice-dsp-preview";
  url.search = "";
  const response = await fetch(url, {
    headers: { Upgrade: "websocket", "X-Voice-Gateway-Secret": secret },
    redirect: "manual",
    signal: AbortSignal.timeout(8000),
  });
  const socket = response.webSocket;
  if (response.status !== 101 || !socket) throw Error("preview renderer rejected request");
  return new Promise((resolve, reject) => {
    let received = false;
    const timer = setTimeout(() => finish(reject, Error("preview deadline")), 8000);
    function finish(callback, value) {
      clearTimeout(timer);
      try { socket.close(); } catch { /* transport already closed */ }
      callback(value);
    }
    socket.addEventListener("message", async ({ data }) => {
      received = true;
      try {
        if (typeof data === "string") throw Error("renderer returned an error");
        finish(resolve, data instanceof Blob ? await data.arrayBuffer() : data);
      } catch (error) {
        finish(reject, error);
      }
    }, { once: true });
    socket.addEventListener("close", () => {
      if (!received) finish(reject, Error("preview renderer closed"));
    }, { once: true });
    try {
      socket.accept();
      socket.send(JSON.stringify({ ...options, wav_bytes: wav.byteLength }));
      for (let from = 0; from < wav.byteLength; from += WS_CHUNK_BYTES) {
        socket.send(wav.subarray(from, from + WS_CHUNK_BYTES));
      }
    } catch (error) {
      finish(reject, error);
    }
  });
}
