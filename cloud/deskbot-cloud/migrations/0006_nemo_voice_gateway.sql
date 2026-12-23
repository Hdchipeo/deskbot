-- Milestone 1: Nemo Voice Gateway Control Plane, Safe Dev Quotas, and Metadata-Only Usage
-- No raw audio, no transcripts, no provider API keys stored in D1.

CREATE TABLE IF NOT EXISTS voice_gateway_policy (
  id INTEGER PRIMARY KEY CHECK (id = 1),
  enabled INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0, 1)),
  public_ws_url TEXT NOT NULL DEFAULT 'wss://voice.chotdiy.store/voice',
  default_device_daily_minutes INTEGER NOT NULL DEFAULT 30 CHECK (default_device_daily_minutes BETWEEN 1 AND 1440),
  fleet_daily_minutes INTEGER NOT NULL DEFAULT 120 CHECK (fleet_daily_minutes BETWEEN 1 AND 14400),
  max_concurrent_sessions INTEGER NOT NULL DEFAULT 5 CHECK (max_concurrent_sessions BETWEEN 1 AND 100),
  updated_at INTEGER NOT NULL DEFAULT (unixepoch())
);

INSERT OR IGNORE INTO voice_gateway_policy (id) VALUES (1);

CREATE TABLE IF NOT EXISTS device_voice_configs (
  device_id TEXT PRIMARY KEY NOT NULL CHECK (length(device_id) BETWEEN 3 AND 23
    AND device_id NOT GLOB '*[^a-z0-9-]*' AND device_id NOT LIKE '-%'),
  mode TEXT NOT NULL DEFAULT 'xiaozhi' CHECK (mode IN ('xiaozhi', 'nemo_pilot')),
  provider TEXT NOT NULL DEFAULT 'gemini' CHECK (provider IN ('gemini')),
  model TEXT NOT NULL DEFAULT 'gemini-live-1',
  language TEXT NOT NULL DEFAULT 'vi-VN',
  voice TEXT NOT NULL DEFAULT '',
  preset TEXT NOT NULL DEFAULT 'vi_general' CHECK (preset IN ('vi_general', 'english_practice')),
  idle_seconds INTEGER NOT NULL DEFAULT 20 CHECK (idle_seconds BETWEEN 5 AND 60),
  max_seconds INTEGER NOT NULL DEFAULT 300 CHECK (max_seconds BETWEEN 30 AND 300),
  daily_minutes_override INTEGER CHECK (daily_minutes_override IS NULL OR (daily_minutes_override BETWEEN 1 AND 1440)),
  token_version INTEGER NOT NULL DEFAULT 1 CHECK (token_version >= 1),
  config_version INTEGER NOT NULL DEFAULT 1 CHECK (config_version >= 1),
  updated_at INTEGER NOT NULL DEFAULT (unixepoch())
);

CREATE TABLE IF NOT EXISTS voice_usage_daily (
  day TEXT NOT NULL,
  device_id TEXT NOT NULL,
  sessions INTEGER NOT NULL DEFAULT 0,
  duration_sec INTEGER NOT NULL DEFAULT 0,
  input_tokens INTEGER NOT NULL DEFAULT 0,
  output_tokens INTEGER NOT NULL DEFAULT 0,
  barge_in_count INTEGER NOT NULL DEFAULT 0,
  updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
  PRIMARY KEY (day, device_id)
);

CREATE TABLE IF NOT EXISTS voice_sessions_log (
  session_id TEXT PRIMARY KEY,
  day TEXT NOT NULL,
  device_id TEXT NOT NULL,
  provider TEXT NOT NULL,
  model TEXT NOT NULL,
  duration_sec INTEGER NOT NULL,
  input_tokens INTEGER NOT NULL,
  output_tokens INTEGER NOT NULL,
  barge_in_count INTEGER NOT NULL DEFAULT 0,
  underruns INTEGER NOT NULL DEFAULT 0,
  close_reason TEXT NOT NULL DEFAULT '',
  created_at INTEGER NOT NULL DEFAULT (unixepoch())
);

CREATE INDEX IF NOT EXISTS idx_voice_sessions_device_day ON voice_sessions_log (device_id, day);
