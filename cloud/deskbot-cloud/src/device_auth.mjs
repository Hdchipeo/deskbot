export function isValidDeviceId(id) {
  return typeof id === "string" && /^[a-z0-9][a-z0-9-]{2,22}$/.test(id);
}

export async function activeKey(env, id) {
  if (!isValidDeviceId(id) || !env.NEMO_DB) return null;
  return env.NEMO_DB.prepare(
    "SELECT key_hash,key_version FROM device_credentials WHERE device_id=? AND state='active' AND (expires_at IS NULL OR expires_at>unixepoch())"
  ).bind(id).first();
}

export async function verifyDeviceAuth(request, env, id) {
  const url = new URL(request.url);
  const header = request.headers.get("X-Device-Id");
  if ((header !== null && header !== id) ||
      ["device", "device_id"].some(k => url.searchParams.getAll(k).some(v => v !== id))) return false;
  const auth = request.headers.get("Authorization");
  const secret = request.headers.get("X-Device-Secret");
  const key = auth === null ? secret : /^Bearer (.+)$/.exec(auth)?.[1];
  if (!key || !/^[a-zA-Z0-9_-]{32,47}$/.test(key) || (secret !== null && key !== secret)) return false;
  const row = await activeKey(env, id);
  if (!row) return false;
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(key)));
  const expected = Uint8Array.from(row.key_hash.match(/../g), v => parseInt(v,16));
  return crypto.subtle.timingSafeEqual(digest, expected) && row.key_version;
}
