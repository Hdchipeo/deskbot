-- Add user-customizable role/style prompt for Nemo Voice & synced text chat.
ALTER TABLE device_voice_configs ADD COLUMN custom_prompt TEXT NOT NULL DEFAULT '';
