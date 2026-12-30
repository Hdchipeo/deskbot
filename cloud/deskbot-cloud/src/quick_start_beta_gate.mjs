// Owned-device Quick Start policy (fleet-wide stable production).
// Default policy grants Quick Start access to any authenticated, owned device
// with a valid ownership_version >= 1 when Quick Start is enabled.
// Never honors wildcard "*" allowlists.
// Optional rollback/beta escape hatch: QUICK_START_POLICY="beta_allowlist"
// restricts access to exact owner:device:epoch entries in QUICK_START_BETA_ALLOWLIST.

const DEVICE_ID_RE = /^[a-z0-9][a-z0-9-]{2,22}$/;

function isTruthyFlag(val) {
  const s = String(val ?? "").trim().toLowerCase();
  return s === "true" || s === "1";
}

function isFalsyFlag(val) {
  const s = String(val ?? "").trim().toLowerCase();
  return s === "false" || s === "0";
}

export function isQuickStartEnabled(env) {
  if (!env) return false;
  if (env.QUICK_START_ENABLED !== undefined && String(env.QUICK_START_ENABLED).trim() !== "") {
    if (isFalsyFlag(env.QUICK_START_ENABLED)) return false;
    return isTruthyFlag(env.QUICK_START_ENABLED);
  }
  if (String(env.FLEET_ENV || "").trim().toLowerCase() === "staging") {
    return false;
  }
  return isTruthyFlag(env.QUICK_START_BETA_ENABLE);
}

function parseQuickStartAllowlist(env) {
  const raw = typeof env?.QUICK_START_BETA_ALLOWLIST === "string"
    ? env.QUICK_START_BETA_ALLOWLIST.trim()
    : "";
  if (!raw || raw === "*") return [];
  const entries = [];
  for (const part of raw.split(",")) {
    const item = part.trim();
    if (!item || item === "*") continue;
    const match = /^([A-Za-z0-9_-]{1,128}):([a-z0-9][a-z0-9-]{2,22}):([1-9][0-9]*)$/.exec(item);
    if (!match || match[0] !== item) continue;
    const epoch = Number(match[3]);
    if (!Number.isSafeInteger(epoch)) continue;
    entries.push({ owner: match[1], deviceId: match[2], epoch });
  }
  return entries;
}

export function isQuickStartDevice(env, device) {
  if (!isQuickStartEnabled(env) || !device) return false;
  const deviceId = device.device_id;
  const owner = device.owner_user_id;
  const epoch = device.ownership_version;
  if (typeof deviceId !== "string" || !DEVICE_ID_RE.test(deviceId)) return false;
  if (typeof owner !== "string" || owner.length === 0) return false;
  if (!Number.isSafeInteger(epoch) || epoch < 1) return false;
  if (String(env?.QUICK_START_POLICY || "").trim().toLowerCase() === "beta_allowlist") {
    return parseQuickStartAllowlist(env).some(
      (entry) => entry.owner === owner && entry.deviceId === deviceId && entry.epoch === epoch,
    );
  }
  return true;
}

// Legacy alias kept for compatibility with callers and tests.
export const isQuickStartBetaDevice = isQuickStartDevice;

export function quickStartBetaScope(env, deviceId) {
  if (!isQuickStartEnabled(env) || typeof deviceId !== "string" || !DEVICE_ID_RE.test(deviceId)) {
    return null;
  }
  const raw = env?.QUICK_START_BETA_ALLOWLIST;
  if (typeof raw !== "string" || raw.trim() === "" || raw.trim() === "*") return null;
  const match = /^([A-Za-z0-9_-]{1,128}):([a-z0-9][a-z0-9-]{2,22}):([1-9][0-9]*)$/.exec(raw);
  if (!match || match[0] !== raw || match[2] !== deviceId) return null;
  const epoch = Number(match[3]);
  if (!Number.isSafeInteger(epoch)) return null;
  return { deviceId, owner: match[1], epoch };
}

export function quickStartUnavailable() {
  return Response.json({ ok: false, error: "quick_start_unavailable" }, {
    status: 404,
    headers: { "Cache-Control": "no-store" },
  });
}

export const quickStartBetaUnavailable = quickStartUnavailable;
