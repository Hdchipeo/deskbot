export const QUICK_START_TRIAL_MS = 20_000;

export function isMissingQuickStartTableError(err) {
  const msg = String(err?.message || err || "");
  return msg.includes("no such table: nemo_quick_start");
}

export async function hasQuickStartTable(db) {
  if (!db) return false;
  try {
    const row = await db.prepare(
      "SELECT 1 AS ok FROM sqlite_master WHERE type='table' AND name='nemo_quick_start'",
    ).first();
    return Boolean(row);
  } catch {
    return false;
  }
}

// This combination is emitted by BuildCloudStatusPayload on the audited
// Wi-Fi Deskbot board. Unknown firmware does not inherit its capabilities.
export function isQuickStartDeskbot(telemetry) {
  return Number.isInteger(telemetry?.rig_registry_version) &&
    typeof telemetry.app_presence === "boolean" &&
    telemetry.sd_transfer_protocol === 2 && telemetry.calendar_protocol === 1;
}

export async function quickStartOwner(db, deviceId) {
  return db.prepare(
    "SELECT device_id, owner_user_id, ownership_version, claimed_at FROM devices WHERE device_id=? AND owner_user_id IS NOT NULL",
  ).bind(deviceId).first();
}

const keys = device => [device.device_id, device.owner_user_id, device.ownership_version];
const owned = "device_id=? AND owner_user_id=? AND ownership_version=?";

export async function readQuickStart(db, device) {
  let row;
  try {
    row = await db.prepare(`
      SELECT q.hidden, q.wifi, q.conversation, q.voice_at, q.explored
      FROM devices d LEFT JOIN nemo_quick_start q ON q.device_id=d.device_id AND q.user_id=d.owner_user_id
      WHERE d.device_id=? AND d.owner_user_id=? AND d.ownership_version=?
    `).bind(...keys(device)).first();
  } catch (err) {
    if (isMissingQuickStartTableError(err)) return null;
    throw err;
  }
  if (!row) return null;
  return {
    device_id: device.device_id,
    ownership_version: device.ownership_version,
    hidden: Boolean(row.hidden),
    profile: row.wifi ? "deskbot" : null,
    steps: {
      paired: true,
      wifi: Boolean(row.wifi),
      conversation: Boolean(row.conversation),
      voice: row.voice_at != null,
      explored: Boolean(row.explored),
    },
  };
}

export async function setQuickStartHidden(db, device, hidden) {
  try {
    return await db.prepare(`
      INSERT INTO nemo_quick_start(device_id,user_id,hidden)
      SELECT device_id,owner_user_id,? FROM devices WHERE ${owned}
      ON CONFLICT(device_id,user_id) DO UPDATE SET hidden=excluded.hidden
    `).bind(Number(hidden), ...keys(device)).run();
  } catch (err) {
    if (isMissingQuickStartTableError(err)) return { meta: { changes: 0 } };
    throw err;
  }
}

export async function recordQuickStartWifi(db, device) {
  try {
    return await db.prepare(`
      INSERT INTO nemo_quick_start(device_id,user_id,wifi) SELECT device_id,owner_user_id,1 FROM devices WHERE ${owned}
      ON CONFLICT(device_id,user_id) DO UPDATE SET wifi=1 WHERE wifi=0
    `).bind(...keys(device)).run();
  } catch (err) {
    if (isMissingQuickStartTableError(err)) return { meta: { changes: 0 } };
    throw err;
  }
}

// Only call from the authenticated robot and Gateway ingestion paths.
export function quickStartVoiceEvidence(message, sourceTimestamp, now) {
  if (!message || message.partial !== false || message.interrupted !== false ||
      !["user", "assistant"].includes(message.role) || typeof message.session_id !== "string" ||
      !Number.isSafeInteger(sourceTimestamp) || sourceTimestamp < now - 120_000 ||
      sourceTimestamp > now + 2_000) return null;
  return { role: message.role, voiceSession: message.session_id, at: sourceTimestamp, receivedAt: now };
}

export function matchesQuickStartTrial(trial, evidence, session, now) {
  return Boolean(trial && evidence.role === "user" && trial.robotSession === session &&
    evidence.at >= trial.startedAt && evidence.receivedAt >= trial.startedAt && now < trial.expiresAt);
}

export async function recordQuickStartVoice(db, device, evidence, explored) {
  if (device.claimed_at != null && evidence.at < (device.claimed_at + 1) * 1000) return false;
  let result;
  try {
    if (evidence.role === "user") {
      result = await db.prepare(`
        INSERT INTO nemo_quick_start(device_id,user_id,voice_session,voice_at,explored)
        SELECT device_id,owner_user_id,?,?,? FROM devices WHERE ${owned}
        ON CONFLICT(device_id,user_id) DO UPDATE SET
          voice_session=CASE WHEN voice_at IS NULL OR excluded.voice_at>=voice_at THEN excluded.voice_session ELSE voice_session END,
          voice_at=MAX(COALESCE(voice_at,0),excluded.voice_at),
          conversation=MAX(conversation, CASE WHEN reply_session=excluded.voice_session
            AND reply_at BETWEEN excluded.voice_at AND excluded.voice_at+120000 THEN 1 ELSE 0 END),
          explored=MAX(explored,excluded.explored)
        WHERE (conversation=0 AND (voice_at IS NULL OR excluded.voice_at>=voice_at))
          OR excluded.explored>explored
      `).bind(evidence.voiceSession, evidence.at, Number(explored), ...keys(device)).run();
    } else {
      result = await db.prepare(`
        INSERT INTO nemo_quick_start(device_id,user_id,reply_session,reply_at)
        SELECT device_id,owner_user_id,?,? FROM devices WHERE ${owned}
        ON CONFLICT(device_id,user_id) DO UPDATE SET
          reply_session=excluded.reply_session, reply_at=excluded.reply_at,
          conversation=CASE WHEN voice_session=excluded.reply_session
            AND voice_at BETWEEN excluded.reply_at-120000 AND excluded.reply_at THEN 1 ELSE 0 END
        WHERE conversation=0 AND (reply_at IS NULL OR excluded.reply_at>=reply_at)
      `).bind(evidence.voiceSession, evidence.at, ...keys(device)).run();
    }
  } catch (err) {
    if (isMissingQuickStartTableError(err)) return false;
    throw err;
  }
  return Number(result.meta?.changes) > 0;
}
