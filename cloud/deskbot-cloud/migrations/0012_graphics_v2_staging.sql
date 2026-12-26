-- U1: Persistent owner/device-scoped Graphics V2 staging & preferences.
-- Follows Voice P4 migrations 0010_voice_owner_scope.sql & 0011_voice_studio.sql.
-- Default runtime V2 remains strictly OFF. Never modifies Library50 or Voice tables.

CREATE TABLE graphics_v2_device_prefs (
  device_id TEXT PRIMARY KEY REFERENCES devices(device_id) ON DELETE CASCADE,
  ownership_epoch INTEGER NOT NULL DEFAULT 1,
  enabled_scenarios_json TEXT NOT NULL DEFAULT '["s01_morning_coffee"]' CHECK (json_valid(enabled_scenarios_json)),
  mixer_json TEXT NOT NULL DEFAULT '{"foley":0,"character_sfx":0,"ambience":-6,"voice":0}' CHECK (json_valid(mixer_json)),
  voice_duck_db REAL NOT NULL DEFAULT -12 CHECK (voice_duck_db BETWEEN -30 AND 0),
  preview_fps INTEGER NOT NULL DEFAULT 12 CHECK (preview_fps IN (12, 30)),
  updated_at INTEGER NOT NULL DEFAULT (unixepoch())
);

CREATE TABLE graphics_v2_staging_state (
  device_id TEXT PRIMARY KEY REFERENCES devices(device_id) ON DELETE CASCADE,
  ownership_epoch INTEGER NOT NULL DEFAULT 1,
  revision INTEGER NOT NULL DEFAULT 0,
  state TEXT NOT NULL DEFAULT 'idle' CHECK (state IN (
    'idle',
    'draft',
    'validated',
    'staging_published_awaiting_ack',
    'applied',
    'cancelled',
    'rolled_back'
  )),
  active_ticket_json TEXT CHECK (active_ticket_json IS NULL OR json_valid(active_ticket_json)),
  applied_revision INTEGER,
  applied_bundle_sha256 TEXT,
  last_draft_json TEXT CHECK (last_draft_json IS NULL OR json_valid(last_draft_json)),
  last_validation_json TEXT CHECK (last_validation_json IS NULL OR json_valid(last_validation_json)),
  default_runtime_v2 TEXT NOT NULL DEFAULT 'OFF' CHECK (default_runtime_v2 IN ('OFF', 'BENCH_ONLY')),
  history_json TEXT NOT NULL DEFAULT '[]' CHECK (json_valid(history_json)),
  updated_at INTEGER NOT NULL DEFAULT (unixepoch())
);

CREATE TABLE graphics_v2_ack_nonces (
  device_id TEXT NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
  file_id TEXT NOT NULL,
  revision INTEGER NOT NULL,
  ownership_epoch INTEGER NOT NULL,
  sha256 TEXT NOT NULL,
  applied_at INTEGER NOT NULL DEFAULT (unixepoch()),
  PRIMARY KEY (device_id, file_id, revision, ownership_epoch)
);

CREATE INDEX idx_graphics_v2_ack_device_time ON graphics_v2_ack_nonces(device_id, applied_at);

CREATE TRIGGER graphics_v2_clear_owner_state
AFTER UPDATE OF owner_user_id ON devices
WHEN OLD.owner_user_id IS NOT NULL AND NEW.owner_user_id IS NOT OLD.owner_user_id
BEGIN
  DELETE FROM graphics_v2_device_prefs WHERE device_id = NEW.device_id;
  DELETE FROM graphics_v2_staging_state WHERE device_id = NEW.device_id;
  DELETE FROM graphics_v2_ack_nonces WHERE device_id = NEW.device_id;
END;
