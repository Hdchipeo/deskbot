# Nemo UI final polish report

**2026-12-28.** Bản chỉnh sửa đã sẵn sàng để review tại [PR #10](https://github.com/Hdchipeo/deskbot/pull/10). Giao diện vẫn theo Nemo UI/UX Standard v1.0. Việc phát hành Wave 1 chờ ứng viên tích hợp, gói ký, kiểm thử thiết bị thật và phê duyệt của chủ dự án.

| Review item | Pin |
| --- | --- |
| Baseline | `1d5acccf53e0ead18a037499ea7ecb63296f2aeb` · [Draft PR #9](https://github.com/Hdchipeo/deskbot/pull/9) |
| Reviewed application and test inputs | `3d817d74f8d669d3f575a2a4146ac909784b35ba` · [Draft PR #10](https://github.com/Hdchipeo/deskbot/pull/10) |
| RC3 target | `4329c3a6aa91f51b5eb0119e51d178a9f5636593` |
| Design | [Nemo UI/UX Standard v1.0](../design/NEMO_UI_UX_STANDARD.md) · no design deviations |

The assigned checkout was clean and detached at `8d169d75c9d935c65fd12be522c83d16fedc941a`. The review branch started from the UI baseline after confirming its SHA and RC3 base against draft PR #9. Preflight found 8.1 GiB free. The review reused the installed Flutter and Chrome toolchains and separate Web output directories. No full Xcode or Android emulator was available in the isolated host environment.

## Before and after

| Area | Baseline observation | Polish |
| --- | --- | --- |
| Overview activity | Firmware's conversation `idle` and nonempty `scenario` were displayed as “Đang nghỉ” and “Đang chạy”. Missing voice state also appeared idle. | “Hội thoại đang nghỉ” and “Kịch bản đang chạy” describe independent fields. Unknown conversation telemetry is explicit. The original Nemo hero, active scenario title and stop control stay visible. |
| Overview power | Battery level zero was hidden when ambiguous, but firmware's `ext_pwr` boolean was ignored. | A fixture with `batt: 0` and `ext_pwr: true` shows “Nguồn USB”. Power and scenario details use fresh device state. |
| Customization | “Âm thanh & Chuyển động” and adjacent labels used light-theme colors in dark mode. Long dropdown labels overflowed narrow layout in Flutter tests. | Shared primary, secondary and accent foregrounds. The dark heading contrast rose from 1.06:1 to 17.69:1 against the card. Responsive dropdowns and a centered content width on large screens. |
| Voice Studio | Returning to a pinned choice could create an Apply draft. Switching to XiaoZhi could carry a previous preset draft. Cached receipts could reappear on reconnect before the current read. | Shared accessible rows, 48dp preview buttons and draft/status indicators. Reverting a selection preserves its pin. The legacy choice retains its own mode. A fresh matching receipt is required for “Đang dùng”, with distinct offline and pending labels. |
| Web startup and navigation | The authenticated Web shell attempted to subscribe to `phone_events` and logged a `MissingPluginException`. Tab semantics repeated their visible names. | Web skips the native event subscription. Native event registration remains on the same path. The tab bar announces each name once and gives scaled labels a second line. The eye selector gives labels more room at 200% text. |

The three choices use the repository's existing voice catalog and preview cache path. Gemini model, preset revision, variant and preview version continue to govern preview eligibility. The browser's audio fixture was silent PCM to exercise Play/Pause. Live processed samples and real device receipts require pilot acceptance. Inter and the hero are bundled. The build still requests the Flutter engine's pre-existing Roboto fallback. The browser harness served that fallback and CanvasKit from the local SDK/build while blocking other non-loopback requests.

## Verification

| Gate | Status | Evidence |
| --- | --- | --- |
| Flutter analyze | **PASS** | Flutter 3.50.1, Dart 3.14.0. `flutter pub get && flutter analyze --no-fatal-infos` exited 0 with 100 info-level findings. |
| Flutter complete suite | **PASS** | `flutter test` passed **72** tests. Includes five widths and two themes, 200% text, dark heading contrast, three voices, unavailable and independent preview, Play/Pause, draft and Apply, switch-back, CAS 409, stale/failed read, offline, reconnect, ownership/device switch, and real-event Quick Start fixture coverage. |
| Unified CI | **PASS** | The Flutter, Cloud build/drift/staging dry-run, native DSP and graphics host/evaluator jobs passed. GitHub’s test merge `f07300d3c14c8c31cebe3cb9fbeb2315560951b1` has the same tree as the reviewed app commit. [Run 52309144062](https://github.com/Hdchipeo/deskbot/actions/runs/52309144062) |
| Browser matrix and Web-only plugin guard | **PASS** | Chrome 159, localhost HTTP/WebSocket fixtures. No console errors or blocked requests in all 11 updated cases. The baseline reproduced the Web-only phone-events exception. |
| Flutter Web release build at private mount | **PASS** | JavaScript release build, private mount and default endpoint resolution in isolated output. Existing WASM dry-run warnings from legacy secure-storage dependencies. |
| Android unsigned release APK/AAB | **PASS** | See unsigned artifact provenance below. |
| iOS unsigned release IPA | **PASS** | See unsigned artifact provenance below. |
| Installed PWA cache upgrade, physical iPhone/Android safe areas, DB-001 live ACK, provider playback, latency/soak and OTA rollback | **NOT_RUN** | Requires the final integrated candidate and the respective approved bench, signing and device setup. |

## Browser evidence

Chrome loaded the real Flutter JavaScript build with fixture-only HTTP and WebSocket endpoints. The Overview fixture supplied four of five Quick Start steps, idle conversation, active painting scenario and USB power. Both utility routes opened from the header overflow. Voice Studio exercised preview Play/Pause and keyboard activation through its accessible label, and showed the independently selectable XiaoZhi row. At 390px, the Quick Start illustration produced identical frames 650ms apart with reduced motion enabled. A fixture disconnect kept Quick Start at 4/5, and Voice Studio stayed pending after reconnect until a matching receipt event arrived.

The [before set](../fleet/nemo-wave1-ui-review/before/) uses the same fixture, widths and themes. Updated captures follow.

| Width | Overview | Voice Studio |
| --- | --- | --- |
| 360px | [Light](../fleet/nemo-wave1-ui-review/after/360-light-overview.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/360-dark-overview.webp) | [Light](../fleet/nemo-wave1-ui-review/after/360-light-voice-studio.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/360-dark-voice-studio.webp) |
| 390px | [Light](../fleet/nemo-wave1-ui-review/after/390-light-overview.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/390-dark-overview.webp) | [Light](../fleet/nemo-wave1-ui-review/after/390-light-voice-studio.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/390-dark-voice-studio.webp) |
| 430px | [Light](../fleet/nemo-wave1-ui-review/after/430-light-overview.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/430-dark-overview.webp) | [Light](../fleet/nemo-wave1-ui-review/after/430-light-voice-studio.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/430-dark-voice-studio.webp) |
| 768px | [Light](../fleet/nemo-wave1-ui-review/after/768-light-overview.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/768-dark-overview.webp) | [Light](../fleet/nemo-wave1-ui-review/after/768-light-voice-studio.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/768-dark-voice-studio.webp) |
| 1280px | [Light](../fleet/nemo-wave1-ui-review/after/1280-light-overview.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/1280-dark-overview.webp) | [Light](../fleet/nemo-wave1-ui-review/after/1280-light-voice-studio.webp) · [Dark](../fleet/nemo-wave1-ui-review/after/1280-dark-voice-studio.webp) |

- 390px dark at 200% text · [Overview](../fleet/nemo-wave1-ui-review/after/390-dark-200pct-overview.webp) · [Voice Studio](../fleet/nemo-wave1-ui-review/after/390-dark-200pct-voice-studio.webp) · [Eye themes](../fleet/nemo-wave1-ui-review/after/390-dark-200pct-eye-themes.webp)
- Sound and motion heading · [Before](../fleet/nemo-wave1-ui-review/before/390-dark-sound-motion.webp) · [After](../fleet/nemo-wave1-ui-review/after/390-dark-sound-motion.webp)
- Utility navigation · [Header overflow](../fleet/nemo-wave1-ui-review/after/390-dark-utility-menu.webp)

The separate packaging check used the repository build script’s release arguments with a dedicated output directory. The browser build added loopback API/WS defines. Neither build was uploaded.

```sh
cd app/nemo_app
flutter build web --release --base-href=/app/db001-beta/ \
  --dart-define=NEMO_WEB_MOUNT=/app/db001-beta/ --output="$NEMO_WEB_OUTPUT"
```

| Generated beta file | SHA-256 |
| --- | --- |
| `index.html` | `522011361f9d3aef6d8e5f93738d88c36bfcda122e49fa473e43b6f6efe2f3db` |
| `flutter_bootstrap.js` | `c97f1a20ade36a85da38505c7ba8f6123abc7785ed9c914cef8e0b463aa13c41` |
| `main.dart.js` | `8c8f9e2a3e01d167d0b6a0cddf0dac31ab33f07c5c9c52a71eddefa5a918f62d` |
| `flutter_service_worker.js` | `a131df5ca46154cc4eb79044f7f5a14029c2f8bfccf8cef34e3ec3b5a9f5a88c` |
| `manifest.json` | `1dc2a0b12ea057443e52d97931fe66611a2bda250cb829cb7a6b83856af40868` |

Web reports version `0.1.5+6` with relative manifest start URL and scope. The generated worker is Flutter’s legacy service-worker unregister stub. Installed PWA upgrade and offline startup remain separate release checks.

## Unsigned artifact provenance

Both workflows were dispatched with `signed_release=false` and the repository’s default native API/WS endpoints. These are release-mode compile artifacts. The artifact IDs and package SHA-256 values below are from the successful workflow provenance for the exact app input SHA. Physical installation and production distribution require separate signing and acceptance.

| Package | Workflow and artifact | Package SHA-256 |
| --- | --- | --- |
| Android APK | [Run 52309182321](https://github.com/Hdchipeo/deskbot/actions/runs/52309182321) · [Artifact 18055528168](https://github.com/Hdchipeo/deskbot/actions/runs/52309182321/artifacts/18055528168) | `65603935ab5a48cc9aa51262f69688e6bd38baf2acb43399e66c2a201dbfc9b0` |
| Android AAB | [Run 52309182321](https://github.com/Hdchipeo/deskbot/actions/runs/52309182321) · [Artifact 18055528168](https://github.com/Hdchipeo/deskbot/actions/runs/52309182321/artifacts/18055528168) | `df78f1401d61bcbf7cac4e58799b4eb41fa3a77b241b5f759af5da2db7336765` |
| iOS IPA | [Run 52309182110](https://github.com/Hdchipeo/deskbot/actions/runs/52309182110) · [Artifact 18056197966](https://github.com/Hdchipeo/deskbot/actions/runs/52309182110/artifacts/18056197966) | `03d6ad26fe96af24b06633da822bf29811fcb16cf8f7a5fc4c73eec2de01e71c` |

## Decision

**GO** for code and release-packet review. **HOLD** for production Wave 1. The [release-readiness packet](Nemo_Wave1_Release_Readiness.md) tracks integration, signing, native devices, DB-001 physical acceptance, rollback evidence and rollout approval.

**Bước tiếp theo.** Review PR #10 cùng PR #9. Chốt mốc tích hợp sau nghiệm thu Instant Connect. Sau đó xác minh gói ký và chạy ca kiểm thử iPhone, Android và DB-001 trên đúng bản ứng viên trước khi xin duyệt phát hành.
