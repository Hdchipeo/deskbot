# Nemo App & Deskbot-2 Master Specification (Phase 0 Baseline)

**Target Platforms:** Android & iOS (Flutter 3.x) + Deskbot-2 Firmware (ESP32-S3 / ESP-IDF 6.0.2 / LVGL 9.5) + Cloudflare Edge (`deskbot-api.chotdiy.store`) + ChotDIY MCP Hub (`https://mcp.chotdiy.store`).

---

## 1. End-to-End Architecture

```mermaid
flowchart LR
    subgraph Mobile["App Nemo (Flutter: Android & iOS)"]
        UI["Flutter UI (Riverpod + GoRouter)"]
        AND["Android Native Bridge (NotificationListener + MediaSession)"]
        IOS["iOS Native (BLE ANCS/AMS - Phase 4)"]
    end

    subgraph Cloud["Cloudflare Edge (deskbot-api.chotdiy.store)"]
        API["Worker REST + JWT Auth"]
        D1["Cloudflare D1 (NEMO_DB)"]
        DO["Durable Object (DeskbotSessionDO)"]
        R2["R2 Bucket (SD_STAGING)"]
    end

    subgraph MCP["ChotDIY Xiaozhi MCP Hub (https://mcp.chotdiy.store)"]
        MCPAPI["FastAPI REST (/api/tools, /api/devices/* + X-API-Key)"]
        BRIDGE["Inverted WS Bridge -> wss://api.xiaozhi.me/mcp"]
    end

    subgraph Robot["Deskbot-2 Firmware (ESP32-S3)"]
        CB["DeskbotCloudBridge (TLS WS + RPC)"]
        DISP["LVGL 9.5 (AMOLED 466x466 + Vector SVG + Now Playing)"]
        RTC["RtcScheduler (NVS + PCF85063 + SD schedule.json)"]
    end

    UI <-->|"HTTPS REST + WSS"| API
    UI <-->|"WSS Realtime"| DO
    AND -->|"Push Notify / Media Sync"| DO
    IOS -.->|"BLE ANCS / AMS (Phase 4)"| Robot
    API <--> D1
    API -->|"Sync Memory + Retry"| MCPAPI
    MCPAPI --> BRIDGE
    DO <-->|"TLS WS RPC"| CB
    R2 -->|"HTTPS Pull + SHA256"| CB
    CB --> DISP
    CB --> RTC
```

---

## 2. REST API v1 Contract (`deskbot-api.chotdiy.store`)

All `/api/v1/*` endpoints except `/api/v1/auth/register`, `/api/v1/auth/login`, and `/api/v1/auth/refresh` require:
`Authorization: Bearer <access_jwt>`

### 2.1. Authentication
| Method | Path | Request Body | Response (`200` / `201`) |
| :--- | :--- | :--- | :--- |
| `POST` | `/api/v1/auth/register` | `{ "email", "password", "display_name" }` | `{ "user", "access_token", "refresh_token", "expires_in" }` |
| `POST` | `/api/v1/auth/login` | `{ "email", "password", "device_label" }` | `{ "user", "access_token", "refresh_token", "expires_in" }` |
| `POST` | `/api/v1/auth/refresh` | `{ "refresh_token" }` | `{ "access_token", "refresh_token", "expires_in" }` |
| `POST` | `/api/v1/auth/logout` | `{ "refresh_token" }` | `{ "ok": true }` |
| `GET` | `/api/v1/auth/me` | — | `{ "id", "email", "display_name", "created_at" }` |

### 2.2. Devices & Pairing
| Method | Path | Purpose |
| :--- | :--- | :--- |
| `GET` | `/api/v1/devices` | List devices owned by authenticated user (`owner_user_id = user.id`). |
| `POST` | `/api/v1/devices/claim` | Verify 6-char QR claim code (`pairing_codes`), bind `device_id` to `user.id`. |
| `PATCH` | `/api/v1/devices/:deviceId` | Rename device or link `mcp_device_id` / `mcp_endpoint_url`. |
| `DELETE` | `/api/v1/devices/:deviceId` | Unbind device from user account. |
| `GET` | `/api/v1/devices/:deviceId/status` | Read live Durable Object session status + telemetry snapshot. |

### 2.3. Schedules (6 Kinds)
Supported `kind` values: `timer` | `alarm` | `reminder` | `daily_plan` | `timetable` | `event`.

| Method | Path | Purpose |
| :--- | :--- | :--- |
| `GET` | `/api/v1/devices/:deviceId/schedules` | List all schedule items for device. |
| `POST` | `/api/v1/devices/:deviceId/schedules` | Create schedule item in D1 and push `schedule_sync` RPC to Deskbot. |
| `PUT` | `/api/v1/devices/:deviceId/schedules/:id` | Update schedule item and bump `version`. |
| `DELETE` | `/api/v1/devices/:deviceId/schedules/:id` | Delete schedule item and sync removal to Deskbot. |

### 2.4. Personal Memories -> `https://mcp.chotdiy.store`
Supported `category` values: `profile` | `preference` | `routine` | `contact` | `fact` | `note`.

| Method | Path | Purpose |
| :--- | :--- | :--- |
| `GET` | `/api/v1/devices/:deviceId/memories` | List user memories + `sync_status` (`pending`, `synced`, `failed`). |
| `POST` | `/api/v1/devices/:deviceId/memories` | Save to D1 (`pending`) and trigger server-to-server MCP Hub sync. |
| `PUT` | `/api/v1/devices/:deviceId/memories/:id` | Update memory and re-sync unified MCP tool. |
| `DELETE` | `/api/v1/devices/:deviceId/memories/:id` | Delete memory and re-sync unified MCP tool. |
| `POST` | `/api/v1/devices/:deviceId/memories/sync` | Force manual re-sync to `https://mcp.chotdiy.store`. |

---

## 3. Extended WebSocket RPC v2 Contract (App <-> DO <-> Firmware)

Existing firmware RPCs preserved: `get_status`, `sd_rescan`, `list_scenarios`, `play_scenario`, `stop_scenario`, `set_eye_theme`, `set_sound_pack`, `show_media`, `jukebox`, `alarm`, `mic_debug`, `subtitle_config`.

New RPCs added across Phase 1–3:

### 3.1. `push_notification` (App -> Firmware)
```json
{
  "type": "rpc",
  "req_id": "ntf_102",
  "cmd": "push_notification",
  "params": {
    "app_id": "zalo",
    "sender": "Minh Tâm",
    "body": "Tối nay 8h họp dự án Nemo nhé",
    "duration_ms": 6000,
    "chime": true,
    "ts_ms": 1765659028000
  }
}
```

### 3.2. `phone_media_sync` (App -> Firmware) & `phone_media_control` (Firmware -> App)
```json
{
  "type": "rpc",
  "req_id": "mus_205",
  "cmd": "phone_media_sync",
  "params": {
    "state": "playing",
    "source": "spotify",
    "title": "Nơi Này Có Anh",
    "artist": "Sơn Tùng M-TP",
    "duration_ms": 260000,
    "position_ms": 42500,
    "ts_ms": 1765659028000,
    "accent_rgb": "0x1DB954"
  }
}
```
Touch control event sent back from Deskbot AMOLED screen to App Nemo:
```json
{
  "type": "device_event",
  "event": "phone_media_control",
  "params": { "action": "next" }
}
```
Supported `action`: `play`, `pause`, `toggle`, `next`, `prev`.

### 3.3. `schedule_sync` / `set_audio_config` / `set_dance_mode` / `set_timezone`
- `schedule_sync`: Triggers atomic `/sdcard/schedule/schedule.json` pull or direct NVS update for alarms/timers/timetable/events.
- `set_audio_config`: `{ "volume_pct": 80, "mute": false }`.
- `set_dance_mode`: `{ "enabled": true, "intensity": "normal" }`.
- `set_timezone`: `{ "tz_offset_min": 420 }`.

---

## 4. Vector SVG Icon Registry (`NotifySvgId`)

Compiled into Flash `constexpr` polylines (`RigSvgPath` format, zero dynamic heap allocation, zero runtime XML parser) for crisp rendering on LVGL 9.5 at 466x466:

| Enum ID | `app_id` string | Brand / Purpose | Default Accent |
| :--- | :--- | :--- | :--- |
| `kGeneric` | `generic` | Default notification bell | `0x26D9FF` |
| `kFacebook` | `facebook` | Facebook | `0x1877F2` |
| `kMessenger` | `messenger` | Facebook Messenger | `0x00B2FF` |
| `kZalo` | `zalo` | Zalo | `0x0068FF` |
| `kTelegram` | `telegram` | Telegram | `0x26A5E4` |
| `kInstagram` | `instagram` | Instagram | `0xE4405F` |
| `kTikTok` | `tiktok` | TikTok | `0xFF0050` |
| `kGmail` | `gmail` | Gmail | `0xEA4335` |
| `kSms` | `sms` | SMS / Messages | `0x34C759` |
| `kPhone` | `phone` | Incoming / Missed Call | `0x30D158` |
| `kCalendar` | `calendar` | Calendar / Event | `0xFF9F0A` |
| `kMusic` | `music` | Music / Media Sync | `0x1DB954` |

---

## 5. Unified Memory Tool Contract (`https://mcp.chotdiy.store`)

To prevent LLM tool list bloat and token waste on Xiaozhi, all enabled user memories for a device are consolidated into a single MCP tool:
- **Tool ID:** `nemo_memory_<device_id>` (sanitized `[a-zA-Z0-9_-]`)
- **Execution Type:** `prompt_template`
- **Auth Header:** `X-API-Key: <MCP_HUB_API_KEY>` (never stored in mobile app; called server-to-server from Cloudflare Worker only).
- **Sync Sequence:**
  1. `PUT https://mcp.chotdiy.store/api/tools/nemo_memory_<device_id>`
  2. If HTTP `404`: `POST https://mcp.chotdiy.store/api/tools`
  3. If `mcp_device_id` is linked: `POST https://mcp.chotdiy.store/api/devices/{mcp_device_id}/tools/nemo_memory_<device_id>` with `{"is_enabled": true}` (triggers `bridge_manager.reload_device()`).

---

## 6. Android vs iOS Parity Plan

- **Phase 1–3 (Launch Priority):** Full Cloud + Android native services:
  - `NemoNotificationService` (`NotificationListenerService`): app whitelist, OTP/sensitive keyword redaction, 1.5s per-app rate limiting.
  - `NemoMediaBridge` (`MediaSessionManager`): active session metadata sync (`500ms` debounce) + transport controls.
- **Phase 4 (iOS Parity):**
  - ESP32-S3 NimBLE GATT Peripheral implementing **BLE ANCS** (Apple Notification Center Service) and **BLE AMS** (Apple Media Service), gated by strict Internal SRAM / PSRAM budget verification.
