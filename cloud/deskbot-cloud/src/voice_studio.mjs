import { MAX_CUSTOM_PROMPT_CHARS, sanitizeCustomPrompt } from "./voice_conversation.mjs";
// The P2A control plane. Only published revisions can reach an owner or a live session.
export const ZEPHYR_PROFILE = "zephyr-38-8-p2-f103-v1";
export const STUDIO_PERSONA = "nemo_youthful_v1";
const BYPASS = "bypass";
const CATALOG = {
  voices: ["Zephyr", "Sadachbia"], locales: ["vi-VN", "en-US"],
  personas: [STUDIO_PERSONA, "nemo_youthful_vi_v1"], profiles: [ZEPHYR_PROFILE, BYPASS],
};
const PRESET_ID = /^[a-z][a-z0-9_-]{1,39}$/;
const SESSION_ID = /^[a-zA-Z0-9_-]{8,64}$/;
const HASH = /^[a-f0-9]{64}$/;
const own = Object.hasOwn;
const positiveInt = (value) => Number.isSafeInteger(value) && value > 0;

export const studioJson = (data, status = 200) => new Response(JSON.stringify(data), {
  status,
  headers: { "Content-Type": "application/json", "Cache-Control": "no-store" },
});
export const studioError = (error, status, extra = {}) => studioJson({ ok: false, error, ...extra }, status);

export async function objectBody(request) {
  try {
    const value = await request.json();
    return value && typeof value === "object" && !Array.isArray(value) ? value : null;
  } catch {
    return null;
  }
}

export async function digestHex(buffer) {
  return Array.from(new Uint8Array(await crypto.subtle.digest("SHA-256", buffer)),
    (byte) => byte.toString(16).padStart(2, "0")).join("");
}
export const digestFields = (fields) => digestHex(new TextEncoder().encode(JSON.stringify(fields)));

function parseDraft(body) {
  if (typeof body.label !== "string" || !body.label.trim() || body.label.length > 80 ||
      !CATALOG.voices.includes(body.voice) ||
      ![BYPASS, ZEPHYR_PROFILE].includes(body.dsp_profile) ||
      (body.voice === "Sadachbia" && body.dsp_profile !== BYPASS)) return null;
  const language = body.language ?? "vi-VN";
  const persona = body.persona ?? STUDIO_PERSONA;
  if (!CATALOG.locales.includes(language) || !CATALOG.personas.includes(persona) ||
      (body.dsp_profile === ZEPHYR_PROFILE && (language !== "vi-VN" || persona !== STUDIO_PERSONA))) return null;
  const preview = body.preview;
  if (preview !== undefined && (!preview || !Number.isFinite(preview.pitch) ||
      Math.round(preview.pitch * 10) / 10 !== preview.pitch || Math.abs(preview.pitch) > 4 ||
      !Number.isFinite(preview.formant) || Math.round(preview.formant * 100) / 100 !== preview.formant ||
      preview.formant < 0.95 || preview.formant > 1.08 ||
      ![preview.eq_low, preview.eq_high].every(value => Number.isInteger(value) && Math.abs(value) <= 6) ||
      (body.voice === "Sadachbia" && (preview.pitch !== 0 || preview.formant !== 1 || preview.eq_low !== 0 || preview.eq_high !== 0)))) return null;
  return {
    label: body.label.trim(),
    voice: body.voice,
    model: "gemini-live-1",
    language,
    persona,
    ...(preview ? { preview: { pitch: preview.pitch, formant: preview.formant, eq_low: preview.eq_low, eq_high: preview.eq_high } } : {}),
    dsp_profile: body.dsp_profile,
  };
}

async function adminPresets(request, db, path) {
  const prefix = "/api/admin/voice-gateway/presets";
  if (path === prefix && request.method === "GET") {
    const [rows, defaults] = await db.batch([
      db.prepare("SELECT id,label,version,active_revision,draft_json,(draft_raw_key IS NOT NULL) AS draft_has_raw FROM voice_studio_presets ORDER BY id"),
      db.prepare("SELECT default_preset_id,version FROM voice_studio_settings WHERE id=1"),
    ]);
    return studioJson({ ok: true, presets: rows.results.map(adminPreset), defaults: defaults.results[0], catalog: CATALOG });
  }
  const history = path.slice(prefix.length).match(/^\/([a-z][a-z0-9_-]{1,39})\/revisions$/);
  if (history && request.method === "GET") {
    const rows = await db.prepare(`SELECT revision,config_json,published_at,(raw_key IS NOT NULL) AS has_raw
      FROM voice_studio_revisions WHERE preset_id=? ORDER BY revision DESC`).bind(history[1]).all();
    return studioJson({ ok: true, revisions: rows.results.map(row => ({ revision: row.revision,
      config: JSON.parse(row.config_json), published_at: row.published_at, has_raw: Boolean(row.has_raw) })) });
  }
  const body = await objectBody(request);
  if (!body) return studioError("invalid_json", 400);
  if (path === prefix && request.method === "POST") {
    const draft = parseDraft(body);
    if (typeof body.id !== "string" || !PRESET_ID.test(body.id) || !draft) return studioError("invalid_preset", 400);
    const row = await db.prepare(
      "INSERT INTO voice_studio_presets(id,label,draft_json) VALUES(?,?,?) ON CONFLICT DO NOTHING RETURNING *",
    ).bind(body.id, draft.label, JSON.stringify(draft)).first();
    return row ? studioJson({ ok: true, preset: adminPreset(row) }, 201) : studioError("preset_exists", 409);
  }
  if (path === prefix + "/default" && request.method === "PUT") {
    if (!positiveInt(body.expected_version) ||
        !(body.preset_id === null || (typeof body.preset_id === "string" && PRESET_ID.test(body.preset_id)))) {
      return studioError("invalid_default", 400);
    }
    const row = await db.prepare(`UPDATE voice_studio_settings SET default_preset_id=?,version=version+1
      WHERE id=1 AND version=? AND (? IS NULL OR EXISTS (
        SELECT 1 FROM voice_studio_presets WHERE id=? AND active_revision IS NOT NULL
      )) RETURNING version,default_preset_id`)
      .bind(body.preset_id, body.expected_version, body.preset_id, body.preset_id).first();
    return row ? studioJson({ ok: true, ...row }) : studioError("default_conflict", 409);
  }
  const match = path.match(/\/([a-z][a-z0-9_-]{1,39})\/(draft|publish|rollback)$/);
  if (!match || path !== prefix + match[0]) return studioError("not_found", 404);
  const [, id, action] = match;
  if (request.method !== (action === "draft" ? "PATCH" : "POST")) return studioError("method_not_allowed", 405);
  if (!positiveInt(body.expected_version)) return studioError("expected_version_required", 400);

  if (action === "draft") {
    const draft = parseDraft(body);
    if (!draft) return studioError("invalid_preset", 400);
    const encoded = JSON.stringify(draft);
    const row = await db.prepare(`UPDATE voice_studio_presets
      SET draft_raw_key=CASE WHEN json_extract(draft_json,'$.voice')=?
        AND json_extract(draft_json,'$.language')=? AND json_extract(draft_json,'$.persona')=? THEN draft_raw_key END,
          label=?,draft_json=?,version=version+1
      WHERE id=? AND version=? RETURNING *`).bind(draft.voice, draft.language, draft.persona, draft.label, encoded, id, body.expected_version).first();
    return row ? studioJson({ ok: true, preset: adminPreset(row) }) : studioError("preset_conflict", 409);
  }
  if (action === "publish") {
    const result = await db.batch([
      db.prepare(`INSERT INTO voice_studio_revisions(preset_id,revision,config_json,raw_key)
        SELECT id,version,draft_json,draft_raw_key FROM voice_studio_presets WHERE id=? AND version=?`)
        .bind(id, body.expected_version),
      db.prepare(`UPDATE voice_studio_presets SET active_revision=version,version=version+1,publication_epoch=publication_epoch+1
        WHERE id=? AND version=? RETURNING *`).bind(id, body.expected_version),
    ]);
    const row = result[1].results[0];
    return row ? studioJson({ ok: true, preset: adminPreset(row) }) : studioError("preset_conflict", 409);
  }
  if (!positiveInt(body.revision)) return studioError("invalid_revision", 400);
  const row = await db.prepare(`UPDATE voice_studio_presets SET active_revision=?,version=version+1,publication_epoch=publication_epoch+1
    WHERE id=? AND version=? AND EXISTS (
      SELECT 1 FROM voice_studio_revisions WHERE preset_id=? AND revision=?
    ) RETURNING *`).bind(body.revision, id, body.expected_version, id, body.revision).first();
  return row ? studioJson({ ok: true, preset: adminPreset(row) }) : studioError("preset_conflict", 409);
}

function adminPreset(row) {
  return {
    id: row.id,
    label: row.label,
    version: row.version,
    active_revision: row.active_revision,
    draft: JSON.parse(row.draft_json),
    draft_has_raw: row.draft_has_raw === 1 || Boolean(row.draft_raw_key),
  };
}

export function handleAdminStudioPresets(request, env, path) {
  return env.NEMO_DB ? adminPresets(request, env.NEMO_DB, path) : studioError("database_unavailable", 503);
}

export function findOwnedDesired(db, device) {
  return db.prepare(`SELECT * FROM voice_studio_desired
    WHERE device_id=? AND owner_user_id=? AND ownership_epoch=?`)
    .bind(device.device_id, device.owner_user_id, device.ownership_version).first();
}

export async function handleDeviceStudioConfig(request, env, device, pushDeviceRpc = null, buildRpcParams = null) {
  const db = env.NEMO_DB;
  if (!db) return studioError("database_unavailable", 503);
  const row = await findOwnedDesired(db, device);
  if (!row) return studioError("device_forbidden", 403);
  if (request.method === "GET") return readStudioDevice(db, row, device);
  if (request.method !== "PATCH") return studioError("method_not_allowed", 405);
  const body = await objectBody(request);
  if (!body || !positiveInt(body.expected_config_version) ||
      Object.keys(body).some(k => !["expected_config_version","mode","sound_preset_id","pinned_revision","dsp_override","conversation","wake_greeting_enabled"].includes(k))) {
    return studioError("invalid_override", 400);
  }
  const currentMode = row.mode === "xiaozhi" ? "xiaozhi" : "nemo_pilot";
  const nextMode = own(body, "mode") ? body.mode : currentMode;
  if (!["nemo_pilot", "xiaozhi"].includes(nextMode)) {
    return studioError("invalid_mode", 400);
  }
  const conversation = body.conversation;
  if (own(body, "conversation") && (!conversation ||
      !["vi_general", "english_practice"].includes(conversation.role) ||
      !CATALOG.locales.includes(conversation.language) ||
      typeof conversation.personality !== "string" || conversation.personality.length > MAX_CUSTOM_PROMPT_CHARS)) {
    return studioError("invalid_conversation", 400);
  }
  const preset = own(body, "sound_preset_id") ? body.sound_preset_id : row.sound_preset_id;
  const pin = own(body, "pinned_revision") ? body.pinned_revision
    : preset === row.sound_preset_id ? row.pinned_revision : null;
  const dsp = own(body, "dsp_override") ? body.dsp_override : row.dsp_override;
  const wakeGreeting = own(body, "wake_greeting_enabled")
    ? body.wake_greeting_enabled
    : Boolean(row.wake_greeting_enabled);
  if (!(preset === null || (typeof preset === "string" && PRESET_ID.test(preset))) ||
      !(pin === null || (preset && positiveInt(pin))) ||
      ![null, BYPASS, ZEPHYR_PROFILE].includes(dsp) ||
      typeof wakeGreeting !== "boolean") {
    return studioError("invalid_override", 400);
  }
  if (row.config_version !== body.expected_config_version) {
    return studioError("config_conflict", 409, { config_version: row.config_version });
  }
  const wakeGreetingInt = wakeGreeting ? 1 : 0;
  const scope = [device.device_id, device.owner_user_id, device.ownership_version];
  // Both the owner epoch and the shared configuration version are checked in the write.
  const saved = await db.prepare(`INSERT INTO device_voice_configs
    (device_id,mode,sound_preset_id,pinned_revision,dsp_override,preset,language,custom_prompt,wake_greeting_enabled,config_version,updated_at)
    SELECT device_id,?,?,?,?,COALESCE(?,preset,'vi_general'),COALESCE(?,language,'vi-VN'),
      COALESCE(?,custom_prompt,''),?,config_version+1,unixepoch()
    FROM voice_studio_desired
    WHERE device_id=? AND owner_user_id=? AND ownership_epoch=? AND config_version=?
      AND (? IS NULL OR EXISTS (
        SELECT 1 FROM voice_studio_presets p JOIN voice_studio_revisions r
          ON r.preset_id=p.id AND r.revision=COALESCE(?,p.active_revision)
        WHERE p.id=? AND p.active_revision IS NOT NULL
      ))
    ON CONFLICT(device_id) DO UPDATE SET mode=excluded.mode,
      sound_preset_id=excluded.sound_preset_id,
      pinned_revision=excluded.pinned_revision,dsp_override=excluded.dsp_override,
      preset=excluded.preset,language=excluded.language,custom_prompt=excluded.custom_prompt,
      wake_greeting_enabled=excluded.wake_greeting_enabled,
      config_version=excluded.config_version,updated_at=excluded.updated_at
    RETURNING config_version,mode,sound_preset_id,pinned_revision,dsp_override,wake_greeting_enabled,token_version`)
    .bind(nextMode, preset, pin, dsp, conversation?.role ?? null, conversation?.language ?? null,
      conversation ? sanitizeCustomPrompt(conversation.personality) : null,
      wakeGreetingInt, ...scope, body.expected_config_version, preset, pin, preset).first();
  if (!saved) {
    const current = await findOwnedDesired(db, device);
    if (!current) return studioError("device_forbidden", 403);
    return studioError("preset_or_config_conflict", 409, { config_version: current.config_version });
  }
  const modeChanged = currentMode !== saved.mode;
  const greetingChanged = Boolean(row.wake_greeting_enabled) !== Boolean(saved.wake_greeting_enabled);
  if ((modeChanged || greetingChanged) && typeof pushDeviceRpc === "function") {
    try {
      let rpcParams = {
        action: "set",
        ...(modeChanged ? { mode: saved.mode } : {}),
        wake_greeting_enabled: Boolean(saved.wake_greeting_enabled),
      };
      if ((modeChanged || saved.mode === "nemo_pilot") && typeof buildRpcParams === "function") {
        const built = await buildRpcParams(env, db, device.device_id, saved);
        rpcParams = built?.rpcParams ?? null;
      }
      if (rpcParams) await pushDeviceRpc("voice_gateway_config", rpcParams);
    } catch {
      // Committed in D1; device syncs on next online poll/reconnect.
    }
  }
  await notifyVoiceConfig(env, device.device_id, device.ownership_version);
  return studioJson({
    ok: true,
    config_version: saved.config_version,
    mode: saved.mode === "xiaozhi" ? "xiaozhi" : "nemo_pilot",
    sound_preset_id: saved.sound_preset_id,
    pinned_revision: saved.pinned_revision,
    dsp_override: saved.dsp_override,
    wake_greeting_enabled: Boolean(saved.wake_greeting_enabled),
  });
}

export async function notifyVoiceConfig(env, deviceId, epoch) {
  try {
    await env.DESKBOT_DO?.getByName(deviceId).broadcastClientEvent({
      type: "voice_config_updated", device_id: deviceId, ownership_epoch: epoch,
    });
  } catch {
    // The write is committed. Clients also refetch on reconnect and periodically.
  }
}

export async function handleAdminStudioDevice(request, env, deviceId) {
  if (request.method !== "GET") return studioError("method_not_allowed", 405);
  const db = env.NEMO_DB;
  if (!db) return studioError("database_unavailable", 503);
  const row = await db.prepare("SELECT * FROM voice_studio_desired WHERE device_id=?").bind(deviceId).first();
  return row ? readStudioDevice(db, row) : studioError("device_not_found", 404);
}

async function readStudioDevice(db, row, device) {
  const { snapshot } = await makeSnapshot(row);
  const applied = await db.prepare(`SELECT status,actual_dsp,config_version,preset_id,revision,snapshot_hash,applied_at,ownership_epoch
    FROM voice_studio_applied WHERE device_id=? AND ownership_epoch=?`)
    .bind(row.device_id, row.ownership_epoch).first();
  const current = await db.prepare("SELECT ownership_version FROM devices WHERE device_id=?").bind(row.device_id).first();
  if (current?.ownership_version !== row.ownership_epoch || (device && !await findOwnedDesired(db, device))) {
    return studioError(device ? "device_forbidden" : "device_changed", device ? 403 : 409);
  }
  return studioJson({ ok: true, config_version: row.config_version,
    mode: row.mode === "xiaozhi" ? "xiaozhi" : "nemo_pilot",
    sound_preset_id: row.sound_preset_id, pinned_revision: row.pinned_revision,
    dsp_override: row.dsp_override, desired: snapshot, provider: row.provider ?? "gemini",
    conversation: { role: row.preset ?? "vi_general", language: row.language ?? "vi-VN",
      personality: row.custom_prompt ?? "" },
    wake_greeting_enabled: Boolean(row.wake_greeting_enabled),
    applied: applied && {
      ...applied, preset_id: applied.preset_id || null, revision: applied.revision || null,
      is_current: applied.snapshot_hash === snapshot.snapshot_hash && row.mode === "nemo_pilot",
    } });
}

async function makeSnapshot(row) {
  const studio = row.config_json ? JSON.parse(row.config_json) : null;
  const legacyLanguage = row.language && row.language !== "vi-VN" ? row.language : null;
  const language = row.preset === "english_practice" ? "en-US" : (legacyLanguage || studio?.language || "vi-VN");
  const model = row.model || "gemini-live-1";
  const voice = studio?.voice ?? row.voice ?? "";
  const requested = row.dsp_override ?? studio?.dsp_profile ?? null;
  const dsp_profile = requested === ZEPHYR_PROFILE && (voice !== "Zephyr" || language !== "vi-VN" || model !== "gemini-live-1" || (studio && studio.persona !== STUDIO_PERSONA))
    ? BYPASS : requested;
  const snapshot = {
    schema_version: 1, device_id: row.device_id, ownership_epoch: row.ownership_epoch,
    config_version: row.config_version, preset_id: row.preset_id || null, revision: row.revision || null,
    publication_epoch: row.publication_epoch, default_epoch: row.default_epoch,
    dsp_profile, voice, language, model, wake_greeting_enabled: Boolean(row.wake_greeting_enabled),
    ...(studio ? { voice_persona: studio.persona } : {}),
  };
  const snapshot_hash = await digestFields([snapshot, row.provider, row.preset, row.custom_prompt, row.idle_seconds, row.max_seconds]);
  return { snapshot: { ...snapshot, snapshot_hash } };
}

const matchesDesired = `d.ownership_epoch=s.ownership_epoch AND d.config_version=s.config_version
  AND d.preset_id=s.preset_id AND d.revision=s.revision
  AND d.publication_epoch=s.publication_epoch AND d.default_epoch=s.default_epoch`;

export async function issueVoiceSnapshot(db, deviceId, tokenVersion, sessionId) {
  if (typeof sessionId !== "string" || !SESSION_ID.test(sessionId)) return null;
  const row = await db.prepare("SELECT * FROM voice_studio_desired WHERE device_id=? AND mode='nemo_pilot' AND token_version=?")
    .bind(deviceId, tokenVersion).first();
  if (!row) return null;
  const { snapshot } = await makeSnapshot(row);
  // A retry with the same session id is safe. A newer issuance makes older ACKs stale.
  const issued = await db.prepare(`INSERT INTO voice_studio_sessions
    (session_id,device_id,ownership_epoch,config_version,preset_id,revision,publication_epoch,default_epoch,snapshot_hash,requested_dsp,expires_at)
    SELECT ?,d.device_id,d.ownership_epoch,d.config_version,d.preset_id,d.revision,d.publication_epoch,d.default_epoch,?,?,unixepoch()+360
    FROM voice_studio_desired d
    WHERE d.device_id=? AND d.mode='nemo_pilot' AND d.token_version=? AND d.ownership_epoch=? AND d.config_version=?
      AND d.preset_id=? AND d.revision=? AND d.publication_epoch=? AND d.default_epoch=?
    ON CONFLICT(session_id) DO NOTHING RETURNING seq`)
    .bind(sessionId, snapshot.snapshot_hash, snapshot.dsp_profile, deviceId, tokenVersion, row.ownership_epoch,
      row.config_version, row.preset_id, row.revision, row.publication_epoch, row.default_epoch).first();
  if (!issued && !await db.prepare(`SELECT 1 AS ok FROM voice_studio_sessions s
      JOIN voice_studio_desired d ON d.device_id=s.device_id AND ${matchesDesired}
      WHERE s.session_id=? AND s.device_id=? AND s.snapshot_hash=? AND s.expires_at>=unixepoch()
        AND d.token_version=? AND d.mode='nemo_pilot'`)
    .bind(sessionId, deviceId, snapshot.snapshot_hash, tokenVersion).first()) return null;
  await db.prepare("DELETE FROM voice_studio_sessions WHERE seq IN (SELECT seq FROM voice_studio_sessions WHERE expires_at < unixepoch()-3600 ORDER BY expires_at LIMIT 32)").run();
  return { snapshot, config: row };
}

export async function acknowledgeVoiceSnapshot(db, body) {
  if (!body || !SESSION_ID.test(body.session_id ?? "") || !HASH.test(body.snapshot_hash ?? "") ||
      !positiveInt(body.ownership_epoch) || !(body.revision === null || positiveInt(body.revision)) ||
      ![BYPASS, ZEPHYR_PROFILE].includes(body.actual_dsp) || !["applied", "degraded"].includes(body.status)) {
    return studioError("invalid_ack", 400);
  }
  const saved = await db.prepare(`INSERT INTO voice_studio_applied
    (device_id,session_seq,ownership_epoch,config_version,preset_id,revision,snapshot_hash,status,actual_dsp)
    SELECT s.device_id,s.seq,s.ownership_epoch,s.config_version,s.preset_id,s.revision,s.snapshot_hash,?,?
    FROM voice_studio_sessions s JOIN voice_studio_desired d ON d.device_id=s.device_id AND ${matchesDesired}
    WHERE s.session_id=? AND s.device_id=? AND s.snapshot_hash=? AND s.ownership_epoch=? AND s.revision=?
      AND s.expires_at>=unixepoch() AND d.mode='nemo_pilot'
      AND EXISTS (SELECT 1 FROM voice_gateway_policy WHERE id=1 AND enabled=1)
      AND ((?='applied' AND (s.requested_dsp IS NULL OR s.requested_dsp=?))
        OR (?='degraded' AND ?='bypass'))
      AND NOT EXISTS (SELECT 1 FROM voice_studio_sessions newer WHERE newer.device_id=s.device_id AND newer.seq>s.seq)
    ON CONFLICT(device_id) DO UPDATE SET session_seq=excluded.session_seq,ownership_epoch=excluded.ownership_epoch,
      config_version=excluded.config_version,preset_id=excluded.preset_id,revision=excluded.revision,
      snapshot_hash=excluded.snapshot_hash,status=excluded.status,actual_dsp=excluded.actual_dsp,applied_at=unixepoch()
    WHERE voice_studio_applied.session_seq<excluded.session_seq OR
      (voice_studio_applied.session_seq=excluded.session_seq AND
        (voice_studio_applied.status=excluded.status OR excluded.status='degraded'))
    RETURNING config_version,status`).bind(body.status, body.actual_dsp,
      body.session_id, body.device_id ?? "", body.snapshot_hash, body.ownership_epoch,
      body.revision ?? 0, body.status, body.actual_dsp, body.status, body.actual_dsp).first();
  return saved ? studioJson({ ok: true, ...saved }) : studioError("stale_snapshot", 409);
}
