// Fail-closed server-side feature flag and exact owner+device+ownership_version allowlist gate.
// Default state is strictly OFF unless explicitly enabled AND allowlisted.
// Wildcard "*" is honored ONLY when FLEET_ENV === "staging"; production always rejects "*".

const DEVICE_ID_RE = /^[a-z0-9][a-z0-9-]{2,22}$/;

const NO_STORE_JSON = {
  "Content-Type": "application/json; charset=utf-8",
  "Cache-Control": "no-store",
};

function isTruthyFlag(val) {
  const s = String(val ?? "").trim().toLowerCase();
  return s === "true" || s === "1";
}

export function isVoiceStudioEnabled(env) {
  return isTruthyFlag(env?.VOICE_STUDIO_ENABLED) || isTruthyFlag(env?.VOICE_STUDIO_BETA_ENABLE);
}

export function isGraphicsV2ApiEnabled(env) {
  return isTruthyFlag(env?.GRAPHICS_V2_ENABLED);
}

export function voiceStudioUnavailableResp() {
  return new Response(JSON.stringify({ ok: false, error: "voice_studio_unavailable" }), {
    status: 404,
    headers: NO_STORE_JSON,
  });
}

export function graphicsV2DisabledResp() {
  return new Response(JSON.stringify({ ok: false, error: "graphics_v2_disabled" }), {
    status: 404,
    headers: NO_STORE_JSON,
  });
}

export function parseVoiceStudioAllowlist(env) {
  const raw = String(env?.VOICE_STUDIO_BETA_ALLOWLIST || env?.VOICE_STUDIO_ALLOWLIST || "").trim();
  if (!raw) {
    return { wildcard: false, entries: [] };
  }
  if (raw === "*") {
    if (String(env?.FLEET_ENV || "").trim().toLowerCase() === "staging") {
      return { wildcard: true, entries: [] };
    }
    // Fail closed on production or any non-staging environment.
    return { wildcard: false, entries: [] };
  }
  const entries = [];
  for (const part of raw.split(",")) {
    const item = part.trim();
    if (!item || item === "*") continue;
    const cols = item.split(":");
    if (cols.length !== 3) continue;
    const [ownerUserId, deviceId, versionRaw] = cols.map((c) => c.trim());
    const ownershipVersion = Number(versionRaw);
    if (
      !ownerUserId ||
      !DEVICE_ID_RE.test(deviceId) ||
      !Number.isSafeInteger(ownershipVersion) ||
      ownershipVersion <= 0
    ) {
      continue;
    }
    entries.push({ ownerUserId, deviceId, ownershipVersion });
  }
  return { wildcard: false, entries };
}

export function isDeviceAllowedForVoiceStudio(env, device) {
  if (!isVoiceStudioEnabled(env) || !device) return false;
  const allow = parseVoiceStudioAllowlist(env);
  if (allow.wildcard) return true;
  const owner = String(device.owner_user_id || "");
  const deviceId = String(device.device_id || "");
  const version = Number(device.ownership_version);
  if (!owner || !deviceId || !Number.isSafeInteger(version) || version <= 0) return false;
  return allow.entries.some(
    (e) => e.ownerUserId === owner && e.deviceId === deviceId && e.ownershipVersion === version,
  );
}

export async function isOwnerAllowedForVoiceStudio(env, db, ownerUserId) {
  if (!isVoiceStudioEnabled(env) || !ownerUserId) return false;
  const allow = parseVoiceStudioAllowlist(env);
  if (allow.wildcard) return true;
  const candidates = allow.entries.filter((e) => e.ownerUserId === ownerUserId);
  if (candidates.length === 0 || !db) return false;
  for (const c of candidates) {
    const row = await db
      .prepare("SELECT device_id, owner_user_id, ownership_version FROM devices WHERE device_id=? AND owner_user_id=? AND ownership_version=?")
      .bind(c.deviceId, c.ownerUserId, c.ownershipVersion)
      .first();
    if (row) return true;
  }
  return false;
}

export async function isDeviceIdAllowedForVoiceStudio(env, db, deviceId, expectedOwnershipEpoch = null) {
  if (!isVoiceStudioEnabled(env) || !deviceId || !DEVICE_ID_RE.test(deviceId) || !db) return false;
  const allow = parseVoiceStudioAllowlist(env);
  if (allow.wildcard) {
    if (expectedOwnershipEpoch === null) return true;
    const row = await db.prepare("SELECT ownership_version FROM devices WHERE device_id=?").bind(deviceId).first();
    return Boolean(row && Number(row.ownership_version) === Number(expectedOwnershipEpoch));
  }
  const row = await db
    .prepare("SELECT device_id, owner_user_id, ownership_version FROM devices WHERE device_id=?")
    .bind(deviceId)
    .first();
  if (!row) return false;
  if (expectedOwnershipEpoch !== null && Number(row.ownership_version) !== Number(expectedOwnershipEpoch)) {
    return false;
  }
  return isDeviceAllowedForVoiceStudio(env, row);
}
