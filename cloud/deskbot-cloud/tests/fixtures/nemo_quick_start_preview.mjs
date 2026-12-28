// Loopback-only mock for screenshots of the real Flutter Web build.
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { extname, resolve, sep } from "node:path";
import { fileURLToPath } from "node:url";
import { WebSocketServer } from "ws";

const root = resolve(process.env.NEMO_PREVIEW_WEB_ROOT ??
  fileURLToPath(new URL("../../../../app/nemo_app/build/web/", import.meta.url)));
const port = 18783;
const deviceId = "fixture-nemo-a";
const accessToken = "quick-start-preview-only";
const hiddenAccessToken = "quick-start-preview-hidden";
const completedAccessToken = "quick-start-preview-completed";
const preferences = new Map([[accessToken, false], [hiddenAccessToken, true], [completedAccessToken, false]]);
const readToken = request => request.headers.authorization?.replace(/^Bearer /, "");
const user = { id: "preview-owner", email: "preview@fixture.test", display_name: "Preview" };
const progress = {
  device_id: deviceId, ownership_version: 1, profile: "deskbot", hidden: false,
  steps: { paired: true, wifi: true, conversation: false, voice: false, explored: false },
};
const telemetry = {
  batt: 82, sd_mounted: true, voice_state: "idle", theme: "emo_classic",
  rig_registry_version: 1, app_presence: true, calendar_protocol: 1, sd_transfer_protocol: 2,
};
const sockets = new WebSocketServer({ noServer: true });
const mime = {
  ".js": "text/javascript", ".json": "application/json", ".html": "text/html",
  ".wasm": "application/wasm", ".webp": "image/webp", ".png": "image/png",
};
function sendJson(response, body, status = 200) {
  response.writeHead(status, { "Content-Type": "application/json", "Cache-Control": "no-store" });
  response.end(JSON.stringify(body));
}
async function readBody(request) {
  const chunks = [];
  for await (const chunk of request) chunks.push(chunk);
  try { return JSON.parse(Buffer.concat(chunks)); } catch { return {}; }
}
const server = createServer(async (request, response) => {
  const url = new URL(request.url, `http://127.0.0.1:${port}`);
  if (url.pathname === "/api/v1/auth/google/exchange") {
    const { code } = await readBody(request);
    const token = code === "preview-hidden" ? hiddenAccessToken :
      code === "preview-completed" ? completedAccessToken : accessToken;
    preferences.set(token, code === "preview-hidden");
    return sendJson(response, { access_token: token, refresh_token: "preview-refresh", user });
  }
  if (url.pathname.startsWith("/api/")) {
    const token = readToken(request);
    if (!preferences.has(token)) return sendJson(response, {}, 401);
    if (url.pathname === "/api/v1/auth/me") return sendJson(response, { user });
    if (url.pathname === "/api/v1/devices") return sendJson(response, {
      devices: [{ device_id: deviceId, name: "Nemo", ownership_version: 1, online: true, quick_start_enabled: true }],
    });
    if (url.pathname === `/api/v1/devices/${deviceId}/quick-start`) {
      if (request.method === "PATCH") {
        const body = await readBody(request);
        if (typeof body.hidden !== "boolean") return sendJson(response, {}, 400);
        preferences.set(token, body.hidden);
      }
      const steps = token === completedAccessToken
        ? Object.fromEntries(Object.keys(progress.steps).map(step => [step, true]))
        : progress.steps;
      return sendJson(response, { ...progress, hidden: preferences.get(token), steps });
    }
    return sendJson(response, {}, 404);
  }
  const filename = resolve(root, `.${url.pathname === "/" ? "/index.html" : decodeURIComponent(url.pathname)}`);
  if (!filename.startsWith(root.endsWith(sep) ? root : root + sep)) {
    response.writeHead(404).end();
    return;
  }
  try {
    const bytes = await readFile(filename);
    response.writeHead(200, { "Content-Type": mime[extname(filename)] ?? "application/octet-stream" });
    response.end(bytes);
  } catch {
    response.writeHead(404).end();
  }
});
server.on("upgrade", (request, socket, head) => {
  const token = request.headers["sec-websocket-protocol"]?.replace(/^bearer\./, "");
  if (request.url !== `/ws/client?device=${deviceId}` || !preferences.has(token)) {
    socket.destroy();
    return;
  }
  sockets.handleUpgrade(request, socket, head, ws => {
    ws.on("message", raw => {
      const frame = JSON.parse(raw);
      if (frame.type === "ping") ws.send(JSON.stringify({ type: "pong", ts: frame.ts }));
      if (frame.type === "rpc") ws.send(JSON.stringify({
        type: "rpc_reply", device_id: deviceId, req_id: frame.req_id,
        ok: frame.cmd === "get_status", data: frame.cmd === "get_status" ? telemetry : {},
      }));
    });
    ws.send(JSON.stringify({ type: "presence", device_id: deviceId, online: true }));
  });
});
server.listen(port, "127.0.0.1", () => {
  console.log(`Preview at http://127.0.0.1:${port}/?oauth_code=preview`);
});
