import test from "node:test";
import assert from "node:assert/strict";

import {
  AUDIO_CATALOG_MANIFEST_KEY,
  AUDIO_CATALOG_PREFIX,
  handleAudioCatalogManifest,
  handleAudioCatalogStage,
  isProtectedR2Key,
} from "../src/audio_catalog.mjs";

const SHA_A = "a".repeat(64);
const SHA_B = "b".repeat(64);
const SAMPLE_MANIFEST = {
  version: "2026.12.24-v1",
  prefix: AUDIO_CATALOG_PREFIX,
  legacy_alarms: ["sunrise_harp.ogg"],
  groups: {
    alarms: [
      {
        dst_path: "sounds/alarms/apple_reflection_glow.ogg",
        r2_key: `${AUDIO_CATALOG_PREFIX}sounds/alarms/apple_reflection_glow.ogg`,
        sha256: SHA_A,
        size: 110516,
      },
    ],
  },
  bundles: {
    nemo_cyber_future: {
      dst_path: "sounds/bundles/nemo_cyber_future.tar",
      r2_key: `${AUDIO_CATALOG_PREFIX}sounds/bundles/nemo_cyber_future.tar`,
      sha256: SHA_B,
      size: 2240000,
    },
  },
};

function makeFakeEnv(manifest = SAMPLE_MANIFEST) {
  const registered = [];
  const objects = new Map();
  if (manifest !== null) {
    objects.set(AUDIO_CATALOG_MANIFEST_KEY, JSON.stringify(manifest));
  }
  return {
    registered,
    env: {
      SD_STAGING: {
        async get(key) {
          if (!objects.has(key)) return null;
          const val = objects.get(key);
          return {
            async text() {
              return val;
            },
          };
        },
      },
      DESKBOT_DO: {
        getByName(deviceId) {
          return {
            async registerR2StagedFile(fileId, dstPath, sha256, size, id, customObjectKey) {
              const row = { fileId, dstPath, sha256, size, id, customObjectKey };
              registered.push(row);
              return { file_id: fileId, dst_path: dstPath, sha256, size };
            },
          };
        },
      },
    },
  };
}

test("isProtectedR2Key protects catalog/ objects and allows staged/ cleanup", () => {
  assert.equal(isProtectedR2Key("catalog/audio/v1/manifest.json"), true);
  assert.equal(isProtectedR2Key("catalog/audio/v1/sounds/alarms/apple_reflection_glow.ogg"), true);
  assert.equal(isProtectedR2Key("staged/production/deskbot-01/abcdef1234567890"), false);
  assert.equal(isProtectedR2Key(""), false);
  assert.equal(isProtectedR2Key(null), false);
});

test("handleAudioCatalogManifest returns 200 with published manifest and 404 when absent", async () => {
  const okCtx = makeFakeEnv(SAMPLE_MANIFEST);
  const resOk = await handleAudioCatalogManifest(
    new Request("https://deskbot-api.chotdiy.store/api/v1/devices/deskbot-01/audio-catalog/manifest"),
    okCtx.env,
  );
  assert.equal(resOk.status, 200);
  const bodyOk = await resOk.json();
  assert.equal(bodyOk.ok, true);
  assert.equal(bodyOk.version, "2026.12.24-v1");
  assert.equal(bodyOk.groups.alarms.length, 1);

  const missingCtx = makeFakeEnv(null);
  const res404 = await handleAudioCatalogManifest(
    new Request("https://deskbot-api.chotdiy.store/api/v1/devices/deskbot-01/audio-catalog/manifest"),
    missingCtx.env,
  );
  assert.equal(res404.status, 404);
});

test("handleAudioCatalogStage registers whitelisted catalog R2 key and rejects unknown paths", async () => {
  const ctx = makeFakeEnv(SAMPLE_MANIFEST);
  const reqOk = new Request(
    "https://deskbot-api.chotdiy.store/api/v1/devices/deskbot-01/audio-catalog/stage",
    {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ dst_path: "sounds/alarms/apple_reflection_glow.ogg" }),
    },
  );
  const resOk = await handleAudioCatalogStage(reqOk, ctx.env, "deskbot-01");
  assert.equal(resOk.status, 200);
  const bodyOk = await resOk.json();
  assert.equal(bodyOk.ok, true);
  assert.equal(bodyOk.storage, "r2_catalog");
  assert.equal(bodyOk.sha256, SHA_A);
  assert.equal(ctx.registered.length, 1);
  assert.equal(
    ctx.registered[0].customObjectKey,
    `${AUDIO_CATALOG_PREFIX}sounds/alarms/apple_reflection_glow.ogg`,
  );

  const reqBad = new Request(
    "https://deskbot-api.chotdiy.store/api/v1/devices/deskbot-01/audio-catalog/stage",
    {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ dst_path: "sounds/alarms/not_in_manifest.ogg" }),
    },
  );
  const res404 = await handleAudioCatalogStage(reqBad, ctx.env, "deskbot-01");
  assert.equal(res404.status, 404);
  assert.equal(ctx.registered.length, 1);

  const reqTrav = new Request(
    "https://deskbot-api.chotdiy.store/api/v1/devices/deskbot-01/audio-catalog/stage",
    {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ dst_path: "sounds/../secret.ogg" }),
    },
  );
  const res400 = await handleAudioCatalogStage(reqTrav, ctx.env, "deskbot-01");
  assert.equal(res400.status, 400);

  const reqTar = new Request(
    "https://deskbot-api.chotdiy.store/api/v1/devices/deskbot-01/audio-catalog/stage",
    {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ dst_path: "sounds/bundles/nemo_cyber_future.tar" }),
    },
  );
  const resTar = await handleAudioCatalogStage(reqTar, ctx.env, "deskbot-01");
  assert.equal(resTar.status, 200);
  const bodyTar = await resTar.json();
  assert.equal(bodyTar.storage, "r2_catalog");
  assert.equal(bodyTar.sha256, SHA_B);

  const reqExe = new Request(
    "https://deskbot-api.chotdiy.store/api/v1/devices/deskbot-01/audio-catalog/stage",
    {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ dst_path: "sounds/bad.sh" }),
    },
  );
  assert.equal((await handleAudioCatalogStage(reqExe, ctx.env, "deskbot-01")).status, 400);
});
