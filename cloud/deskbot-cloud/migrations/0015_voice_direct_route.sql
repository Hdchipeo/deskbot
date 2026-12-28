-- Nemo Direct Gateway Production v1.0: additive per-device route override & secondary fallback.
-- Existing rows stay NULL, preserving global voice_gateway_policy.public_ws_url for all customer robots.
ALTER TABLE device_voice_configs ADD COLUMN ws_url_override TEXT DEFAULT NULL;
ALTER TABLE device_voice_configs ADD COLUMN secondary_ws_url TEXT DEFAULT NULL;
