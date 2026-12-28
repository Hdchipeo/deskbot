// Live isolated staging validation (G1 / G2 / V2=OFF).
// Reads synthetic credentials from ~/.config/nemo-staging/secrets.json.
// HARD-REFUSES any non-staging URL. Never prints secrets or tokens.
import assert from "node:assert/strict";
import { readFileSync, writeFileSync, mkdirSync } from "node:fs";
import { resolve, dirname } from "node:path";
import { homedir } from "node:os";
import { randomUUID } from "node:crypto";

const API_BASE = "https://staging-api.chotdiy.store";
const DESKBOT_BASE = "https://staging-deskbot.chotdiy.store";
const NEMO_BASE = "https://staging-nemo.chotdiy.store";
const GW_BASE = "http://127.0.0.1:18080";

for (const u of [API_BASE, DESKBOT_BASE, NEMO_BASE, GW_BASE]) {
  assert(
    u.startsWith("https://staging-") || u === "http://127.0.0.1:18080",
    `REFUSED non-staging target: ${u}`,
  );
}

const credsPath = resolve(homedir(), ".config/nemo-staging/secrets.json");
const creds = JSON.parse(readFileSync(credsPath, "utf8"));
const results = [];
const startIso = new Date().toISOString();

async function check(id, gate, fn) {
  const t0 = Date.now();
  try {
    const detail = await fn();
    results.push({ id, gate, status: "PASS", ms: Date.now() - t0, detail: detail ?? null });
    console.log(`PASS [${gate}] ${id} (${Date.now() - t0}ms)`);
  } catch (err) {
    results.push({ id, gate, status: "FAIL", ms: Date.now() - t0, error: String(err?.message || err) });
    console.error(`FAIL [${gate}] ${id}: ${err?.message || err}`);
    throw err;
  }
}

async function jsonReq(url, opts = {}) {
  const r = await fetch(url, { signal: AbortSignal.timeout(15000), ...opts });
  const text = await r.text();
  let json = null;
  try { json = JSON.parse(text); } catch {}
  return { status: r.status, headers: r.headers, text, json };
}

async function ensureOwnerToken(owner) {
  let r = await jsonReq(`${API_BASE}/api/v1/auth/register`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ email: owner.email, password: owner.password, display_name: owner.name }),
  });
  if (r.status === 409) {
    r = await jsonReq(`${API_BASE}/api/v1/auth/login`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ email: owner.email, password: owner.password }),
    });
  }
  assert(r.status === 200 || r.status === 201, `owner auth failed: ${r.status} ${r.text}`);
  const token = r.json?.access_token;
  assert(typeof token === "string" && token.length > 20, "missing access_token");
  return token;
}

async function ensureClaimed(ownerToken, deviceId, devSecret) {
  const list = await jsonReq(`${API_BASE}/api/v1/devices`, {
    headers: { Authorization: `Bearer ${ownerToken}` },
  });
  assert.equal(list.status, 200);
  if ((list.json?.devices || []).some((d) => d.device_id === deviceId)) return;
  const codeResp = await jsonReq(`${API_BASE}/device/pairing-code`, {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      "X-Device-Id": deviceId,
      "X-Device-Secret": devSecret,
    },
    body: JSON.stringify({ device_id: deviceId }),
  });
  assert.equal(codeResp.status, 200, `pairing-code ${deviceId}: ${codeResp.status} ${codeResp.text}`);
  const code = codeResp.json?.code || codeResp.json?.pairing_code;
  assert(code, `missing pairing code for ${deviceId}`);
  const claim = await jsonReq(`${API_BASE}/api/v1/devices/claim`, {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      Authorization: `Bearer ${ownerToken}`,
    },
    body: JSON.stringify({ code, name: deviceId }),
  });
  assert.equal(claim.status, 200, `claim ${deviceId}: ${claim.status} ${claim.text}`);
}

async function openWs(url, opts = {}) {
  const ws = new WebSocket(url, opts.protocols);
  await new Promise((resolveP, rejectP) => {
    const timer = setTimeout(() => rejectP(new Error(`WS timeout: ${url}`)), 10000);
    ws.addEventListener("open", () => { clearTimeout(timer); resolveP(); }, { once: true });
    ws.addEventListener("error", (e) => { clearTimeout(timer); rejectP(new Error(e?.message || `WS error: ${url}`)); }, { once: true });
  });
  return ws;
}

const wait = (ms) => new Promise((r) => setTimeout(r, ms));

let tokenA, tokenB, adminCookie;

await check("staging_health_and_env", "G1", async () => {
  const r = await jsonReq(`${API_BASE}/health`);
  assert.equal(r.status, 200);
  assert.equal(r.json?.ok, true);
  assert.equal(r.json?.env, "staging");
  assert.equal(r.json?.storage, "r2");
  return { env: r.json.env, storage: r.json.storage, cf_access_configured: r.json.cf_access_configured };
});

await check("staging_nemo_pwa_and_redirect", "G1", async () => {
  const redir = await fetch(`${NEMO_BASE}/`, { redirect: "manual", signal: AbortSignal.timeout(15000) });
  assert.equal(redir.status, 302);
  assert.equal(redir.headers.get("Location"), `${NEMO_BASE}/app/`);
  const app = await fetch(`${NEMO_BASE}/app/`, { signal: AbortSignal.timeout(15000) });
  assert.equal(app.status, 200);
  const body = await app.text();
  assert(body.includes("flutter"), "missing flutter bootstrap in /app/");
  return { redirect: 302, app_status: 200, bytes: body.length };
});

await check("unauth_and_forged_cf_access_rejected", "G1", async () => {
  const r1 = await jsonReq(`${DESKBOT_BASE}/api/studio/devices`);
  assert.equal(r1.status, 401);
  const r2 = await jsonReq(`${DESKBOT_BASE}/api/studio/devices`, {
    headers: { "Cf-Access-Jwt-Assertion": "eyJhbGciOiJSUzI1NiIsImtpZCI6ImZha2UifQ.eyJpc3MiOiJmYWtlIn0.ZmFrZQ" },
  });
  assert.equal(r2.status, 401);
  return { unauth: 401, forged_jwt: 401 };
});

await check("staging_cors_isolation", "G1", async () => {
  const ok = await fetch(`${API_BASE}/api/v1/auth/me`, {
    method: "OPTIONS",
    headers: { Origin: NEMO_BASE },
    signal: AbortSignal.timeout(15000),
  });
  assert.equal(ok.status, 204);
  assert.equal(ok.headers.get("Access-Control-Allow-Origin"), NEMO_BASE);
  const bad = await fetch(`${API_BASE}/api/v1/auth/me`, {
    method: "OPTIONS",
    headers: { Origin: "https://evil.example" },
    signal: AbortSignal.timeout(15000),
  });
  assert.equal(bad.headers.get("Access-Control-Allow-Origin"), null);
  return { staging_origin_allowed: true, evil_origin_blocked: true };
});

await check("seed_owners_claim_and_ownership_isolation", "G1", async () => {
  tokenA = await ensureOwnerToken(creds.owners.a);
  tokenB = await ensureOwnerToken(creds.owners.b);
  await ensureClaimed(tokenA, "stg-bot-01", creds.devices["stg-bot-01"].secret);
  await ensureClaimed(tokenB, "stg-bot-02", creds.devices["stg-bot-02"].secret);

  const listA = await jsonReq(`${API_BASE}/api/studio/devices`, { headers: { Authorization: `Bearer ${tokenA}` } });
  assert.equal(listA.status, 200);
  assert.deepEqual(listA.json.devices.map((d) => d.device_id), ["stg-bot-01"]);

  const listB = await jsonReq(`${API_BASE}/api/studio/devices`, { headers: { Authorization: `Bearer ${tokenB}` } });
  assert.equal(listB.status, 200);
  assert.deepEqual(listB.json.devices.map((d) => d.device_id), ["stg-bot-02"]);

  const crossA = await jsonReq(`${API_BASE}/api/studio/devices/stg-bot-02/status`, { headers: { Authorization: `Bearer ${tokenA}` } });
  assert.equal(crossA.status, 403);
  const crossB = await jsonReq(`${API_BASE}/api/studio/devices/stg-bot-01/status`, { headers: { Authorization: `Bearer ${tokenB}` } });
  assert.equal(crossB.status, 403);

  const adminLogin = await jsonReq(`${DESKBOT_BASE}/api/auth/login`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ key: creds.DASHBOARD_ADMIN_KEY }),
  });
  assert.equal(adminLogin.status, 200, `admin login failed: ${adminLogin.status} ${adminLogin.text}`);
  const setCookie = adminLogin.headers.get("set-cookie") || "";
  adminCookie = setCookie.split(";")[0];
  assert(adminCookie, "missing admin session cookie");

  const listAdmin = await jsonReq(`${DESKBOT_BASE}/api/studio/devices`, { headers: { Cookie: adminCookie } });
  assert.equal(listAdmin.status, 200);
  const adminIds = listAdmin.json.devices.map((d) => d.device_id).sort();
  assert.deepEqual(adminIds, ["stg-bot-01", "stg-bot-02"]);
  return { owner_a_ids: ["stg-bot-01"], owner_b_ids: ["stg-bot-02"], admin_ids: adminIds, cross_owner_status: 403 };
});

await check("graphics_v2_default_off_and_review_required_blocked", "G1", async () => {
  const st = await jsonReq(`${API_BASE}/api/v1/devices/stg-bot-01/graphics-v2/staging/status`, {
    headers: { Authorization: `Bearer ${tokenA}` },
  });
  assert.equal(st.status, 200, `v2 state: ${st.status} ${st.text}`);
  assert.equal(st.json?.staging?.default_runtime_v2 ?? st.json?.default_runtime_v2, "OFF");
  const cross = await jsonReq(`${API_BASE}/api/v1/devices/stg-bot-02/graphics-v2/staging/status`, {
    headers: { Authorization: `Bearer ${tokenA}` },
  });
  assert.equal(cross.status, 403);
  const pubDeny = await jsonReq(`${API_BASE}/api/v1/devices/stg-bot-01/graphics-v2/staging/publish`, {
    method: "POST",
    headers: { "Content-Type": "application/json", Authorization: `Bearer ${tokenA}` },
    body: JSON.stringify({ expected_revision: 0 }),
  });
  assert.equal(pubDeny.status, 403, `owner publish should be 403, got ${pubDeny.status}`);
  return { default_runtime_v2: "OFF", cross_owner_v2: 403, owner_publish_denied: 403 };
});

await check("studio_device_ws_presence_reconnect_and_rpc_ack", "G2", async () => {
  const devWs = await openWs(
    `wss://staging-api.chotdiy.store/ws/device?device=stg-bot-01`,
    { protocols: [] },
  ).catch(() => null);
  // Node's native WebSocket cannot pass custom Authorization headers directly; use undici/headers via query or ws package.
  if (devWs) devWs.close();
  const { WebSocket: NodeWs } = await import("ws");
  const connectDev = () => new Promise((res, rej) => {
    const ws = new NodeWs(`wss://staging-api.chotdiy.store/ws/device?device=stg-bot-01`, {
      headers: { Authorization: `Bearer ${creds.devices["stg-bot-01"].secret}` },
    });
    ws.once("open", () => res(ws));
    ws.once("error", rej);
  });
  const dws1 = await connectDev();
  dws1.on("message", (buf) => {
    const m = JSON.parse(String(buf));
    if (m.type === "rpc") {
      dws1.send(JSON.stringify({ type: "rpc_reply", req_id: m.req_id, ok: true, data: { theme: "emo_classic", v2_enabled: false, stg_bot: "stg-bot-01" } }));
    }
  });
  dws1.send(JSON.stringify({ type: "telemetry", batt: 90, heap: 500000, psram: 557056, sd_mounted: true, scenarios: 50, fw: "2.6.0-nemo.18" }));
  await wait(500);

  const stOn = await jsonReq(`${DESKBOT_BASE}/api/studio/devices/stg-bot-01/status`, { headers: { Cookie: adminCookie } });
  assert.equal(stOn.status, 200);
  assert.equal(stOn.json.presence, "online");

  // Studio client WS RPC + exact ACK
  const reqId = randomUUID();
  const reply = await new Promise((res, rej) => {
    const cws = new NodeWs(`wss://staging-deskbot.chotdiy.store/ws/client?scope=studio&device=stg-bot-01`, {
      headers: { Cookie: adminCookie, Origin: DESKBOT_BASE },
    });
    const t = setTimeout(() => { cws.close(); rej(new Error("rpc_reply timeout")); }, 8000);
    cws.on("open", () => cws.send(JSON.stringify({ type: "rpc", device_id: "stg-bot-01", req_id: reqId, cmd: "get_status", params: {} })));
    cws.on("message", (buf) => {
      const m = JSON.parse(String(buf));
      if (m.type === "rpc_reply" && m.req_id === reqId) {
        clearTimeout(t);
        cws.close();
        res(m);
      }
    });
    cws.on("error", (e) => { clearTimeout(t); rej(e); });
  });
  assert.equal(reply.ok, true);
  assert.equal(reply.data.v2_enabled, false);

  // Disconnect -> offline
  dws1.close();
  await wait(700);
  const stOff = await jsonReq(`${DESKBOT_BASE}/api/studio/devices/stg-bot-01/status`, { headers: { Cookie: adminCookie } });
  assert.equal(stOff.status, 200);
  assert.equal(stOff.json.presence, "offline");

  // Reconnect -> online
  const dws2 = await connectDev();
  dws2.send(JSON.stringify({ type: "telemetry", batt: 90, heap: 500000, psram: 557056, sd_mounted: true, scenarios: 50, fw: "2.6.0-nemo.18" }));
  await wait(500);
  const stRe = await jsonReq(`${DESKBOT_BASE}/api/studio/devices/stg-bot-01/status`, { headers: { Cookie: adminCookie } });
  assert.equal(stRe.status, 200);
  assert.equal(stRe.json.presence, "online");
  dws2.close();
  return { online: true, rpc_ack_matched: true, offline_after_close: true, reconnected_online: true };
});

await check("voice_config_sync_preview_fail_closed_and_mock_gw", "G2", async () => {
  const get1 = await jsonReq(`${API_BASE}/api/v1/devices/stg-bot-01/voice-config`, {
    headers: { Authorization: `Bearer ${tokenA}` },
  });
  assert.equal(get1.status, 200, `voice-config GET: ${get1.status} ${get1.text}`);
  let ver = get1.json?.config?.config_version ?? get1.json?.config_version ?? 1;
  for (let i = 0; i < 5; i++) {
    const preset = i % 2 === 0 ? "english_practice" : "vi_general";
    const put = await jsonReq(`${API_BASE}/api/v1/devices/stg-bot-01/voice-config`, {
      method: "PUT",
      headers: { "Content-Type": "application/json", Authorization: `Bearer ${tokenA}` },
      body: JSON.stringify({ preset, expected_config_version: ver }),
    });
    assert.equal(put.status, 200, `voice-config PUT #${i}: ${put.status} ${put.text}`);
    ver = put.json?.config?.config_version ?? ver + 1;
  }
  const prev = await jsonReq(`${API_BASE}/api/v1/voice/preview?voice=Aoede&language=vi-VN`, {
    headers: { Authorization: `Bearer ${tokenA}` },
  });
  assert.equal(prev.status, 503, `expected fail-closed 503 on staging preview, got ${prev.status} ${prev.text}`);
  const gw = await jsonReq(`${GW_BASE}/healthz`);
  assert.equal(gw.status, 200);
  assert.equal(gw.text.trim(), "ok");
  return { voice_config_updates: 5, final_version: ver, preview_fail_closed: 503, gw_healthz: "ok" };
});

const outPath = resolve("scenarios/dist/nemo_m4_rc1/m4_staging_validation_results.json");
mkdirSync(dirname(outPath), { recursive: true });
const report = {
  started_utc: startIso,
  finished_utc: new Date().toISOString(),
  api_base: API_BASE,
  deskbot_base: DESKBOT_BASE,
  nemo_base: NEMO_BASE,
  gw_base: GW_BASE,
  all_passed: results.every((r) => r.status === "PASS"),
  results,
};
writeFileSync(outPath, JSON.stringify(report, null, 2) + "\n");
console.log(`ALL_M4_STAGING_CHECKS_PASSED=${report.all_passed} (${results.length}/${results.length})`);
