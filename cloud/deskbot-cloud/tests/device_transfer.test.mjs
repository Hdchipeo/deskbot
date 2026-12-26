import test from "node:test";
import assert from "node:assert/strict";
import { DatabaseSync } from "node:sqlite";
import fs from "node:fs";

import { handleNemoApiRequest, releaseDeviceTransfer } from "../src/nemo_api.mjs";

function createTestEnv() {
  const db = new DatabaseSync(":memory:");
  for (const f of fs.readdirSync("migrations").sort()) {
    if (f.endsWith(".sql")) db.exec(fs.readFileSync("migrations/" + f, "utf8"));
  }
  const env = {
    NEMO_JWT_SECRET: "transfer-test-jwt-secret-key-2026",
    DASHBOARD_ADMIN_KEY: "test-admin-key-for-transfer-route",
    MCP_HUB_API_KEY: "test-hub-key",
    NEMO_DB: {
      prepare(sql) {
        const q = db.prepare(sql);
        return {
          bind(...args) {
            return {
              async run() {
                return { meta: q.run(...args) };
              },
              async first() {
                return q.get(...args) || null;
              },
              async all() {
                return { results: q.all(...args) };
              },
            };
          },
        };
      },
      async batch(list) {
        db.exec("BEGIN");
        try {
          for (const q of list) await q.run();
          db.exec("COMMIT");
        } catch (e) {
          db.exec("ROLLBACK");
          throw e;
        }
      },
    },
  };
  return { db, env };
}

function issueCode(db, code, deviceId) {
  const now = Math.floor(Date.now() / 1000);
  db.prepare(
    "INSERT INTO pairing_codes (code, device_id, expires_at, claimed_by_user_id, claimed_at, created_at) VALUES (?, ?, ?, NULL, NULL, ?)",
  ).run(code, deviceId, now + 300, now);
}

test("unlink transfer policy, specific 409 claim codes, and admin release-transfer", async () => {
  const { db, env } = createTestEnv();
  try {
    const call = (path, method = "GET", body, token = "") =>
      handleNemoApiRequest(
        new Request("https://nemo.chotdiy.store/api/v1/" + path, {
          method,
          headers: {
            "Content-Type": "application/json",
            ...(token ? { Authorization: "Bearer " + token } : {}),
          },
          body: body ? JSON.stringify(body) : undefined,
        }),
        env,
        { fetchImpl: async () => ({ ok: true }) },
      );

    const pw = "SafePass!1234";
    const owner = await (await call("auth/register", "POST", { email: "owner@example.org", password: pw })).json();
    const buyer = await (await call("auth/register", "POST", { email: "buyer@example.org", password: pw })).json();

    db.prepare(
      "INSERT INTO device_credentials (device_id, hardware_id, key_hash, key_version, state) VALUES (?, ?, ?, 1, 'active')",
    ).run("deskbot-03", "aabbccddeeff", "1".repeat(64));

    // 1. Owner claims device
    issueCode(db, "AAA111", "deskbot-03");
    const c1 = await call("devices/claim", "POST", { code: "AAA111", name: "Nemo-03" }, owner.access_token);
    assert.equal(c1.status, 200);

    // 2. Buyer trying to claim while still owned -> 409 already_claimed
    issueCode(db, "BBB222", "deskbot-03");
    const cOwned = await call("devices/claim", "POST", { code: "BBB222" }, buyer.access_token);
    assert.equal(cOwned.status, 409);
    assert.equal((await cOwned.json()).code, "already_claimed");

    // 3. Owner unlinks WITHOUT allow_transfer -> transfer_locked for buyer, owner can reclaim
    const uLock = await call("devices/deskbot-03", "DELETE", undefined, owner.access_token);
    assert.equal(uLock.status, 200);
    issueCode(db, "CCC333", "deskbot-03");
    const cLocked = await call("devices/claim", "POST", { code: "CCC333" }, buyer.access_token);
    assert.equal(cLocked.status, 409);
    assert.equal((await cLocked.json()).code, "transfer_locked");

    const cReclaim = await call("devices/claim", "POST", { code: "CCC333" }, owner.access_token);
    assert.equal(cReclaim.status, 200);

    // 4. Owner unlinks WITH allow_transfer=1 -> buyer can claim immediately
    const uTransfer = await call("devices/deskbot-03?allow_transfer=1", "DELETE", undefined, owner.access_token);
    assert.equal(uTransfer.status, 200);
    assert.equal((await uTransfer.json()).transfer_released, true);
    issueCode(db, "DDD444", "deskbot-03");
    const cBuyer = await call("devices/claim", "POST", { code: "DDD444", name: "Buyer Nemo" }, buyer.access_token);
    assert.equal(cBuyer.status, 200);

    // 5. Buyer unlinks without allow_transfer, then admin releases via releaseDeviceTransfer helper
    await call("devices/deskbot-03", "DELETE", undefined, buyer.access_token);
    issueCode(db, "EEE555", "deskbot-03");
    const cStillLocked = await call("devices/claim", "POST", { code: "EEE555" }, owner.access_token);
    assert.equal(cStillLocked.status, 409);
    assert.equal((await cStillLocked.json()).code, "transfer_locked");

    await releaseDeviceTransfer(env, "deskbot-03");
    const cAfterAdmin = await call("devices/claim", "POST", { code: "EEE555" }, owner.access_token);
    assert.equal(cAfterAdmin.status, 200);
  } finally {
    db.close();
  }
});
