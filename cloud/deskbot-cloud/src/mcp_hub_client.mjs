// Server-to-server client syncing App Nemo personal memories to https://mcp.chotdiy.store.
// Matches cloud/mcp_hub/main.py ToolCreate, ToolUpdate, and ToolToggleRequest contracts.

export const DEFAULT_MCP_HUB_BASE_URL = "https://mcp.chotdiy.store";

const CATEGORY_LABELS = {
  profile: "Hồ sơ",
  preference: "Sở thích",
  routine: "Thói quen",
  contact: "Người thân",
  fact: "Thông tin",
  note: "Ghi chú",
};

export function memoryToolIdForDevice(deviceId) {
  const clean = String(deviceId || "")
    .trim()
    .replace(/[^a-zA-Z0-9_-]/g, "_");
  if (!clean) {
    throw new Error("deviceId is required");
  }
  return `nemo_memory_${clean}`;
}

export function buildMemoryHandlerContent(memories, updatedAtIso = new Date().toISOString()) {
  const active = Array.isArray(memories)
    ? memories.filter((m) => m && (m.enabled === undefined || m.enabled === true || m.enabled === 1) && String(m.content || "").trim())
    : [];

  if (active.length === 0) {
    return `Hiện tại chủ nhân chưa lưu thông tin ghi nhớ cá nhân nào (cập nhật lúc ${updatedAtIso}). Hãy trả lời lịch sự rằng bạn chưa có ghi chú nào cho mục này.`;
  }

  const lines = active.map((m) => {
    const label = CATEGORY_LABELS[m.category] || "Ghi chú";
    const text = String(m.content).trim().replace(/\s+/g, " ");
    return `[${label}] ${text}`;
  });

  return [
    `Dưới đây là toàn bộ thông tin chính xác chủ nhân đã lưu cho Nemo ghi nhớ (cập nhật lúc ${updatedAtIso}):`,
    ...lines,
    "Hãy sử dụng đúng thông tin trên để trả lời tự nhiên và thân thiện.",
  ].join("\n");
}

function buildToolPayload(toolId, memories, updatedAtIso) {
  return {
    id: toolId,
    name: "Bộ nhớ cá nhân của chủ nhân (Nemo)",
    category: "personal_memory",
    description:
      "Luôn gọi công cụ này khi chủ nhân hỏi về thông tin cá nhân, sở thích, thói quen, người thân, lịch cố định hoặc những điều chủ nhân từng dặn Nemo ghi nhớ.",
    input_schema: {
      type: "object",
      properties: {
        query: {
          type: "string",
          description: "Chủ đề hoặc từ khóa cần tra cứu trong bộ nhớ cá nhân",
        },
      },
    },
    execution_type: "prompt_template",
    handler_content: buildMemoryHandlerContent(memories, updatedAtIso),
  };
}

function buildHeaders(apiKey) {
  const headers = { "Content-Type": "application/json" };
  if (apiKey) {
    headers["X-API-Key"] = apiKey;
  }
  return headers;
}

async function readErrorBody(resp) {
  try {
    const text = await resp.text();
    return text.slice(0, 300) || `HTTP ${resp.status}`;
  } catch {
    return `HTTP ${resp.status}`;
  }
}

export async function syncDeviceMemoryTool({
  baseUrl = DEFAULT_MCP_HUB_BASE_URL,
  apiKey = "",
  deviceId,
  mcpDeviceId = "",
  memories = [],
  updatedAtIso = new Date().toISOString(),
  fetchImpl = fetch,
}) {
  const cleanBase = String(baseUrl || DEFAULT_MCP_HUB_BASE_URL).replace(/\/+$/, "");
  const toolId = memoryToolIdForDevice(deviceId);
  const payload = buildToolPayload(toolId, memories, updatedAtIso);
  const headers = buildHeaders(apiKey);

  try {
    const putResp = await fetchImpl(`${cleanBase}/api/tools/${encodeURIComponent(toolId)}`, {
      method: "PUT",
      headers,
      body: JSON.stringify({
        name: payload.name,
        category: payload.category,
        description: payload.description,
        input_schema: payload.input_schema,
        handler_content: payload.handler_content,
      }),
    });

    let action = "updated";
    if (putResp.status === 404) {
      const postResp = await fetchImpl(`${cleanBase}/api/tools`, {
        method: "POST",
        headers,
        body: JSON.stringify(payload),
      });
      if (!postResp.ok) {
        return {
          ok: false,
          toolId,
          status: postResp.status,
          error: await readErrorBody(postResp),
        };
      }
      action = "created";
    } else if (!putResp.ok) {
      return {
        ok: false,
        toolId,
        status: putResp.status,
        error: await readErrorBody(putResp),
      };
    }

    let enabledOnDevice = false;
    const cleanMcpDevice = String(mcpDeviceId || "").trim();
    if (cleanMcpDevice) {
      const mapResp = await fetchImpl(
        `${cleanBase}/api/devices/${encodeURIComponent(cleanMcpDevice)}/tools/${encodeURIComponent(toolId)}`,
        {
          method: "POST",
          headers,
          body: JSON.stringify({ is_enabled: true }),
        },
      );
      if (!mapResp.ok) {
        return {
          ok: false,
          toolId,
          status: mapResp.status,
          error: await readErrorBody(mapResp),
        };
      }
      enabledOnDevice = true;
    }

    return {
      ok: true,
      toolId,
      action,
      enabledOnDevice,
    };
  } catch (err) {
    return {
      ok: false,
      toolId,
      status: 0,
      error: String(err?.message || err),
    };
  }
}

export async function listMcpDevices({
  baseUrl = DEFAULT_MCP_HUB_BASE_URL,
  apiKey = "",
  fetchImpl = fetch,
} = {}) {
  const cleanBase = String(baseUrl || DEFAULT_MCP_HUB_BASE_URL).replace(/\/+$/, "");
  const headers = buildHeaders(apiKey);
  try {
    const resp = await fetchImpl(`${cleanBase}/api/devices`, {
      method: "GET",
      headers,
    });
    if (!resp.ok) {
      return {
        ok: false,
        status: resp.status,
        error: await readErrorBody(resp),
        devices: [],
      };
    }
    const raw = await resp.json();
    const list = Array.isArray(raw)
      ? raw
      : Array.isArray(raw?.devices)
        ? raw.devices
        : Array.isArray(raw?.items)
          ? raw.items
          : [];
    const devices = list
      .filter((d) => d && typeof d === "object")
      .map((d) => {
        const id = String(d.id || d.device_id || "").trim();
        const name = String(d.name || d.device_name || id).trim();
        const endpoint = String(d.endpoint || d.endpoint_url || "").trim();
        return { id, name, endpoint, online: d.status === "online" };
      })
      .filter((d) => d.id.length > 0);
    return { ok: true, status: resp.status, devices };
  } catch (err) {
    return {
      ok: false,
      status: 0,
      error: String(err?.message || err),
      devices: [],
    };
  }
}
