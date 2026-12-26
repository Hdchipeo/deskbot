import test from "node:test";
import assert from "node:assert/strict";

import { handleNemoApiRequest, verifyNemoWsAuth } from "../src/nemo_api.mjs";

const TEST_JWT_SECRET = "nemo-phase1-jwt-secret-key-2026";
const TEST_DEVICE_SECRET = "nemo-device-pair-secret-2026";

class MockD1Statement {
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

class MockD1Database {
  constructor() {
    this.users = [];
    this.refresh_tokens = [];
    this.devices = [];
    this.pairing_codes = [];
  }
  prepare(sql) {
    return new MockD1Statement(this, sql);
  }
  exec(sql, args, mode) {
    if (sql.startsWith("SELECT owner_user_id, ownership_version FROM devices WHERE device_id = ?")) {
      const row = this.devices.find((d) => d.device_id === args[0]);
      return row ? { owner_user_id: row.owner_user_id } : null;
    }
    if (sql.startsWith("SELECT id FROM users WHERE email = ?")) {
      return this.users.find((u) => u.email === args[0]) || null;
    }
    if (sql.startsWith("INSERT INTO users")) {
      const [id, email, password_hash, display_name, created_at, updated_at] = args;
      this.users.push({ id, email, password_hash, display_name, created_at, updated_at });
      return null;
    }
    if (sql.startsWith("SELECT id, email, password_hash, display_name, created_at FROM users WHERE email = ?")) {
      return this.users.find((u) => u.email === args[0]) || null;
    }
    if (sql.startsWith("SELECT id, email, display_name, created_at FROM users WHERE id = ?")) {
      const u = this.users.find((x) => x.id === args[0]);
      return u
        ? { id: u.id, email: u.email, display_name: u.display_name, created_at: u.created_at }
        : null;
    }
    if (sql.startsWith("INSERT INTO refresh_tokens")) {
      const [id, user_id, token_hash, device_label, expires_at, created_at] = args;
      this.refresh_tokens.push({
        id,
        user_id,
        token_hash,
        device_label,
        expires_at,
        revoked_at: null,
        created_at,
      });
      return null;
    }
    if (sql.includes("FROM refresh_tokens rt JOIN users u")) {
      const rt = this.refresh_tokens.find((r) => r.token_hash === args[0]);
      if (!rt) return null;
      const u = this.users.find((x) => x.id === rt.user_id);
      if (!u) return null;
      return {
        rt_id: rt.id,
        user_id: rt.user_id,
        device_label: rt.device_label,
        expires_at: rt.expires_at,
        revoked_at: rt.revoked_at,
        email: u.email,
        display_name: u.display_name,
      };
    }
    if (sql.startsWith("UPDATE refresh_tokens SET revoked_at = ? WHERE id = ?")) {
      const rt = this.refresh_tokens.find((r) => r.id === args[1]);
      if (rt) rt.revoked_at = args[0];
      return null;
    }
    if (sql.startsWith("UPDATE refresh_tokens SET revoked_at = ? WHERE token_hash = ?")) {
      for (const rt of this.refresh_tokens) {
        if (rt.token_hash === args[1] && rt.revoked_at === null) {
          rt.revoked_at = args[0];
        }
      }
      return null;
    }
    if (sql.startsWith("INSERT INTO device_operations")) return {ticket:args[0]};
    if (sql.startsWith("DELETE FROM device_operations")) return null;
    if (sql.startsWith("INSERT INTO pairing_codes")) {
      const [code, device_id, expires_at, created_at] = args;
      this.pairing_codes.push({
        code,
        device_id,
        expires_at,
        claimed_by_user_id: null,
        claimed_at: null,
        created_at,
      });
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
    if (sql.startsWith("UPDATE devices SET owner_user_id = ?, name = ?, claimed_at = ? WHERE device_id = ?")) {
      const d = this.devices.find((x) => x.device_id === args[3]);
      if (d) {
        d.owner_user_id = args[0];
        d.name = args[1];
        d.claimed_at = args[2];
      }
      return null;
    }
    if (sql.includes("FROM devices WHERE owner_user_id = ?")) {
      const list = this.devices.filter((d) => d.owner_user_id === args[0]);
      return mode === "all" ? list : list[0] || null;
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
    if (sql.startsWith("UPDATE devices SET owner_user_id = NULL, claimed_at = NULL")) {
      const d = this.devices.find((x) => x.device_id === args[0] && x.owner_user_id === args[1]);
      if (d) {
        d.owner_user_id = null;
        d.claimed_at = null;
      }
      return null;
    }
    if (sql.startsWith("DELETE FROM voice_transcripts WHERE device_id=")) {
      return null;
    }
    throw new Error(`Unhandled SQL in MockD1Database: ${sql}`);
  }
}

function makeEnv(db) {
  return {
    NEMO_DB: db,
    NEMO_JWT_SECRET: TEST_JWT_SECRET,
    DEVICE_PAIR_SECRET: TEST_DEVICE_SECRET,
    DESKBOT_DO: {
      getByName(deviceId) {
        return {
          async disconnectClients() {},
          async getStatus() {
            return { deviceId, online: true, lastSeen: 1765660000000 };
          },
        };
      },
    },
  };
}

const deps = {
  isValidDeviceId: (id) => /^[a-zA-Z0-9_-]{3,24}$/.test(id),
  verifyDeviceAuth: async (req, env) =>
    req.headers.get("Authorization") === `Bearer ${env.DEVICE_PAIR_SECRET}`,
  logEvent: () => {},
};

async function callApi(env, path, { method = "GET", body = null, headers = {} } = {}) {
  const req = new Request(`https://deskbot-api.chotdiy.store${path}`, {
    method,
    headers: {
      "Content-Type": "application/json",
      ...headers,
    },
    body: body ? JSON.stringify(body) : undefined,
  });
  const resp = await handleNemoApiRequest(req, env, deps);
  const data = await resp.json();
  return { status: resp.status, data };
}

test("Phase 1 Auth flow: register, duplicate 409, login, me, refresh rotation, logout", async () => {
  const db = new MockD1Database();
  const env = makeEnv(db);

  const reg = await callApi(env, "/api/v1/auth/register", {
    method: "POST",
    body: { email: "tam@chotdiy.store", password: "Password123!", display_name: "Tam" },
  });
  assert.equal(reg.status, 201);
  assert.equal(reg.data.user.email, "tam@chotdiy.store");
  assert.ok(reg.data.access_token);
  assert.ok(reg.data.refresh_token);

  const dup = await callApi(env, "/api/v1/auth/register", {
    method: "POST",
    body: { email: "TAM@chotdiy.store", password: "Password123!" },
  });
  assert.equal(dup.status, 409);

  const badLogin = await callApi(env, "/api/v1/auth/login", {
    method: "POST",
    body: { email: "tam@chotdiy.store", password: "wrong" },
  });
  assert.equal(badLogin.status, 401);

  const login = await callApi(env, "/api/v1/auth/login", {
    method: "POST",
    body: { email: "tam@chotdiy.store", password: "Password123!", device_label: "Pixel 9" },
  });
  assert.equal(login.status, 200);

  const me = await callApi(env, "/api/v1/auth/me", {
    headers: { Authorization: `Bearer ${login.data.access_token}` },
  });
  assert.equal(me.status, 200);
  assert.equal(me.data.user.display_name, "Tam");

  const ref = await callApi(env, "/api/v1/auth/refresh", {
    method: "POST",
    body: { refresh_token: login.data.refresh_token },
  });
  assert.equal(ref.status, 200);
  assert.notEqual(ref.data.refresh_token, login.data.refresh_token);

  // Reusing rotated refresh token must fail
  const reuse = await callApi(env, "/api/v1/auth/refresh", {
    method: "POST",
    body: { refresh_token: login.data.refresh_token },
  });
  assert.equal(reuse.status, 401);

  const out = await callApi(env, "/api/v1/auth/logout", {
    method: "POST",
    body: { refresh_token: ref.data.refresh_token },
  });
  assert.equal(out.status, 200);

  const afterLogout = await callApi(env, "/api/v1/auth/refresh", {
    method: "POST",
    body: { refresh_token: ref.data.refresh_token },
  });
  assert.equal(afterLogout.status, 401);
});

test("Phase 1 Device pairing, ownership isolation, and WS JWT check", async () => {
  const db = new MockD1Database();
  const env = makeEnv(db);

  const userA = (
    await callApi(env, "/api/v1/auth/register", {
      method: "POST",
      body: { email: "a@chotdiy.store", password: "Password123!" },
    })
  ).data;
  const userB = (
    await callApi(env, "/api/v1/auth/register", {
      method: "POST",
      body: { email: "b@chotdiy.store", password: "Password123!" },
    })
  ).data;

  // Device pairing-code requires device secret
  const unauthPair = await callApi(env, "/device/pairing-code", {
    method: "POST",
    body: { device_id: "deskbot-01" },
  });
  assert.equal(unauthPair.status, 401);

  const issued = await callApi(env, "/device/pairing-code", {
    method: "POST",
    headers: { Authorization: `Bearer ${TEST_DEVICE_SECRET}` },
    body: { device_id: "deskbot-01" },
  });
  assert.equal(issued.status, 200);
  assert.match(issued.data.code, /^[A-Z0-9]{6}$/);

  // User A claims device
  const claim = await callApi(env, "/api/v1/devices/claim", {
    method: "POST",
    headers: { Authorization: `Bearer ${userA.access_token}` },
    body: { code: issued.data.code, name: "Nemo Bàn Làm Việc" },
  });
  assert.equal(claim.status, 200);
  assert.equal(claim.data.device.device_id, "deskbot-01");
  assert.equal(claim.data.device.name, "Nemo Bàn Làm Việc");

  // Claiming same code twice fails
  const claimTwice = await callApi(env, "/api/v1/devices/claim", {
    method: "POST",
    headers: { Authorization: `Bearer ${userB.access_token}` },
    body: { code: issued.data.code },
  });
  assert.equal(claimTwice.status, 404);

  // User A lists, patches, checks status
  const listA = await callApi(env, "/api/v1/devices", {
    headers: { Authorization: `Bearer ${userA.access_token}` },
  });
  assert.equal(listA.status, 200);
  assert.equal(listA.data.devices.length, 1);
  assert.equal(listA.data.devices[0].online, true);

  const patchA = await callApi(env, "/api/v1/devices/deskbot-01", {
    method: "PATCH",
    headers: { Authorization: `Bearer ${userA.access_token}` },
    body: { mcp_device_id: "mcp_dev_01" },
  });
  assert.equal(patchA.status, 403);

  // User B is forbidden from User A's device APIs and WS
  const statusB = await callApi(env, "/api/v1/devices/deskbot-01/status", {
    headers: { Authorization: `Bearer ${userB.access_token}` },
  });
  assert.equal(statusB.status, 403);

  const wsB = await verifyNemoWsAuth(
    new Request("https://deskbot-api.chotdiy.store/ws/client?device=deskbot-01", {
      headers: { "Sec-WebSocket-Protocol": `bearer.${userB.access_token}` },
    }),
    env,
    "deskbot-01",
  );
  assert.equal(wsB.ok, false);
  assert.equal(wsB.status, 403);

  const wsA = await verifyNemoWsAuth(
    new Request("https://deskbot-api.chotdiy.store/ws/client?device=deskbot-01", {
      headers: { "Sec-WebSocket-Protocol": `bearer.${userA.access_token}` },
    }),
    env,
    "deskbot-01",
  );
  assert.equal(wsA.ok, true);

  // User A unbinds device
  const delA = await callApi(env, "/api/v1/devices/deskbot-01", {
    method: "DELETE",
    headers: { Authorization: `Bearer ${userA.access_token}` },
  });
  assert.equal(delA.status, 200);

  const listAfterDel = await callApi(env, "/api/v1/devices", {
    headers: { Authorization: `Bearer ${userA.access_token}` },
  });
  assert.equal(listAfterDel.data.devices.length, 0);
});
