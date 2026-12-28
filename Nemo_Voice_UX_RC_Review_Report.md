# Nemo Voice UX · Unified RC2 owner review

**GO for code and owner review. HOLD merge, remote preview publication, and release.** [Draft PR #8](https://github.com/Hdchipeo/deskbot/pull/8) targets `release/nemo-unified-rc2`. The Unified RC agent received the [handoff in PR #7](https://github.com/Hdchipeo/deskbot/pull/7#issuecomment-8141409060). Owner audio/UI approval is pending.

| Reference | SHA |
| --- | --- |
| Original Voice UX | `689a8342b33d554011977793ee4dedc31aac2bc0` |
| Unified RC2 base | `6b44ecb36c48c305830dd09cfc163b5853029d21` |
| Reconciled code | `956eb0efc412177531953dd5216afc7620164b11` |
| GitHub test merge for reconciled code | `ddbc47fb4e38ac28f44e95ad4c51d93e365b7a9b` |
| Validated executable tree before report-only commit | `32092d10279d8a4296f2d7bd09388c5c437817ba` |

## Owner files

- [Download review ZIP](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/Nemo_Voice_UX_RC_Owner_Review.zip). Contains both existing RAW/Processed Gemini Live WAV pairs, both provenance manifests, screenshots, a 10-second silent interaction recording and SHA256SUMS. WAV checksums match the original capture. No new Gemini request.
- [NoSample](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/Nemo_Voice_UX_iPhone390_NoSample.png) · [Pending](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/Nemo_Voice_UX_iPhone390_Pending.png) · [Applied](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/Nemo_Voice_UX_iPhone390_Applied.png). Flutter Web at a 390px iPhone viewport, light theme.
- [Dark component](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/Nemo_Voice_UX_iPhone390_Dark_Widget.png) · [Interaction recording](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/Nemo_Voice_UX_RC_Interaction.webm) · [SHA256SUMS](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/SHA256SUMS). The dark image is a widget harness specimen. The Web shell does not expose a dark-theme switch.
- [Staging import procedure](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/STAGING_IMPORT.md) · [Redacted evidence log](/Users/dangminhtam/.codex/visualizations/2026/12/26/01a2afb4-c147-79f3-a9f9-50441f9ffc38/voice-ux-rc-review/Nemo_Voice_UX_RC_Redacted_Log.txt).

## Reconciliation and evidence

- Quick Start migration `0013` and greeting migration `0014` match RC2. The existing greeting toggle is in the conversation accordion. Voice selection, greeting and conversation are committed with one ownership-scoped, versioned Studio PATCH. An old unversioned owner form cannot overwrite Studio-managed fields. The compact picker, centered status, separate Play, and one Apply remain.
- **PASS merged-tree regression.** Local Cloud **175/175**, Flutter **56/56**, focused Gateway greeting/snapshot **5/5**. Combined greeting ON/OFF, stale ACK, `409`, ownership transfer, Quick Start and legacy compatibility passed. [Unified CI](https://github.com/Hdchipeo/deskbot/actions/runs/52238744354) passed all four gates on the reconciled PR code.
- **PASS isolated import rehearsal.** Workerd applied 0001–0014, admitted both real pairs at local active revision 1, validated SHA-256, rejected a mismatched sample version with `409` and denied a cross-owner read. Flutter Web made three cache reads at preload and zero on Play/Pause/A–B. New ACK matched revision, hash and epoch. Offline and reconnect passed.
- **HOLD remote staging publication.** Dedicated RC2 Worker health reports staging, private R2 storage and configured Access. The read-only SELECT against `deskbot-nemo-db-rc2-stg` (`2e834aea-f440-4194-a4af-b9f3de6effea`) returned zero rows for the two curated preset IDs and wrote zero rows. No active staging revision exists for either pair. The staging import requires owner approval, published matching preset definitions, and the reviewed importer on the isolated Worker. The import procedure checks actual active revisions and checksums before writing.
- **NOT_RUN hardware and production.** Native phone acceptance, real acoustic confirmation and release remain outside this review. Work used loopback fixtures and a read-only staging check. The M4 soak, DB-001, DB-004, production, and OTA were untouched.
