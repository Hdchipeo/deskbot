// Validates isolated Cloudflare Worker + D1/R2/DO + Voice Gateway staging config.
// Zero network calls, zero secret output. Exits non-zero on any isolation breach.
import { readFileSync, readdirSync, existsSync } from "node:fs";
import { resolve, dirname } from "node:path";
import { fileURLToPath } from "node:url";

const SENTINEL_D1_ID = "00000000-0000-0000-0000-000000000000";
const EXPECTED_MIGRATIONS = [
  "0001_init_nemo_app.sql",
  "0002_device_credentials.sql",
  "0003_owner_scope.sql",
  "0004_privacy.sql",
  "0005_nemo_ota.sql",
  "0006_nemo_voice_gateway.sql",
  "0007_voice_transcripts.sql",
  "0008_voice_custom_prompt.sql",
  "0009_google_oauth.sql",
  "0010_voice_owner_scope.sql",
  "0011_voice_studio.sql",
  "0012_graphics_v2_staging.sql",
];

export function stripJsonComments(text) {
  let out = "";
  let inString = false;
  let escape = false;
  for (let i = 0; i < text.length; i++) {
    const ch = text[i];
    const next = text[i + 1];
    if (inString) {
      out += ch;
      if (escape) {
        escape = false;
      } else if (ch === "\\") {
        escape = true;
      } else if (ch === '"') {
        inString = false;
      }
      continue;
    }
    if (ch === '"') {
      inString = true;
      out += ch;
      continue;
    }
    if (ch === "/" && next === "/") {
      while (i < text.length && text[i] !== "\n") i++;
      out += "\n";
      continue;
    }
    if (ch === "/" && next === "*") {
      i += 2;
      while (i < text.length && !(text[i] === "*" && text[i + 1] === "/")) i++;
      i++;
      continue;
    }
    out += ch;
  }
  return out;
}

export function parseEnvFile(text) {
  const vars = {};
  for (const rawLine of text.split(/\r?\n/)) {
    const line = rawLine.trim();
    if (!line || line.startsWith("#")) continue;
    const eq = line.indexOf("=");
    if (eq <= 0) continue;
    const key = line.slice(0, eq).trim();
    const val = line.slice(eq + 1).trim();
    vars[key] = val;
  }
  return vars;
}

function getRoutes(cfg) {
  return (cfg?.routes || []).map((r) => (typeof r === "string" ? r : r?.pattern)).filter(Boolean);
}

function getD1Entries(cfg) {
  return (cfg?.d1_databases || []).map((d) => ({
    binding: d.binding,
    name: d.database_name,
    id: d.database_id,
  }));
}

function getR2Names(cfg) {
  return (cfg?.r2_buckets || []).map((b) => b.bucket_name).filter(Boolean);
}

export function validateStagingIsolation({
  wranglerConfig,
  gatewayEnvVars,
  migrationsDir,
  strictProvisioned = false,
}) {
  const errors = [];
  const warnings = [];
  const prod = wranglerConfig || {};
  const stg = prod?.env?.staging;

  if (!stg) {
    return { ok: false, errors: ["Missing env.staging in wrangler.jsonc"], warnings };
  }

  // Worker name isolation
  if (!stg.name || stg.name === prod.name) {
    errors.push(`env.staging.name (${stg.name}) must differ from production name (${prod.name})`);
  }

  // Observability (logs + traces required)
  if (stg.observability?.enabled !== true) {
    errors.push("env.staging.observability.enabled must be true");
  }
  if (stg.observability?.traces?.enabled !== true) {
    errors.push("env.staging.observability.traces.enabled must be true");
  }

  // Route isolation
  const prodRoutes = new Set(getRoutes(prod));
  const stgRoutes = getRoutes(stg);
  if (stgRoutes.length === 0) {
    errors.push("env.staging.routes must define dedicated staging hostnames");
  }
  for (const r of stgRoutes) {
    if (prodRoutes.has(r)) {
      errors.push(`env.staging route collides with production route: ${r}`);
    }
  }

  // Environment marker & Access AUD isolation
  if (stg.vars?.FLEET_ENV !== "staging") {
    errors.push(`env.staging.vars.FLEET_ENV must be "staging" (got ${stg.vars?.FLEET_ENV})`);
  }
  const stgAud = stg.vars?.CF_ACCESS_AUD || "";
  if (!stgAud) {
    errors.push("env.staging.vars.CF_ACCESS_AUD must be set");
  } else if (stgAud === prod.vars?.CF_ACCESS_AUD) {
    errors.push("env.staging.vars.CF_ACCESS_AUD must not reuse production Access AUD");
  } else if (stgAud.includes("PENDING_APPROVAL")) {
    const msg = "env.staging.vars.CF_ACCESS_AUD is a pending placeholder (awaiting Bro approval)";
    if (strictProvisioned) errors.push(msg);
    else warnings.push(msg);
  }

  // D1 isolation
  const prodD1Names = new Set(getD1Entries(prod).map((d) => d.name));
  const prodD1Ids = new Set(getD1Entries(prod).map((d) => d.id));
  const stgD1 = getD1Entries(stg);
  if (stgD1.length === 0) {
    errors.push("env.staging.d1_databases must declare NEMO_DB");
  }
  for (const d of stgD1) {
    if (prodD1Names.has(d.name)) {
      errors.push(`env.staging D1 database_name collides with production: ${d.name}`);
    }
    if (prodD1Ids.has(d.id)) {
      errors.push(`env.staging D1 database_id collides with production: ${d.id}`);
    }
    if (!d.id || d.id === SENTINEL_D1_ID) {
      const msg = "env.staging D1 database_id is unprovisioned sentinel (awaiting Bro approval)";
      if (strictProvisioned) errors.push(msg);
      else warnings.push(msg);
    }
  }

  // R2 isolation
  const prodR2 = new Set(getR2Names(prod));
  const stgR2 = getR2Names(stg);
  if (stgR2.length === 0) {
    errors.push("env.staging.r2_buckets must declare isolated staging buckets");
  }
  for (const b of stgR2) {
    if (prodR2.has(b)) {
      errors.push(`env.staging R2 bucket collides with production: ${b}`);
    }
  }

  // Durable Object binding present
  const hasDo = (stg.durable_objects?.bindings || []).some(
    (b) => b.name === "DESKBOT_DO" && b.class_name === "DeskbotSessionDO",
  );
  if (!hasDo) {
    errors.push("env.staging.durable_objects must bind DESKBOT_DO -> DeskbotSessionDO");
  }

  // Migrations 0001..0012 verification
  if (migrationsDir) {
    if (!existsSync(migrationsDir)) {
      errors.push(`Migrations directory missing: ${migrationsDir}`);
    } else {
      const files = readdirSync(migrationsDir).filter((f) => f.endsWith(".sql")).sort();
      for (const expected of EXPECTED_MIGRATIONS) {
        if (!files.includes(expected)) {
          errors.push(`Missing expected additive migration: ${expected}`);
        }
      }
      const m12Path = resolve(migrationsDir, "0012_graphics_v2_staging.sql");
      if (existsSync(m12Path)) {
        const m12 = readFileSync(m12Path, "utf8");
        if (!/default_runtime_v2\s+TEXT\s+NOT\s+NULL\s+DEFAULT\s+'OFF'/i.test(m12)) {
          errors.push("0012_graphics_v2_staging.sql must keep default_runtime_v2 DEFAULT 'OFF'");
        }
        if (!/CREATE\s+TRIGGER\s+graphics_v2_clear_owner_state/i.test(m12)) {
          errors.push("0012_graphics_v2_staging.sql must define graphics_v2_clear_owner_state trigger");
        }
      }
    }
  }

  // Voice Gateway staging env template checks
  if (gatewayEnvVars) {
    if (gatewayEnvVars.NEMO_PROVIDER !== "mock") {
      errors.push(`Gateway staging default NEMO_PROVIDER must be "mock" (got ${gatewayEnvVars.NEMO_PROVIDER})`);
    }
    if (gatewayEnvVars.NEMO_HOST !== "127.0.0.1") {
      errors.push(`Gateway staging default NEMO_HOST must be loopback 127.0.0.1 (got ${gatewayEnvVars.NEMO_HOST})`);
    }
    if (gatewayEnvVars.GEMINI_API_KEY) {
      errors.push("Gateway staging example must not set GEMINI_API_KEY");
    }
    if (gatewayEnvVars.NEMO_LIVE_CONFIRM === "YES") {
      errors.push("Gateway staging example must not enable NEMO_LIVE_CONFIRM=YES by default");
    }
    const maxSec = Number(gatewayEnvVars.NEMO_MAX_SECONDS);
    const idleSec = Number(gatewayEnvVars.NEMO_IDLE_SECONDS);
    const maxConc = Number(gatewayEnvVars.NEMO_MAX_CONCURRENT_SESSIONS);
    if (!Number.isFinite(maxSec) || maxSec <= 0 || maxSec > 300) {
      errors.push(`Gateway NEMO_MAX_SECONDS must be 1..300 (got ${gatewayEnvVars.NEMO_MAX_SECONDS})`);
    }
    if (!Number.isFinite(idleSec) || idleSec <= 0 || idleSec > 60) {
      errors.push(`Gateway NEMO_IDLE_SECONDS must be 1..60 (got ${gatewayEnvVars.NEMO_IDLE_SECONDS})`);
    }
    if (!Number.isFinite(maxConc) || maxConc < 1 || maxConc > 50) {
      errors.push(`Gateway NEMO_MAX_CONCURRENT_SESSIONS must be 1..50 (got ${gatewayEnvVars.NEMO_MAX_CONCURRENT_SESSIONS})`);
    }
    const allow = (gatewayEnvVars.NEMO_DEVICE_ALLOWLIST || "").split(",").map((s) => s.trim()).filter(Boolean);
    if (allow.length === 0) {
      errors.push("Gateway staging NEMO_DEVICE_ALLOWLIST must restrict synthetic test devices");
    }
    if (allow.some((id) => /^db-?001$/i.test(id) || /^deskbot-01$/i.test(id))) {
      errors.push("Gateway staging NEMO_DEVICE_ALLOWLIST must not include production/hardware device IDs by default");
    }
  }

  return { ok: errors.length === 0, errors, warnings };
}

function main() {
  const args = new Set(process.argv.slice(2));
  const strictProvisioned = args.has("--strict-provisioned");
  const here = dirname(fileURLToPath(import.meta.url));
  const cloudRoot = resolve(here, "..");
  const repoRoot = resolve(cloudRoot, "..", "..");

  const wranglerRaw = readFileSync(resolve(cloudRoot, "wrangler.jsonc"), "utf8");
  const wranglerConfig = JSON.parse(stripJsonComments(wranglerRaw));
  const gwRaw = readFileSync(
    resolve(repoRoot, "services", "nemo-voice-gateway", ".env.staging.example"),
    "utf8",
  );
  const gatewayEnvVars = parseEnvFile(gwRaw);
  const migrationsDir = resolve(cloudRoot, "migrations");

  const result = validateStagingIsolation({
    wranglerConfig,
    gatewayEnvVars,
    migrationsDir,
    strictProvisioned,
  });

  console.log(JSON.stringify({
    mode: strictProvisioned ? "strict-provisioned" : "dry-run",
    ...result,
  }, null, 2));

  if (!result.ok) {
    process.exit(1);
  }
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main();
}
