# Nemo Wave 1 release readiness

**2026-12-28 · Production HOLD.** Hồ sơ đã sẵn sàng để tích hợp thử trên nhánh ứng viên riêng. Chỉ bắt đầu nghiệm thu DB-001 sau khi chốt đủ SHA và ký firmware. Giữ giao diện Web ổn định tại `/app/` và để Graphics V2 ở trạng thái OFF. Chưa có ngày phát hành.

## Verified source pins

| Role | Ref at review | Commit |
| --- | --- | --- |
| RC3 pilot base | `origin/release/nemo-unified-rc3-db001` | `4329c3a6aa91f51b5eb0119e51d178a9f5636593` |
| UI standard and Home v1.0 | `origin/nemo_ui_ux_standards` · [Draft PR #9](https://github.com/Hdchipeo/deskbot/pull/9) | `1d5acccf53e0ead18a037499ea7ecb63296f2aeb` |
| UI polish application inputs | `origin/fix/nemo-ui-release-readiness` · [Draft PR #10](https://github.com/Hdchipeo/deskbot/pull/10) | `3d817d74f8d669d3f575a2a4146ac909784b35ba` |
| Shared wake hotfix ancestor | Ancestor of both UI v1.0 and Instant Connect | `c7fcd361634f1a355b8bccac99c9f7b6cb526f57` |
| Wake quiet-speech follow-up | `origin/fix/rc3-wake-greeting-regression` · ancestor of Instant Connect | `c578cc56813da37a5835429c2c89b92789e163e7` |
| Latest Instant Connect review | `origin/feat/nemo-instant-connect` | `e3c5818e76db23e64e5aad14eb2ceec04de8002d` |
| Historical wider integration | `origin/integration/nemo-voice-graphics-v2` | `46c64c570cd14145d938273f66e002c5dbc748df` |
| Final Wave 1 candidate | **PENDING** | **PENDING** |

### Proposed integration order

1. Refresh all remote pins and check out the approved RC3 base on a separate candidate branch. Review [PR #9](https://github.com/Hdchipeo/deskbot/pull/9) and [PR #10](https://github.com/Hdchipeo/deskbot/pull/10) together. Preserve the ancestry of the approved UI baseline and polish so the shared wake hotfix is integrated once.
2. Integrate the reviewed Instant Connect SHA frozen by the firmware/Gateway owner. At the observed pin, it already includes the wake follow-up. If the final Instant Connect branch lacks it, integrate the wake follow-up first and repeat the overlap review. Recheck Graphics V2 remains OFF and Instant Connect is limited to the intended pilot.
3. Rebuild the exact integrated candidate and rerun unified CI, unsigned native compile gates, targeted Cloud/Gateway compatibility and isolated Web checks. Freeze the resulting application, Web bundle, Worker, Gateway and signed firmware identities as a set. Then complete physical hardware and rollout gates below.

**Provisional dry run · PASS.** `git merge-tree --write-tree 3d817d7 e3c5818` exited 0 and returned tree `f4943bdcf2148b79673138b22a6c2329385c62e7`. The independent wake follow-up merge with `c578cc5` also exited 0. These commands created no integration branch or candidate commit. RC3 is an ancestor of the polish branch. The Instant Connect branch advanced from `6e8cb94` with preconnect and timeout follow-ups `a92f46c` and `e3c5818`. The latest pin is integration review input and still needs final acceptance.

| Overlap from RC3 | Review at the frozen pins |
| --- | --- |
| `firmware/xiaozhi-esp32/main/application.cc` and `application.h` | Shared wake changes plus new transport/session lifecycle. Verify wake cancellation, standby, turn transitions and reconnect ownership. |
| `.../esp32-s3-touch-amoled-1.75-deskbot/deskbot_audio_manager.cc`, `main/protocols/test_voice_wake_latency.cc`, `main/protocols/voice_wake_telemetry.h` | Shared chime/wake history with later transport telemetry. Confirm chime level and latency signal definitions on the candidate. |
| `services/nemo-voice-gateway/nemo_gateway/server.py`, `services/nemo-voice-gateway/tests/test_gateway.py`, `tools/firmware_checks/test_local_wake.py` | Quiet-speech gate, standby/session behavior and matching tests. Verify the resulting settings and old-client behavior. |
| Flutter polish vs Instant Connect | No file overlap at the observed pins. Validate the shared Cloud/Gateway/firmware integration at runtime. |
| Generated PWA files and Worker dashboard | Flutter output under `cloud/deskbot-cloud/public/app/` is generated/ignored. Build from the resolved sources for the intended mount. Unified CI separately regenerates the tracked `src/dashboard_ui.mjs` and checks drift. |

## Release checklist

| Gate | State | Acceptance record to attach |
| --- | --- | --- |
| Candidate identity | **PENDING** | Candidate SHA, board/variant, release build number, exact version, build toolchain, ELF and BIN SHA-256, binary byte count, prior known-good slot and binary. The configured `ota_0` and `ota_1` sizes are each `0x580000` / 5,767,168 bytes. Compute actual signed image headroom against both slots. [Partition table](../../firmware/xiaozhi-esp32/partitions/v2/deskbot-16m.csv) |
| Signed firmware and OTA manifest | **PENDING** | Trusted release process, signature verified against the trusted public key, and manifest target, size, digest, version and monotonic build matching the exact binary. Use `check_release.py` and the repo's signed-package checks as part of the release gate. [Packaging and OTA](../deskbot-sd-ota.md) |
| Version/distribution compatibility | **PENDING** | Worker OTA currently accepts the exact `2.6.0-nemo.N` form with a nonzero decimal build and no additional prerelease or metadata suffix. Verify the candidate version with firmware, Worker, app and existing clients, including lower/equal builds and the earlier prerelease parsing concern. Confirm current board/layout, migration IDs, ownership epoch and allowlist before exposing an update. [Worker version parser](../../cloud/deskbot-cloud/src/nemo_ota_api.mjs) |
| NVS and microSD retention | **NOT_RUN** | Capture an appropriately secured pre-test backup and verify pairing, Wi-Fi, calibration, settings, scheduled items and the SD content inventory after install and rollback. |
| First boot and physical rollback | **NOT_RUN** | Evidence of actual candidate image, the correct slot reaching `VALID`, app reconnect and OTA status. Exercise a controlled failure/revert on DB-001 and verify the previous slot/version plus data retention. [Physical OTA checks](../fleet/nemo-ota-physical-checklist.md) |
| DB-001 acoustic acceptance and soak | **NOT_RUN** | Record the approved test protocol and soak duration before testing. Attach measured wake-to-ready, first audible output, interruption, drop/recovery and real provider-usage evidence on the exact integrated candidate. Include awake/quiet cases and successful restart/reconnect. |
| Physical iOS / Android | **NOT_RUN** | Owner-authorized signing and install, real safe areas and 200% system text, both themes, normal and offline Quick Start, preset switch/preview, correct ACK after reconnect, and utility navigation. |
| Customer rollout | **HOLD** | Owner approves the stable release after DB-001 acceptance. DB-002 through DB-004 remain stable-only. Record an approved allowlist and stop criteria before enabling any expansion. |

## App, Web and service release matrix

| Surface | Review evidence | Freeze and acceptance |
| --- | --- | --- |
| Stable Web/PWA `/app/` | Existing stable mount. No release action performed. | Pin prior Worker version and stable bundle digest, asset/cache settings and installed PWA smoke results before any owner-approved promotion. Compare the stable entrypoint and bundle hashes independently of beta. |
| Private Web/PWA `/app/db001-beta/` | Local Flutter release build at the private mount against fixtures. Existing private beta deployment is historical evidence. | Build with `build_nemo_web.sh --db001-beta` in a packaging checkout. Record entrypoint, bootstrap, generated worker behavior, JS/assets digests and manifest scope. Flutter 3.50.1 emits an unregister stub for the legacy service worker. Verify cache revalidation, an upgraded existing install, same-origin routing and owner/allowlist isolation. The current staging Worker deliberately returns 404 for this beta mount and needs a distinct isolated test setup. [Static routes](../../cloud/deskbot-cloud/src/static_assets.mjs) |
| Cloudflare Worker, D1 and R2 | Inherited `0013_nemo_quick_start.sql` and `0014_wake_greeting.sql` at RC3. The Flutter polish adds no migration. | Pin Worker version, binding/environment IDs, backup bookmark, applied migration ledger, prior asset bundles and preview cache compatibility. Verify older clients, Quick Start scope, voice CAS and ACK behavior in isolated staging. Preserve preview provenance and cache access policy. |
| Voice Gateway | Instant Connect review pin is separate from the polished Flutter app. | Pin exact runtime SHA, configuration/allowlist and firmware compatibility. Verify existing-mode operation, reconnect and DB-001 usage and latency on the integrated candidate. |
| Android APK/AAB | **PASS** · [Unsigned release workflow](https://github.com/Hdchipeo/deskbot/actions/runs/52309182321) on the app input SHA. | Sign through the trusted Android pipeline and verify signing identity, app/version code, endpoint selection and update/installation compatibility. Exercise an approved test track or device before distribution. |
| iOS IPA | **PASS** · [Unsigned release workflow](https://github.com/Hdchipeo/deskbot/actions/runs/52309182110) on the app input SHA. | Use an approved certificate, matching bundle ID/entitlements, and appropriate provisioning for TestFlight, ad hoc or an owner-approved sideload. Sideloadly is conditional on permitted Apple signing and device requirements. Verify the resulting installed app and endpoints. |
| Build endpoint defaults | The native compile workflows use `https://deskbot-api.chotdiy.store` and `wss://deskbot-api.chotdiy.store` when no overrides are supplied. | Record the exact environment and signing state in provenance for each candidate. Use deliberately isolated endpoints for test installs. [App config](../../app/nemo_app/lib/core/config/app_config.dart) |

## Rollout and independent rollback

Historical pins give the integrator a recovery starting point. Confirm the exact active and recoverable pins again at freeze.

| Layer | Historical evidence | Freeze verification |
| --- | --- | --- |
| DB-001 firmware | U2.3 fallback in `ota_1` · SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`. P0 hotfix `8162343` · SHA-256 `c9b280cc73964d5d949fa9985f609c2691413fc36d9ee0d32424672308f59db0`. [RC staging report](../../Nemo_Unified_RC_Staging_Report.md) | **PENDING** actual slot/build, current approved recovery binary and a physical rollback result. |
| Worker | Previous private-beta pin `39c2e397-c74e-4a58-8ff4-59ddcdd34d0a`. Prior reported deployment `718af499-05d2-4da2-a401-220ca735d91e`. [RC3 beta report](../../Nemo_RC3_Overview_UI_UX_Implementation_Report.md) | **PENDING** active version, compatible backup bookmark and available rollback version. |
| Web app | Previous stable `/app/main.dart.js` SHA-256 `f8e762b68f3afa6c65db7d83bed5e658b34bdb7497a3d99429ec74fc5e5da896`. [RC3 beta report](../../Nemo_RC3_Overview_UI_UX_Implementation_Report.md) | **PENDING** complete stable and private-beta rollback bundle digests against the approved asset set. |
| Gateway | Source pins are in the integration map. | **PENDING** exact last-known-good runtime SHA and configuration ID from the Gateway owner. |

1. Record the candidate and known-good firmware slot/build/BIN SHA, Worker version and asset digest, stable and beta app bundle digests, native package/signing identities, Gateway SHA plus config reference, and a recoverable D1 backup bookmark. Do this before mutation. Keep rollback artifacts accessible to the designated operator.
2. After isolated validation and explicit bench approval, begin on DB-001. Run first-boot sanity for power/reboot, Wi-Fi, presence, gestures, voice, scenarios, app cache and sign-in, and FOTA state. Complete the pre-agreed soak. Pause on any reboot loop, wrong slot, loss of settings, state/ACK inconsistency, unexpected usage or unacceptable voice performance.
3. On a fault, stop expansion and preserve the diagnostic record. Restore the failing layer and retest its boundary before resuming. Keep the DB-001 gate closed until the exact restored state is verified. Expand to stable devices only with owner approval.

| Layer | Independently restorable pin and verification |
| --- | --- |
| Firmware | Use previously validated slot/bootloader recovery for a failed first boot. Where approved firmware already reached `VALID`, use the documented and authorized recovery path with the verified known-good image. Normal network OTA requires a higher build. Confirm boot slot, version, NVS/SD retention, voice and reconnect. |
| Web assets | Restore the approved previous bundle to the affected mount and verify bootstrap and entrypoint hashes, cache invalidation, and a returning PWA session. Verify the other mount independently. |
| Worker and D1 | Restore the known-good Worker version and bindings through the approved rollback runbook. Determine DB compatibility and restore a verified backup only under separate authorization and recovery review. Verify owner authorization, older clients, OTA isolation, Quick Start scope and preview access. |
| Gateway | Restore the pinned prior runtime SHA/config using the approved operator path. Check health, old firmware compatibility, session recovery and usage. |
| Native app | Retain the last approved release channel and binaries. Use a version-code/build-compatible signed recovery release for installed users. Test login, pairing and connections after restoring. |

## Draft release notes

- Nemo Home shows conversation activity, scenario playback and supported power information alongside the original Nemo photo.
- Quick Start guides the eligible pilot through five steps using saved progress and device feedback.
- Voice Studio offers Nemo Thân Thiện, Nemo Điềm Tĩnh and the XiaoZhi (DeepSeek) legacy assistant. Preview availability is shown separately from choice selection, and the app reports when Nemo confirms a change.
- Instant Connect remains under physical acceptance. Publish latency, usage or rollout claims only when measured on the frozen release set. Graphics V2 is OFF.

**Bước tiếp theo.** Chốt SHA ứng viên cùng người phụ trách firmware và Gateway. Chạy lại CI, xác minh gói ký và diễn tập quay lui riêng cho từng lớp. Ghi kết quả kiểm thử DB-001, iPhone và Android trước khi xin phê duyệt mở rộng.
