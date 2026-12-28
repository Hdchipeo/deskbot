-- Add per-device wake greeting preference (default OFF for backwards compatibility).
ALTER TABLE device_voice_configs
  ADD COLUMN wake_greeting_enabled INTEGER NOT NULL DEFAULT 0 CHECK (wake_greeting_enabled IN (0, 1));

DROP VIEW IF EXISTS voice_studio_desired;
CREATE VIEW voice_studio_desired AS
SELECT d.device_id, d.owner_user_id, d.ownership_version AS ownership_epoch,
       COALESCE(c.config_version,1) AS config_version, c.token_version, c.mode,
       c.sound_preset_id, c.pinned_revision, c.dsp_override,
       c.provider, c.model, c.language, c.voice, c.preset, c.custom_prompt,
       c.idle_seconds, c.max_seconds,
       COALESCE(c.wake_greeting_enabled,0) AS wake_greeting_enabled,
       COALESCE(p.id,'') AS preset_id, COALESCE(r.revision,0) AS revision,
       COALESCE(CASE WHEN c.pinned_revision IS NULL THEN p.publication_epoch END,0) AS publication_epoch,
       CASE WHEN c.sound_preset_id IS NULL THEN s.version ELSE 0 END AS default_epoch,
       r.config_json, r.raw_key
FROM devices d
LEFT JOIN device_voice_configs c ON c.device_id=d.device_id
JOIN voice_studio_settings s ON s.id=1
LEFT JOIN voice_studio_presets p ON p.id=COALESCE(c.sound_preset_id,s.default_preset_id)
LEFT JOIN voice_studio_revisions r ON r.preset_id=p.id AND r.revision=COALESCE(c.pinned_revision,p.active_revision);

DROP TRIGGER IF EXISTS voice_studio_clear_owner_state;
CREATE TRIGGER voice_studio_clear_owner_state
AFTER UPDATE OF owner_user_id ON devices
WHEN OLD.owner_user_id IS NOT NULL AND NEW.owner_user_id IS NOT OLD.owner_user_id
BEGIN
  UPDATE device_voice_configs
    SET sound_preset_id=NULL,pinned_revision=NULL,dsp_override=NULL,wake_greeting_enabled=0
    WHERE device_id=NEW.device_id;
  DELETE FROM voice_studio_applied WHERE device_id=NEW.device_id;
  DELETE FROM voice_transcripts WHERE device_id=NEW.device_id;
  INSERT OR IGNORE INTO voice_studio_owner_transfers(device_id) VALUES(NEW.device_id);
  -- Keep a short-lived lease so a late event from the prior owner can be rejected.
END;
