# P4 Asset Manifest — Authentic Nemo Photos & Blender 3D CAD Pilot Cards

**Date:** 2026-12-29
**Branch:** `feat/nemo-ui-ux-polish-v1-1`
**Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1**

## 1. Authentic Product Photography (`Hdchipeo/chotdiy_web@134221e`)

Downloaded directly via `gh api` (raw binary) into `app/nemo_app/assets/images/nemo/` — **local bundled assets, zero external hotlinks**.

| Asset path | Source | Dimensions | Bytes | SHA-256 | Usage / Alt Semantics | Status |
| --- | --- | --- | ---: | --- | --- | --- |
| `app/nemo_app/assets/images/nemo/hero-small.webp` | `chotdiy_web@134221e:public/images/nemo/hero-small.webp` | `960×540` | `13,540` | `071a8ec57e1d328bc4ebdb3901412d86a10fd6240cd876b31a4aa77d78564664` | Light Hero (`width < 600`) — "Ảnh sản phẩm robot Nemo" | Bundled |
| `app/nemo_app/assets/images/nemo/hero.webp` | `chotdiy_web@134221e:public/images/nemo/hero.webp` | `1920×1080` | `38,092` | `b55dc4f4261f3b2618b3cb930d72198c77dd1c21450e3d1231786bf395cf67a0` | Light Hero (`width >= 600`) — "Ảnh sản phẩm robot Nemo" | Bundled |
| `app/nemo_app/assets/images/nemo/night.webp` | `chotdiy_web@134221e:public/images/nemo/night.webp` | `1000×1777` | `27,918` | `c2a25fe169f3aad63f553ecb198570a0b8e5e17294c333e6d5b039931f74d505` | Dark Hero — "Ảnh sản phẩm robot Nemo buổi tối" | Bundled |
| `app/nemo_app/assets/images/nemo/front.webp` | `chotdiy_web@134221e:public/images/nemo/front.webp` | `1000×1777` | `29,190` | `035d4614c1e9387abf025b1b3a0dc02f5aeceb06eaa41f782307757eb820ee03` | Fallback & product detail front angle | Bundled |
| `app/nemo_app/assets/images/nemo/profile.webp` | `chotdiy_web@134221e:public/images/nemo/profile.webp` | `1000×1777` | `26,704` | `6a535773140e214c10c26aac91e8bfdf0bc4e1168aca06705e9eccc3eebfa944` | Product detail 3/4 profile angle | Bundled |

## 2. Blender 5.3.1 3D CAD Pilot Interaction Cards

Generated reproducibly by [`tools/asset_pipeline/render_nemo_p4_cards.py`](../../tools/asset_pipeline/render_nemo_p4_cards.py) from exact Deskbot-2 CAD STL meshes (`sim/mujoco_sim/assets/meshes/{base_mesh,pan_gimbal_mesh,head_shell_mesh,head_display_mesh}.stl`) and `sim/mujoco_sim/assets/deskbot2.xml` transforms. Zero imaginary buttons or unverified sensors.

| Asset path | Master PNG | Dimensions | WebP Bytes | SHA-256 (WebP) | Pose / Card Mapping | Status |
| --- | --- | --- | ---: | --- | --- | --- |
| `app/nemo_app/assets/images/nemo/renders/card_touch.webp` | `docs/ui-polish/screenshots/p4/masters/card_touch.png` (`532,508` B) | `800×520` | `11,856` | `65238e6be2eb40fb07c24a5982bdf97dbe7b96d6aab1b01161628bb47cc83cbc` | Touch (`pan=-10°, tilt=+11°`, red side accents & base, pill-rounded happy cyan arches, orange swipe arc, seamless studio) → `Tương tác` | Polished |
| `app/nemo_app/assets/images/nemo/renders/card_wake_conversation.webp` | `docs/ui-polish/screenshots/p4/masters/card_wake_conversation.png` (`526,108` B) | `800×520` | `11,000` | `5b5c38f2f699462610982381152120cb49923a3fde8a0ec65c7768a2523127bd` | Wake / Conversation (`pan=+12°, tilt=+6°`, red side accents & base, rounded-rect cyan eyes, 3-bar orange acoustic cue, seamless studio) → `Trò chuyện` | Polished |
| `app/nemo_app/assets/images/nemo/renders/card_rest.webp` | `docs/ui-polish/screenshots/p4/masters/card_rest.png` (`543,834` B) | `800×520` | `9,178` | `d2783736fa16909cd9e4493edf3f1b36baef0c7d59f6924f984b70a4972080b5` | Rest (`pan=0°, tilt=-8°`, red side accents & base, calm half-closed rounded cyan bars, soft neutral studio) → `Giọng & tính cách` | Polished |

**Contact sheet:** [`screenshots/p4/nemo_p4_pilot_contact_sheet.png`](screenshots/p4/nemo_p4_pilot_contact_sheet.png) (`1,330,130` B, SHA-256 `910a2f2ce0a67a3e319c9516c071878a18cb49e98aa54202b220816381fc2313`, `Touch | Wake / Conversation | Rest`)

## 3. Footprint Summary
- Authentic `chotdiy_web@134221e` photos total: **135,444 bytes** (~132 KiB)
- 3D CAD pilot card WebPs total: **32,034 bytes** (~31.3 KiB; ~10.4 KiB/card — well under the 40–100 KB target)
- Note: External Google Drive OAuth (`gdrive` plugin) is not signed in; existing verified repo CAD STL meshes (`sim/mujoco_sim/assets/meshes/`) sourced from the project CAD (`3D model/DeskBot-2.iges.gz`) were used directly without fabricating geometry.
