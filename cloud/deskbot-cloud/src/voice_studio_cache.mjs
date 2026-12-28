// Admitted A/B pairs are prepared offline. Owner playback never renders or calls Gemini.
import { digestFields, digestHex, studioError, studioJson, ZEPHYR_PROFILE } from "./voice_studio.mjs";

const ROOT = "voice-studio/v2/pairs";
const SHA = /^[a-f0-9]{64}$/;
const MAX_WAV = 44 + 8 * 48000;
const PRIVATE_WAV = { "Content-Type": "audio/wav", "Cache-Control": "private, no-store" };

const sampleIdentity = (id, spec) => [
  id, "gemini_live", spec.model, spec.voice, spec.language, spec.persona, spec.dsp_profile,
];
const manifestIdentity = (manifest) => [
  manifest.preset_id, manifest.provider, manifest.model, manifest.voice, manifest.language,
  manifest.persona, manifest.profile,
];
const sampleKey = async (id, spec) => `${ROOT}/${await digestFields(sampleIdentity(id, spec))}`;
export const studioPreviewBucket = (env) => env.VOICE_STUDIO_PREVIEWS ?? env.SD_STAGING;

function pairMatches(manifest, id, spec) {
  if (!manifest || JSON.stringify(manifestIdentity(manifest)) !== JSON.stringify(sampleIdentity(id, spec))) return false;
  const {raw, processed} = manifest;
  if (![raw, processed].every(entry => SHA.test(entry?.sha256 ?? "") &&
      Number.isInteger(entry.frames) && entry.frames >= 12000 && entry.frames <= 192000 &&
      Number.isInteger(entry.peak_pcm16) && entry.peak_pcm16 > 0 && entry.peak_pcm16 < 32767 &&
      entry.clipped_samples === 0) || raw.frames !== processed.frames ||
      raw.sha256 !== manifest.source_sha256) return false;
  return spec.dsp_profile === "bypass"
    ? raw.sha256 === processed.sha256 && manifest.dsp_worker_sha256 === null
    : spec.dsp_profile === ZEPHYR_PROFILE && raw.sha256 !== processed.sha256 &&
      SHA.test(manifest.dsp_worker_sha256 ?? "");
}

async function verifiedWav(bytes, entry) {
  // Capture emits a canonical 44-byte WAV. Reject ambiguity from alternate chunks.
  if (bytes.length !== 44 + entry.frames * 2 || bytes.length > MAX_WAV) return false;
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (view.getUint32(0) !== 0x52494646 || view.getUint32(4, true) !== bytes.length - 8 ||
      view.getUint32(8) !== 0x57415645 || view.getUint32(12) !== 0x666d7420 ||
      view.getUint32(16, true) !== 16 || view.getUint16(20, true) !== 1 ||
      view.getUint16(22, true) !== 1 || view.getUint32(24, true) !== 24000 ||
      view.getUint32(28, true) !== 48000 || view.getUint16(32, true) !== 2 ||
      view.getUint16(34, true) !== 16 || view.getUint32(36) !== 0x64617461 ||
      view.getUint32(40, true) !== bytes.length - 44) return false;
  let peak = 0;
  for (let i = 44; i < bytes.length; i += 2) peak = Math.max(peak, Math.abs(view.getInt16(i, true)));
  return peak === entry.peak_pcm16 && await digestHex(bytes) === entry.sha256;
}

export async function cachedStudioPair(bucket, id, spec) {
  if (!bucket || !spec?.model) return null;
  const directory = await sampleKey(id, spec);
  const object = await bucket.get(directory + "/manifest.json");
  if (!object) return null;
  const manifest = await object.json();
  if (!pairMatches(manifest, id, spec)) return null;
  const version = await digestFields([manifest.raw.sha256, manifest.processed.sha256]);
  return { directory, manifest, version };
}

export async function readVerifiedPreview(bucket, pair, raw) {
  if (!pair) return studioError("preview_not_ready", 404);
  const evidence = pair.manifest[raw ? "raw" : "processed"];
  const object = await bucket.get(`${pair.directory}/${evidence.sha256}.wav`);
  if (!object) return studioError("preview_not_ready", 404);
  const bytes = new Uint8Array(await object.arrayBuffer());
  if (!await verifiedWav(bytes, evidence)) return studioError("preview_not_ready", 404);
  return new Response(bytes, { headers: { ...PRIVATE_WAV, "X-Voice-Sample-SHA256": evidence.sha256 } });
}

export async function importStudioPair(request, env, id, row) {
  if (request.method !== "PUT") return studioError("method_not_allowed", 405);
  const version = Number(request.headers.get("If-Match"));
  if (!Number.isSafeInteger(version) || version <= 0) return studioError("invalid_sample_version", 400);
  if (row.active_revision !== version) return studioError("preset_conflict", 409);
  // Limit the multipart body before parsing, including requests without Content-Length.
  const maxBody = MAX_WAV * 2 + 16384;
  const reader = request.body?.getReader();
  if (!reader) return studioError("invalid_preview_pair", 400);
  const parts = [];
  let size = 0;
  try {
    for (;;) {
      const {value, done} = await reader.read();
      if (done) break;
      size += value.byteLength;
      if (size > maxBody) {
        await reader.cancel();
        return studioError("invalid_preview_pair", 400);
      }
      parts.push(value);
    }
  } finally {
    reader.releaseLock();
  }
  let manifest, raw, processed;
  try {
    const form = await new Response(new Blob(parts), {
      headers: { "Content-Type": request.headers.get("Content-Type") ?? "" },
    }).formData();
    manifest = JSON.parse(form.get("manifest"));
    raw = new Uint8Array(await form.get("raw").arrayBuffer());
    processed = new Uint8Array(await form.get("processed").arrayBuffer());
  } catch {
    return studioError("invalid_preview_pair", 400);
  }
  const db = env.NEMO_DB;
  const lookup = () => db.prepare(`SELECT r.config_json FROM voice_studio_presets p
    JOIN voice_studio_revisions r ON r.preset_id=p.id AND r.revision=p.active_revision
    WHERE p.id=? AND r.revision=?`).bind(id, version).first();
  const active = await lookup();
  if (!active) return studioError("preset_conflict", 409);
  const spec = JSON.parse(active.config_json);
  if (!pairMatches(manifest, id, spec) || !await verifiedWav(raw, manifest.raw) ||
      !await verifiedWav(processed, manifest.processed)) {
    return studioError("invalid_preview_pair", 400);
  }
  const bucket = studioPreviewBucket(env);
  const directory = await sampleKey(id, spec);
  const options = { httpMetadata: { contentType: "audio/wav" } };
  await bucket.put(`${directory}/${manifest.raw.sha256}.wav`, raw, options);
  if (manifest.raw.sha256 !== manifest.processed.sha256) {
    await bucket.put(`${directory}/${manifest.processed.sha256}.wav`, processed, options);
  }
  if (!await lookup()) return studioError("preset_conflict", 409);
  // The manifest is the publication marker after both immutable artifacts are available.
  await bucket.put(directory + "/manifest.json", JSON.stringify(manifest));
  return studioJson({ ok: true, version: await digestFields([manifest.raw.sha256, manifest.processed.sha256]) });
}
