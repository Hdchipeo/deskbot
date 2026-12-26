// Phase 2 Cloud APIs: Comprehensive Schedules (6 kinds) & Personal Memories -> https://mcp.chotdiy.store.

import { listMcpDevices, syncDeviceMemoryTool } from "./mcp_hub_client.mjs";

const VALID_SCHEDULE_KINDS = new Set([
  "timer",
  "alarm",
  "reminder",
  "daily_plan",
  "timetable",
  "event",
]);

const VALID_MEMORY_CATEGORIES = new Set([
  "profile",
  "preference",
  "routine",
  "contact",
  "fact",
  "note",
]);

function jsonResp(data, status = 200) {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "Cache-Control": "no-store",
    },
  });
}

async function readJsonBody(request) {
  try {
    const body = await request.json();
    return body && typeof body === "object" ? body : null;
  } catch {
    return null;
  }
}

function parseScheduleRow(row) {
  let payload = {};
  try {
    payload = JSON.parse(row.payload_json || "{}");
  } catch {
    payload = {};
  }
  return {
    id: row.id,
    device_id: row.device_id,
    kind: row.kind,
    title: row.title,
    payload,
    enabled: row.enabled === 1 || row.enabled === true,
    version: row.version,
    updated_at: row.updated_at,
  };
}

async function syncAllDeviceMemoriesToMcp(env, device, deps = {}) {
  const nowSec = Math.floor(Date.now() / 1000);
  const resAll = await env.NEMO_DB.prepare(
    `SELECT id, user_id, device_id, category, content, enabled, mcp_tool_id, sync_status, last_error, retry_count, updated_at, synced_at
     FROM user_memories WHERE device_id = ? AND user_id = ? ORDER BY updated_at ASC`,
  )
    .bind(device.device_id, device.owner_user_id)
    .all();
  const memories = resAll?.results || [];

  const mcpDeviceId = String(device.mcp_device_id || "").trim();
  if (!mcpDeviceId) {
    if (memories.length > 0) {
      await env.NEMO_DB.prepare(
        "UPDATE user_memories SET sync_status = 'pending_link', last_error = NULL WHERE device_id = ? AND user_id = ?",
      )
        .bind(device.device_id, device.owner_user_id)
        .run();
    }
    return {
      ok: false,
      skipped: true,
      reason: "pending_link",
      message: "Device is not yet linked to mcp.chotdiy.store",
    };
  }

  // Check the binding again after reading memories and before publishing.
  const current = await env.NEMO_DB.prepare(
    "SELECT owner_user_id, ownership_version, mcp_device_id FROM devices WHERE device_id = ?"
  ).bind(device.device_id).first();
  if (!env.MCP_HUB_API_KEY || current?.owner_user_id !== device.owner_user_id ||
      current?.ownership_version !== device.ownership_version || current?.mcp_device_id !== mcpDeviceId) {
    return { ok:false, skipped:true, reason:"unverified_link" };
  }
  const syncRes = await syncDeviceMemoryTool({
    baseUrl: env.MCP_HUB_BASE_URL || undefined,
    apiKey: env.MCP_HUB_API_KEY || "",
    deviceId: device.device_id,
    mcpDeviceId,
    memories,
    updatedAtIso: new Date(nowSec * 1000).toISOString(),
    fetchImpl: (url,init) => (deps.fetchImpl || fetch)(url,{
      ...init, redirect:"manual", signal:AbortSignal.timeout(10000)
    }),
  });

  if (syncRes.ok) {
    await env.NEMO_DB.prepare(
      `UPDATE user_memories
       SET mcp_tool_id = ?, sync_status = 'synced', last_error = NULL, synced_at = ?
       WHERE device_id = ? AND user_id = ?`,
    )
      .bind(syncRes.toolId, nowSec, device.device_id, device.owner_user_id)
      .run();
    deps.logEvent?.("info", "mcp_memories_synced", {
      deviceId: device.device_id,
      toolId: syncRes.toolId,
      count: memories.length,
    });
  } else {
    await env.NEMO_DB.prepare(
      `UPDATE user_memories
       SET sync_status = 'failed', last_error = ?, retry_count = retry_count + 1
       WHERE device_id = ? AND user_id = ?`,
    )
      .bind(String(syncRes.error || "MCP sync failed").slice(0, 240), device.device_id, device.owner_user_id)
      .run();
    deps.logEvent?.("warn", "mcp_memories_sync_failed", {
      deviceId: device.device_id,
      status: syncRes.status,
      error: syncRes.error,
    });
  }

  return syncRes;
}

export async function handleNemoPhase2Request({ request, env, auth, device, subPath, deps = {} }) {
  const url = new URL(request.url);
  const nowSec = Math.floor(Date.now() / 1000);

  // ---------------- Schedules CRUD + Bundle ----------------
  if (subPath === "/schedules" && request.method === "GET") {
    const kind = url.searchParams.get("kind");
    let res = null;
    if (kind && VALID_SCHEDULE_KINDS.has(kind)) {
      res = await env.NEMO_DB.prepare(
        `SELECT id, device_id, kind, title, payload_json, enabled, version, updated_at
         FROM schedules WHERE device_id = ? AND kind = ? AND user_id = ? ORDER BY updated_at DESC`,
      )
        .bind(device.device_id, kind, device.owner_user_id)
        .all();
    } else {
      res = await env.NEMO_DB.prepare(
        `SELECT id, device_id, kind, title, payload_json, enabled, version, updated_at
         FROM schedules WHERE device_id = ? AND user_id = ? ORDER BY updated_at DESC`,
      )
        .bind(device.device_id, device.owner_user_id)
        .all();
    }
    const items = (res?.results || []).map(parseScheduleRow);
    return jsonResp({ ok: true, items });
  }

  if (subPath === "/schedules/bundle" && request.method === "GET") {
    const res = await env.NEMO_DB.prepare(
      `SELECT id, device_id, kind, title, payload_json, enabled, version, updated_at
       FROM schedules WHERE device_id = ? AND enabled = 1 AND user_id = ? ORDER BY kind ASC, updated_at ASC`,
    )
      .bind(device.device_id, device.owner_user_id)
      .all();
    const items = (res?.results || []).map(parseScheduleRow);
    const maxVersion = items.reduce((acc, it) => Math.max(acc, Number(it.version || 0)), 0);
    return jsonResp({
      ok: true,
      device_id: device.device_id,
      generated_at: nowSec,
      version: maxVersion,
      items,
    });
  }

  if (subPath === "/schedules" && request.method === "POST") {
    const body = await readJsonBody(request);
    if (!body) return jsonResp({ ok: false, error: "Invalid JSON" }, 400);

    const kind = String(body.kind || "").trim();
    const title = String(body.title || "").trim().slice(0, 80);
    const payload = body.payload && typeof body.payload === "object" ? body.payload : {};
    const enabled = body.enabled === false || body.enabled === 0 ? 0 : 1;

    if (!VALID_SCHEDULE_KINDS.has(kind)) {
      return jsonResp({ ok: false, error: "Invalid schedule kind" }, 400);
    }
    if (!title) {
      return jsonResp({ ok: false, error: "Schedule title is required" }, 400);
    }

    const key = payload.calendar_key;
    let id = crypto.randomUUID();
    if (key !== undefined) {
      if (kind !== "event" || typeof key !== "string" || !key || key.length > 512 ||
          !Number.isSafeInteger(payload.start_ms) || payload.start_ms < 0 ||
          !["calendar", "apple_reminder"].includes(payload.source_kind)) {
        return jsonResp({ok:false,error:"Invalid calendar occurrence"},400);
      }
      // Include authenticated ownership and device identity in the import key.
      const digest = await crypto.subtle.digest("SHA-256",
        new TextEncoder().encode(JSON.stringify([auth.userId, device.device_id, key])));
      id = [...new Uint8Array(digest)].map(byte=>byte.toString(16).padStart(2,"0")).join("");
    }
    const payloadJson = JSON.stringify(payload);
    await env.NEMO_DB.prepare(
      `INSERT INTO schedules (id, device_id, kind, title, payload_json, enabled, version, updated_at, user_id)
       VALUES (?, ?, ?, ?, ?, ?, 1, ?, ?)
       ${key !== undefined ? "ON CONFLICT(id) DO UPDATE SET title=excluded.title,payload_json=excluded.payload_json,version=schedules.version+1,updated_at=excluded.updated_at WHERE schedules.user_id=excluded.user_id AND schedules.device_id=excluded.device_id" : ""}`,
    )
      .bind(id, device.device_id, kind, title, payloadJson, enabled, nowSec, auth.userId)
      .run();

    const imported = key !== undefined ? await env.NEMO_DB.prepare(
      "SELECT id, device_id, kind, title, payload_json, enabled, version, updated_at FROM schedules WHERE id = ? AND device_id = ? AND user_id = ?"
    ).bind(id,device.device_id,auth.userId).first() : null;
    const item = parseScheduleRow(imported || {
      id,
      device_id: device.device_id,
      kind,
      title,
      payload_json: payloadJson,
      enabled,
      version: 1,
      updated_at: nowSec,
    });
    return jsonResp({ ok: true, item }, 201);
  }

  const schedIdMatch = subPath.match(/^\/schedules\/([a-zA-Z0-9_-]{4,64})$/);
  if (schedIdMatch) {
    const scheduleId = schedIdMatch[1];
    const existing = await env.NEMO_DB.prepare(
      `SELECT id, device_id, kind, title, payload_json, enabled, version, updated_at
       FROM schedules WHERE id = ? AND device_id = ? AND user_id = ?`,
    )
      .bind(scheduleId, device.device_id, device.owner_user_id)
      .first();

    if (!existing) {
      return jsonResp({ ok: false, error: "Schedule not found" }, 404);
    }

    if (request.method === "PUT") {
      const body = await readJsonBody(request);
      if (!body) return jsonResp({ ok: false, error: "Invalid JSON" }, 400);

      const nextKind = body.kind !== undefined ? String(body.kind).trim() : existing.kind;
      if (!VALID_SCHEDULE_KINDS.has(nextKind)) {
        return jsonResp({ ok: false, error: "Invalid schedule kind" }, 400);
      }
      const nextTitle =
        body.title !== undefined
          ? String(body.title).trim().slice(0, 80) || existing.title
          : existing.title;
      const nextPayloadJson =
        body.payload !== undefined && typeof body.payload === "object"
          ? JSON.stringify(body.payload)
          : existing.payload_json;
      const nextEnabled =
        body.enabled !== undefined
          ? (body.enabled === false || body.enabled === 0 ? 0 : 1)
          : existing.enabled;
      const nextVersion = Number(existing.version || 1) + 1;

      await env.NEMO_DB.prepare(
        `UPDATE schedules
         SET kind = ?, title = ?, payload_json = ?, enabled = ?, version = ?, updated_at = ?
         WHERE id = ? AND device_id = ? AND user_id = ?`,
      )
        .bind(nextKind, nextTitle, nextPayloadJson, nextEnabled, nextVersion, nowSec, scheduleId, device.device_id, device.owner_user_id)
        .run();

      const item = parseScheduleRow({
        id: scheduleId,
        device_id: device.device_id,
        kind: nextKind,
        title: nextTitle,
        payload_json: nextPayloadJson,
        enabled: nextEnabled,
        version: nextVersion,
        updated_at: nowSec,
      });
      return jsonResp({ ok: true, item });
    }

    if (request.method === "DELETE") {
      await env.NEMO_DB.prepare("DELETE FROM schedules WHERE id = ? AND device_id = ? AND user_id = ?")
        .bind(scheduleId, device.device_id, device.owner_user_id)
        .run();
      return jsonResp({ ok: true });
    }
  }

  // ---------------- Personal Memories -> https://mcp.chotdiy.store ----------------
  if (subPath === "/memories/mcp-devices" && request.method === "GET") {
    if (!env.MCP_HUB_API_KEY || !device.mcp_device_id) return jsonResp({ ok:true, linked_id:null, devices:[] });
    const res = await listMcpDevices({
      baseUrl: env.MCP_HUB_BASE_URL || undefined,
      apiKey: env.MCP_HUB_API_KEY || "",
      fetchImpl: (url,init) => (deps.fetchImpl || fetch)(url,{
      ...init, redirect:"manual", signal:AbortSignal.timeout(10000)
    }),
    });
    if (!res.ok) {
      return jsonResp({ ok: false, error: res.error || "Upstream error", devices: [] }, 502);
    }
    return jsonResp({
      ok: true,
      linked_id: device.mcp_device_id || null,
      devices: res.devices.filter(d => d.id === device.mcp_device_id),
    });
  }

  if (subPath === "/memories" && request.method === "GET") {
    let res = await env.NEMO_DB.prepare(
      `SELECT id, user_id, device_id, category, content, enabled, mcp_tool_id, sync_status, last_error, retry_count, updated_at, synced_at
       FROM user_memories WHERE device_id = ? AND user_id = ? ORDER BY updated_at DESC`,
    )
      .bind(device.device_id, device.owner_user_id)
      .all();
    const items = (res?.results || []).map((r) => ({
      ...r,
      enabled: r.enabled === 1 || r.enabled === true,
    }));
    const counts = { synced: 0, pending: 0, failed: 0, pending_link: 0 };
    for (const item of items) {
      if (counts[item.sync_status] !== undefined) {
        counts[item.sync_status]++;
      }
    }
    return jsonResp({
      ok: true,
      mcp_device_id: device.mcp_device_id || null,
      counts,
      items,
    });
  }

  if (subPath === "/memories/sync" && request.method === "POST") {
    const mcpSync = await syncAllDeviceMemoriesToMcp(env, device, deps);
    return jsonResp({ ok: true, mcp_sync: mcpSync });
  }

  if (subPath === "/memories" && request.method === "POST") {
    const body = await readJsonBody(request);
    if (!body) return jsonResp({ ok: false, error: "Invalid JSON" }, 400);

    const category = String(body.category || "note").trim();
    const content = String(body.content || "").trim().slice(0, 500);
    const enabled = body.enabled === false || body.enabled === 0 ? 0 : 1;

    if (!VALID_MEMORY_CATEGORIES.has(category)) {
      return jsonResp({ ok: false, error: "Invalid memory category" }, 400);
    }
    if (!content) {
      return jsonResp({ ok: false, error: "Memory content is required" }, 400);
    }

    const id = crypto.randomUUID();
    await env.NEMO_DB.prepare(
      `INSERT INTO user_memories (id, user_id, device_id, category, content, enabled, mcp_tool_id, sync_status, last_error, retry_count, updated_at, synced_at)
       VALUES (?, ?, ?, ?, ?, ?, NULL, 'pending', NULL, 0, ?, NULL)`,
    )
      .bind(id, auth.userId, device.device_id, category, content, enabled, nowSec)
      .run();

    const mcpSync = await syncAllDeviceMemoriesToMcp(env, device, deps);
    const saved = await env.NEMO_DB.prepare(
      `SELECT id, user_id, device_id, category, content, enabled, mcp_tool_id, sync_status, last_error, retry_count, updated_at, synced_at
       FROM user_memories WHERE id = ? AND device_id = ? AND user_id = ?`,
    )
      .bind(id, device.device_id, device.owner_user_id)
      .first();

    return jsonResp(
      {
        ok: true,
        memory: saved ? { ...saved, enabled: saved.enabled === 1 || saved.enabled === true } : null,
        mcp_sync: mcpSync,
      },
      201,
    );
  }

  const memIdMatch = subPath.match(/^\/memories\/([a-zA-Z0-9_-]{4,64})$/);
  if (memIdMatch) {
    const memoryId = memIdMatch[1];
    const existing = await env.NEMO_DB.prepare(
      `SELECT id, user_id, device_id, category, content, enabled
       FROM user_memories WHERE id = ? AND device_id = ? AND user_id = ?`,
    )
      .bind(memoryId, device.device_id, device.owner_user_id)
      .first();
    if (!existing) {
      return jsonResp({ ok: false, error: "Memory not found" }, 404);
    }

    if (request.method === "PUT") {
      const body = await readJsonBody(request);
      if (!body) return jsonResp({ ok: false, error: "Invalid JSON" }, 400);

      const nextCat = body.category !== undefined ? String(body.category).trim() : existing.category;
      if (!VALID_MEMORY_CATEGORIES.has(nextCat)) {
        return jsonResp({ ok: false, error: "Invalid memory category" }, 400);
      }
      const nextContent =
        body.content !== undefined
          ? String(body.content).trim().slice(0, 500) || existing.content
          : existing.content;
      const nextEnabled =
        body.enabled !== undefined
          ? (body.enabled === false || body.enabled === 0 ? 0 : 1)
          : existing.enabled;

      await env.NEMO_DB.prepare(
        `UPDATE user_memories
         SET category = ?, content = ?, enabled = ?, sync_status = 'pending', updated_at = ?
         WHERE id = ? AND device_id = ? AND user_id = ?`,
      )
        .bind(nextCat, nextContent, nextEnabled, nowSec, memoryId, device.device_id, device.owner_user_id)
        .run();

      const mcpSync = await syncAllDeviceMemoriesToMcp(env, device, deps);
      const updated = await env.NEMO_DB.prepare(
        `SELECT id, user_id, device_id, category, content, enabled, mcp_tool_id, sync_status, last_error, retry_count, updated_at, synced_at
         FROM user_memories WHERE id = ? AND device_id = ? AND user_id = ?`,
      )
        .bind(memoryId, device.device_id, device.owner_user_id)
        .first();

      return jsonResp({
        ok: true,
        memory: updated ? { ...updated, enabled: updated.enabled === 1 || updated.enabled === true } : null,
        mcp_sync: mcpSync,
      });
    }

    if (request.method === "DELETE") {
      await env.NEMO_DB.prepare("DELETE FROM user_memories WHERE id = ? AND device_id = ? AND user_id = ?")
        .bind(memoryId, device.device_id, device.owner_user_id)
        .run();

      const mcpSync = await syncAllDeviceMemoriesToMcp(env, device, deps);
      return jsonResp({ ok: true, mcp_sync: mcpSync });
    }
  }

  return jsonResp({ ok: false, error: "Not found" }, 404);
}
