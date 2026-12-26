-- P2A adds Studio state to the existing owner-scoped voice configuration.
CREATE TABLE voice_studio_presets (
  id TEXT PRIMARY KEY,
  label TEXT NOT NULL,
  draft_json TEXT NOT NULL CHECK (json_valid(draft_json)),
  draft_raw_key TEXT,
  version INTEGER NOT NULL DEFAULT 1,
  active_revision INTEGER,
  publication_epoch INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE voice_studio_revisions (
  preset_id TEXT NOT NULL REFERENCES voice_studio_presets(id),
  revision INTEGER NOT NULL,
  config_json TEXT NOT NULL CHECK (json_valid(config_json)),
  raw_key TEXT,
  published_at INTEGER NOT NULL DEFAULT (unixepoch()),
  PRIMARY KEY (preset_id, revision)
);
CREATE TRIGGER voice_studio_revision_immutable_update BEFORE UPDATE ON voice_studio_revisions
BEGIN SELECT RAISE(ABORT, 'Voice Studio revisions are immutable'); END;
CREATE TRIGGER voice_studio_revision_immutable_delete BEFORE DELETE ON voice_studio_revisions
BEGIN SELECT RAISE(ABORT, 'Voice Studio revisions are immutable'); END;

CREATE TABLE voice_studio_settings (
  id INTEGER PRIMARY KEY CHECK (id=1),
  default_preset_id TEXT REFERENCES voice_studio_presets(id),
  version INTEGER NOT NULL DEFAULT 1
);
INSERT INTO voice_studio_settings(id) VALUES(1);

ALTER TABLE device_voice_configs ADD COLUMN sound_preset_id TEXT REFERENCES voice_studio_presets(id);
ALTER TABLE device_voice_configs ADD COLUMN pinned_revision INTEGER;
ALTER TABLE device_voice_configs ADD COLUMN dsp_override TEXT;

CREATE VIEW voice_studio_desired AS
SELECT d.device_id, d.owner_user_id, d.ownership_version AS ownership_epoch,
       COALESCE(c.config_version,1) AS config_version, c.token_version, c.mode,
       c.sound_preset_id, c.pinned_revision, c.dsp_override,
       c.provider, c.model, c.language, c.voice, c.preset, c.custom_prompt,
       c.idle_seconds, c.max_seconds,
       COALESCE(p.id,'') AS preset_id, COALESCE(r.revision,0) AS revision,
       COALESCE(CASE WHEN c.pinned_revision IS NULL THEN p.publication_epoch END,0) AS publication_epoch,
       CASE WHEN c.sound_preset_id IS NULL THEN s.version ELSE 0 END AS default_epoch,
       r.config_json, r.raw_key
FROM devices d
LEFT JOIN device_voice_configs c ON c.device_id=d.device_id
JOIN voice_studio_settings s ON s.id=1
LEFT JOIN voice_studio_presets p ON p.id=COALESCE(c.sound_preset_id,s.default_preset_id)
LEFT JOIN voice_studio_revisions r ON r.preset_id=p.id AND r.revision=COALESCE(c.pinned_revision,p.active_revision);

CREATE TABLE voice_studio_sessions (
  seq INTEGER PRIMARY KEY AUTOINCREMENT,
  session_id TEXT NOT NULL UNIQUE,
  device_id TEXT NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
  ownership_epoch INTEGER NOT NULL,
  config_version INTEGER NOT NULL,
  preset_id TEXT NOT NULL,
  revision INTEGER NOT NULL,
  publication_epoch INTEGER NOT NULL,
  default_epoch INTEGER NOT NULL,
  snapshot_hash TEXT NOT NULL,
  requested_dsp TEXT,
  expires_at INTEGER NOT NULL
);
CREATE INDEX voice_studio_sessions_device_seq ON voice_studio_sessions(device_id,seq);
CREATE INDEX voice_studio_sessions_expires ON voice_studio_sessions(expires_at);

CREATE TABLE voice_studio_applied (
  device_id TEXT PRIMARY KEY REFERENCES devices(device_id) ON DELETE CASCADE,
  session_seq INTEGER NOT NULL,
  ownership_epoch INTEGER NOT NULL,
  config_version INTEGER NOT NULL,
  preset_id TEXT NOT NULL,
  revision INTEGER NOT NULL,
  snapshot_hash TEXT NOT NULL,
  status TEXT NOT NULL CHECK(status IN ('applied','degraded')),
  actual_dsp TEXT NOT NULL,
  applied_at INTEGER NOT NULL DEFAULT (unixepoch())
);
CREATE TABLE voice_studio_preview_quota (
  actor TEXT PRIMARY KEY,
  hour INTEGER NOT NULL,
  used INTEGER NOT NULL
);

CREATE TABLE voice_studio_owner_transfers (
  device_id TEXT PRIMARY KEY REFERENCES devices(device_id) ON DELETE CASCADE
);

CREATE TABLE voice_studio_preview_jobs (
  cache_key TEXT PRIMARY KEY,
  lease_id TEXT NOT NULL,
  expires_at INTEGER NOT NULL
);

CREATE TRIGGER voice_studio_clear_owner_state
AFTER UPDATE OF owner_user_id ON devices
WHEN OLD.owner_user_id IS NOT NULL AND NEW.owner_user_id IS NOT OLD.owner_user_id
BEGIN
  UPDATE device_voice_configs SET sound_preset_id=NULL,pinned_revision=NULL,dsp_override=NULL
    WHERE device_id=NEW.device_id;
  DELETE FROM voice_studio_applied WHERE device_id=NEW.device_id;
  DELETE FROM voice_transcripts WHERE device_id=NEW.device_id;
  INSERT OR IGNORE INTO voice_studio_owner_transfers(device_id) VALUES(NEW.device_id);
  -- Keep a short-lived lease so a late event from the prior owner can be rejected.
END;
