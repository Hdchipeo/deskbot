import test from "node:test";
import assert from "node:assert/strict";

import { handleNemoApiRequest } from "../src/nemo_api.mjs";

const TEST_JWT_SECRET = "nemo-phase2-jwt-secret-key-2026";
const TEST_DEVICE_SECRET = "nemo-device-pair-secret-2026";

class MockPhase2D1Statement {
  constructor(db, sql) {
    this.db = db;
    this.sql = sql.replace(/\s+/g, " ").trim();
    this.args = [];
  }
  bind(...args) {
    this.args = args;
    return this;
  }
  async first() {
    return this.db.exec(this.sql, this.args, "first");
  }
  async all() {
    return { results: this.db.exec(this.sql, this.args, "all") };
  }
  async run() {
    this.db.exec(this.sql, this.args, "run");
    return { success: true };
  }
}

class MockPhase2D1 {
  constructor() {
    this.users = [];
    this.refresh_tokens = [];
    this.devices = [];
    this.pairing_codes = [];
    this.schedules = [];
    this.user_memories = [];
  }
  prepare(sql) {
    return new MockPhase2D1Statement(this, sql);
  }
  exec(sql, args, mode) {
    if (sql.startsWith("SELECT id FROM users WHERE email = ?")) {
      return this.users.find((u) => u.email === args[0]) || null;
    }
    if (sql.startsWith("INSERT INTO users")) {
      const [id, email, password_hash, display_name, created_at, updated_at] = args;
      this.users.push({ id, email, password_hash, display_name, created_at, updated_at });
      return null;
    }
    if (sql.startsWith("INSERT INTO refresh_tokens")) {
      const [id, user_id, token_hash, device_label, expires_at, created_at] = args;
      this.refresh_tokens.push({ id, user_id, token_hash, device_label, expires_at, revoked_at: null, created_at });
      return null;
    }
    if (sql.startsWith("UPDATE devices SET owner_user_id = NULL")) {
      const d=this.devices.find(d=>d.device_id===args[0] && d.owner_user_id===args[1]);
      if (d) Object.assign(d,{owner_user_id:null,mcp_device_id:null});
      return null;
    }
    if (sql.startsWith("INSERT INTO device_operations")) return {ticket:args[0]};
    if (sql.startsWith("DELETE FROM device_operations")) return null;
    if (sql.startsWith("INSERT INTO pairing_codes")) {
      const [code, device_id, expires_at, created_at] = args;
      this.pairing_codes.push({ code, device_id, expires_at, claimed_by_user_id: null, claimed_at: null, created_at });
      return null;
    }
    if (sql.startsWith("SELECT code, device_id, expires_at, claimed_at FROM pairing_codes WHERE code = ?")) {
      return this.pairing_codes.find((p) => p.code === args[0]) || null;
    }
    if (sql.startsWith("INSERT INTO claim_rate")) return { attempts: 1 };
    if (sql.startsWith("UPDATE pairing_codes SET claimed_by_user_id")) {
      const [owner, now, name, code, id] = args;
      const pair = this.pairing_codes.find(p => p.code === code && !p.claimed_at);
      const prev = this.devices.find(d => d.device_id === id);
      if (!pair || (prev?.owner_user_id && prev.owner_user_id !== owner)) return null;
      Object.assign(pair, {claimed_by_user_id:owner, claimed_at:now});
      if (!prev) this.exec("INSERT INTO devices", [id,owner,"",name || "Nemo",now,now]);
      else Object.assign(prev, {owner_user_id:owner, claimed_at:now, name:name || prev.name});
      return {device_id:id};
    }
    if (sql.startsWith("SELECT device_id, name FROM devices WHERE device_id = ?")) {
      return this.devices.find((d) => d.device_id === args[0]) || null;
    }
    if (sql.startsWith("INSERT INTO devices")) {
      const [device_id, owner_user_id, device_secret_hash, name, claimed_at, created_at] = args;
      this.devices.push({
        device_id,
        owner_user_id,
        device_secret_hash,
        name,
        mcp_device_id: null,
        mcp_endpoint_url: null,
        claimed_at,
        last_seen_at: null,
        created_at,
      });
      return null;
    }
    if (sql.includes("FROM devices WHERE device_id = ?")) {
      return this.devices.find((d) => d.device_id === args[0]) || null;
    }
    if (sql.startsWith("UPDATE devices SET name = ?, mcp_device_id = ?, mcp_endpoint_url = ?")) {
      const d = this.devices.find((x) => x.device_id === args[3] && x.owner_user_id === args[4]);
      if (d) {
        d.name = args[0];
        d.mcp_device_id = args[1];
        d.mcp_endpoint_url = args[2];
      }
      return null;
    }
    if (sql.startsWith("UPDATE devices SET mcp_device_id = ? WHERE device_id = ?")) {
      const d = this.devices.find((x) => x.device_id === args[1]);
      if (d) {
        d.mcp_device_id = args[0];
      }
      return null;
    }
    // Schedules
    if (sql.includes("FROM schedules WHERE device_id = ? AND kind = ?")) {
      return this.schedules.filter((s) => s.device_id === args[0] && s.kind === args[1]);
    }
    if (sql.includes("FROM schedules WHERE device_id = ? AND enabled = 1")) {
      return this.schedules.filter((s) => s.device_id === args[0] && s.enabled === 1);
    }
    if (sql.includes("FROM schedules WHERE device_id = ?")) {
      return this.schedules.filter((s) => s.device_id === args[0]);
    }
    if (sql.startsWith("INSERT INTO schedules")) {
      const [id, device_id, kind, title, payload_json, enabled, updated_at] = args;
      this.schedules.push({ id, device_id, kind, title, payload_json, enabled, version: 1, updated_at });
      return null;
    }
    if (sql.includes("FROM schedules WHERE id = ? AND device_id = ?")) {
      return this.schedules.find((s) => s.id === args[0] && s.device_id === args[1]) || null;
    }
    if (sql.startsWith("UPDATE schedules SET kind = ?")) {
      const [kind, title, payload_json, enabled, version, updated_at, id, device_id] = args;
      const s = this.schedules.find((x) => x.id === id && x.device_id === device_id);
      if (s) Object.assign(s, { kind, title, payload_json, enabled, version, updated_at });
      return null;
    }
    if (sql.startsWith("DELETE FROM schedules WHERE id = ? AND device_id = ?")) {
      this.schedules = this.schedules.filter((s) => !(s.id === args[0] && s.device_id === args[1]));
      return null;
    }
    // Memories
    if (sql.startsWith("DELETE FROM user_memories WHERE id = ? AND device_id = ?")) {
      this.user_memories = this.user_memories.filter((m) => !(m.id === args[0] && m.device_id === args[1]));
      return null;
    }
    if (sql.startsWith("UPDATE user_memories SET sync_status = 'pending_link'")) {
      for (const m of this.user_memories) {
        if (m.device_id === args[0]) {
          m.sync_status = "pending_link";
          m.last_error = null;
        }
      }
      return null;
    }
    if (sql.startsWith("UPDATE user_memories SET mcp_tool_id = ?, sync_status = 'synced'")) {
      for (const m of this.user_memories) {
        if (m.device_id === args[2]) {
          m.mcp_tool_id = args[0];
          m.sync_status = "synced";
          m.last_error = null;
          m.synced_at = args[1];
        }
      }
      return null;
    }
    if (sql.startsWith("UPDATE user_memories SET sync_status = 'failed'")) {
      for (const m of this.user_memories) {
        if (m.device_id === args[1]) {
          m.sync_status = "failed";
          m.last_error = args[0];
          m.retry_count += 1;
        }
      }
      return null;
    }
    if (sql.startsWith("UPDATE user_memories SET category = ?")) {
      const [category, content, enabled, updated_at, id, device_id] = args;
      const m = this.user_memories.find((x) => x.id === id && x.device_id === device_id);
      if (m) Object.assign(m, { category, content, enabled, sync_status: "pending", updated_at });
      return null;
    }
    if (sql.startsWith("INSERT INTO user_memories")) {
      const [id, user_id, device_id, category, content, enabled, updated_at] = args;
      this.user_memories.push({
        id,
        user_id,
        device_id,
        category,
        content,
        enabled,
        mcp_tool_id: null,
        sync_status: "pending",
        last_error: null,
        retry_count: 0,
        updated_at,
        synced_at: null,
      });
      return null;
    }
    if (sql.includes("FROM user_memories WHERE device_id = ?")) {
      const list = this.user_memories.filter((m) => m.device_id === args[0]);
      return mode === "all" ? list : list[0] || null;
    }
    if (sql.includes("FROM user_memories WHERE id = ?")) {
      if (args.length === 2) {
        return this.user_memories.find((m) => m.id === args[0] && m.device_id === args[1]) || null;
      }
      return this.user_memories.find((m) => m.id === args[0]) || null;
    }
    if (sql.startsWith("DELETE FROM voice_transcripts WHERE device_id=")) {
      return null;
    }
    throw new Error(`Unhandled SQL in MockPhase2D1: ${sql}`);
  }
}

async function callApi(env, path, { method = "GET", body = null, headers = {}, fetchImpl } = {}) {
  const req = new Request(`https://deskbot-api.chotdiy.store${path}`, {
    method,
    headers: { "Content-Type": "application/json", ...headers },
    body: body ? JSON.stringify(body) : undefined,
  });
  const resp = await handleNemoApiRequest(req, env, {
    isValidDeviceId: (id) => /^[a-zA-Z0-9_-]{3,24}$/.test(id),
    verifyDeviceAuth: async (r, e) => r.headers.get("Authorization") === `Bearer ${e.DEVICE_PAIR_SECRET}`,
    fetchImpl,
    logEvent: () => {},
  });
  return { status: resp.status, data: await resp.json() };
}

async function setupUserAndClaimedDevice(env) {
  const userA = (
    await callApi(env, "/api/v1/auth/register", {
      method: "POST",
      body: { email: "owner@chotdiy.store", password: "Password123!" },
    })
  ).data;
  const userB = (
    await callApi(env, "/api/v1/auth/register", {
      method: "POST",
      body: { email: "other@chotdiy.store", password: "Password123!" },
    })
  ).data;

  const pair = (
    await callApi(env, "/device/pairing-code", {
      method: "POST",
      headers: { Authorization: `Bearer ${TEST_DEVICE_SECRET}` },
      body: { device_id: "deskbot-01" },
    })
  ).data;

  await callApi(env, "/api/v1/devices/claim", {
    method: "POST",
    headers: { Authorization: `Bearer ${userA.access_token}` },
    body: { code: pair.code, name: "Nemo" },
  });

  return { tokenA: userA.access_token, tokenB: userB.access_token };
}

test("Phase 2 Schedules CRUD + bundle supports all 6 kinds and enforces ownership", async () => {
  const db = new MockPhase2D1();
  const env = { NEMO_DB: db, NEMO_JWT_SECRET: TEST_JWT_SECRET, DEVICE_PAIR_SECRET: TEST_DEVICE_SECRET };
  const { tokenA, tokenB } = await setupUserAndClaimedDevice(env);

  const kinds = [
    { kind: "timer", title: "Pomodoro 25p", payload: { timer_min: 25 } },
    { kind: "alarm", title: "Thức dậy", payload: { hour: 7, minute: 0, days_mask: 127 } },
    { kind: "reminder", title: "Uống nước", payload: { hour: 15, minute: 30 } },
    { kind: "daily_plan", title: "Đọc sách tối", payload: { hour: 21, minute: 0 } },
    { kind: "timetable", title: "Tiết 1: Toán", payload: { weekday: 1, hour: 7, minute: 30 } },
    { kind: "event", title: "Sinh nhật bạn", payload: { date: "2026-12-20", hour: 19, minute: 0 } },
  ];

  const createdIds = [];
  for (const item of kinds) {
    const res = await callApi(env, "/api/v1/devices/deskbot-01/schedules", {
      method: "POST",
      headers: { Authorization: `Bearer ${tokenA}` },
      body: item,
    });
    assert.equal(res.status, 201);
    createdIds.push(res.data.item.id);
  }

  // Non-owner blocked with 403
  const forbidden = await callApi(env, "/api/v1/devices/deskbot-01/schedules", {
    headers: { Authorization: `Bearer ${tokenB}` },
  });
  assert.equal(forbidden.status, 403);

  // Filter by kind
  const alarms = await callApi(env, "/api/v1/devices/deskbot-01/schedules?kind=alarm", {
    headers: { Authorization: `Bearer ${tokenA}` },
  });
  assert.equal(alarms.data.items.length, 1);

  // Update first schedule bumps version
  const upd = await callApi(env, `/api/v1/devices/deskbot-01/schedules/${createdIds[0]}`, {
    method: "PUT",
    headers: { Authorization: `Bearer ${tokenA}` },
    body: { title: "Pomodoro 30p", enabled: false },
  });
  assert.equal(upd.status, 200);
  assert.equal(upd.data.item.version, 2);
  assert.equal(upd.data.item.enabled, false);

  // Bundle only returns enabled items (5 remaining enabled)
  const bundle = await callApi(env, "/api/v1/devices/deskbot-01/schedules/bundle", {
    headers: { Authorization: `Bearer ${tokenA}` },
  });
  assert.equal(bundle.data.items.length, 5);

  // Delete one
  const del = await callApi(env, `/api/v1/devices/deskbot-01/schedules/${createdIds[1]}`, {
    method: "DELETE",
    headers: { Authorization: `Bearer ${tokenA}` },
  });
  assert.equal(del.status, 200);
});

test("Phase 2 Memories auto-sync to https://mcp.chotdiy.store with retry on failure", async () => {
  const db = new MockPhase2D1();
  const env = {
    NEMO_DB: db,
    NEMO_JWT_SECRET: TEST_JWT_SECRET,
    DEVICE_PAIR_SECRET: TEST_DEVICE_SECRET,
    MCP_HUB_API_KEY: "mcp-test-key",
  };
  const { tokenA } = await setupUserAndClaimedDevice(env);

  // 1. Before linking mcp_device_id -> stored as pending_link
  const m1 = await callApi(env, "/api/v1/devices/deskbot-01/memories", {
    method: "POST",
    headers: { Authorization: `Bearer ${tokenA}` },
    body: { category: "profile", content: "Chủ nhân tên Minh Tâm" },
  });
  assert.equal(m1.status, 201);
  assert.equal(m1.data.memory.sync_status, "pending_link");
  assert.equal(m1.data.mcp_sync.reason, "pending_link");

  // Simulate verified server-side binding.
  db.devices[0].mcp_device_id = "dev_xiaozhi_01";

  const mcpCalls = [];
  const okFetch = async (url, init) => {
    mcpCalls.push({ url, method: init.method, apiKey: init.headers["X-API-Key"], body: JSON.parse(init.body) });
    if (init.method === "PUT") return new Response("Not found", { status: 404 });
    return new Response(JSON.stringify({ ok: true }), { status: 200 });
  };

  const m2 = await callApi(env, "/api/v1/devices/deskbot-01/memories", {
    method: "POST",
    headers: { Authorization: `Bearer ${tokenA}` },
    body: { category: "preference", content: "Thích uống cà phê đen" },
    fetchImpl: okFetch,
  });
  assert.equal(m2.status, 201);
  assert.equal(m2.data.mcp_sync.ok, true);
  assert.equal(m2.data.memory.sync_status, "synced");
  assert.equal(mcpCalls.length, 3);
  assert.equal(mcpCalls[0].apiKey, "mcp-test-key");
  assert.match(mcpCalls[1].body.handler_content, /Minh Tâm/);
  assert.match(mcpCalls[1].body.handler_content, /cà phê đen/);

  // 3. Delete m1 -> triggers MCP re-sync removing m1 content
  let lastSyncedText = "";
  const updateFetch = async (url, init) => {
    const parsed = JSON.parse(init.body);
    if (parsed.handler_content) lastSyncedText = parsed.handler_content;
    return new Response(JSON.stringify({ ok: true }), { status: 200 });
  };
  const delRes = await callApi(env, `/api/v1/devices/deskbot-01/memories/${m1.data.memory.id}`, {
    method: "DELETE",
    headers: { Authorization: `Bearer ${tokenA}` },
    fetchImpl: updateFetch,
  });
  assert.equal(delRes.status, 200);
  assert.doesNotMatch(lastSyncedText, /Minh Tâm/);
  assert.match(lastSyncedText, /cà phê đen/);

  // 4. Simulate MCP server 500 -> marks failed, then manual /memories/sync recovers
  const failFetch = async () => new Response("Upstream down", { status: 500 });
  const failUpd = await callApi(env, `/api/v1/devices/deskbot-01/memories/${m2.data.memory.id}`, {
    method: "PUT",
    headers: { Authorization: `Bearer ${tokenA}` },
    body: { content: "Thích trà đào" },
    fetchImpl: failFetch,
  });
  assert.equal(failUpd.status, 200);
  assert.equal(failUpd.data.memory.sync_status, "failed");
  assert.equal(failUpd.data.memory.retry_count, 1);

  const retryOk = await callApi(env, "/api/v1/devices/deskbot-01/memories/sync", {
    method: "POST",
    headers: { Authorization: `Bearer ${tokenA}` },
    fetchImpl: updateFetch,
  });
  assert.equal(retryOk.status, 200);
  assert.equal(retryOk.data.mcp_sync.ok, true);
  assert.match(lastSyncedText, /Thích trà đào/);
});

test("Phase 2 never auto-links a single Hub device or exposes it in /memories/mcp-devices", async () => {
  const db = new MockPhase2D1();
  const env = {
    NEMO_DB: db,
    NEMO_JWT_SECRET: TEST_JWT_SECRET,
    DEVICE_PAIR_SECRET: TEST_DEVICE_SECRET,
    MCP_HUB_API_KEY: "mcp-test-key",
  };
  const { tokenA } = await setupUserAndClaimedDevice(env);

  const mockFetch = async (url, init) => {
    if (url.endsWith("/api/devices")) {
      return new Response(JSON.stringify([{ id: "dev_auto_99", name: "Nemo Desk" }]), { status: 200 });
    }
    if (init.method === "PUT") return new Response("Not found", { status: 404 });
    return new Response(JSON.stringify({ ok: true }), { status: 200 });
  };

  // List available MCP devices
  const listRes = await callApi(env, "/api/v1/devices/deskbot-01/memories/mcp-devices", {
    headers: { Authorization: `Bearer ${tokenA}` },
    fetchImpl: mockFetch,
  });
  assert.equal(listRes.status, 200);
  assert.deepEqual(listRes.data.devices, []);
  const memRes = await callApi(env, "/api/v1/devices/deskbot-01/memories", {
    method: "POST",
    headers: { Authorization: `Bearer ${tokenA}` },
    body: { category: "profile", content: "Tôi làm kỹ sư phần mềm" },
    fetchImpl: mockFetch,
  });
  assert.equal(memRes.status, 201);
  assert.equal(memRes.data.memory.sync_status, "pending_link");
  assert.equal(memRes.data.mcp_sync.reason, "pending_link");

  const getRes = await callApi(env, "/api/v1/devices/deskbot-01/memories", {
    headers: { Authorization: `Bearer ${tokenA}` },
    fetchImpl: mockFetch,
  });
  assert.equal(getRes.status, 200);
  assert.equal(getRes.data.mcp_device_id, null);
});

test("Unbinding requires disabling only this device's memory tool before releasing ownership",async()=>{
  const db=new MockPhase2D1();
  const env={NEMO_DB:db,NEMO_JWT_SECRET:TEST_JWT_SECRET,DEVICE_PAIR_SECRET:TEST_DEVICE_SECRET,MCP_HUB_API_KEY:'test'};
  const {tokenA}=await setupUserAndClaimedDevice(env);
  db.devices[0].mcp_device_id='hub-a';
  const remove=(status)=>callApi(env,'/api/v1/devices/deskbot-01',{
    method:'DELETE',headers:{Authorization:'Bearer '+tokenA},
    fetchImpl:async(url,init)=>{
      assert.equal(url,'https://mcp.chotdiy.store/api/devices/hub-a/tools/nemo_memory_deskbot-01');
      assert.deepEqual(JSON.parse(init.body),{is_enabled:false});
      return new Response('{}',{status});
    }
  });
  assert.equal((await remove(503)).status,502);
  assert.ok(db.devices[0].owner_user_id);
  assert.equal((await remove(200)).status,200);
  assert.equal(db.devices[0].owner_user_id,null);
});
