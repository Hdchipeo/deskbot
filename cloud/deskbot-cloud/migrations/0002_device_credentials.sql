CREATE TABLE device_credentials (
  device_id TEXT PRIMARY KEY NOT NULL CHECK(length(device_id) BETWEEN 3 AND 23
    AND device_id NOT GLOB '*[^a-z0-9-]*' AND device_id NOT LIKE '-%'),
  hardware_id TEXT UNIQUE NOT NULL CHECK(length(hardware_id)=12 AND hardware_id NOT GLOB '*[^0-9a-f]*'),
  key_hash TEXT UNIQUE NOT NULL CHECK(length(key_hash)=64 AND key_hash NOT GLOB '*[^0-9a-f]*'),
  key_version INTEGER NOT NULL CHECK(key_version>=1),
  state TEXT NOT NULL CHECK(state IN ('pending','active','revoked')),
  expires_at INTEGER,
  updated_at INTEGER NOT NULL DEFAULT (unixepoch())
);
CREATE TRIGGER credential_guard BEFORE UPDATE ON device_credentials
WHEN NEW.device_id<>OLD.device_id OR NEW.hardware_id<>OLD.hardware_id OR OLD.state='revoked'
  OR NEW.key_version<>OLD.key_version+(NEW.key_hash<>OLD.key_hash)
BEGIN SELECT RAISE(ABORT,'invalid credential change'); END;
CREATE TRIGGER credential_keep BEFORE DELETE ON device_credentials
BEGIN SELECT RAISE(ABORT,'revoke instead'); END;
CREATE TRIGGER credential_reset AFTER UPDATE ON device_credentials
BEGIN DELETE FROM pairing_codes WHERE device_id=NEW.device_id AND claimed_at IS NULL; END;
DELETE FROM pairing_codes WHERE claimed_at IS NULL;
CREATE TRIGGER latest_pair AFTER INSERT ON pairing_codes
BEGIN DELETE FROM pairing_codes WHERE device_id=NEW.device_id AND code<>NEW.code AND claimed_at IS NULL; END;

-- A conditional UPDATE consumes the code and sets ownership in the same statement.
ALTER TABLE pairing_codes ADD COLUMN requested_name TEXT;
CREATE TRIGGER claim_owner AFTER UPDATE OF claimed_at ON pairing_codes
WHEN NEW.claimed_at IS NOT NULL
BEGIN
  INSERT INTO devices(device_id,owner_user_id,device_secret_hash,name,claimed_at,created_at)
  VALUES(NEW.device_id,NEW.claimed_by_user_id,'',coalesce(NEW.requested_name,'Nemo'),NEW.claimed_at,NEW.claimed_at)
  ON CONFLICT(device_id) DO UPDATE SET owner_user_id=excluded.owner_user_id,
    name=coalesce(NEW.requested_name,devices.name),claimed_at=excluded.claimed_at
  WHERE devices.owner_user_id IS NULL OR devices.owner_user_id=excluded.owner_user_id;
END;
CREATE TABLE claim_rate(user_id TEXT PRIMARY KEY, minute INTEGER NOT NULL, attempts INTEGER NOT NULL);

CREATE UNIQUE INDEX unique_hub_device ON devices(mcp_device_id) WHERE mcp_device_id IS NOT NULL AND mcp_device_id<>'';
CREATE TABLE released_devices(device_id TEXT PRIMARY KEY, prior_owner TEXT NOT NULL);
CREATE TRIGGER retain_owner AFTER UPDATE OF owner_user_id ON devices
WHEN OLD.owner_user_id IS NOT NULL AND NEW.owner_user_id IS NULL
BEGIN
  INSERT OR REPLACE INTO released_devices VALUES(OLD.device_id,OLD.owner_user_id);
  DELETE FROM pairing_codes WHERE device_id=OLD.device_id AND claimed_at IS NULL;
END;
