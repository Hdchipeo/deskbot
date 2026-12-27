import { DEVICE_HEARTBEAT_TTL_MS } from './session_health.mjs';

const registry = `
  SELECT c.device_id, c.key_version, d.name, d.last_seen_at, d.ownership_version
  FROM device_credentials c LEFT JOIN devices d ON d.device_id = c.device_id
  WHERE c.state = 'active' AND (c.expires_at IS NULL OR c.expires_at > unixepoch())
`;

export function studioDevice(env, id, owner = null) {
  const query = registry + ' AND c.device_id = ?';
  return owner === null
    ? env.NEMO_DB.prepare(query).bind(id).first()
    : env.NEMO_DB.prepare(query + ' AND d.owner_user_id = ?').bind(id, owner).first();
}

async function studioRegistry(env, owner) {
  const statement = owner === null
    ? env.NEMO_DB.prepare(registry)
    : env.NEMO_DB.prepare(registry + ' AND d.owner_user_id = ?').bind(owner);
  return (await statement.all()).results;
}

export function sameStudioRegistration(before, after) {
  return Boolean(after && before.key_version === after.key_version &&
    before.ownership_version === after.ownership_version);
}

export function projectStudioPresence(device, status, now = Date.now()) {
  const heartbeat = Date.parse(status?.last_seen);
  const hasHeartbeat = Number.isFinite(heartbeat);
  const online = status?.online === true && hasHeartbeat && now - heartbeat < DEVICE_HEARTBEAT_TTL_MS &&
    heartbeat <= now;
  return {
    device_id: device.device_id,
    name: device.name || 'Nemo',
    presence: online ? 'online' : hasHeartbeat ? 'offline' : 'unknown',
    last_seen_at: hasHeartbeat ? Math.floor(heartbeat / 1000) : device.last_seen_at ?? null,
    firmware: status?.key_version === device.key_version ? status.firmware : null,
    capabilities: status?.key_version === device.key_version ? status.capabilities : null,
  };
}

export async function listStudioDevices(env, owner) {
  const rows = await studioRegistry(env, owner);
  const devices = [];
  // A missing or failed DO lookup means presence is unknown. Bound work for a fleet.
  for (let offset = 0; offset < rows.length; offset += 16) {
    const batch = await Promise.all(rows.slice(offset, offset + 16).map(async device => {
      let status;
      try {
        status = await env.DESKBOT_DO?.getByName(device.device_id).getStudioPresence(device.key_version);
      } catch {}
      return projectStudioPresence(device, status);
    }));
    devices.push(...batch);
  }
  const current = new Map((await studioRegistry(env, owner)).map(row => [row.device_id, row]));
  return devices.filter((_, index) => sameStudioRegistration(rows[index], current.get(rows[index].device_id)))
    .sort((a, b) => a.name.localeCompare(b.name, 'vi') || a.device_id.localeCompare(b.device_id));
}

export function studioCapabilities(telemetry) {
  if (!telemetry) return null;
  const hints = {
    scenarios: typeof telemetry.scenarios === 'number',
    resources: typeof telemetry.sd_mounted === 'boolean',
    alarms: telemetry.calendar_protocol > 0,
    audio: typeof telemetry.mic_rec === 'boolean',
  };
  const capabilities = {};
  for (const key of ['scenarios', 'resources', 'music', 'alarms', 'audio']) {
    const explicit = telemetry.capabilities?.[key];
    if (typeof explicit === 'boolean') capabilities[key] = explicit;
    else if (hints[key]) capabilities[key] = true;
  }
  return capabilities;
}
