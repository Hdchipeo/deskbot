# Nemo UI/UX Standard — v1.1.2
- **Status:** Owner-approved final stable Voice UI & fleet parity standard · 30 December 2026
- **Source of approved changes:** Owner design correction for consumer Voice UI (`VoiceAssistantCard` across Web/iOS/Android; supersedes previous Voice Studio redesign)
- **Previous versions (provenance):** [`docs/design/history/NEMO_UI_UX_STANDARD_v1.1.1.md`](history/NEMO_UI_UX_STANDARD_v1.1.1.md) (`f814452`) · [`docs/design/history/NEMO_UI_UX_STANDARD_v1.1.md`](history/NEMO_UI_UX_STANDARD_v1.1.md) (`e1de0b1`) · [`docs/design/history/NEMO_UI_UX_STANDARD_v1.0.md`](history/NEMO_UI_UX_STANDARD_v1.0.md) (`94a75e6` / `6a8d47c`)
**Canonical repository destination:** `docs/design/NEMO_UI_UX_STANDARD.md`  
**Applies to:** Nemo consumer Web/PWA, iOS and Android; shared Flutter design system. Admin/Deskbot Studio must preserve its own information architecture while reusing compatible primitives.  
**Audience:** All engineering, design and coding agents.

## 1. Product direction and non-negotiable rules

Nemo is a living desk companion, not a configuration dashboard. The home screen should make people want to meet and interact with their robot. Use expressive, original Nemo imagery, calm surfaces, clear controls and genuinely useful state. Make common tasks effortless, reveal secondary controls only when needed, and move implementation diagnostics out of the consumer experience.

Reference: owner-supplied `reachy_mini_ui_spec.json` (captured 2026-12-11, a consumer-tech website reference). Reuse its visual vocabulary: product-first photography, Inter, warm orange, soft neutral surfaces, and rounded cards. Do **not** reproduce Reachy Mini's product, logo, marketing copy, website navigation or landing-page proportions. Actual Nemo app flows and approved Nemo assets take precedence. Preserve the established orange Nemo identity, existing approved robot eye style and themes; do not redesign the robot.

**Mandatory change-control:** Read this document and the existing shared theme/components before every UI change. Do not invent a new theme, change the brand palette or font families, replace navigation, introduce new visual variants, or substantially alter approved layout without explicit owner approval. Changes to this standard require an owner-approved version increment and a changelog. Improvements to accessibility and bug fixes may implement the standard without redefining it. Existing out-of-scope screens remain unchanged until specifically reviewed.

## 2. Design system

### 2.1 Semantic colors

| Token | Light | Dark | Usage |
|---|---|---|---|
| Canvas | #F5F5F7 | #0B0B0E | Main page surface |
| Surface | #FFFFFF | #18181D | Cards/dialogs |
| Subtle surface | #F5F5F7 | #121216 | Secondary controls |
| Text primary | #111115 | #FFFFFF | Titles, values, controls |
| Text secondary | #6E6E73 | #A1A1AA | Supporting copy |
| Text muted | #8E8E93 | #71717A | Decorative/disabled details only; never sole essential text |
| Brand accent | #FF5C00 | #FF5C00 | Primary actions, selected state, progress |
| Accent pressed | #E65300 | #E65300 | Pressed state |
| Accent wash | #FFF0E7 | #302016 | Soft selected backgrounds |
| Border | #E5E5EA | rgba(255,255,255,0.12) | Separators and quiet borders |
| Success | #22C55E | #22C55E | Online/confirmed status, paired with text |

Use semantic tokens from a shared theme rather than hard-coded hex values in widgets. Use accessible darker foreground variants where necessary for contrast (e.g. dark orange text on light surfaces, dark ink on bright orange buttons). Normal text meets WCAG AA 4.5:1; meaningful graphics and controls 3:1. Do not use color alone for state. Verify both themes, including disabled controls and focus outlines. Retain existing brand-compatible warning/error tokens.

### 2.2 Typography and rhythm

- One licensed, bundled Inter family with full Vietnamese glyph coverage across Web/iOS/Android. Use platform sans-serif fallbacks only when needed; avoid accidental mixing of Roboto, Inter and custom fonts. Use the existing licensed asset if already present; record any actual fallback in the design audit rather than introducing external runtime font downloads.
- App scale (logical px/dp, not landing-page hero sizes): page heading 24–28 / 700; section title 18 / 600; card title and control label 16 / 600 or 500; body 14–16 / 400; supporting/status 13–14 / 400–500. Line heights 1.25 for titles, 1.4–1.5 for body. Vietnamese tone marks must not clip. No uppercase eyebrow text in ordinary controls.
- Spacing: 4, 8, 12, 16, 24, 32. Page margin 16 on mobile, 24–32 on wider Web; card internal padding 16; section gaps 16–24; row spacing 8–12. Align labels, values and trailing controls by their visual center.
- Radii: large card 24, ordinary card 16, compact controls 12–16, pills only for badges/tags or primary actions where consistent. Quiet thin borders; subtle shadow only where useful. Avoid excessive gradients, shadows, stacked cards and empty gaps.
- Touch targets at least 48×48 logical pixels; minimum visual row 56. Honor safe areas, keyboard focus, reduced motion and system text scaling up to 200% without clipping. Use native text selection semantics and screen-reader labels.
- Single icon family, consistent weight/size (20–24). Do not use emoji as primary control icons. Decorative illustrations can be expressive.

### 2.3 Responsive layout

Mobile-first, fluid, not a fixed phone-frame mockup. At 360–430 logical px, render one column and preserve existing bottom navigation. At tablet widths, use comfortable centered content and two columns only where content remains legible. Desktop Web can use a centered real app canvas with two-column Overview (Nemo hero left, discover right), sensible max content width ~1120 px. Retain the established navigation shell and routing; do not replicate a small simulated phone in a large empty viewport. Existing header device selector and overflow remain accessible. No horizontal page scrolling, clipped labels or floating controls overlapping content.

## 3. Overview — Nemo Home

Design principle: *meet Nemo → see real state → choose something to do*. Remove the “Thông báo & nhạc” and “Cập nhật firmware” rows from Overview entirely. Preserve those features, permissions and routes via existing header shortcuts or a compact device overflow/settings entry. Do not duplicate them under the hero or delete functional modules.

### 3.1 Mobile information architecture

```text
Nemo                 [device] [bell] [...]
┌─────────────────────────────────────┐
│ [Nemo product image / subtle stage] │
│ Nemo                     ● Trực tuyến│
│ [actual state] [power if meaningful]│
│ [current scenario + play/stop]      │
└─────────────────────────────────────┘
Khám phá Nemo            [4/5 · Tiếp tục]
[small real progress bar if unfinished]
┌─────────────────┬───────────────────┐
│ Nemo illustration│ Nemo illustration │
│ Trò chuyện       │ Tương tác         │
│ one clear action │ one clear action  │
├─────────────────┼───────────────────┤
│ Biểu cảm         │ Giọng & tính cách │
│ one clear action │ one clear action  │
└─────────────────┴───────────────────┘
[more discovery content if supported, naturally scroll]
[existing bottom navigation + safe area]
```

**Hero:** original Nemo full/three-quarter product photo/render or approved cutout; not the current tiny square avatar stretched to a banner. Use a soft neutral visual stage, generous but bounded image region (~180–210 mobile dp, total hero content ~260–320 depending on text scaling). Show device name and one online/offline state. Prioritize actual activity (Đang lắng nghe / Đang nói / Đang nghỉ). Preserve scenario controls and display actual scenario title only when applicable; a tap has existing real behavior. Collapse SD, theme, Bluetooth and similar metadata into device details instead of a permanent icon cloud. Show battery only when present and valid; USB-only/no battery must not appear as alarming 0%. If power status cannot be established, omit or show neutral unknown. Avoid fake reactions/animations implying the robot is listening. Offline or stale data is explicitly distinguished.

**Discover:** integrate the existing five-step Quick Start checklist, progress and completion behavior. Keep one progress indicator and one contextual CTA (e.g. “Tiếp tục”, “Khám phá lại”). At completion show a compact completed state; retain useful discovery cards for repeat use. Use illustrative 2-column cards on mobile (1 on narrow/accessibility widths) with short title, visual, and single action. Suggested card taxonomy (not an instruction to add new firmware capabilities):

| Card | Example visual | Behavior |
|---|---|---|
| Trò chuyện | Nemo head with speech bubble | Open supported conversation guide and wake examples; real wake verification only if telemetry supports it. |
| Tương tác | Nemo silhouette + hand / gesture cue | Open gesture guide with 2–4s silent illustration or static storyboard; include only verified touch, lift/tilt or proximity behaviors actually present in current model/firmware. |
| Biểu cảm | Existing Nemo eyes / approved scene thumbnail | Open supported scenario list or invoke a real allowlisted action using existing RPC. |
| Giọng & tính cách | Nemo speaking with subtle waveform | Deep-link to current Voice Studio configuration. |
| Làm quen / Kết nối | Existing approved setup artwork | Preserve setup/pairing entry and progress semantics if not complete; no duplicate pairing wizard. |

Map the cards to actual existing checklist IDs and actions by audit. Cards are discovery categories, not extra fabricated completion steps. No fictional success. If a physical interaction has no verified event, use “Xem cách làm”, never “Thử ngay” with an automatic PASS. Use real progress from canonical API; unknown stays “Chưa đồng bộ” with compact retry, not a fake 0/5 or 5/5. Event-driven refresh, preserve offline cached data truthfully, restore completion after reconnect. **Nemo has no user button: no BOOT/button location illustrations or instructions.** Never copy another robot's anatomy or invent sensors/modes.

### 3.2 Asset direction

Use original Nemo approved assets from repository, product photos/renders or existing graphics. Match real shape, recognizable eyes, colors and scale. For each card use simple polished visual cues rather than generic icon-only lists. Prefer transparent optimized WebP/PNG, SVG for existing vector symbols, static first render; subtle animation only if it improves comprehension and already supported. Respect reduced motion. Do not make the hero dependent on external image URLs, external model calls or paid image regeneration. Record asset provenance and fallback; if no appropriate approved asset, implement a clearly identified temporary original-image layout using available Nemo material and report the gap. No Reachy/EMO asset reuse.

## 4. Voice UI — final stable consumer standard (`VoiceAssistantCard`)

Supersedes the earlier v1.0/v1.1.1 Voice Studio consumer layout. Use the **exact owner-approved `VoiceAssistantCard` layout** consistently across Web/PWA, iOS, Android, and all authorized devices:
- Card title **“Trợ lý giọng nói Nemo”** with one truthful status pill (`Nemo Voice` / `DeepSeek` / `Tạm dừng`).
- Explicit **`Nemo Voice`** (`nemo_pilot`) / **`DeepSeek`** (`xiaozhi`) segmented selector — never force-switch provider or silently map voices.
- Under `Nemo Voice`, keep all approved controls directly accessible (do **not** collapse voice choices into an advanced settings section):
  - **Phong cách trò chuyện:** `Trợ lý tiếng Việt` / `Luyện tiếng Anh` chips.
  - **Giọng đọc:** selectable voice chips from the backend catalog (plus any currently saved non-catalog voice) with genuine **`Nghe thử`** preview button.
  - **Vai trò & phong cách (tùy chọn):** preset role chips + editable custom prompt field.
  - **Tự đóng mic khi im lặng:** slider (`10..60 giây`).
  - **Lời chào khi đánh thức:** toggle bound to `wake_greeting_enabled`.
- **Daily trial quota UI removed:** Do **not** render the daily trial quota label (`Hôm nay: X / Y phút (Giai đoạn thử nghiệm)`) or its progress bar on consumer surfaces. Keep **backend quota enforcement** strictly active and display a clear, actionable exhaustion banner/error only when quota is actually exhausted (`remaining_sec <= 0` or HTTP `429`).
- **Truthful sync/ACK line:** Display one concise line reflecting real state (offline / `DeepSeek` / `Đã đồng bộ với Nemo` on confirmed ACK or push / `Đang dùng giọng gốc ổn định` on degraded ACK / pending next session). Hide internal URLs, tokens, snapshot hashes, and debug metadata in Admin Studio.
- One primary **`Lưu cấu hình`** button using semantic theme tokens (`context.nemoColors`) in both Light and Dark Mode. Preserve existing values, Studio backend capabilities, and versioned CAS/ACK contracts.

## 5. Interaction and state contracts

Keep backend IDs, permissions, device ownership, versioned CAS, ACK validation and event contracts intact. UI must reflect actual state, never fake completion, readiness, online or connection, greeting or voice state. Do not let an old receipt appear current after switching devices or revision. Fail closed for unauthorized controls. Device settings, notification/media controls, firmware update entry and all existing accessible routes remain reachable outside Overview. Never broaden beta exposure for a UI change. Maintain DB-001-only testing; DB-002/003/004 remain stable users, untouched unless owner approves release. Graphics V2 stays OFF in Wave 1.

## 6. Quality and approval gate

Every UI PR must state the exact document version, show token/component reuse, list intentional differences (none by default), and provide visual evidence. Minimum:
- screenshots: 360, 390, 430, 768 and 1280 px; light/dark; 200% text check; real mobile safe area; screenshot before/after at matching viewport.
- visual review: no clipping, overlap, mixed fonts, redundant copy, excessive empty areas, incorrect selected state, or placeholder product art.
- functionality: real navigation/links, progress, offline, empty, loading, error, retry, completion, device switch, voice preview and ACK. Include keyboard and accessible labels.
- Web/PWA and native use equivalent design and data, not pixel-identical by force. Build and test across supported platforms. Confirm stable devices retain previous behavior using fixtures or read-only permitted checks; avoid changing users' settings.
- any token change, new layout pattern, artwork replacement or alternate navigation that departs from this standard requires a proposed diff and explicit owner sign-off before merge/deploy. Do not self-approve a visual redesign.

## 7. Repository governance

Install this file at `docs/design/NEMO_UI_UX_STANDARD.md`, refer to it from repo root `AGENTS.md` and applicable nested agent instructions without overwriting unrelated rules. Keep one canonical source; old references become historical explanation, not competing style specifications. Put reusable tokens and component contracts in code, and a lightweight UI regression gate in CI where feasible (deterministic snapshots/widget tests at representative widths, semantic contrast and overflow checks). All UI PRs link this version. Owner-approved edits increment version and append changelog.

**Required agent instruction:**
> Before any user-facing UI/UX change, read docs/design/NEMO_UI_UX_STANDARD.md and inspect existing shared theme/components. Follow its semantic colors, typography, spacing, assets, layout and state contracts. Do not change the approved style or navigation without explicit owner approval. Reuse components, add responsive/accessibility tests, and attach before/after screenshots. If requirements conflict, stop that design decision and ask the owner; continue independent compliant work. Never overwrite other AGENTS.md rules.

## 8. v1.1 Consumer Polish Rules (Approved 2026-12-29)

These rules refine (and do not replace) the v1.0 tokens, navigation, and hardware-honesty contracts:

- **Consumer-first simplicity:** Apple Settings / Apple Music–inspired restraint under the existing approved Nemo tokens (`NemoColors`, `NemoTheme`, bundled `Inter`). No competing theme or ad-hoc palette changes. Maintain 44–48 logical-px touch targets (48×48 for primary controls/icon buttons, consistent with platform guidelines) and zero clipped, truncated, or overlapping controls at `320–430` logical px or up to `200%` text scaling.
- **No technical or OTA controls on consumer screens:** Remove debug, developer, asset-pack sync, OTA sync, and revision controls from end-user views (including SFX pack and ringtone pack OTA triggers). Keep necessary recovery/provisioning services and APIs intact on backend/admin surfaces. Show user-friendly readiness/error states only when actionable.
- **One primary action per section:** Minimize duplicate titles, descriptions, and unnecessary helper text. Keep Vietnamese UI labels in Vietnamese for the Vietnamese locale. Concise display labels (e.g., `"Nemo Tương Lai"`) must preserve underlying persisted IDs (`nemo_cyber_future`). Preserve established chat bubble colors and familiar choices unless explicitly approved.
- **Conversation streaming & motion:** Render real streaming deltas smoothly with frame coalescing and bounded catch-up, preserving Vietnamese diacritics, emoji, and Markdown boundaries. Never duplicate replayed events, fake streaming/progress/read receipts, or animate pre-existing history. Handle interruption truthfully (preserve text that actually arrived and mark interrupted state). Respect system reduced-motion settings. Keep local wake/system status (e.g., `"Gọi ‘Nemo’ để đánh thức"`) separate from assistant chat bubbles.
- **Authentic product visuals:** Use genuine Nemo photography or CAD-accurate 3D renders for Overview hero and supported interaction cards. Never depict generic fake robots or physical buttons that Nemo lacks. Keep neutral lighting, consistent framing, and localized native UI text rather than baked-in imagery text.
- **Cross-platform visual evidence:** Component/widget tests alone do not pass the UI gate. Attach before/after screenshots at matching viewports across light/dark themes and large text scaling (plus safe area/keyboard checks where applicable), and clearly label fixture vs device vs production verification.

## 9. v1.1.1 Live Beta Feedback Rules (Approved 2026-12-30)

- **CAD-accurate 3D visuals everywhere in Quick Start & detail views:** Replace remaining 2D vector robot drawings in Quick Start / interaction detail sheets with matching Blender CAD renders derived from `sim/mujoco_sim/assets/meshes/` (red side accents, red base, rounded-rect cyan eyes, seamless shadow-catcher studio, zero fictitious buttons). Keep instructions concise, consistent, and physically accurate; keep 2D painter strictly as `errorBuilder` fallback only.
- **Genuine muted-loop Hero with zero layout shift:** Overview hero may play a short (6–10 s) muted looping clip (`hero-loop.webp`) sourced exclusively from authentic Nemo video media (`chotdiy_web` / authorized Deskbot Drive). Must preserve fixed container height (zero CLS), display the static local poster (`heroFor`) until decoded or on error, and stay static when system reduced motion (`disableAnimations`) is enabled. Keep all robot status/action controls untouched.
- **Hide unreleased Graphics V2 from consumer UI:** Never expose unreleased `Graphics V2` tabs, staging labels, `P5-F RC1`, `PSRAM`, or `Foley` technical metadata to consumer users unless **both** a production release/admin preview flag **and** explicit device capability (`graphics_v2_enabled == true`) allow it. Preserve `Library50` as default consumer experience and keep existing RBAC / admin preview controllers intact.
- **Truthful chat online/offline status & simplified composer:** Display concise, truthful status (`"Trực tuyến"` / `"Robot ngoại tuyến"` / `"Ngoại tuyến"`) instead of live-sync jargon. Remove the desktop/monitor icon from the default composer row; preserve `"Hiện trên màn hình Nemo"` inside the header overflow menu when the robot is online without removing existing behavior.
- **v1.2 Feature-Flagged English Reply Suggestions:** When enabled and the user is in an active English-learning conversation (last turn is finalized assistant English, not wake prompt, not sending/partial), render 2–3 short beginner-friendly (A1–A2) reply chips above the composer. Tapping fills an **editable draft** and **never auto-sends**. Zero extra chips in Vietnamese mode, zero fabricated personal facts, zero stale chips after a new user turn, and zero extra blocking network calls. Prefer structured provider `reply_suggestions` when available.

## 10. v1.1.2 Final Stable Voice UI & Fleet Parity Rules (Approved 2026-12-30)

- **Unified `VoiceAssistantCard` across the fleet:** Render the exact owner-approved `VoiceAssistantCard` layout on Web, iOS, and Android for every authorized device — no separate Studio-only layout for consumer accounts, no collapsing voice choices behind advanced drawers, and no fallback to legacy dashboards.
- **No consumer daily trial quota bar:** Remove the `"Hôm nay: X / Y phút (Giai đoạn thử nghiệm)"` text and progress bar from `VoiceAssistantCard`. Backend quota enforcement (`429 device_quota_exceeded` / `fleet_quota_exceeded`) remains unchanged; show a clear actionable banner/error only when exhausted.
- **Explicit voice selection & truthful ACKs:** Versioned `PATCH /voice-config` updates containing an explicit `voice` change on Studio-allowlisted devices must honor the chosen voice and clear conflicting `sound_preset_id`/`pinned_revision`/`dsp_override` atomically (while non-voice edits preserve Studio presets and unversioned legacy `PUT` remains protected). Robot connect-time route sync covers all `nemo_pilot` devices (Direct+Tunnel override and Tunnel-only policy URL).
- **Release isolation:** Keep Graphics V2, Action Engine, and English Reply Suggestions strictly OFF for consumer production until explicitly approved.

## Changelog
- v1.1.2 (2026-12-30): Standardized consumer Voice UI on `VoiceAssistantCard` across Web/iOS/Android for all authorized devices (superseding previous Voice Studio consumer redesign); removed daily trial quota label & progress bar while preserving backend quota enforcement and actionable exhaustion errors; added `wake_greeting_enabled` and truthful `sync_status` ACK line; kept Graphics V2/Action Engine/English suggestions OFF for production. Archived v1.1.1 at `docs/design/history/NEMO_UI_UX_STANDARD_v1.1.1.md`.
- v1.1.1 (2026-12-30): Incorporated live DB-001 beta owner feedback: CAD 3D Quick Start/detail visuals, genuine muted-loop hero (`hero-loop.webp`) with poster & reduced-motion fallback, consumer hiding of unreleased Graphics V2, truthful chat online/offline status & simplified composer (display-on-robot moved to overflow menu), and v1.2 feature-flagged English Reply Suggestions contract. Archived v1.1 at `docs/design/history/NEMO_UI_UX_STANDARD_v1.1.md` (`e1de0b1`).
- v1.1 (2026-12-29): Added approved consumer polish rules from `Nemo_UI_UX_Polish_Master_Plan_v1.1.md`: consumer-first simplicity under existing tokens, removal of consumer OTA/asset-pack sync controls, one primary action per section, truthful streaming/interruption/reduced-motion chat rules, authentic Nemo photography/CAD-accurate 3D visual rules, and mandatory cross-platform before/after visual evidence. Preserved v1.0 snapshot at `docs/design/history/NEMO_UI_UX_STANDARD_v1.0.md` (`94a75e6` / `6a8d47c`).
- v1.0 (2026-12-28): Owner-directed initial standard; references original Reachy-inspired visual tokens, new Nemo product-first Overview, Quick Start discovery, minimal Voice Studio with explicit XiaoZhi, accessibility, and agent design governance.
