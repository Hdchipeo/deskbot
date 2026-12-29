# AGENTS.md — Nemo Flutter App (`app/nemo_app`)

> Before any user-facing UI/UX change, read `docs/design/NEMO_UI_UX_STANDARD.md` and inspect existing shared theme/components. Follow its semantic colors, typography, spacing, assets, layout and state contracts. Do not change the approved style or navigation without explicit owner approval. Reuse components, add responsive/accessibility tests, and attach before/after screenshots. If requirements conflict, stop that design decision and ask the owner; continue independent compliant work. Never overwrite other AGENTS.md rules.

## Canonical References
- UI/UX Standard (source of truth): [`docs/design/NEMO_UI_UX_STANDARD.md`](../../docs/design/NEMO_UI_UX_STANDARD.md) — **v1.1** (2026-12-29; archived v1.0 at [`docs/design/history/NEMO_UI_UX_STANDARD_v1.0.md`](../../docs/design/history/NEMO_UI_UX_STANDARD_v1.0.md))
- Shared design tokens & themes: [`lib/core/theme/nemo_theme.dart`](lib/core/theme/nemo_theme.dart) (`NemoColors.light`, `NemoColors.dark`, `NemoTheme.studio()`, `NemoTheme.studioDark()`)
- Approved offline Nemo imagery: [`lib/core/media/deskbot_media.dart`](lib/core/media/deskbot_media.dart) (original Deskbot-2 photos only; never reuse Reachy Mini or EMO assets)
- Root repository rules: [`Agent.md`](../../Agent.md)

## Non-Negotiable Constraints
- Read `docs/design/NEMO_UI_UX_STANDARD.md` and inspect existing shared theme/components before every UI edit.
- Use semantic tokens (`context.nemoColors` / `Theme.of(context)`) — no hardcoded hex values in new or refactored widgets.
- Typography: bundled `Inter` with Vietnamese glyph support (`web/fonts/`); never introduce external runtime font downloads.
- Touch targets: ≥ 48×48 logical pixels; visual rows ≥ 56 logical pixels; verify 200% text scaling without clipping.
- Contrast: WCAG AA 4.5:1 normal text, 3:1 meaningful graphics/controls. Never use color alone for status.
- Overview (`DashboardScreen`): product-first hero + integrated 5-step Quick Start discovery cards. Do **not** place "Thông báo & nhạc" or "Cập nhật firmware" utility rows on Overview; keep them reachable from the shell header/overflow menu.
- Hardware honesty: Nemo has **no user button** — never add BOOT/button location graphics or unverified gesture instructions. Never show alarming `0%` battery on USB-only units. Never fake online, listening, completion, preview audio, or ACK status.
- Scope isolation: keep `StandardDashboardScreen` intact for non-beta stable devices (`!active.quickStartEnabled`). DB-002/003/004 remain untouched unless owner approves release. Graphics V2 stays OFF in Wave 1.
- Changes to `docs/design/NEMO_UI_UX_STANDARD.md` require explicit owner sign-off, a version increment, and a changelog entry.

## UI PR Checklist (Mandatory)
- [ ] States exact standard version (`NEMO_UI_UX_STANDARD.md v1.1`).
- [ ] Reuses shared tokens/components (`NemoColors`, `DeskbotMedia`, `NemoTheme`).
- [ ] Lists intentional differences from standard (`none` by default; owner sign-off required for any departure).
- [ ] Visual matrix attached (before/after at matching viewports): `360`, `390`, `430`, `768`, `1280` px; Light & Dark; `200%` text scale; safe areas.
- [ ] Functional verification: online/offline/reconnecting, USB-only/unknown battery, scenario play/stop, Quick Start partial/completed/unknown/error, verified interactions (`Xem cách làm` vs real wake trial), header/overflow reachability for utilities, Voice Studio (3 choices, genuine previews, Apply/ACK, device switch, stale write 409).
- [ ] Passes `flutter analyze --no-fatal-infos && flutter test` (including `ui_standard_regression_test.dart`).
