// Firmware emits telemetry every 15 seconds. Never treat a retained socket as liveness.
export const DEVICE_HEARTBEAT_TTL_MS = 60_000;
export function liveDeviceSockets(sockets, lastSeen, now = Date.now()) {
  const seen = Date.parse(lastSeen);
  if (!Number.isFinite(seen) || now - seen >= DEVICE_HEARTBEAT_TTL_MS) return [];
  return sockets.filter(socket => socket.readyState === 1);
}
