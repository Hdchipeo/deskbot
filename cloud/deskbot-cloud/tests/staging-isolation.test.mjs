import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { resolve, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import {
  stripJsonComments,
  parseEnvFile,
  validateStagingIsolation,
} from "../scripts/validate_staging_config.mjs";
import { buildStagingRollbackPlan } from "../scripts/staging_rollback_drill.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const cloudRoot = resolve(here, "..");
const repoRoot = resolve(cloudRoot, "..", "..");

function loadFixtures() {
  const wranglerConfig = JSON.parse(
    stripJsonComments(readFileSync(resolve(cloudRoot, "wrangler.jsonc"), "utf8")),
  );
  const gatewayEnvVars = parseEnvFile(
    readFileSync(resolve(repoRoot, "services/nemo-voice-gateway/.env.staging.example"), "utf8"),
  );
  const migrationsDir = resolve(cloudRoot, "migrations");
  return { wranglerConfig, gatewayEnvVars, migrationsDir };
}

test("repo wrangler.jsonc env.staging & gateway template pass dry-run isolation", () => {
  const res = validateStagingIsolation({ ...loadFixtures(), strictProvisioned: false });
  assert.equal(res.ok, true, res.errors.join("; "));
  assert.equal(res.errors.length, 0);
});

test("strictProvisioned rejects placeholder D1 ID and CF_ACCESS_AUD (each and combined)", () => {
  const { wranglerConfig, gatewayEnvVars, migrationsDir } = loadFixtures();

  const bothPlaceholders = structuredClone(wranglerConfig);
  bothPlaceholders.env.staging.d1_databases[0].database_id = "00000000-0000-0000-0000-000000000000";
  bothPlaceholders.env.staging.vars.CF_ACCESS_AUD = "STAGING_CF_ACCESS_AUD_PENDING_APPROVAL";
  const dryBoth = validateStagingIsolation({
    wranglerConfig: bothPlaceholders,
    gatewayEnvVars,
    migrationsDir,
    strictProvisioned: false,
  });
  assert.equal(dryBoth.ok, true, dryBoth.errors.join("; "));
  assert.equal(dryBoth.warnings.length, 2);
  const strictBoth = validateStagingIsolation({
    wranglerConfig: bothPlaceholders,
    gatewayEnvVars,
    migrationsDir,
    strictProvisioned: true,
  });
  assert.equal(strictBoth.ok, false);
  assert.ok(strictBoth.errors.some((e) => e.includes("database_id")));
  assert.ok(strictBoth.errors.some((e) => e.includes("CF_ACCESS_AUD")));

  const d1Only = structuredClone(wranglerConfig);
  d1Only.env.staging.d1_databases[0].database_id = "00000000-0000-0000-0000-000000000000";
  d1Only.env.staging.vars.CF_ACCESS_AUD = "staging-access-aud-fixture-valid";
  const strictD1 = validateStagingIsolation({
    wranglerConfig: d1Only,
    gatewayEnvVars,
    migrationsDir,
    strictProvisioned: true,
  });
  assert.equal(strictD1.ok, false);
  assert.ok(strictD1.errors.some((e) => e.includes("database_id")));
  assert.equal(strictD1.errors.some((e) => e.includes("CF_ACCESS_AUD")), false);

  const audOnly = structuredClone(wranglerConfig);
  audOnly.env.staging.d1_databases[0].database_id = "11111111-2222-3333-4444-555555555555";
  audOnly.env.staging.vars.CF_ACCESS_AUD = "STAGING_CF_ACCESS_AUD_PENDING_APPROVAL";
  const strictAud = validateStagingIsolation({
    wranglerConfig: audOnly,
    gatewayEnvVars,
    migrationsDir,
    strictProvisioned: true,
  });
  assert.equal(strictAud.ok, false);
  assert.equal(strictAud.errors.some((e) => e.includes("database_id")), false);
  assert.ok(strictAud.errors.some((e) => e.includes("CF_ACCESS_AUD")));
});

test("strictProvisioned accepts fully provisioned isolated staging config", () => {
  const { wranglerConfig, gatewayEnvVars, migrationsDir } = loadFixtures();
  const provisioned = structuredClone(wranglerConfig);
  provisioned.env.staging.d1_databases[0].database_id = "11111111-2222-3333-4444-555555555555";
  provisioned.env.staging.vars.CF_ACCESS_AUD = "staging-access-aud-fixture-valid";
  const res = validateStagingIsolation({
    wranglerConfig: provisioned,
    gatewayEnvVars,
    migrationsDir,
    strictProvisioned: true,
  });
  assert.equal(res.ok, true, res.errors.join("; "));
  assert.equal(res.errors.length, 0);
  assert.equal(res.warnings.length, 0);
});

test("validator rejects collisions with production D1, R2, route, AUD, and live Gemini default", () => {
  const { wranglerConfig, gatewayEnvVars, migrationsDir } = loadFixtures();
  const badCfg = structuredClone(wranglerConfig);
  badCfg.env.staging.name = badCfg.name;
  badCfg.env.staging.d1_databases[0].database_id = badCfg.d1_databases[0].database_id;
  badCfg.env.staging.r2_buckets[0].bucket_name = badCfg.r2_buckets[0].bucket_name;
  badCfg.env.staging.routes[0].pattern = badCfg.routes[0].pattern;
  badCfg.env.staging.vars.CF_ACCESS_AUD = badCfg.vars.CF_ACCESS_AUD;
  const badGw = {
    ...gatewayEnvVars,
    NEMO_PROVIDER: "gemini",
    NEMO_HOST: "0.0.0.0",
    NEMO_LIVE_CONFIRM: "YES",
    NEMO_DEVICE_ALLOWLIST: "DB-001",
  };
  const res = validateStagingIsolation({
    wranglerConfig: badCfg,
    gatewayEnvVars: badGw,
    migrationsDir,
  });
  assert.equal(res.ok, false);
  assert.ok(res.errors.some((e) => e.includes("name")));
  assert.ok(res.errors.some((e) => e.includes("D1 database_id")));
  assert.ok(res.errors.some((e) => e.includes("R2 bucket")));
  assert.ok(res.errors.some((e) => e.includes("route collides")));
  assert.ok(res.errors.some((e) => e.includes("CF_ACCESS_AUD")));
  assert.ok(res.errors.some((e) => e.includes("mock")));
  assert.ok(res.errors.some((e) => e.includes("loopback")));
  assert.ok(res.errors.some((e) => e.includes("NEMO_LIVE_CONFIRM")));
  assert.ok(res.errors.some((e) => e.includes("production/hardware")));
});

test("staging rollback drill outputs safe dry-run plan and refuses production targets", () => {
  const { wranglerConfig } = loadFixtures();
  const plan = buildStagingRollbackPlan(wranglerConfig);
  assert.equal(plan.environment, "staging");
  assert.equal(plan.dry_run, true);
  assert.equal(plan.worker, "deskbot-cloud-staging");
  assert.equal(plan.steps.length, 4);

  const badCfg = structuredClone(wranglerConfig);
  badCfg.env.staging.d1_databases[0].database_id = "fd21b724-b1cb-4e33-a185-24a67219f462";
  assert.throws(() => buildStagingRollbackPlan(badCfg), /REFUSED/);
});

test("M3.1 §5: worker /health reports env and gates staging-nemo redirect to staging", () => {
  const workerSrc = readFileSync(resolve(cloudRoot, "src/worker.mjs"), "utf8");
  assert.match(workerSrc, /env\.FLEET_ENV === "staging" && url\.hostname === "staging-nemo\.chotdiy\.store"/);
  assert.match(workerSrc, /env:\s*env\.FLEET_ENV \|\| "production"/);
  assert.equal(/url\.hostname === "staging-nemo\.chotdiy\.store"/.test(workerSrc.replace(/env\.FLEET_ENV === "staging" && url\.hostname === "staging-nemo\.chotdiy\.store"/, "")), false);
});

test("M3.1 §5: staging CORS origins are allowed ONLY when FLEET_ENV === 'staging'", async () => {
  const { handleNemoApiRequest } = await import("../src/nemo_api.mjs");
  const req = () => new Request("https://staging-api.chotdiy.store/api/v1/auth/me", {
    method: "OPTIONS",
    headers: { Origin: "https://staging-nemo.chotdiy.store" },
  });
  const stgResp = await handleNemoApiRequest(req(), { FLEET_ENV: "staging" });
  assert.equal(stgResp.status, 204);
  assert.equal(stgResp.headers.get("Access-Control-Allow-Origin"), "https://staging-nemo.chotdiy.store");

  const prodResp = await handleNemoApiRequest(req(), { FLEET_ENV: "production" });
  assert.equal(prodResp.status, 204);
  assert.equal(prodResp.headers.get("Access-Control-Allow-Origin"), null);
});

test("M3.1 §5: staging voice preview & policy fail closed instead of hitting prod voice.chotdiy.store", async () => {
  const { handleOwnerVoicePreview } = await import("../src/nemo_voice_api.mjs");
  let fetchCalled = false;
  const origFetch = globalThis.fetch;
  globalThis.fetch = async () => {
    fetchCalled = true;
    throw new Error("should not call fetch");
  };
  try {
    // Use non-trial voice 'Aoede' to reach the Gateway origin resolution path.
    const resp = await handleOwnerVoicePreview(
      new Request("https://staging-api.chotdiy.store/api/v1/voice/preview?voice=Aoede&language=vi-VN"),
      {
        FLEET_ENV: "staging",
        VOICE_GATEWAY_SHARED_SECRET: "s".repeat(32),
      },
    );
    assert.equal(resp.status, 503);
    assert.equal(fetchCalled, false);
  } finally {
    globalThis.fetch = origFetch;
  }
});
