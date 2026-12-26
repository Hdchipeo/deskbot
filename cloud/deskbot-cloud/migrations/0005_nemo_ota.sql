CREATE TABLE IF NOT EXISTS ota_releases (
  release_id TEXT PRIMARY KEY,
  build_number INTEGER NOT NULL UNIQUE CHECK(build_number > 0),
  version TEXT NOT NULL,
  manifest TEXT NOT NULL,
  signature TEXT NOT NULL,
  sha256 TEXT NOT NULL,
  size INTEGER NOT NULL CHECK(size BETWEEN 4096 AND 5767168),
  artifact_key TEXT NOT NULL UNIQUE,
  notes TEXT NOT NULL DEFAULT '',
  enabled INTEGER NOT NULL DEFAULT 0 CHECK(enabled IN (0,1))
);
CREATE TABLE IF NOT EXISTS ota_release_devices (
  release_id TEXT NOT NULL REFERENCES ota_releases(release_id),
  device_id TEXT NOT NULL REFERENCES devices(device_id),
  PRIMARY KEY(release_id, device_id)
);
CREATE TABLE IF NOT EXISTS ota_device_versions (
  device_id TEXT PRIMARY KEY REFERENCES devices(device_id),
  build_number INTEGER NOT NULL,
  version TEXT NOT NULL,
  seen_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS ota_jobs (
  job_id TEXT PRIMARY KEY,
  device_id TEXT NOT NULL REFERENCES devices(device_id),
  release_id TEXT NOT NULL REFERENCES ota_releases(release_id),
  owner_user_id TEXT NOT NULL,
  ownership_version INTEGER NOT NULL,
  previous_build INTEGER NOT NULL,
  state TEXT NOT NULL CHECK(state IN ('approved','downloading','verifying','rebooting','valid','rolled_back','failed','cancelled')),
  progress INTEGER NOT NULL DEFAULT 0 CHECK(progress BETWEEN 0 AND 100),
  error TEXT NOT NULL DEFAULT '',
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);
CREATE UNIQUE INDEX IF NOT EXISTS ota_one_active_job ON ota_jobs(device_id)
WHERE state IN ('approved','downloading','verifying','rebooting');
