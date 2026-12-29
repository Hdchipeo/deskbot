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
| `app/nemo_app/assets/images/nemo/renders/card_touch.webp` | `docs/ui-polish/screenshots/p4/masters/card_touch.png` | `800×520` | `10,512` | `6c9a1ca665d8d457963b3a054df8d1d597cf0fc93e1bd9bd0a39d19cc85403a9` | Touch (`pan=-10°, tilt=+11°`, happy arched cyan eyes, subtle orange swipe arc) → `Tương tác` | Pilot (review) |
| `app/nemo_app/assets/images/nemo/renders/card_wake_conversation.webp` | `docs/ui-polish/screenshots/p4/masters/card_wake_conversation.png` | `800×520` | `9,750` | `755aec1928e724dca049819e1d34f77c7fc3a3a7a245351ede8ca6081b008d76` | Wake / Conversation (`pan=+12°, tilt=+6°`, bright cyan eyes, 3-bar orange acoustic cue) → `Trò chuyện` | Pilot (review) |
| `app/nemo_app/assets/images/nemo/renders/card_rest.webp` | `docs/ui-polish/screenshots/p4/masters/card_rest.png` | `800×520` | `8,738` | `5dc2ab9cf776963be9c7f5eb3c61573365f0ea435c0835993f308183e2abea62` | Rest (`pan=0°, tilt=-8°`, relaxed cyan eyes, calm neutral studio) → `Giọng & tính cách` | Pilot (review) |

**Contact sheet:** [`screenshots/p4/nemo_p4_pilot_contact_sheet.png`](screenshots/p4/nemo_p4_pilot_contact_sheet.png) (`Touch | Wake / Conversation | Rest`)

## 3. Footprint Summary
- Authentic `chotdiy_web@134221e` photos total: **135,444 bytes** (~132 KB)
- 3D CAD pilot card WebPs total: **29,000 bytes** (~28 KB; ~9.6 KB/card — well under the 40–100 KB target)
- Note: External Google Drive OAuth (`gdrive` plugin) is not signed in; existing verified repo CAD STL meshes (`sim/mujoco_sim/assets/meshes/`) sourced from the project CAD (`3D model/DeskBot-2.iges.gz`) were used directly without fabricating geometry.
