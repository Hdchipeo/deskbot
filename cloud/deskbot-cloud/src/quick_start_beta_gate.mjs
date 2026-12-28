const DB001_DEVICE_ID = "deskbot-01";

// One exact, independently configured grant. The DB still supplies current
// ownership and the command also requires an authenticated owner socket.
export function quickStartBetaScope(env, deviceId) {
  if (env?.QUICK_START_BETA_ENABLE !== "true" || deviceId !== DB001_DEVICE_ID ||
      env.FLEET_ENV === "staging") return null;
  const raw = env.QUICK_START_BETA_ALLOWLIST;
  const match = typeof raw === "string" &&
    /^([A-Za-z0-9_-]{1,128}):deskbot-01:([1-9][0-9]*)$/.exec(raw);
  if (!match || match[0] !== raw) return null;
  const epoch = Number(match[2]);
  if (!Number.isSafeInteger(epoch)) return null;
  return { deviceId, owner: match[1], epoch };
}

export function isQuickStartBetaDevice(env, device) {
  const scope = quickStartBetaScope(env, device?.device_id);
  return Boolean(scope && device.owner_user_id === scope.owner &&
    device.ownership_version === scope.epoch);
}

export function quickStartBetaUnavailable() {
  return Response.json({ ok: false, error: "quick_start_unavailable" }, {
    status: 404,
    headers: { "Cache-Control": "no-store" },
  });
}
