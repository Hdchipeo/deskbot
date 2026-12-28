import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { DatabaseSync } from "node:sqlite";
import test from "node:test";

const MIG_DIR = new URL("../migrations/", import.meta.url);
const BASE_MIGRATIONS = [
  "0001_init_nemo_app.sql",
  "0002_device_credentials.sql",
  "0003_owner_scope.sql",
  "0004_privacy.sql",
  "0005_nemo_ota.sql",
  "0006_nemo_voice_gateway.sql",
  "0007_voice_transcripts.sql",
  "0008_voice_custom_prompt.sql",
  "0009_google_oauth.sql",
  "0010_voice_owner_scope.sql",
  "0011_voice_studio.sql",
  "0012_graphics_v2_staging.sql",
];

function loadSql(name) {
  return readFileSync(new URL(name, MIG_DIR), "utf8");
}

function loadQuickStartSql() {
  const localUrl = new URL("0013_nemo_quick_start.sql", MIG_DIR);
  if (existsSync(localUrl)) {
    return readFileSync(localUrl, "utf8");
  }
  // On the review branch before merging integration, validate against the copied fixture.
  return `CREATE TABLE nemo_quick_start (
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
END;`;
}

function makeDbAt0012() {
  const db = new DatabaseSync(":memory:");
  for (const f of BASE_MIGRATIONS) {
    db.exec(loadSql(f));
  }
  db.exec(`
    INSERT INTO users(id, email, password_hash, created_at, updated_at)
      VALUES ('u1', 'a@example.com', 'h', 1, 1), ('u2', 'b@example.com', 'h', 1, 1);
    INSERT INTO devices(device_id, owner_user_id, device_secret_hash, created_at, ownership_version)
      VALUES ('db-001', 'u1', 's', 1, 1);
    INSERT INTO device_voice_configs(device_id, mode, voice, custom_prompt, config_version, updated_at)
      VALUES ('db-001', 'nemo_pilot', 'Zephyr', 'giữ nguyên cấu hình', 5, 100);
  `);
  return db;
}

test("upgrade from 0012 preserves owner/device settings in both migration orders", () => {
  const quickStart = loadQuickStartSql();
  const wakeGreeting = loadSql("0014_wake_greeting.sql");

  for (const [label, order] of [
    ["0013_quick_start -> 0014_wake_greeting", [quickStart, wakeGreeting]],
    ["0014_wake_greeting -> 0013_quick_start", [wakeGreeting, quickStart]],
  ]) {
    const db = makeDbAt0012();
    try {
      for (const sql of order) {
        db.exec(sql);
      }
      // Existing device settings remain intact; wake_greeting_enabled defaults to 0.
      const cfg = db.prepare("SELECT * FROM device_voice_configs WHERE device_id='db-001'").get();
      assert.equal(cfg.mode, "nemo_pilot", label);
      assert.equal(cfg.voice, "Zephyr", label);
      assert.equal(cfg.custom_prompt, "giữ nguyên cấu hình", label);
      assert.equal(cfg.config_version, 5, label);
      assert.equal(cfg.wake_greeting_enabled, 0, label);

      const desired = db.prepare("SELECT * FROM voice_studio_desired WHERE device_id='db-001'").get();
      assert.equal(desired.wake_greeting_enabled, 0, label);

      // Quick Start row works alongside wake_greeting_enabled=1.
      db.prepare("UPDATE device_voice_configs SET wake_greeting_enabled=1 WHERE device_id='db-001'").run();
      db.prepare("INSERT INTO nemo_quick_start(device_id, user_id, wifi) VALUES ('db-001', 'u1', 1)").run();
      assert.equal(
        db.prepare("SELECT wifi FROM nemo_quick_start WHERE device_id='db-001' AND user_id='u1'").get().wifi,
        1,
        label,
      );

      // Owner transfer clears BOTH Quick Start and wake_greeting_enabled cleanly.
      db.prepare("UPDATE devices SET owner_user_id='u2', ownership_version=2 WHERE device_id='db-001'").run();
      assert.equal(
        db.prepare("SELECT COUNT(*) AS n FROM nemo_quick_start WHERE device_id='db-001'").get().n,
        0,
        label,
      );
      assert.equal(
        db.prepare("SELECT wake_greeting_enabled FROM device_voice_configs WHERE device_id='db-001'").get().wake_greeting_enabled,
        0,
        label,
      );
    } finally {
      db.close();
    }
  }
});

test("fresh database and independent rollback preserve Quick Start and legacy voice settings", () => {
  const db = new DatabaseSync(":memory:");
  try {
    for (const f of BASE_MIGRATIONS) db.exec(loadSql(f));
    db.exec(loadQuickStartSql());
    db.exec(loadSql("0014_wake_greeting.sql"));
    db.exec(`
      INSERT INTO users(id, email, password_hash, created_at, updated_at) VALUES ('u1', 'a@example.com', 'h', 1, 1);
      INSERT INTO devices(device_id, owner_user_id, device_secret_hash, created_at, ownership_version)
        VALUES ('db-002', 'u1', 's', 1, 1);
      INSERT INTO device_voice_configs(device_id, mode, voice, wake_greeting_enabled, config_version, updated_at)
        VALUES ('db-002', 'nemo_pilot', 'Zephyr', 1, 2, 10);
      INSERT INTO nemo_quick_start(device_id, user_id, conversation) VALUES ('db-002', 'u1', 1);
    `);

    // Roll back 0014 view/trigger to 0011 shape without dropping column (safe additive rollback).
    db.exec(`
      DROP VIEW IF EXISTS voice_studio_desired;
      CREATE VIEW voice_studio_desired AS
      SELECT d.device_id, d.owner_user_id, d.ownership_version AS ownership_epoch,
             COALESCE(c.config_version,1) AS config_version, c.token_version, c.mode,
             c.sound_preset_id, c.pinned_revision, c.dsp_override,
             c.provider, c.model, c.language, c.voice, c.preset, c.custom_prompt,
             c.idle_seconds, c.max_seconds,
             COALESCE(p.id,'') AS preset_id, COALESCE(r.revision,0) AS revision,
             COALESCE(CASE WHEN c.pinned_revision IS NULL THEN p.publication_epoch END,0) AS publication_epoch,
             CASE WHEN c.sound_preset_id IS NULL THEN s.version ELSE 0 END AS default_epoch,
             r.config_json, r.raw_key
      FROM devices d
      LEFT JOIN device_voice_configs c ON c.device_id=d.device_id
      JOIN voice_studio_settings s ON s.id=1
      LEFT JOIN voice_studio_presets p ON p.id=COALESCE(c.sound_preset_id,s.default_preset_id)
      LEFT JOIN voice_studio_revisions r ON r.preset_id=p.id AND r.revision=COALESCE(c.pinned_revision,p.active_revision);
    `);
    assert.equal(db.prepare("SELECT conversation FROM nemo_quick_start WHERE device_id='db-002'").get().conversation, 1);
    assert.equal(db.prepare("SELECT voice FROM device_voice_configs WHERE device_id='db-002'").get().voice, "Zephyr");

    // Independent rollback of Quick Start preserves wake_greeting_enabled & voice config.
    db.exec("DROP TRIGGER IF EXISTS clear_quick_start_on_owner_change; DROP TABLE IF EXISTS nemo_quick_start;");
    assert.equal(
      db.prepare("SELECT wake_greeting_enabled FROM device_voice_configs WHERE device_id='db-002'").get().wake_greeting_enabled,
      1,
    );
  } finally {
    db.close();
  }
});
