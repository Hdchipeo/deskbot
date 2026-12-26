-- Only rows with an identifiable owner are visible in the app.
ALTER TABLE schedules ADD COLUMN user_id TEXT;
UPDATE schedules SET user_id = (SELECT owner_user_id FROM devices d WHERE d.device_id=schedules.device_id);
CREATE INDEX schedules_scope ON schedules(device_id,user_id,kind);
CREATE INDEX memories_scope ON user_memories(device_id,user_id,updated_at);
ALTER TABLE devices ADD COLUMN ownership_version INTEGER NOT NULL DEFAULT 1;
CREATE TRIGGER owner_epoch AFTER UPDATE OF owner_user_id,mcp_device_id ON devices
WHEN NEW.owner_user_id IS NOT OLD.owner_user_id OR NEW.mcp_device_id IS NOT OLD.mcp_device_id
BEGIN
  UPDATE devices SET ownership_version=ownership_version+1 WHERE device_id=NEW.device_id;
END;
CREATE TRIGGER schedule_owner BEFORE INSERT ON schedules
WHEN NEW.user_id IS NOT NULL AND NOT EXISTS (
  SELECT 1 FROM devices WHERE device_id=NEW.device_id AND owner_user_id=NEW.user_id)
BEGIN SELECT RAISE(ABORT,'stale schedule owner'); END;
CREATE TRIGGER schedule_legacy AFTER INSERT ON schedules WHEN NEW.user_id IS NULL
BEGIN
  UPDATE schedules SET user_id=(SELECT owner_user_id FROM devices WHERE device_id=NEW.device_id)
  WHERE id=NEW.id;
END;
CREATE TRIGGER memory_owner BEFORE INSERT ON user_memories
WHEN NOT EXISTS (SELECT 1 FROM devices WHERE device_id=NEW.device_id AND owner_user_id=NEW.user_id)
BEGIN SELECT RAISE(ABORT,'stale memory owner'); END;
CREATE TABLE device_operations(
  device_id TEXT PRIMARY KEY REFERENCES devices(device_id) ON DELETE CASCADE,
  ticket TEXT NOT NULL,
  expires_at INTEGER NOT NULL
);
