CREATE TABLE nemo_quick_start (
  device_id TEXT NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
  user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  hidden INTEGER NOT NULL DEFAULT 0,
  wifi INTEGER NOT NULL DEFAULT 0,
  conversation INTEGER NOT NULL DEFAULT 0,
  voice_session TEXT,
  voice_at INTEGER,
  reply_session TEXT,
  reply_at INTEGER,
  explored INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (device_id, user_id)
);

CREATE TRIGGER clear_quick_start_on_owner_change
AFTER UPDATE OF owner_user_id ON devices
WHEN NEW.owner_user_id IS NOT OLD.owner_user_id
BEGIN
  DELETE FROM nemo_quick_start WHERE device_id = OLD.device_id;
END;
