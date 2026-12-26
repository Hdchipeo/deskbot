// Ownership-checked, device-isolated Graphics V2 Catalog & Staging API for Web Nemo & App.
// Enforces:
// - User (device owner): read catalog, preview metadata, enable/disable scenarios, mixer prefs, cancel.
// - Admin: draft -> validate -> publish staging -> rollback (RBAC enforced via auth.role or X-Nemo-Admin-Key).
// - Approved-only publish gate: blocks any prop/animation still marked review_required (HTTP 422).
// - Revision conflict protection (HTTP 409) & strict device ACK matching before applied (HTTP 409 on mismatch).
// - Never mutates Library50, Voice Studio state, or active firmware slots; V2 defaults to OFF.

import { GRAPHICS_V2_CATALOG } from "./graphics_v2_catalog_data.mjs";

const CEILING_RING2_KIB = 271.5;
const MIN_PSRAM_RESERVE_KIB = 160.0;
const PROP_ID_RE = /^p\d{3}$/;

const _deviceStates = new Map();
const _devicePrefs = new Map();

export function resetGraphicsV2StateForTests() {
  _deviceStates.clear();
  _devicePrefs.clear();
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

function getOrCreateState(deviceId) {
  if (!_deviceStates.has(deviceId)) {
    _deviceStates.set(deviceId, {
      schema_version: 1,
      device_id: deviceId,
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
    });
  }
  return _deviceStates.get(deviceId);
}

function getOrCreatePrefs(deviceId) {
  if (!_devicePrefs.has(deviceId)) {
    _devicePrefs.set(deviceId, {
      enabled_scenarios: ["s01_morning_coffee"],
      mixer: { foley: 0, character_sfx: 0, ambience: -6, voice: 0 },
      voice_duck_db: -12,
      preview_fps: 12,
    });
  }
  return _devicePrefs.get(deviceId);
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

export async function handleOwnerGraphicsV2({ request, env, auth, device, subPath }) {
  const deviceId = device.device_id;
  const admin = isGraphicsAdmin(request, env, auth);
  const method = request.method;

  if (subPath === "/graphics-v2/catalog" && method === "GET") {
    return jsonResp({
      ok: true,
      device_id: deviceId,
      role: admin ? "admin" : "user",
      ...GRAPHICS_V2_CATALOG,
      device_prefs: getOrCreatePrefs(deviceId),
      staging: getOrCreateState(deviceId),
    });
  }

  if (subPath === "/graphics-v2/prefs" && (method === "PATCH" || method === "PUT")) {
    const body = await readJson(request);
    const prefs = getOrCreatePrefs(deviceId);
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
    return jsonResp({ ok: true, device_id: deviceId, device_prefs: prefs });
  }

  if (subPath === "/graphics-v2/staging/status" && method === "GET") {
    return jsonResp({
      ok: true,
      device_id: deviceId,
      role: admin ? "admin" : "user",
      staging: getOrCreateState(deviceId),
    });
  }

  if (subPath === "/graphics-v2/staging/cancel" && method === "POST") {
    const body = await readJson(request);
    const st = getOrCreateState(deviceId);
    st.state = "cancelled";
    if (st.active_ticket) {
      st.active_ticket.status = "cancelled";
      st.active_ticket.applied = false;
    }
    appendHistory(st, "cancelled", { reason: String(body.reason || "user_or_voice_cancel"), revision: st.revision });
    return jsonResp({ ok: true, device_id: deviceId, staging: st });
  }

  if (subPath === "/graphics-v2/staging/ack" && method === "POST") {
    const body = await readJson(request);
    const st = getOrCreateState(deviceId);
    const ticket = st.active_ticket;
    if (!ticket || st.state !== "staging_published_awaiting_ack") {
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
      return jsonResp(
        {
          ok: false,
          code: "ack_mismatch",
          error: `Device ACK rejected (mismatched ${mismatches.join(", ")}). State remains awaiting ACK.`,
        },
        409,
      );
    }
    ticket.status = "applied";
    ticket.applied = true;
    st.state = "applied";
    st.applied_revision = ticket.revision;
    st.applied_bundle_sha256 = ticket.bundle_sha256;
    appendHistory(st, "ack_accepted", { revision: ticket.revision, file_id: ticket.file_id });
    return jsonResp({ ok: true, device_id: deviceId, staging: st });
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
    const st = getOrCreateState(deviceId);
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
      return jsonResp({ ok: true, device_id: deviceId, staging: st });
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
      return jsonResp({ ok: true, device_id: deviceId, staging: st });
    }

    if (subPath === "/graphics-v2/staging/publish") {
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
      return jsonResp({ ok: true, device_id: deviceId, staging: st });
    }

    if (subPath === "/graphics-v2/staging/rollback") {
      st.revision += 1;
      st.state = "rolled_back";
      st.active_ticket = null;
      st.applied_revision = null;
      st.applied_bundle_sha256 = null;
      st.default_runtime_v2 = "OFF";
      appendHistory(st, "rolled_back", { revision: st.revision, reason: String(body.reason || "manual_rollback") });
      return jsonResp({ ok: true, device_id: deviceId, staging: st });
    }
  }

  return jsonResp({ ok: false, error: "Not found" }, 404);
}
