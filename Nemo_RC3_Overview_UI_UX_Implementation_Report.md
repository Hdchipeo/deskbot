# Nemo RC3 Overview & UI/UX Standard v1.0 — Implementation & Deployment Report

**Branch / PR:** `nemo_ui_ux_standards` → [Draft PR #9](https://github.com/Hdchipeo/deskbot/pull/9) (`release/nemo-unified-rc3-db001`)
**Code Commit SHA:** **`263d5c3e94efbb578f063cc9084807a5a5a67d95`** (RC3 baseline `4329c3a6aa91f51b5eb0119e51d178a9f5636593` + UI/UX v1.0 `94a75e6`, `c0d1e45`, `7d1df2b` + wake-greeting hotfix `c7fcd36` merged cleanly with **0 conflicts**)
**Canonical UI/UX Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](docs/design/NEMO_UI_UX_STANDARD.md) (**v1.0**, 2026-12-28)
**Deployed DB-001 Private Beta:** **`https://nemo.chotdiy.store/app/db001-beta/`** (Worker version **`718af499-05d2-4da2-a401-220ca735d91e`**)
**Rollback Pin (Pre-Deploy Worker):** **`39c2e397-c74e-4a58-8ff4-59ddcdd34d0a`** (previous RC3 beta; stable `/app/` preserved byte-for-byte!)
**Scope:** **DB-001 (`deskbot-01`, owner `2a2b73da-ddb7-4d4b-8c0e-52d90546e893`, `ownership_version=1`) ONLY** · **Graphics V2 `OFF`** · **No DB-001 reflash · No fleet OTA**
**Decision:** **`GO` (DB-001 Private Beta Live on Web/Cloud)** · **`HOLD` (Owner physical iPhone sideload + live XiaoZhi/next-session ACK test)** · **NO fleet approval.**

---

## Tóm tắt điều hành (Vietnamese Executive Summary)

- Đã hoàn tất **Nemo UI/UX Standard v1.0**, nhúng đầy đủ font **OFL-1.1 Inter v4.1** (cả `.woff2` cho Web/PWA lẫn 4 file **`.ttf` tĩnh `Regular/Medium/SemiBold/Bold` đạt 102/102 glyph tiếng Việt** cho iOS/Android), và xuất gói duyệt **13 ảnh sau + 2 ảnh trước** (`Nemo_RC3_Overview_UI_UX_Review_Bundle.zip`).
- Đã phối hợp sạch với agent sửa lỗi lời chào đánh thức: merge commit **`c7fcd36`** (`fix/rc3-wake-greeting-regression`, **0 xung đột**) vào `nemo_ui_ux_standards` mà không chạm firmware hay khởi động lại Gateway.
- **Tất cả 3 cổng CI GitHub Actions đều XANH ngay lần đầu:**
  - `Nemo Unified CI Gates` (`52284276296`) — **PASS**
  - `Build Nemo Android APK & AAB` (`52284282911`) — **PASS** (6m5s)
  - `Build Nemo iOS IPA` (`52284276703`) — **PASS** (16m31s, đã xác nhận cả 4 file `Inter-*.ttf` nằm bên trong `NemoApp-unsigned.ipa`)
- **Đã triển khai Private Beta chỉ riêng cho DB-001** (Worker **`718af499-05d2-4da2-a401-220ca735d91e`**) sau khi sao lưu D1 (`56f8d4d3...`), snapshot DB-002/003/004 (`a1bb271a...`), và ghim rollback **`39c2e397-c74e-4a58-8ff4-59ddcdd34d0a`**.
- **Xác minh thực tế trên Production (`https://nemo.chotdiy.store/app/db001-beta/`):**
  - `/app/` ổn định **không đổi từng byte** (`f8e762b6...`).
  - **DB-002 / DB-003 / DB-004** khớp tuyệt đối snapshot trước deploy (`DB002_003_004_EXACT_MATCH=True`).
  - Giao diện **Tổng quan (Nemo Home)** thực tế trên DB-001: hiển thị `Trực tuyến`, `Đang nghỉ`, `Đang chạy: Vẽ tranh trên giá vẽ`, `Khám phá Nemo 4/5`, **không có `0%` pin ảo**, **không có 2 hàng tiện ích thừa**, toàn bộ font Inter HTTP `200`, `0/27` request lỗi.
  - Giao diện **Tùy chỉnh / Voice Studio** thực tế (read-only): đủ 3 lựa chọn (`Nemo Thân Thiện`, `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)`), trạng thái **`Giọng mặc định · Đang dùng`**, mục `Cách Nemo trò chuyện` thu gọn, HTTP `200` trên `/voice/presets`, `/voice-config/studio` và cả 3 mẫu nghe thử `/preview`.
- **Còn chờ chủ sở hữu (không giả lập kết quả):** Ký & cài `NemoApp-unsigned.ipa` lên iPhone thật, tự thử bấm chuyển đổi `Nemo Thân Thiện` / `Nemo Điềm Tĩnh` / `XiaoZhi (DeepSeek)` và kiểm tra ACK phiên kế tiếp trên DB-001 thật.

---

## 1. P0 Audit, Root Causes & Governance

- **Canonical Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](docs/design/NEMO_UI_UX_STANDARD.md) (v1.0) linked from root [`Agent.md`](Agent.md) and [`app/nemo_app/AGENTS.md`](app/nemo_app/AGENTS.md).
- **Overview (`dashboard_screen.dart`, `nemo_home_widgets.dart`, `quick_start_section.dart`):** Replaced tiny 52×52 avatar, chip cloud, utility rows (`Thông báo & nhạc`, `Cập nhật firmware`), and 480 px Web frame with product-first `img_8054.webp` hero stage, truthful power status (`NemoPowerStatus` omits `0%` on USB-only), collapsed details sheet, real scenario controls, integrated 5-step Quick Start discovery grid (`Trò chuyện`, `Tương tác`, `Biểu cảm`, `Giọng & tính cách`, conditional `Làm quen & kết nối`), and fluid `maxWidth: 1120` 2-column desktop canvas. Utilities stay reachable via shell header bell & overflow `...` menu.
- **Voice Studio & XiaoZhi (`voice_studio.mjs`, `nemo_voice_api.mjs`, `voice_studio_panel.dart`):** Added optional CAS-protected `mode: 'nemo_pilot' | 'xiaozhi'` with shared `buildVoiceGatewayRpcParams` RPC push and stale ACK suppression. Restored explicit 3 choices (`Nemo Thân Thiện`, `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)`), removed redundant taglines and consumer debug accordion, preserved wake greeting/role/language/personality + reset inside collapsed `Cách Nemo trò chuyện`, and kept DB-001 allowlist untouched.
- **Native Inter v4.1 TTF Bundling (`app/nemo_app/assets/fonts/` + `pubspec.yaml`):**
  - Source: Official OFL-1.1 Inter v4.1 release (`github.com/rsms/inter/releases/tag/v4.1`).
  - Vietnamese coverage (`fontTools`): **102/102 glyphs (`missing=[]`)** verified on all 4 weights.
  - `Inter-Regular.ttf` (400): `40d692fce188e4471e2b3cba937be967878f631ad3ebbbdcd587687c7ebe0c82`
  - `Inter-Medium.ttf` (500): `97ad806f526e41546d46365bb3a393145f75b7b1568913db74549ad8b8dba872`
  - `Inter-SemiBold.ttf` (600): `78a843fade9d4612a5567302fb595b56976eb5fcebf4fea5a5912d638bafcde3`
  - `Inter-Bold.ttf` (700): `288316099b1e0a47a4716d159098005eef7c0066921f34e3200393dbdb01947f`
  - `OFL.txt`: `262481e844521b326f5ecd053e59b98c8b2da78c8ee1bdbb6e8174305e54935a`
  - Confirmed all 4 `Inter-*.ttf` files are packaged inside `NemoApp-unsigned.ipa` (`Payload/Runner.app/Frameworks/App.framework/flutter_assets/assets/fonts/`).
  - Web/PWA also serves self-hosted OFL `Inter` variable `.woff2` files from `app/nemo_app/web/fonts/`.
- **Wake-Greeting Hotfix Integration:** Cleanly merged `fix/rc3-wake-greeting-regression` (`c7fcd36`, firmware + gateway only, **0 conflicts**) to preserve wake-tail/chime suppression and warm standby fixes on the review branch without modifying or restarting the running DB-001 firmware/Gateway.

---

## 2. CI Runs, Artifacts & Review Bundle

| Artifact / Run | ID / URL | SHA-256 | Status |
| --- | --- | --- | --- |
| **Unified CI Gates** | [`52284276296`](https://github.com/Hdchipeo/deskbot/actions/runs/52284276296) | Branch `263d5c3` | **PASS** |
| **Build Nemo iOS IPA** | [`52284276703`](https://github.com/Hdchipeo/deskbot/actions/runs/52284276703) · Artifact `18046462263` (`16.8 MB`) | `NemoApp-unsigned.ipa`: `e5ba93dca1adb65192fe8fad24719915746f674234857cc709ace66e1c3c6de7`<br>`ios-build-provenance.json`: `0d17ebc8f40c57f7702f1f7c7681b802f310b4e4b1857b9145c7b3c020099795` | **PASS** |
| **Build Nemo Android APK & AAB** | [`52284282911`](https://github.com/Hdchipeo/deskbot/actions/runs/52284282911) · Artifact `18046495785` (`102.8 MB`) | `NemoApp-unsigned.apk`: `0fae5b278610688f89f51b5ffcfcd2606d8679aa744f73ef07488cbef7b8115e`<br>`NemoApp-unsigned.aab`: `662e917e6395e8c2321f0df461a4b575411fd2c7174d74c1ef26fcef6daace5d`<br>`android-build-provenance.json`: `e55e06981ba27dcaa46152215ecd3bc1a6a5d22423baab35293333ced671f827` | **PASS** |
| **Local Review Bundle** | `/Users/dangminhtam/Downloads/Nemo_RC3_Overview_UI_UX_Review_Bundle.zip` | SHA-256 `75c2d40ed305a62a062fb2c3f9fcbf81b00ac399c50a45f164fe8e1ea196c547` (19 files, 4.6 MB) | **PASS** |
| **Local Downloads CI Folder** | `/Users/dangminhtam/Downloads/NemoApp-RC3-UIUX-v1.0-CI/` | Matches provenance SHA-256 above | **PASS** |
| **Local Wrangler staging dry-run** | `wrangler@4.173.1 --dry-run --env staging` | `644.19 KiB / gzip 143.08 KiB` (112 assets) | **PASS** |
| **Local Automated Suites** | Cloud `npm test` · `test:runtime:config` · Flutter `analyze` + `test` | Cloud **178/178** · Runtime **22/22** · Flutter **70/70** (`0` errors) | **PASS** |

---

## 3. Pre-Deploy State, Live Production Deploy & Verification

| Item | Pre-Deploy Pin | Post-Deploy Verified |
| --- | --- | --- |
| **Worker (`deskbot-cloud`)** | **`39c2e397-c74e-4a58-8ff4-59ddcdd34d0a`** (rollback pin) | **`718af499-05d2-4da2-a401-220ca735d91e`** (15 files uploaded, 142 reused) |
| **D1 Backup (`chmod 600`)** | `~/.nemo_bench_backups/prod_rc3_uiux_v1_0/deskbot-nemo-db-pre-uiux.sql` (`228 KB`, `56f8d4d33836c3706d42c3bf98210bf5c9b6d40ba193e2864ce060f557ae61a8`) | Additive schema unchanged (`0013` + `0014`) |
| **DB-002/003/004 Snapshot** | `other_devices_pre.json` (`a1bb271af3e6e8d109ad0b868ee916a39cda21dc66d3ac0befdb74b5d4c16ffd`) | **`DB002_003_004_EXACT_MATCH=True`** (`3` devices, `1` config row) |
| **DB-001 State (`deskbot-01`)** | `mode='nemo_pilot'`, `voice='Zephyr'`, `wake_greeting_enabled=1`, `config_version=33`, `status='applied'`, Quick Start `4/5` | Preserved live on production |
| **Stable `/app/main.dart.js`** | `f8e762b68f3afa6c65db7d83bed5e658b34bdb7497a3d99429ec74fc5e5da896` | **`STABLE_APP_UNCHANGED=TRUE`** (exact byte-for-byte match) |
| **Beta `/app/db001-beta/main.dart.js`** | Old `a9c5daeeb94892233214590b195b597932034c0e1f5c9b0d16bca606d916fa17` | **`c41a7ec81748e998c65e5d2eeb5725bf1f8fa46207863eb333c23aa87fb27356`** (`BETA_APP_MATCH=TRUE`) |
| **Beta Fonts Live** | — | `inter-vietnamese-wght-normal.woff2` HTTP **`200`** · `Inter-Regular.ttf` HTTP **`200`** |
| **API Health & Fail-Closed Gate** | `200`, `env="production"`, `storage="r2"` | `200`, `cf_access_configured=true`; unauth internal `/applied` → **`401 Unauthorized gateway`** |
| **Prod Gateway (`voice.chotdiy.store`)** | Running (`:8080/healthz` = `ok`, PID `98482` at start) | Running (`:8080/healthz` = `ok`, `voice.chotdiy.store/healthz` = `ok`, PID `2222` — refreshed externally, not restarted by UI deploy) |
| **Live Beta Web (`deskbot-01`)** | Old RC3 UI | **PASS (read-only live browser check):** HTTP `200`, 0/27 failed requests, rendered dark Overview (`Trực tuyến`, `Đang nghỉ`, `Đang chạy Vẽ tranh trên giá vẽ`, `Khám phá Nemo 4/5`) & Voice Studio (`Nemo Thân Thiện`, `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)`, `Giọng mặc định · Đang dùng`, HTTP `200` on `/presets`, `/studio`, and 3× `/preview`). |
| **Physical iPhone + Live XiaoZhi Switch / ACK** | — | **PENDING OWNER** (requires signing/sideloading `NemoApp-unsigned.ipa` and interactively switching voices to avoid interrupting DB-001). |

---

## 4. Visual Evidence Matrix

All screenshots in [`docs/fleet/nemo-rc3-overview-ui-ux/screenshots/`](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/):

- **Live Production (`https://nemo.chotdiy.store/app/db001-beta/`):** [live-db001-beta-overview-390-dark.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/live-db001-beta-overview-390-dark.png) · [live-db001-beta-voice-studio-390-dark.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/live-db001-beta-voice-studio-390-dark.png)
- **Before Baseline (`4329c3a`):** [before-390-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/before-390-overview-light.png) · [before-1440-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/before-1440-overview-light.png)
- **After Matrix (13 Headless Chrome PNGs):** `after-360-overview-light/dark.png`, `after-390-overview-light/dark.png`, `after-430-overview-light.png`, `after-768-overview-light.png`, `after-1280-overview-light/dark.png`, `after-390-overview-completed.png`, `after-390-gesture-guide.png`, `after-390-overflow-menu.png`, `after-390-voice-studio-light/dark.png`.

**Non-blocking observations noted transparently:**
1. Web console logs a non-fatal `MissingPluginException` for native-only channel `store.chotdiy.nemo/phone_events` on desktop/mobile Web (guarded fallback).
2. Further down `customize_screen.dart`, the out-of-scope legacy `Âm thanh & Chuyển động` section title still uses hardcoded `NemoTheme.ink` in dark mode (left out of scope per `NEMO_UI_UX_STANDARD.md` §1 for a future polish PR).

---

## 5. Rollback Procedure & Owner Next Steps (Vietnamese)

**Rollback tức thời nếu cần:**
- **Worker:** `npx --yes wrangler@4.173.1 rollback --version-id 39c2e397-c74e-4a58-8ff4-59ddcdd34d0a --config cloud/deskbot-cloud/wrangler.jsonc --yes`
- **D1:** Giữ nguyên migration additive `0013` / `0014` (backup mới nhất: `deskbot-nemo-db-pre-uiux.sql`, SHA-256 `56f8d4d3...`).
- **Firmware / Gateway:** Không bị thay đổi bởi bản UI/UX này.

**Bước tiếp theo dành cho chủ sở hữu:**
1. Mở [Draft PR #9](https://github.com/Hdchipeo/deskbot/pull/9) và gói ảnh `Nemo_RC3_Overview_UI_UX_Review_Bundle.zip` để duyệt cuối trước khi merge.
2. Ký & cài `/Users/dangminhtam/Downloads/NemoApp-RC3-UIUX-v1.0-CI/ios/NemoApp-iOS-unsigned-ipa/NemoApp-unsigned.ipa` (SHA-256 `e5ba93dc...`) lên iPhone thật.
3. Trên DB-001 thật, thử lần lượt: Quick Start `Khám phá Nemo`, nghe thử cả 2 giọng Nemo (`Nemo Thân Thiện`, `Nemo Điềm Tĩnh`), chuyển sang `XiaoZhi (DeepSeek)` rồi quay lại Nemo và xác nhận **ACK phiên kế tiếp**.
4. Nếu có PR tiếp theo: dọn màu dark mode cho section `Âm thanh & Chuyển động` trong `customize_screen.dart` và guard `phone_events` trên Web.
