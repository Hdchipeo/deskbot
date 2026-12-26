// Ownership-checked, device-isolated Graphics V2 Catalog & Staging API for Web Nemo & App.
// U1 Persistence: Uses D1 migration 0012_graphics_v2_staging.sql when env.NEMO_DB is bound
// (with an in-memory fallback for standalone unit tests) and broadcasts live updates through
// the existing DESKBOT_DO Durable Object.
//
// Invariants:
// - User (device owner): read catalog, preview metadata, enable/disable scenarios, mixer prefs, cancel.
// - Admin: draft -> validate -> publish staging -> rollback (auth.role==='admin' or X-Nemo-Admin-Key).
// - Approved-only publish gate: blocks any prop/animation still marked review_required (HTTP 422).
// - Atomic revision guard (HTTP 409) & strict device ACK matching + ownership_epoch + anti-replay (HTTP 409).
// - Rejects mock/preview ACKs outright (HTTP 400).
// - Never mutates Library50, Voice Studio state, or active firmware slots; V2 defaults strictly to OFF.

import { GRAPHICS_V2_CATALOG } from "./graphics_v2_catalog_data.mjs";

const CEILING_RING2_KIB = 271.5;
const MIN_PSRAM_RESERVE_KIB = 160.0;
const PROP_ID_RE = /^p\d{3}$/;

const _deviceStates = new Map();
const _devicePrefs = new Map();
const _ackNonces = new Set();

export function resetGraphicsV2StateForTests() {
  _deviceStates.clear();
  _devicePrefs.clear();
  _ackNonces.clear();
}

export function isProductionEnv(env) {
  const mode = String(env?.ENVIRONMENT || env?.NODE_ENV || env?.CF_ENV || "").trim().toLowerCase();
  return mode === "production" || mode === "prod";
}

export function resolveUnifiedFeatureFlags(env) {
  const voiceRaw = String(env?.VOICE_GATEWAY_ENABLED ?? "false").trim().toLowerCase();
  const gfxRaw = String(env?.GRAPHICS_V2_ENABLED ?? "false").trim().toLowerCase();
  return {
    voice_gateway_enabled: voiceRaw === "true" || voiceRaw === "1",
    graphics_v2_enabled: gfxRaw === "true" || gfxRaw === "1",
    default_runtime_v2: "OFF",
  };
}

function jsonResp(data, status = 200) {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "Cache-Control": "no-store",
    },
  });
}

async function sha256Hex(text) {
  const bytes = new TextEncoder().encode(text);
  const digest = await crypto.subtle.digest("SHA-256", bytes);
  return Array.from(new Uint8Array(digest))
    .map((b) => b.toString(16).padStart(2, "0"))
    .join("");
}

function timingSafeEqualStr(a, b) {
  const sa = String(a || "");
  const sb = String(b || "");
  if (!sa || !sb || sa.length !== sb.length) return false;
  let diff = 0;
  for (let i = 0; i < sa.length; i++) diff |= sa.charCodeAt(i) ^ sb.charCodeAt(i);
  return diff === 0;
}

export function isGraphicsAdmin(request, env, auth) {
  if (auth?.role === "admin") return true;
  const adminKey = String(env?.DASHBOARD_ADMIN_KEY || "").trim();
  const provided = String(request?.headers?.get("X-Nemo-Admin-Key") || "").trim();
  return Boolean(adminKey && provided && timingSafeEqualStr(adminKey, provided));
}

function defaultState(deviceId, ownershipEpoch) {
  return {
    schema_version: 1,
    device_id: deviceId,
    ownership_epoch: ownershipEpoch,
    state: "idle",
    revision: 0,
    active_ticket: null,
    applied_revision: null,
    applied_bundle_sha256: null,
    last_draft: null,
    last_validation: null,
    rollback_target: GRAPHICS_V2_CATALOG.rollback_manifest?.device_known_good_fallback || {
      revision: "Rev.12.1",
    },
    default_runtime_v2: "OFF",
    history: [],
  };
}

function defaultPrefs() {
  return {
    enabled_scenarios: ["s01_morning_coffee"],
    mixer: { foley: 0, character_sfx: 0, ambience: -6, voice: 0 },
    voice_duck_db: -12,
    preview_fps: 12,
  };
}

function safeParseJson(raw, fallback) {
  if (raw == null || raw === "") return fallback;
  try {
    return JSON.parse(raw);
  } catch {
    return fallback;
  }
}

function rowToState(row, deviceId, ownershipEpoch) {
  if (!row || Number(row.ownership_epoch) !== ownershipEpoch) {
    return defaultState(deviceId, ownershipEpoch);
  }
  return {
    schema_version: 1,
    device_id: deviceId,
    ownership_epoch: Number(row.ownership_epoch),
    state: String(row.state || "idle"),
    revision: Number(row.revision || 0),
    active_ticket: safeParseJson(row.active_ticket_json, null),
    applied_revision: row.applied_revision == null ? null : Number(row.applied_revision),
    applied_bundle_sha256: row.applied_bundle_sha256 || null,
    last_draft: safeParseJson(row.last_draft_json, null),
    last_validation: safeParseJson(row.last_validation_json, null),
    rollback_target: GRAPHICS_V2_CATALOG.rollback_manifest?.device_known_good_fallback || {
      revision: "Rev.12.1",
    },
    default_runtime_v2: String(row.default_runtime_v2 || "OFF"),
    history: safeParseJson(row.history_json, []),
  };
}

async function hasD1Tables(env) {
  if (!env?.NEMO_DB) return false;
  try {
    const row = await env.NEMO_DB.prepare(
      "SELECT name FROM sqlite_master WHERE type='table' AND name='graphics_v2_staging_state'",
    ).first();
    return Boolean(row?.name);
  } catch {
    return false;
  }
}

async function loadPrefs(env, useD1, deviceId, ownershipEpoch) {
  if (useD1) {
    const row = await env.NEMO_DB.prepare(
      "SELECT * FROM graphics_v2_device_prefs WHERE device_id = ?",
    ).bind(deviceId).first();
    if (!row || Number(row.ownership_epoch) !== ownershipEpoch) return defaultPrefs();
    return {
      enabled_scenarios: safeParseJson(row.enabled_scenarios_json, ["s01_morning_coffee"]),
      mixer: safeParseJson(row.mixer_json, { foley: 0, character_sfx: 0, ambience: -6, voice: 0 }),
      voice_duck_db: Number(row.voice_duck_db ?? -12),
      preview_fps: Number(row.preview_fps ?? 12),
    };
  }
  const key = `${deviceId}@${ownershipEpoch}`;
  if (!_devicePrefs.has(key)) _devicePrefs.set(key, defaultPrefs());
  return structuredClone(_devicePrefs.get(key));
}

async function savePrefs(env, useD1, deviceId, ownershipEpoch, prefs) {
  if (useD1) {
    await env.NEMO_DB.prepare(
      `INSERT INTO graphics_v2_device_prefs
         (device_id, ownership_epoch, enabled_scenarios_json, mixer_json, voice_duck_db, preview_fps, updated_at)
       VALUES (?, ?, ?, ?, ?, ?, unixepoch())
       ON CONFLICT(device_id) DO UPDATE SET
         ownership_epoch = excluded.ownership_epoch,
         enabled_scenarios_json = excluded.enabled_scenarios_json,
         mixer_json = excluded.mixer_json,
         voice_duck_db = excluded.voice_duck_db,
         preview_fps = excluded.preview_fps,
         updated_at = unixepoch()`,
    ).bind(
      deviceId,
      ownershipEpoch,
      JSON.stringify(prefs.enabled_scenarios),
      JSON.stringify(prefs.mixer),
      prefs.voice_duck_db,
      prefs.preview_fps,
    ).run();
    return;
  }
  _devicePrefs.set(`${deviceId}@${ownershipEpoch}`, prefs);
}

async function loadState(env, useD1, deviceId, ownershipEpoch) {
  if (useD1) {
    const row = await env.NEMO_DB.prepare(
      "SELECT * FROM graphics_v2_staging_state WHERE device_id = ?",
    ).bind(deviceId).first();
    return { state: rowToState(row, deviceId, ownershipEpoch), existed: Boolean(row), rawEpoch: row ? Number(row.ownership_epoch) : null };
  }
  const key = `${deviceId}@${ownershipEpoch}`;
  if (!_deviceStates.has(key)) {
    const st = defaultState(deviceId, ownershipEpoch);
    _deviceStates.set(key, structuredClone(st));
    return { state: st, existed: false, rawEpoch: ownershipEpoch };
  }
  return { state: structuredClone(_deviceStates.get(key)), existed: true, rawEpoch: ownershipEpoch };
}

/**
 * Atomic CAS update on (device_id, ownership_epoch, prevRevision).
 * Returns false on revision conflict so concurrent writers receive HTTP 409.
 */
async function commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRevision, existed, rawEpoch, nextState) {
  if (useD1) {
    if (!existed || rawEpoch !== ownershipEpoch) {
      if (existed && rawEpoch !== ownershipEpoch) {
        await env.NEMO_DB.prepare("DELETE FROM graphics_v2_staging_state WHERE device_id = ?").bind(deviceId).run();
      }
      const res = await env.NEMO_DB.prepare(
        `INSERT OR IGNORE INTO graphics_v2_staging_state
           (device_id, ownership_epoch, revision, state, active_ticket_json, applied_revision,
            applied_bundle_sha256, last_draft_json, last_validation_json, default_runtime_v2, history_json, updated_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, unixepoch())`,
      ).bind(
        deviceId,
        ownershipEpoch,
        nextState.revision,
        nextState.state,
        nextState.active_ticket ? JSON.stringify(nextState.active_ticket) : null,
        nextState.applied_revision,
        nextState.applied_bundle_sha256,
        nextState.last_draft ? JSON.stringify(nextState.last_draft) : null,
        nextState.last_validation ? JSON.stringify(nextState.last_validation) : null,
        nextState.default_runtime_v2,
        JSON.stringify(nextState.history),
      ).run();
      return Number(res?.meta?.changes || 0) === 1;
    }
    const res = await env.NEMO_DB.prepare(
      `UPDATE graphics_v2_staging_state SET
         revision = ?,
         state = ?,
         active_ticket_json = ?,
         applied_revision = ?,
         applied_bundle_sha256 = ?,
         last_draft_json = ?,
         last_validation_json = ?,
         default_runtime_v2 = ?,
         history_json = ?,
         updated_at = unixepoch()
       WHERE device_id = ? AND ownership_epoch = ? AND revision = ?`,
    ).bind(
      nextState.revision,
      nextState.state,
      nextState.active_ticket ? JSON.stringify(nextState.active_ticket) : null,
      nextState.applied_revision,
      nextState.applied_bundle_sha256,
      nextState.last_draft ? JSON.stringify(nextState.last_draft) : null,
      nextState.last_validation ? JSON.stringify(nextState.last_validation) : null,
      nextState.default_runtime_v2,
      JSON.stringify(nextState.history),
      deviceId,
      ownershipEpoch,
      prevRevision,
    ).run();
    return Number(res?.meta?.changes || 0) === 1;
  }
  const key = `${deviceId}@${ownershipEpoch}`;
  const cur = _deviceStates.get(key);
  if (cur && Number(cur.revision) !== Number(prevRevision)) return false;
  _deviceStates.set(key, structuredClone(nextState));
  return true;
}

async function claimAckNonce(env, useD1, { deviceId, fileId, revision, ownershipEpoch, sha256 }) {
  if (useD1) {
    const res = await env.NEMO_DB.prepare(
      `INSERT OR IGNORE INTO graphics_v2_ack_nonces
         (device_id, file_id, revision, ownership_epoch, sha256, applied_at)
       VALUES (?, ?, ?, ?, ?, unixepoch())`,
    ).bind(deviceId, fileId, revision, ownershipEpoch, sha256).run();
    return Number(res?.meta?.changes || 0) === 1;
  }
  const key = `${deviceId}|${fileId}|${revision}|${ownershipEpoch}`;
  if (_ackNonces.has(key)) return false;
  _ackNonces.add(key);
  return true;
}

function appendHistory(st, event, detail) {
  st.history.push({ ts_ms: Date.now(), event, ...detail });
  if (st.history.length > 100) st.history.splice(0, st.history.length - 100);
}

function checkRevision(st, expectedRevision) {
  if (expectedRevision === undefined || expectedRevision === null) return null;
  if (Number(expectedRevision) !== Number(st.revision)) {
    return jsonResp(
      {
        ok: false,
        code: "revision_conflict",
        error: `Revision conflict: expected ${expectedRevision}, current is ${st.revision}. Refresh and retry.`,
      },
      409,
    );
  }
  return null;
}

function emitDoEvent(broadcast, deviceId, event, st) {
  if (typeof broadcast !== "function") return;
  try {
    broadcast({
      type: "graphics_v2_staging",
      device_id: deviceId,
      ownership_epoch: st.ownership_epoch,
      event,
      state: st.state,
      revision: st.revision,
      applied_revision: st.applied_revision,
      default_runtime_v2: st.default_runtime_v2,
      ts_ms: Date.now(),
    });
  } catch {
    // Non-fatal broadcast error; D1 holds authoritative state for reconnect sync.
  }
}

const _propById = new Map(GRAPHICS_V2_CATALOG.props.map((p) => [p.id, p]));
const _animById = new Map(GRAPHICS_V2_CATALOG.animations.map((a) => [a.id, a]));

async function readJson(request) {
  try {
    const body = await request.json();
    return body && typeof body === "object" ? body : {};
  } catch {
    return {};
  }
}

export async function handleOwnerGraphicsV2({ request, env, auth, device, subPath, broadcast = null }) {
  const deviceId = device.device_id;
  const ownershipEpoch = Number(device.ownership_version ?? 1);
  const admin = isGraphicsAdmin(request, env, auth);
  const method = request.method;
  const flags = resolveUnifiedFeatureFlags(env);
  const useD1 = await hasD1Tables(env);
  if (!useD1 && isProductionEnv(env)) {
    return jsonResp(
      {
        ok: false,
        code: "persistence_unavailable",
        error: "D1 migration 0012_graphics_v2_staging.sql is required in production (memory fallback disabled).",
      },
      503,
    );
  }
  const persistence = useD1 ? "d1_0012" : "memory_fallback";

  if (subPath === "/graphics-v2/catalog" && method === "GET") {
    const [{ state: st }, prefs] = await Promise.all([
      loadState(env, useD1, deviceId, ownershipEpoch),
      loadPrefs(env, useD1, deviceId, ownershipEpoch),
    ]);
    return jsonResp({
      ok: true,
      device_id: deviceId,
      ownership_epoch: ownershipEpoch,
      role: admin ? "admin" : "user",
      persistence,
      feature_flags: flags,
      ...GRAPHICS_V2_CATALOG,
      device_prefs: prefs,
      staging: st,
    });
  }

  if (subPath === "/graphics-v2/prefs" && (method === "PATCH" || method === "PUT")) {
    const body = await readJson(request);
    const prefs = await loadPrefs(env, useD1, deviceId, ownershipEpoch);
    if (Array.isArray(body.enabled_scenarios)) {
      prefs.enabled_scenarios = Array.from(
        new Set(body.enabled_scenarios.map(String).filter((id) => _animById.has(id))),
      );
    }
    if (body.mixer && typeof body.mixer === "object") {
      for (const bus of ["foley", "character_sfx", "ambience", "voice"]) {
        if (typeof body.mixer[bus] === "number" && Number.isFinite(body.mixer[bus])) {
          prefs.mixer[bus] = Math.max(-36, Math.min(6, body.mixer[bus]));
        }
      }
    }
    if (typeof body.voice_duck_db === "number" && Number.isFinite(body.voice_duck_db)) {
      prefs.voice_duck_db = Math.max(-30, Math.min(0, body.voice_duck_db));
    }
    if (body.preview_fps === 12 || body.preview_fps === 30) {
      prefs.preview_fps = body.preview_fps;
    }
    await savePrefs(env, useD1, deviceId, ownershipEpoch, prefs);
    return jsonResp({ ok: true, device_id: deviceId, persistence, device_prefs: prefs });
  }

  if (subPath === "/graphics-v2/staging/status" && method === "GET") {
    const { state: st } = await loadState(env, useD1, deviceId, ownershipEpoch);
    return jsonResp({
      ok: true,
      device_id: deviceId,
      ownership_epoch: ownershipEpoch,
      role: admin ? "admin" : "user",
      persistence,
      feature_flags: flags,
      reconnect_sync: true,
      staging: st,
    });
  }

  if (subPath === "/graphics-v2/staging/cancel" && method === "POST") {
    const body = await readJson(request);
    const { state: st, existed, rawEpoch } = await loadState(env, useD1, deviceId, ownershipEpoch);
    const prevRev = st.revision;
    st.state = "cancelled";
    if (st.active_ticket) {
      st.active_ticket.status = "cancelled";
      st.active_ticket.applied = false;
    }
    appendHistory(st, "cancelled", { reason: String(body.reason || "user_or_voice_cancel"), revision: st.revision });
    const committed = await commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRev, existed, rawEpoch, st);
    if (!committed) return jsonResp({ ok: false, code: "revision_conflict", error: "Concurrent staging update detected." }, 409);
    emitDoEvent(broadcast, deviceId, "cancelled", st);
    return jsonResp({ ok: true, device_id: deviceId, persistence, staging: st });
  }

  if (subPath === "/graphics-v2/staging/ack" && method === "POST") {
    const body = await readJson(request);
    if (body.mock === true || body.preview === true || body.source === "mock" || body.source === "preview") {
      return jsonResp(
        {
          ok: false,
          code: "mock_ack_rejected",
          error: "Mock/preview ACKs are rejected on the real device ACK endpoint.",
        },
        400,
      );
    }
    const { state: st, existed, rawEpoch } = await loadState(env, useD1, deviceId, ownershipEpoch);
    const prevRev = st.revision;
    const ticket = st.active_ticket;
    if (body.ownership_epoch !== undefined && Number(body.ownership_epoch) !== ownershipEpoch) {
      appendHistory(st, "ack_rejected", { mismatches: ["ownership_epoch"], device_id: String(body.device_id || "") });
      await commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRev, existed, rawEpoch, st);
      return jsonResp(
        { ok: false, code: "ownership_epoch_mismatch", error: "Device ACK rejected: stale ownership_epoch." },
        409,
      );
    }
    if (!ticket) {
      return jsonResp({ ok: false, code: "no_pending_ticket", error: "No active staging publish awaiting ACK." }, 409);
    }
    if (st.state === "applied" && String(body.file_id || "") === ticket.file_id && Number(body.revision) === Number(ticket.revision)) {
      return jsonResp(
        { ok: false, code: "ack_replay", error: "Duplicate/replayed ACK rejected; ticket already applied." },
        409,
      );
    }
    if (st.state !== "staging_published_awaiting_ack") {
      return jsonResp({ ok: false, code: "no_pending_ticket", error: "No active staging publish awaiting ACK." }, 409);
    }
    const mismatches = [];
    if (String(body.device_id || "") !== ticket.device_id) mismatches.push("device_id");
    if (String(body.file_id || "") !== ticket.file_id) mismatches.push("file_id");
    if (String(body.dst_path || "") !== ticket.dst_path) mismatches.push("dst_path");
    if (Number(body.revision) !== Number(ticket.revision)) mismatches.push("revision");
    if (String(body.sha256 || "") !== ticket.bundle_sha256) mismatches.push("sha256");
    if (mismatches.length > 0) {
      appendHistory(st, "ack_rejected", { mismatches, device_id: String(body.device_id || "") });
      await commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRev, existed, rawEpoch, st);
      return jsonResp(
        {
          ok: false,
          code: "ack_mismatch",
          error: `Device ACK rejected (mismatched ${mismatches.join(", ")}). State remains awaiting ACK.`,
        },
        409,
      );
    }
    const nonceFresh = await claimAckNonce(env, useD1, {
      deviceId,
      fileId: ticket.file_id,
      revision: ticket.revision,
      ownershipEpoch,
      sha256: ticket.bundle_sha256,
    });
    if (!nonceFresh) {
      return jsonResp(
        { ok: false, code: "ack_replay", error: "Duplicate/replayed ACK nonce rejected." },
        409,
      );
    }
    ticket.status = "applied";
    ticket.applied = true;
    st.state = "applied";
    st.applied_revision = ticket.revision;
    st.applied_bundle_sha256 = ticket.bundle_sha256;
    appendHistory(st, "ack_accepted", { revision: ticket.revision, file_id: ticket.file_id });
    const committed = await commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRev, existed, rawEpoch, st);
    if (!committed) return jsonResp({ ok: false, code: "revision_conflict", error: "Concurrent staging update detected." }, 409);
    emitDoEvent(broadcast, deviceId, "ack_accepted", st);
    return jsonResp({ ok: true, device_id: deviceId, persistence, staging: st });
  }

  // Remaining staging routes require Admin RBAC
  if (
    method === "POST" &&
    (subPath === "/graphics-v2/staging/draft" ||
      subPath === "/graphics-v2/staging/validate" ||
      subPath === "/graphics-v2/staging/publish" ||
      subPath === "/graphics-v2/staging/rollback")
  ) {
    if (!admin) {
      return jsonResp(
        { ok: false, code: "forbidden", error: "Admin role required for authoring/publishing actions." },
        403,
      );
    }
    const body = await readJson(request);
    const { state: st, existed, rawEpoch } = await loadState(env, useD1, deviceId, ownershipEpoch);
    const prevRev = st.revision;
    const revErr = checkRevision(st, body.expected_revision);
    if (revErr) return revErr;

    if (subPath === "/graphics-v2/staging/draft") {
      const animIds = Array.from(new Set((Array.isArray(body.anim_ids) ? body.anim_ids : []).map(String).filter(Boolean))).sort();
      if (animIds.length === 0) {
        return jsonResp({ ok: false, code: "empty_selection", error: "anim_ids must be non-empty." }, 400);
      }
      const unknown = animIds.filter((id) => !_animById.has(id));
      if (unknown.length > 0) {
        return jsonResp({ ok: false, code: "unknown_anim", error: `Unknown animation IDs: ${unknown.join(", ")}` }, 400);
      }
      const propIds = new Set();
      for (const aid of animIds) {
        for (const p of _animById.get(aid).prop_refs || []) {
          if (PROP_ID_RE.test(p)) propIds.add(p);
        }
      }
      const nextRev = st.revision + 1;
      const payload = {
        device_id: deviceId,
        ownership_epoch: ownershipEpoch,
        owner_id: String(auth?.userId || "admin"),
        anim_ids: animIds,
        prop_ids: Array.from(propIds).sort(),
        staging_dst_path: `/sdcard/staging/graphics_v2_rev${nextRev}`,
      };
      const bundleSha = await sha256Hex(JSON.stringify(payload));
      st.revision = nextRev;
      st.state = "draft";
      st.last_draft = { ...payload, revision: nextRev, bundle_sha256: bundleSha };
      st.last_validation = null;
      appendHistory(st, "draft_created", { revision: nextRev, sha256: bundleSha });
      const committed = await commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRev, existed, rawEpoch, st);
      if (!committed) return jsonResp({ ok: false, code: "revision_conflict", error: "Concurrent draft update detected." }, 409);
      return jsonResp({ ok: true, device_id: deviceId, persistence, staging: st });
    }

    if (subPath === "/graphics-v2/staging/validate") {
      if (!st.last_draft) {
        return jsonResp({ ok: false, code: "no_draft", error: "No draft to validate." }, 400);
      }
      const unapprovedAnims = st.last_draft.anim_ids.filter((id) => _animById.get(id)?.review_status !== "approved");
      const unapprovedProps = st.last_draft.prop_ids.filter((id) => _propById.get(id)?.review_state !== "approved");
      let maxRing2 = 0;
      const psramErrors = [];
      for (const aid of st.last_draft.anim_ids) {
        const r2 = Number(_animById.get(aid)?.psram_ring2_kib || 0);
        if (r2 > maxRing2) maxRing2 = r2;
        if (r2 > CEILING_RING2_KIB) {
          psramErrors.push(`${aid}: ${r2} KiB exceeds ceiling ${CEILING_RING2_KIB} KiB`);
        }
      }
      const approvedOnlyOk = unapprovedAnims.length === 0 && unapprovedProps.length === 0;
      const ok = approvedOnlyOk && psramErrors.length === 0;
      st.last_validation = {
        ok,
        revision: st.last_draft.revision,
        approved_only_ok: approvedOnlyOk,
        unapproved_anims: unapprovedAnims,
        unapproved_props: unapprovedProps,
        psram_errors: psramErrors,
        min_reserve_kib: MIN_PSRAM_RESERVE_KIB,
        max_ring2_kib: Number(maxRing2.toFixed(2)),
      };
      st.state = ok ? "validated" : "draft";
      appendHistory(st, "draft_validated", { revision: st.last_draft.revision, ok, approved_only_ok: approvedOnlyOk });
      const committed = await commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRev, existed, rawEpoch, st);
      if (!committed) return jsonResp({ ok: false, code: "revision_conflict", error: "Concurrent validation update detected." }, 409);
      return jsonResp({ ok: true, device_id: deviceId, persistence, staging: st });
    }

    if (subPath === "/graphics-v2/staging/publish") {
      if (env?.GRAPHICS_V2_ENABLED !== undefined && !flags.graphics_v2_enabled) {
        return jsonResp(
          {
            ok: false,
            code: "graphics_v2_disabled",
            error: "Graphics V2 staging publish is blocked while GRAPHICS_V2_ENABLED is OFF.",
          },
          403,
        );
      }
      const draft = st.last_draft;
      const val = st.last_validation;
      if (!draft || !val) {
        return jsonResp({ ok: false, code: "not_validated", error: "Draft must be validated before publishing." }, 400);
      }
      if (!val.approved_only_ok) {
        return jsonResp(
          {
            ok: false,
            code: "unapproved_asset_blocked",
            error: `Blocked unapproved assets: anims=${val.unapproved_anims.join(",")} props=${val.unapproved_props.join(",")}`,
          },
          422,
        );
      }
      if (!val.ok) {
        return jsonResp({ ok: false, code: "validation_failed", error: "Validation failed; cannot publish." }, 422);
      }
      const ticket = {
        file_id: `gv2-staging-r${draft.revision}`,
        device_id: deviceId,
        ownership_epoch: ownershipEpoch,
        dst_path: draft.staging_dst_path,
        revision: draft.revision,
        bundle_sha256: draft.bundle_sha256,
        anim_ids: draft.anim_ids,
        prop_ids: draft.prop_ids,
        status: "awaiting_device_ack",
        applied: false,
      };
      st.state = "staging_published_awaiting_ack";
      st.active_ticket = ticket;
      appendHistory(st, "staging_published", { revision: draft.revision, file_id: ticket.file_id });
      const committed = await commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRev, existed, rawEpoch, st);
      if (!committed) return jsonResp({ ok: false, code: "revision_conflict", error: "Concurrent publish update detected." }, 409);
      emitDoEvent(broadcast, deviceId, "staging_published", st);
      return jsonResp({ ok: true, device_id: deviceId, persistence, staging: st });
    }

    if (subPath === "/graphics-v2/staging/rollback") {
      st.revision += 1;
      st.state = "rolled_back";
      st.active_ticket = null;
      st.applied_revision = null;
      st.applied_bundle_sha256 = null;
      st.default_runtime_v2 = "OFF";
      appendHistory(st, "rolled_back", { revision: st.revision, reason: String(body.reason || "manual_rollback") });
      const committed = await commitStateCas(env, useD1, deviceId, ownershipEpoch, prevRev, existed, rawEpoch, st);
      if (!committed) return jsonResp({ ok: false, code: "revision_conflict", error: "Concurrent rollback update detected." }, 409);
      emitDoEvent(broadcast, deviceId, "rolled_back", st);
      return jsonResp({ ok: true, device_id: deviceId, persistence, staging: st });
    }
  }

  return jsonResp({ ok: false, error: "Not found" }, 404);
}
