// Staging-only rollback drill planner & safety guard.
// Hard-refuses production identifiers. Does NOT execute remote commands.
import { readFileSync } from "node:fs";
import { resolve, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import { stripJsonComments } from "./validate_staging_config.mjs";

const PROD_FORBIDDEN = new Set([
  "deskbot-cloud",
  "deskbot-nemo-db",
  "fd21b724-b1cb-4e33-a185-24a67219f462",
  "deskbot-sd-staging",
  "deskbot.chotdiy.store",
  "deskbot-api.chotdiy.store",
  "nemo.chotdiy.store",
]);

export function buildStagingRollbackPlan(wranglerConfig) {
  const stg = wranglerConfig?.env?.staging;
  if (!stg) {
    throw new Error("Missing env.staging configuration");
  }
  const prod = wranglerConfig;
  const prodIds = new Set([
    ...PROD_FORBIDDEN,
    prod.name,
    ...(prod.d1_databases || []).flatMap((d) => [d.database_name, d.database_id]),
    ...(prod.r2_buckets || []).map((b) => b.bucket_name),
    ...(prod.routes || []).map((r) => (typeof r === "string" ? r : r.pattern)),
  ].filter(Boolean));

  const targets = [
    stg.name,
    ...(stg.d1_databases || []).flatMap((d) => [d.database_name, d.database_id]),
    ...(stg.r2_buckets || []).map((b) => b.bucket_name),
    ...(stg.routes || []).map((r) => (typeof r === "string" ? r : r.pattern)),
  ].filter(Boolean);

  for (const t of targets) {
    if (prodIds.has(t)) {
      throw new Error(`REFUSED: rollback target matches forbidden production identifier: ${t}`);
    }
  }

  const d1Name = stg.d1_databases[0].database_name;
  const stgHost = (typeof stg.routes[0] === "string" ? stg.routes[0] : stg.routes[0].pattern);

  return {
    environment: "staging",
    worker: stg.name,
    d1_database: d1Name,
    health_url: `https://${stgHost}/health`,
    dry_run: true,
    steps: [
      {
        id: "1_pre_migration_backup",
        component: "d1",
        command: `npx wrangler d1 export ${d1Name} --env staging --remote --output backup_staging_pre_rollback.sql`,
        note: "Always export staging D1 before migration or destructive drill; never target production DB.",
      },
      {
        id: "2_worker_rollback",
        component: "worker",
        command: "npx wrangler rollback --env staging",
        note: "Reverts Worker code only; connected D1/R2 data is NOT rolled back automatically.",
      },
      {
        id: "3_gateway_mock_revert",
        component: "voice_gateway",
        command: "NEMO_PROVIDER=mock NEMO_HOST=127.0.0.1 NEMO_PORT=18080 python3 -m nemo_gateway.server",
        note: "Reverts staging Gateway to mock mode (or stop container to trigger XiaoZhi fallback check).",
      },
      {
        id: "4_verify_v2_off_and_health",
        component: "verification",
        command: `curl -fsS https://${stgHost}/health`,
        note: "Confirm cf_access_configured=true, storage=r2, and graphics_v2 default_runtime_v2='OFF'.",
      },
    ],
  };
}

function main() {
  const here = dirname(fileURLToPath(import.meta.url));
  const cloudRoot = resolve(here, "..");
  const raw = readFileSync(resolve(cloudRoot, "wrangler.jsonc"), "utf8");
  const cfg = JSON.parse(stripJsonComments(raw));
  const plan = buildStagingRollbackPlan(cfg);
  console.log(JSON.stringify(plan, null, 2));
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main();
}
