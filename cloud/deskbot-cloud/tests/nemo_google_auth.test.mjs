import test from "node:test";
import assert from "node:assert/strict";

import { handleNemoApiRequest } from "../src/nemo_api.mjs";
import { serveNemoWebApp } from "../src/static_assets.mjs";
import { clearGoogleJwksCache, sanitizeReturnTo, verifyGoogleIdToken } from "../src/nemo_google_auth.mjs";

const TEST_JWT_SECRET = "nemo-google-oauth-jwt-secret-2026";
const TEST_CLIENT_ID = "123456789-abc.apps.googleusercontent.com";
const TEST_CLIENT_SECRET = "test-google-client-secret-value";

function b64url(input) {
  const bytes = input instanceof Uint8Array ? input : new TextEncoder().encode(input);
  let bin = "";
  for (let i = 0; i < bytes.length; i++) bin += String.fromCharCode(bytes[i]);
  return btoa(bin).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "");
}

async function createRsaTestSigner() {
  const pair = await crypto.subtle.generateKey(
    {
      name: "RSASSA-PKCS1-v1_5",
      modulusLength: 2048,
      publicExponent: new Uint8Array([1, 0, 1]),
      hash: "SHA-256",
    },
    true,
    ["sign", "verify"],
  );
  const pubJwk = await crypto.subtle.exportKey("jwk", pair.publicKey);
  pubJwk.kid = "test-kid-1";
  const signIdToken = async (claims) => {
    const header = b64url(JSON.stringify({ alg: "RS256", typ: "JWT", kid: "test-kid-1" }));
    const payload = b64url(JSON.stringify(claims));
    const signingInput = `${header}.${payload}`;
    const sig = new Uint8Array(
      await crypto.subtle.sign("RSASSA-PKCS1-v1_5", pair.privateKey, new TextEncoder().encode(signingInput)),
    );
    return `${signingInput}.${b64url(sig)}`;
  };
  const jwksKeys = new Map([["test-kid-1", pair.publicKey]]);
  return { pubJwk, signIdToken, jwksKeys };
}

class MockGoogleD1 {
  constructor() {
    this.users = [];
    this.refresh_tokens = [];
    this.oauth_exchange_codes = [];
    this.devices = [];
    this.pairing_codes = [];
  }
  prepare(sql) {
    const norm = sql.replace(/\s+/g, " ").trim();
    const self = this;
    let bound = [];
    return {
      bind(...args) {
        bound = args;
        return this;
      },
      async first() {
        return self.exec(norm, bound, "first");
      },
      async all() {
        return { results: self.exec(norm, bound, "all") };
      },
      async run() {
        self.exec(norm, bound, "run");
        return { success: true };
      },
    };
  }
  async batch(stmts) {
    for (const s of stmts) await s.run();
    return [];
  }
  exec(sql, args) {
    if (sql.startsWith("SELECT id, email, display_name, avatar_url, auth_provider, created_at FROM users WHERE google_sub = ?")) {
      return this.users.find((u) => u.google_sub === args[0]) || null;
    }
    if (sql.startsWith("SELECT id, email, display_name, avatar_url, auth_provider, created_at FROM users WHERE email = ?")) {
      return this.users.find((u) => u.email === args[0]) || null;
    }
    if (sql.startsWith("SELECT id, email, display_name, avatar_url, auth_provider, created_at FROM users WHERE id = ?")) {
      const u = this.users.find((x) => x.id === args[0]);
      return u
        ? {
            id: u.id,
            email: u.email,
            display_name: u.display_name,
            avatar_url: u.avatar_url,
            auth_provider: u.auth_provider,
            created_at: u.created_at,
          }
        : null;
    }
    if (sql.startsWith("INSERT INTO users (id, email, password_hash, display_name, google_sub, avatar_url, auth_provider")) {
      const [id, email, password_hash, display_name, google_sub, avatar_url, created_at, updated_at] = args;
      this.users.push({
        id,
        email,
        password_hash,
        display_name,
        google_sub,
        avatar_url,
        auth_provider: "google",
        created_at,
        updated_at,
      });
      return null;
    }
    if (sql.startsWith("UPDATE users SET google_sub = ?, display_name = ?, avatar_url = ?, updated_at = ? WHERE id = ?")) {
      const [google_sub, display_name, avatar_url, updated_at, id] = args;
      const u = this.users.find((x) => x.id === id);
      if (u) Object.assign(u, { google_sub, display_name, avatar_url, updated_at });
      return null;
    }
    if (sql.startsWith("UPDATE users SET avatar_url = ?, updated_at = ? WHERE id = ?")) {
      const [avatar_url, updated_at, id] = args;
      const u = this.users.find((x) => x.id === id);
      if (u) Object.assign(u, { avatar_url, updated_at });
      return null;
    }
    if (sql.startsWith("INSERT INTO oauth_exchange_codes")) {
      const [code_hash, user_id, device_label, expires_at, created_at] = args;
      this.oauth_exchange_codes.push({ code_hash, user_id, device_label, expires_at, used_at: null, created_at });
      return null;
    }
    if (sql.startsWith("UPDATE oauth_exchange_codes SET used_at = ?")) {
      const [used_at, code_hash, nowSec] = args;
      const row = this.oauth_exchange_codes.find(
        (c) => c.code_hash === code_hash && c.used_at === null && c.expires_at > nowSec,
      );
      if (!row) return null;
      row.used_at = used_at;
      return { user_id: row.user_id, device_label: row.device_label };
    }
    if (sql.startsWith("INSERT INTO refresh_tokens")) {
      const [id, user_id, token_hash, device_label, expires_at, created_at] = args;
      this.refresh_tokens.push({ id, user_id, token_hash, device_label, expires_at, revoked_at: null, created_at });
      return null;
    }
    if (sql.startsWith("SELECT email, password_hash FROM users WHERE id=?")) {
      const u = this.users.find((x) => x.id === args[0]);
      return u ? { email: u.email, password_hash: u.password_hash } : null;
    }
    if (sql.startsWith("SELECT device_id,owner_user_id,ownership_version,mcp_device_id FROM devices")) {
      return [];
    }
    if (sql.startsWith("DELETE FROM users WHERE id=?")) {
      this.users = this.users.filter((u) => u.id !== args[0]);
      return null;
    }
    return null;
  }
}

test("sanitizeReturnTo only allows relative /app paths", () => {
  assert.equal(sanitizeReturnTo("/app"), "/app/");
  assert.equal(sanitizeReturnTo("/app/"), "/app/");
  assert.equal(sanitizeReturnTo("/app/pair"), "/app/pair");
  assert.equal(sanitizeReturnTo("https://evil.example/app/"), "/app/");
  assert.equal(sanitizeReturnTo("//evil.example/app/"), "/app/");
  assert.equal(sanitizeReturnTo("/other"), "/app/");
});

test("providers endpoint reflects Google OAuth configuration and CORS allows nemo.chotdiy.store", async () => {
  const db = new MockGoogleD1();
  const resOff = await handleNemoApiRequest(
    new Request("https://nemo.chotdiy.store/api/v1/auth/providers", {
      headers: { Origin: "https://nemo.chotdiy.store" },
    }),
    { NEMO_DB: db, NEMO_JWT_SECRET: TEST_JWT_SECRET },
  );
  assert.equal(resOff.status, 200);
  assert.equal(resOff.headers.get("Access-Control-Allow-Origin"), "https://nemo.chotdiy.store");
  assert.deepEqual(await resOff.json(), { ok: true, email_password: true, google: { enabled: false } });

  const resOn = await handleNemoApiRequest(
    new Request("https://nemo.chotdiy.store/api/v1/auth/providers"),
    {
      NEMO_DB: db,
      NEMO_JWT_SECRET: TEST_JWT_SECRET,
      GOOGLE_CLIENT_ID: TEST_CLIENT_ID,
      GOOGLE_CLIENT_SECRET: TEST_CLIENT_SECRET,
    },
  );
  assert.deepEqual(await resOn.json(), { ok: true, email_password: true, google: { enabled: true } });
});

test("full Google OAuth start -> callback -> one-time exchange -> replay rejected -> Google account delete", async () => {
  clearGoogleJwksCache();
  const signer = await createRsaTestSigner();
  const db = new MockGoogleD1();
  const env = {
    NEMO_DB: db,
    NEMO_JWT_SECRET: TEST_JWT_SECRET,
    GOOGLE_CLIENT_ID: TEST_CLIENT_ID,
    GOOGLE_CLIENT_SECRET: TEST_CLIENT_SECRET,
  };

  // 1. Start redirects to Google with HttpOnly nonce cookie
  const startRes = await handleNemoApiRequest(
    new Request("https://nemo.chotdiy.store/api/v1/auth/google/start?return_to=/app/"),
    env,
  );
  assert.equal(startRes.status, 302);
  const googleAuthUrl = new URL(startRes.headers.get("Location"));
  assert.equal(googleAuthUrl.origin, "https://accounts.google.com");
  assert.equal(googleAuthUrl.searchParams.get("client_id"), TEST_CLIENT_ID);
  assert.equal(
    googleAuthUrl.searchParams.get("redirect_uri"),
    "https://nemo.chotdiy.store/api/v1/auth/google/callback",
  );
  const state = googleAuthUrl.searchParams.get("state");
  const setCookie = startRes.headers.get("Set-Cookie");
  assert.match(setCookie, /nemo_oauth_state=/);
  const cookieHeader = setCookie.split(";")[0];

  // 2. Callback with missing/wrong CSRF cookie fails safely
  const badCb = await handleNemoApiRequest(
    new Request(`https://nemo.chotdiy.store/api/v1/auth/google/callback?code=abc&state=${encodeURIComponent(state)}`),
    env,
  );
  assert.equal(badCb.status, 302);
  assert.match(badCb.headers.get("Location"), /oauth_error=invalid_state/);

  // 3. Valid callback exchanges code, verifies RS256 ID token, creates Google user & emits one-time code
  const nowSec = Math.floor(Date.now() / 1000);
  const idToken = await signer.signIdToken({
    iss: "https://accounts.google.com",
    aud: TEST_CLIENT_ID,
    sub: "google-sub-12345",
    email: "NemoUser@gmail.com",
    email_verified: true,
    name: "Nemo Owner",
    picture: "https://lh3.googleusercontent.com/avatar.png",
    exp: nowSec + 300,
  });

  const deps = {
    jwksKeys: signer.jwksKeys,
    fetchImpl: async (url) => {
      assert.equal(url, "https://oauth2.googleapis.com/token");
      return new Response(JSON.stringify({ id_token: idToken }), {
        status: 200,
        headers: { "Content-Type": "application/json" },
      });
    },
  };

  const cbRes = await handleNemoApiRequest(
    new Request(
      `https://nemo.chotdiy.store/api/v1/auth/google/callback?code=google_auth_code&state=${encodeURIComponent(state)}`,
      { headers: { Cookie: cookieHeader } },
    ),
    env,
    deps,
  );
  assert.equal(cbRes.status, 302);
  const appRedirect = new URL(cbRes.headers.get("Location"), "https://nemo.chotdiy.store");
  assert.equal(appRedirect.pathname, "/app/");
  const oneTimeCode = appRedirect.searchParams.get("oauth_code");
  assert.ok(oneTimeCode && oneTimeCode.startsWith("nemo_oc_"));

  // 4. Exchange one-time code returns JWT + refresh + Google profile
  const exRes = await handleNemoApiRequest(
    new Request("https://nemo.chotdiy.store/api/v1/auth/google/exchange", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ code: oneTimeCode, device_label: "web" }),
    }),
    env,
  );
  assert.equal(exRes.status, 200);
  const exData = await exRes.json();
  assert.equal(exData.ok, true);
  assert.equal(exData.user.email, "nemouser@gmail.com");
  assert.equal(exData.user.auth_provider, "google");
  assert.ok(exData.access_token && exData.refresh_token);

  // 5. Replaying the same one-time code fails with 401
  const replayRes = await handleNemoApiRequest(
    new Request("https://nemo.chotdiy.store/api/v1/auth/google/exchange", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ code: oneTimeCode }),
    }),
    env,
  );
  assert.equal(replayRes.status, 401);

  // 6. Google-only account delete requires matching email + DELETE
  const badDel = await handleNemoApiRequest(
    new Request("https://nemo.chotdiy.store/api/v1/account/delete", {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        Authorization: `Bearer ${exData.access_token}`,
      },
      body: JSON.stringify({ email: "wrong@gmail.com", confirm: "DELETE" }),
    }),
    env,
  );
  assert.equal(badDel.status, 403);

  const okDel = await handleNemoApiRequest(
    new Request("https://nemo.chotdiy.store/api/v1/account/delete", {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        Authorization: `Bearer ${exData.access_token}`,
      },
      body: JSON.stringify({ email: "nemouser@gmail.com", confirm: "DELETE" }),
    }),
    env,
  );
  assert.equal(okDel.status, 200);
  assert.equal(db.users.length, 0);
});

test("verifyGoogleIdToken rejects unverified email or wrong audience", async () => {
  const signer = await createRsaTestSigner();
  const nowSec = Math.floor(Date.now() / 1000);
  const unverified = await signer.signIdToken({
    iss: "https://accounts.google.com",
    aud: TEST_CLIENT_ID,
    sub: "sub-1",
    email: "a@gmail.com",
    email_verified: false,
    exp: nowSec + 300,
  });
  const r1 = await verifyGoogleIdToken(unverified, TEST_CLIENT_ID, { jwksKeys: signer.jwksKeys });
  assert.equal(r1.ok, false);

  const wrongAud = await signer.signIdToken({
    iss: "https://accounts.google.com",
    aud: "other-client.apps.googleusercontent.com",
    sub: "sub-1",
    email: "a@gmail.com",
    email_verified: true,
    exp: nowSec + 300,
  });
  const r2 = await verifyGoogleIdToken(wrongAud, TEST_CLIENT_ID, { jwksKeys: signer.jwksKeys });
  assert.equal(r2.ok, false);
});

test("serveNemoWebApp redirects /app, serves SPA fallback, and leaves non-/app paths untouched", async () => {
  const seen = [];
  const env = {
    ASSETS: {
      fetch: async (req) => {
        const p = new URL(req.url).pathname;
        seen.push(p);
        if (p === "/app/index.html" || p === "/app/main.dart.js") {
          return new Response(`ok:${p}`, { status: 200 });
        }
        return new Response("not found", { status: 404 });
      },
    },
  };

  assert.equal(await serveNemoWebApp(new Request("https://nemo.chotdiy.store/api/v1/auth/me"), env), null);
  const redir = await serveNemoWebApp(new Request("https://nemo.chotdiy.store/app"), env);
  assert.equal(redir.status, 302);
  assert.equal(redir.headers.get("Location"), "https://nemo.chotdiy.store/app/");

  const spa = await serveNemoWebApp(new Request("https://nemo.chotdiy.store/app/pair"), env);
  assert.equal(spa.status, 200);
  assert.equal(await spa.text(), "ok:/app/index.html");
  assert.equal(spa.headers.get("Cache-Control"), "no-cache");

  const missAsset = await serveNemoWebApp(new Request("https://nemo.chotdiy.store/app/missing.js"), env);
  assert.equal(missAsset.status, 404);
  assert.ok(seen.includes("/app/index.html"));
});

test("DB-001 beta PWA has an independent mount and stays unavailable in staging", async () => {
  const origin = "https://nemo.chotdiy.store";
  const stable = "/app/index.html";
  const beta = "/app/db001-beta/index.html";
  const request = path => new Request(new URL(path, origin));
  const assets = deployed => ({
    fetch: async req => {
      const path = new URL(req.url).pathname;
      return new Response(path, { status: path === stable || (deployed && path === beta) ? 200 : 404 });
    },
  });

  assert.equal(sanitizeReturnTo("/app/db001-beta/"), "/app/db001-beta/");
  const redirect = await serveNemoWebApp(request("/app/db001-beta?oauth_code=fixture"), {});
  assert.equal(redirect.headers.get("Location"), origin + "/app/db001-beta/?oauth_code=fixture");
  const env = { ASSETS: assets(true) };
  const betaApp = await serveNemoWebApp(request("/app/db001-beta/pair"), env);
  assert.equal(await betaApp.text(), beta);
  assert.equal(betaApp.headers.get("Cache-Control"), "no-cache");
  assert.equal(await (await serveNemoWebApp(request("/app/pair"), env)).text(), stable);
  assert.equal((await serveNemoWebApp(request("/app/db001-beta/missing.js"), env)).status, 404);
  assert.equal((await serveNemoWebApp(request("/app/db001-beta/"), { ASSETS: assets(false) })).status, 404);
  assert.equal((await serveNemoWebApp(request("/app/db001-beta/"), { ...env, FLEET_ENV: "staging" })).status, 404);
});
