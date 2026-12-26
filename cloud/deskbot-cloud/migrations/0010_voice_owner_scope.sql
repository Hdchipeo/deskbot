-- Reset personal voice settings atomically when the actual account changes.
CREATE TRIGGER reset_voice_config_on_owner_change
AFTER UPDATE OF owner_user_id ON devices
WHEN OLD.owner_user_id IS NOT NULL AND NEW.owner_user_id IS NOT OLD.owner_user_id
BEGIN
  UPDATE device_voice_configs
  SET mode = 'xiaozhi',
      language = 'vi-VN',
      voice = '',
      preset = 'vi_general',
      custom_prompt = '',
      idle_seconds = 20,
      token_version = token_version + 1,
      config_version = config_version + 1,
      updated_at = unixepoch()
  WHERE device_id = NEW.device_id;
END;
