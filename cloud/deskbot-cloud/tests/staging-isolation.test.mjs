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
  assert.ok(res.warnings.length >= 2, "expected pending provisioning warnings in dry-run");
});

test("strictProvisioned rejects placeholder D1 ID and CF_ACCESS_AUD", () => {
  const res = validateStagingIsolation({ ...loadFixtures(), strictProvisioned: true });
  assert.equal(res.ok, false);
  assert.ok(res.errors.some((e) => e.includes("database_id")));
  assert.ok(res.errors.some((e) => e.includes("CF_ACCESS_AUD")));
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
