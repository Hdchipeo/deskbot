-- Voice transcript messages synced between Nemo Voice Gateway and Nemo App.
-- Bounded retention (latest 200 messages per device), strictly per-device isolated,
-- and cleared on device unbind, account deletion, or user clear request.

CREATE TABLE IF NOT EXISTS voice_transcripts (
  id TEXT PRIMARY KEY,
  device_id TEXT NOT NULL,
  session_id TEXT NOT NULL,
  role TEXT NOT NULL CHECK (role IN ('user', 'assistant')),
  text TEXT NOT NULL,
  interrupted INTEGER NOT NULL DEFAULT 0 CHECK (interrupted IN (0, 1)),
  created_at INTEGER NOT NULL DEFAULT (unixepoch() * 1000)
);

CREATE INDEX IF NOT EXISTS idx_voice_transcripts_device_time
  ON voice_transcripts (device_id, created_at DESC, id);
