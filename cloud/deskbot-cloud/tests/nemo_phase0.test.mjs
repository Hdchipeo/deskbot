import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";

import {
  validateEmail,
  validatePassword,
  hashPassword,
  verifyPassword,
  signAccessJwt,
  verifyAccessJwt,
  generateRefreshToken,
  hashOpaqueToken,
} from "../src/nemo_auth.mjs";
import {
  memoryToolIdForDevice,
  buildMemoryHandlerContent,
  syncDeviceMemoryTool,
} from "../src/mcp_hub_client.mjs";

const TEST_JWT_SECRET = "nemo-phase0-test-jwt-secret-key-2026";

test("email and password validation enforces bounds", () => {
  assert.deepEqual(validateEmail("  MinhTam@Example.COM "), {
    ok: true,
    email: "minhtam@example.com",
  });
  assert.equal(validateEmail("not-an-email").ok, false);
  assert.equal(validatePassword("short").ok, false);
  assert.equal(validatePassword("validPass123").ok, true);
});

test("PBKDF2 password hashing uses unique salts and verifies accurately", async () => {
  const h1 = await hashPassword("NemoRobot!2026");
  const h2 = await hashPassword("NemoRobot!2026");

  assert.notEqual(h1, h2);
  assert.match(h1, /^pbkdf2_sha256\$100000\$[0-9a-f]{32}\$[0-9a-f]{64}$/);
  assert.equal(await verifyPassword("NemoRobot!2026", h1), true);
  assert.equal(await verifyPassword("WrongPassword", h1), false);
  assert.equal(await verifyPassword("NemoRobot!2026", "pbkdf2_sha256$100000$bad$bad"), false);
});

test("HS256 JWT signing, verification, expiry, and tamper rejection", async () => {
  const now = 1765659000;
  const tok = await signAccessJwt(
    TEST_JWT_SECRET,
    { sub: "usr_01", email: "user@example.com" },
    900,
    now,
  );
  const verified = await verifyAccessJwt(TEST_JWT_SECRET, tok, now + 60);
  assert.equal(verified?.sub, "usr_01");
  assert.equal(verified?.email, "user@example.com");

  assert.equal(await verifyAccessJwt(TEST_JWT_SECRET, tok, now + 900), null);
  assert.equal(await verifyAccessJwt(TEST_JWT_SECRET, tok + "x", now + 60), null);
  assert.equal(await verifyAccessJwt("another-secret-key-0123456789", tok, now + 60), null);
});

test("refresh token generation and SHA-256 hashing are deterministic", async () => {
  const t1 = generateRefreshToken();
  const t2 = generateRefreshToken();
  assert.notEqual(t1, t2);
  assert.match(t1, /^nemo_rt_[0-9a-f]{64}$/);

  const d1 = await hashOpaqueToken(t1);
  const d2 = await hashOpaqueToken(t1);
  assert.equal(d1, d2);
  assert.match(d1, /^[0-9a-f]{64}$/);
});

test("D1 Phase 0 migration defines all 6 core tables and wrangler.jsonc binds NEMO_DB", () => {
  const sql = fs.readFileSync(
    new URL("../migrations/0001_init_nemo_app.sql", import.meta.url),
    "utf8",
  );
  for (const table of [
    "users",
    "refresh_tokens",
    "devices",
    "pairing_codes",
    "schedules",
    "user_memories",
  ]) {
    assert.match(sql, new RegExp(`CREATE TABLE IF NOT EXISTS ${table}\\b`));
  }

  const wrangler = JSON.parse(fs.readFileSync(new URL("../wrangler.jsonc", import.meta.url), "utf8"));
  assert.equal(wrangler.d1_databases?.[0]?.binding, "NEMO_DB");
});

test("buildMemoryHandlerContent formats enabled memories by Vietnamese category", () => {
  const emptyText = buildMemoryHandlerContent([], "2026-12-14T00:00:00Z");
  assert.match(emptyText, /chưa lưu thông tin ghi nhớ/);

  const populated = buildMemoryHandlerContent(
    [
      { category: "profile", content: "Tên Minh Tâm", enabled: 1 },
      { category: "preference", content: "Thích cà phê đen", enabled: true },
      { category: "note", content: "Đã tắt", enabled: 0 },
    ],
    "2026-12-14T00:00:00Z",
  );
  assert.match(populated, /\[Hồ sơ\] Tên Minh Tâm/);
  assert.match(populated, /\[Sở thích\] Thích cà phê đen/);
  assert.doesNotMatch(populated, /Đã tắt/);
});

test("syncDeviceMemoryTool updates existing tool via PUT and sends X-API-Key", async () => {
  const calls = [];
  const mockFetch = async (url, init) => {
    calls.push({ url, method: init.method, headers: init.headers, body: JSON.parse(init.body) });
    return new Response(JSON.stringify({ id: "nemo_memory_deskbot-01" }), { status: 200 });
  };

  const res = await syncDeviceMemoryTool({
    baseUrl: "https://mcp.chotdiy.store/",
    apiKey: "secret-mcp-key",
    deviceId: "deskbot-01",
    memories: [{ category: "fact", content: "Nhà ở Quận 7" }],
    fetchImpl: mockFetch,
  });

  assert.deepEqual(res, {
    ok: true,
    toolId: "nemo_memory_deskbot-01",
    action: "updated",
    enabledOnDevice: false,
  });
  assert.equal(calls.length, 1);
  assert.equal(calls[0].method, "PUT");
  assert.equal(calls[0].url, "https://mcp.chotdiy.store/api/tools/nemo_memory_deskbot-01");
  assert.equal(calls[0].headers["X-API-Key"], "secret-mcp-key");
  assert.match(calls[0].body.handler_content, /\[Thông tin\] Nhà ở Quận 7/);
});

test("syncDeviceMemoryTool creates tool on 404 and enables it on linked mcpDeviceId", async () => {
  const calls = [];
  const mockFetch = async (url, init) => {
    calls.push({ url, method: init.method, body: JSON.parse(init.body) });
    if (init.method === "PUT") {
      return new Response("Not found", { status: 404 });
    }
    return new Response(JSON.stringify({ ok: true }), { status: 200 });
  };

  const res = await syncDeviceMemoryTool({
    apiKey: "secret-mcp-key",
    deviceId: "deskbot-02",
    mcpDeviceId: "dev_abc123",
    memories: [{ category: "routine", content: "Ngủ lúc 23h" }],
    fetchImpl: mockFetch,
  });

  assert.deepEqual(res, {
    ok: true,
    toolId: memoryToolIdForDevice("deskbot-02"),
    action: "created",
    enabledOnDevice: true,
  });
  assert.equal(calls.length, 3);
  assert.equal(calls[0].method, "PUT");
  assert.equal(calls[1].method, "POST");
  assert.equal(calls[1].url, "https://mcp.chotdiy.store/api/tools");
  assert.equal(calls[1].body.execution_type, "prompt_template");
  assert.equal(calls[2].url, "https://mcp.chotdiy.store/api/devices/dev_abc123/tools/nemo_memory_deskbot-02");
  assert.deepEqual(calls[2].body, { is_enabled: true });
});

test("syncDeviceMemoryTool surfaces server errors cleanly", async () => {
  const mockFetch = async () => new Response("Internal error", { status: 500 });
  const res = await syncDeviceMemoryTool({
    deviceId: "deskbot-01",
    memories: [],
    fetchImpl: mockFetch,
  });
  assert.equal(res.ok, false);
  assert.equal(res.status, 500);
  assert.match(res.error, /Internal error/);
});
