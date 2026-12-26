#!/usr/bin/env python3
"""
Nemo Graphics V2 — P6 Read-Only Catalog Loader & Isolated Staging Workflow.

Responsibilities:
- Read candidate bundle `nemo-graphics-v2-p5f-rc1` (100 props / 40 animations / 80 Foley)
  without modifying Library50, committed assets, or device partitions.
- Resolve thumbnails and WAV audio preview stems safely using strict allow-listed patterns.
- Validate PSRAM budget (<= 271.5 KiB ring2, >= 160 KiB reserve, direct PSRAM DMA OFF, full CRC32).
- Enforce RBAC (`admin` vs `user`), approved-only publish gate, monotonic revisions (409 Conflict),
  and strict device ACK matching (`device_id`, `file_id`, `dst_path`, `revision`, `sha256`).
- Persist all staging drafts, publish tickets, ACK logs, and user preferences strictly inside
  `scenarios/dist/nemo_p6_staging/`.
"""

from __future__ import annotations

import hashlib
import json
import re
import time
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
GRAPHICS_ROOT = REPO_ROOT / "assets" / "graphics" / "v2"
CANDIDATE_BUNDLE_DIR = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_f" / "candidate_bundle_v1.0"
AUDIO_REVIEW_DIR = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_f" / "audio_review_pack"
DEFAULT_STAGING_DIR = REPO_ROOT / "scenarios" / "dist" / "nemo_p6_staging"

BATCH_DIST_ORDER = ("nemo_p5_b1", "nemo_p5_c", "nemo_p5_d", "nemo_p5_e")
VALID_PROP_ID = re.compile(r"^p\d{3}$")
VALID_ANIM_ID = re.compile(r"^[a-z][a-z0-9_]{1,47}$")
VALID_DEVICE_ID = re.compile(r"^[a-zA-Z0-9_-]{2,48}$")
VALID_STEMS = ("mix", "foley", "character_sfx", "ambience")

CEILING_RING2_KIB = 271.5
MIN_PSRAM_RESERVE_KIB = 160.0
ALLOWED_ROLES = ("user", "admin")


class StudioError(Exception):
    """Typed error carrying an HTTP status code and machine-readable code."""

    def __init__(self, message: str, status: int = 400, code: str = "bad_request") -> None:
        super().__init__(message)
        self.status = status
        self.code = code


def _read_json(path: Path) -> dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8"))


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _canonical_json_bytes(obj: Any) -> bytes:
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


def validate_psram_policy(
    ring2_kib: float,
    min_reserve_kib: float = MIN_PSRAM_RESERVE_KIB,
    psram_dma_direct: bool = False,
    full_crc32: bool = True,
) -> dict[str, Any]:
    """Validate runtime PSRAM & safety policy against Rev.12.2 / P5-F baseline."""
    reasons: list[str] = []
    if ring2_kib < 0:
        reasons.append("ring2_kib must be non-negative")
    if ring2_kib > CEILING_RING2_KIB:
        reasons.append(f"ring2_kib {ring2_kib:.1f} exceeds verified ceiling {CEILING_RING2_KIB:.1f} KiB")
    if min_reserve_kib < MIN_PSRAM_RESERVE_KIB:
        reasons.append(f"min_reserve_kib {min_reserve_kib:.1f} below required {MIN_PSRAM_RESERVE_KIB:.1f} KiB")
    if psram_dma_direct:
        reasons.append("psram_dma_direct must remain false")
    if not full_crc32:
        reasons.append("full_crc32 must remain true")
    return {
        "ok": len(reasons) == 0,
        "ring2_kib": round(float(ring2_kib), 2),
        "ceiling_ring2_kib": CEILING_RING2_KIB,
        "min_reserve_kib": round(float(min_reserve_kib), 2),
        "required_reserve_kib": MIN_PSRAM_RESERVE_KIB,
        "utilization_pct": round(min(100.0, max(0.0, (float(ring2_kib) / CEILING_RING2_KIB) * 100.0)), 1),
        "psram_dma_direct": bool(psram_dma_direct),
        "full_crc32": bool(full_crc32),
        "reasons": reasons,
    }


def validate_timeline_doc(doc: dict[str, Any], known_prop_ids: set[str], known_rig_ids: set[str], known_foley_ids: set[str]) -> list[str]:
    """Validate an edited or source V2 timeline document."""
    errs: list[str] = []
    dur = doc.get("duration_ms")
    if not isinstance(dur, (int, float)) or dur < 400 or dur > 60000:
        errs.append("duration_ms must be between 400 and 60000")
    if doc.get("interrupt_policy") != "voice_preempts_scene":
        errs.append("interrupt_policy must remain 'voice_preempts_scene'")
    tracks = doc.get("tracks")
    if not isinstance(tracks, dict):
        return errs + ["tracks object is required"]
    voice = tracks.get("voice_state", [])
    if not voice or not isinstance(voice, list) or not voice[0].get("preemptible", False):
        errs.append("tracks.voice_state[0].preemptible must be true")
    layers: list[str] = []
    for i, ev in enumerate(tracks.get("prop", []) or []):
        ref = ev.get("ref", "")
        if ref not in known_prop_ids and ref not in known_rig_ids:
            errs.append(f"prop[{i}] unknown ref '{ref}'")
        layer = ev.get("layer", "")
        if layer not in ("L2", "L3"):
            errs.append(f"prop[{i}] invalid layer '{layer}'")
        layers.append(layer)
        at_ms = ev.get("at_ms", 0)
        end_ms = ev.get("end_ms", dur or 0)
        if not isinstance(at_ms, (int, float)) or not isinstance(end_ms, (int, float)) or end_ms < at_ms:
            errs.append(f"prop[{i}] invalid time range {at_ms}..{end_ms}")
    if "L3" in layers and "L2" not in layers:
        errs.append("L3 layer cannot be used without base L2 layer")
    for bus in ("foley", "character_sfx", "ambience"):
        for i, cue in enumerate(tracks.get(bus, []) or []):
            clip = cue.get("clip", "")
            if clip and known_foley_ids and clip not in known_foley_ids:
                errs.append(f"{bus}[{i}] unknown foley clip '{clip}'")
    return errs


class GraphicsV2Catalog:
    """Read-only loader over P5-F candidate bundle and assets/graphics/v2 sources."""

    def __init__(
        self,
        repo_root: Path = REPO_ROOT,
        bundle_dir: Path = CANDIDATE_BUNDLE_DIR,
        graphics_root: Path = GRAPHICS_ROOT,
        audio_review_dir: Path = AUDIO_REVIEW_DIR,
    ) -> None:
        self.repo_root = repo_root.resolve()
        self.bundle_dir = bundle_dir.resolve()
        self.graphics_root = graphics_root.resolve()
        self.audio_review_dir = audio_review_dir.resolve()

    def load_summary(self) -> dict[str, Any]:
        manifest = _read_json(self.bundle_dir / "catalog_manifest.json")
        cap_matrix = _read_json(self.bundle_dir / "capability_matrix_p6.json")
        rollback = _read_json(self.bundle_dir / "rollback_manifest.json")
        anim_doc = _read_json(self.graphics_root / "animation_catalog.json")
        foley_doc = _read_json(self.graphics_root / "foley" / "catalog.json")
        rig_doc = _read_json(self.graphics_root / "rigs" / "rig_registry.json")

        pack_by_scene = {p["scene_id"]: p for p in manifest.get("packs", [])}
        anim_meta = {a["id"]: a for a in anim_doc.get("animations", [])}

        props = []
        for p in manifest.get("props", []):
            entry = dict(p)
            entry["thumbnail_url"] = f"/api/v2/thumbnails/{p['id']}"
            entry["has_thumbnail"] = self.resolve_thumbnail(p["id"]) is not None
            props.append(entry)

        animations = []
        for a in manifest.get("animations", []):
            aid = a["id"]
            am = anim_meta.get(aid, {})
            pk = pack_by_scene.get(aid)
            stems = [s for s in VALID_STEMS if self.resolve_audio(aid, s) is not None]
            ring2 = float(pk["psram_ring2_kib"]) if pk else 0.0
            animations.append({
                **a,
                "title_vi": am.get("title_vi", aid),
                "batch": am.get("batch", ""),
                "category": am.get("category", a.get("kind", "")),
                "psram_ring2_kib": ring2,
                "psram_budget": validate_psram_policy(ring2),
                "pack_file": pk["pack_file"] if pk else None,
                "pack_bytes": pk["bytes"] if pk else 0,
                "pack_sha256": pk["sha256"] if pk else None,
                "available_audio_stems": stems,
                "has_audio_review": "mix" in stems,
            })

        return {
            "schema_version": 1,
            "bundle_id": manifest.get("bundle_id", "unknown"),
            "art_direction": manifest.get("art_direction", "stylized_2p5d_stage_v1"),
            "eye_engine": manifest.get("eye_engine", "DeskbotEyes SDF emo_classic (untouched)"),
            "device_hardware_fps_gate": "FAIL_HELD_TO_P7",
            "preview_notice": "Mac Simulator / Studio preview runs at 12 or 30 FPS for authoring. This is NOT measured DB-001 hardware FPS.",
            "counts": manifest.get("counts", {}),
            "psram_policy": manifest.get("psram_policy", {}),
            "capability_matrix": cap_matrix.get("capabilities", []),
            "rollback_manifest": rollback,
            "reserved_animations": anim_doc.get("reserved_animations", []),
            "buses": foley_doc.get("buses", []),
            "rigs": [{"id": r["id"], "kind": r.get("kind", ""), "description": r.get("description", "")} for r in rig_doc.get("rigs", [])],
            "props": props,
            "animations": animations,
            "foley": foley_doc.get("clips", []),
        }

    def known_sets(self) -> tuple[set[str], set[str], set[str]]:
        manifest = _read_json(self.bundle_dir / "catalog_manifest.json")
        rig_doc = _read_json(self.graphics_root / "rigs" / "rig_registry.json")
        foley_doc = _read_json(self.graphics_root / "foley" / "catalog.json")
        return (
            {p["id"] for p in manifest.get("props", [])},
            {r["id"] for r in rig_doc.get("rigs", [])},
            {c["id"] for c in foley_doc.get("clips", [])},
        )

    def resolve_thumbnail(self, pid: str) -> Path | None:
        if not VALID_PROP_ID.match(pid):
            return None
        dist_root = self.repo_root / "scenarios" / "dist"
        for batch_dir in BATCH_DIST_ORDER:
            for candidate in (
                dist_root / batch_dir / "props" / f"{pid}_128.png",
                dist_root / batch_dir / "props" / f"{pid}_96.png",
                dist_root / batch_dir / "props" / f"{pid}_native.png",
                dist_root / batch_dir / "props" / f"{pid}.png",
                dist_root / batch_dir / "props" / f"{pid}_thumb.png",
            ):
                if candidate.is_file():
                    return candidate.resolve()
        for candidate in (
            self.graphics_root / "props" / pid / f"{pid}.png",
            self.graphics_root / "props" / pid / "preview.png",
        ):
            if candidate.is_file():
                return candidate.resolve()
        return None

    def resolve_audio(self, scene_id: str, stem: str) -> Path | None:
        if not VALID_ANIM_ID.match(scene_id) or stem not in VALID_STEMS:
            return None
        if stem == "mix":
            rev = self.audio_review_dir / scene_id / "mix.wav"
            if rev.is_file():
                return rev.resolve()
        dist_root = self.repo_root / "scenarios" / "dist"
        for batch_dir in reversed(BATCH_DIST_ORDER):
            cand = dist_root / batch_dir / "foley" / "scenes" / scene_id / f"{stem}.wav"
            if cand.is_file():
                return cand.resolve()
        return None

    def load_timeline(self, anim_id: str, staging_dir: Path | None = None) -> tuple[dict[str, Any], str]:
        if not VALID_ANIM_ID.match(anim_id):
            raise StudioError(f"Invalid animation id: {anim_id}", 400, "invalid_anim_id")
        if staging_dir is not None:
            draft_p = staging_dir / "drafts" / f"{anim_id}.timeline.json"
            if draft_p.is_file():
                return _read_json(draft_p), "staging_draft"
        src_p = self.graphics_root / "scenes" / anim_id / "timeline.json"
        if not src_p.is_file():
            raise StudioError(f"Timeline not found: {anim_id}", 404, "not_found")
        return _read_json(src_p), "candidate_source"

    def prop_review_map(self) -> dict[str, str]:
        manifest = _read_json(self.bundle_dir / "catalog_manifest.json")
        return {p["id"]: p.get("review_state", "review_required") for p in manifest.get("props", [])}

    def anim_review_map(self) -> dict[str, str]:
        manifest = _read_json(self.bundle_dir / "catalog_manifest.json")
        return {a["id"]: a.get("review_status", "review_required") for a in manifest.get("animations", [])}


class StagingManager:
    """Isolated draft -> validate -> publish staging -> device ACK -> rollback engine."""

    def __init__(self, catalog: GraphicsV2Catalog, staging_dir: Path = DEFAULT_STAGING_DIR) -> None:
        self.catalog = catalog
        self.staging_dir = staging_dir.resolve()
        self.state_file = self.staging_dir / "staging_state.json"
        self.drafts_dir = self.staging_dir / "drafts"
        self.prefs_file = self.staging_dir / "device_prefs.json"

    def _require_admin(self, role: str) -> None:
        if role != "admin":
            raise StudioError("Admin role required for authoring/publishing actions.", 403, "forbidden")

    def _require_role(self, role: str) -> str:
        norm = (role or "user").strip().lower()
        if norm not in ALLOWED_ROLES:
            raise StudioError(f"Unsupported role '{role}'", 400, "invalid_role")
        return norm

    def _default_state(self) -> dict[str, Any]:
        rollback = _read_json(self.catalog.bundle_dir / "rollback_manifest.json")
        return {
            "schema_version": 1,
            "state": "idle",
            "revision": 0,
            "active_device_id": None,
            "active_ticket": None,
            "applied_revision": None,
            "applied_bundle_sha256": None,
            "last_draft": None,
            "last_validation": None,
            "rollback_target": rollback.get("device_known_good_fallback", {}),
            "default_runtime_v2": "OFF",
            "history": [],
        }

    def _load_state(self) -> dict[str, Any]:
        if not self.state_file.is_file():
            return self._default_state()
        return _read_json(self.state_file)

    def _save_state(self, state: dict[str, Any]) -> None:
        self.staging_dir.mkdir(parents=True, exist_ok=True)
        self.state_file.write_text(json.dumps(state, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    def _append_history(self, state: dict[str, Any], event: str, detail: dict[str, Any]) -> None:
        hist = state.setdefault("history", [])
        hist.append({"ts_ms": int(time.time() * 1000), "event": event, **detail})
        if len(hist) > 100:
            del hist[:-100]

    def _check_revision(self, state: dict[str, Any], expected_revision: Any) -> None:
        if expected_revision is None:
            return
        if int(expected_revision) != int(state.get("revision", 0)):
            raise StudioError(
                f"Revision conflict: expected {expected_revision}, current is {state.get('revision', 0)}. Refresh and retry.",
                409,
                "revision_conflict",
            )

    def status(self, device_id: str | None = None) -> dict[str, Any]:
        st = self._load_state()
        prefs = _read_json(self.prefs_file) if self.prefs_file.is_file() else {}
        return {
            **st,
            "staging_dir": str(self.staging_dir.relative_to(self.catalog.repo_root))
            if self.staging_dir.is_relative_to(self.catalog.repo_root)
            else str(self.staging_dir),
            "device_prefs": prefs.get(device_id, {}) if device_id else prefs,
        }

    def save_timeline_draft(self, anim_id: str, timeline_doc: dict[str, Any], role: str) -> dict[str, Any]:
        self._require_admin(self._require_role(role))
        if not VALID_ANIM_ID.match(anim_id):
            raise StudioError(f"Invalid animation id: {anim_id}", 400, "invalid_anim_id")
        props, rigs, foley = self.catalog.known_sets()
        errs = validate_timeline_doc(timeline_doc, props, rigs, foley)
        if errs:
            raise StudioError("Timeline validation failed: " + "; ".join(errs), 400, "invalid_timeline")
        self.drafts_dir.mkdir(parents=True, exist_ok=True)
        out = self.drafts_dir / f"{anim_id}.timeline.json"
        out.write_text(json.dumps(timeline_doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        return {"ok": True, "anim_id": anim_id, "source": "staging_draft", "sha256": _sha256_bytes(_canonical_json_bytes(timeline_doc))}

    def save_device_prefs(self, device_id: str, prefs_patch: dict[str, Any], role: str) -> dict[str, Any]:
        """Both User and Admin can enable/disable/configure scenarios for their device."""
        self._require_role(role)
        if not VALID_DEVICE_ID.match(device_id):
            raise StudioError("Invalid device_id", 400, "invalid_device_id")
        self.staging_dir.mkdir(parents=True, exist_ok=True)
        all_prefs = _read_json(self.prefs_file) if self.prefs_file.is_file() else {}
        cur = dict(all_prefs.get(device_id, {}))
        for k in ("enabled_scenarios", "mixer", "voice_duck_db", "preview_fps"):
            if k in prefs_patch:
                cur[k] = prefs_patch[k]
        all_prefs[device_id] = cur
        self.prefs_file.write_text(json.dumps(all_prefs, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        return {"ok": True, "device_id": device_id, "device_prefs": cur}

    def create_draft(
        self,
        *,
        role: str,
        device_id: str,
        anim_ids: list[str],
        expected_revision: int | None = None,
        owner_id: str = "admin",
        note: str = "",
    ) -> dict[str, Any]:
        self._require_admin(self._require_role(role))
        if not VALID_DEVICE_ID.match(device_id):
            raise StudioError("Invalid device_id", 400, "invalid_device_id")
        if not anim_ids or not isinstance(anim_ids, list):
            raise StudioError("anim_ids must be a non-empty list", 400, "empty_selection")
        st = self._load_state()
        self._check_revision(st, expected_revision)

        unique_anims = sorted({str(a).strip() for a in anim_ids if str(a).strip()})
        prop_refs: set[str] = set()
        for aid in unique_anims:
            tl, _src = self.catalog.load_timeline(aid, self.staging_dir)
            for p in tl.get("prop_refs", []):
                if VALID_PROP_ID.match(p):
                    prop_refs.add(p)

        payload = {
            "device_id": device_id,
            "owner_id": owner_id,
            "anim_ids": unique_anims,
            "prop_ids": sorted(prop_refs),
            "note": note,
            "staging_dst_path": f"/sdcard/staging/graphics_v2_rev{st['revision'] + 1}",
        }
        digest = _sha256_bytes(_canonical_json_bytes(payload))
        st["revision"] = int(st.get("revision", 0)) + 1
        st["state"] = "draft"
        st["active_device_id"] = device_id
        st["last_draft"] = {**payload, "revision": st["revision"], "bundle_sha256": digest}
        st["last_validation"] = None
        self._append_history(st, "draft_created", {"revision": st["revision"], "device_id": device_id, "sha256": digest})
        self._save_state(st)
        return self.status(device_id)

    def validate_draft(self, *, role: str, expected_revision: int | None = None) -> dict[str, Any]:
        self._require_admin(self._require_role(role))
        st = self._load_state()
        self._check_revision(st, expected_revision)
        draft = st.get("last_draft")
        if not draft:
            raise StudioError("No draft to validate", 400, "no_draft")

        prop_reviews = self.catalog.prop_review_map()
        anim_reviews = self.catalog.anim_review_map()
        props, rigs, foley = self.catalog.known_sets()
        summary = self.catalog.load_summary()
        anim_lookup = {a["id"]: a for a in summary["animations"]}

        unapproved_anims = [a for a in draft["anim_ids"] if anim_reviews.get(a) != "approved"]
        unapproved_props = [p for p in draft["prop_ids"] if prop_reviews.get(p) != "approved"]
        timeline_errors: list[str] = []
        psram_errors: list[str] = []
        max_ring2 = 0.0
        for aid in draft["anim_ids"]:
            tl, _ = self.catalog.load_timeline(aid, self.staging_dir)
            errs = validate_timeline_doc(tl, props, rigs, foley)
            timeline_errors.extend(f"{aid}: {e}" for e in errs)
            r2 = float(anim_lookup.get(aid, {}).get("psram_ring2_kib", 0.0))
            max_ring2 = max(max_ring2, r2)
            pchk = validate_psram_policy(r2)
            if not pchk["ok"]:
                psram_errors.append(f"{aid}: {'; '.join(pchk['reasons'])}")

        approved_only_ok = len(unapproved_anims) == 0 and len(unapproved_props) == 0
        ok = approved_only_ok and not timeline_errors and not psram_errors
        val_result = {
            "ok": ok,
            "revision": draft["revision"],
            "approved_only_ok": approved_only_ok,
            "unapproved_anims": unapproved_anims,
            "unapproved_props": unapproved_props,
            "timeline_errors": timeline_errors,
            "psram_errors": psram_errors,
            "max_ring2_kib": round(max_ring2, 2),
        }
        st["last_validation"] = val_result
        st["state"] = "validated" if ok else "draft"
        self._append_history(st, "draft_validated", {"revision": draft["revision"], "ok": ok, "approved_only_ok": approved_only_ok})
        self._save_state(st)
        return self.status(draft["device_id"])

    def publish_staging(
        self,
        *,
        role: str,
        owner_id: str = "admin",
        expected_revision: int | None = None,
    ) -> dict[str, Any]:
        self._require_admin(self._require_role(role))
        st = self._load_state()
        self._check_revision(st, expected_revision)
        draft = st.get("last_draft")
        val = st.get("last_validation")
        if not draft or not val:
            raise StudioError("Draft must be validated before publishing to staging.", 400, "not_validated")
        if draft.get("owner_id") and draft.get("owner_id") != owner_id:
            raise StudioError("Ownership mismatch: only the draft owner/admin can publish.", 403, "ownership_mismatch")
        if not val.get("approved_only_ok"):
            raise StudioError(
                "Blocked unapproved assets (review_required cannot be published to robot): "
                f"anims={val.get('unapproved_anims')} props={val.get('unapproved_props')}",
                422,
                "unapproved_asset_blocked",
            )
        if not val.get("ok"):
            raise StudioError("Validation failed; cannot publish staging.", 422, "validation_failed")

        ticket = {
            "file_id": f"gv2-staging-r{draft['revision']}",
            "device_id": draft["device_id"],
            "dst_path": draft["staging_dst_path"],
            "revision": draft["revision"],
            "bundle_sha256": draft["bundle_sha256"],
            "anim_ids": draft["anim_ids"],
            "prop_ids": draft["prop_ids"],
            "status": "awaiting_device_ack",
            "applied": False,
        }
        st["state"] = "staging_published_awaiting_ack"
        st["active_ticket"] = ticket
        self._append_history(st, "staging_published", {"revision": draft["revision"], "file_id": ticket["file_id"], "device_id": ticket["device_id"]})
        self._save_state(st)
        return self.status(draft["device_id"])

    def record_device_ack(
        self,
        *,
        device_id: str,
        file_id: str,
        dst_path: str,
        revision: int,
        sha256: str,
    ) -> dict[str, Any]:
        """Mark staging applied ONLY when ACK strictly matches active ticket fields."""
        st = self._load_state()
        ticket = st.get("active_ticket")
        if not ticket or st.get("state") != "staging_published_awaiting_ack":
            raise StudioError("No active staging publish awaiting ACK.", 409, "no_pending_ticket")
        mismatches: list[str] = []
        if device_id != ticket["device_id"]:
            mismatches.append("device_id")
        if file_id != ticket["file_id"]:
            mismatches.append("file_id")
        if dst_path != ticket["dst_path"]:
            mismatches.append("dst_path")
        if int(revision) != int(ticket["revision"]):
            mismatches.append("revision")
        if sha256 != ticket["bundle_sha256"]:
            mismatches.append("sha256")
        if mismatches:
            self._append_history(st, "ack_rejected", {"mismatches": mismatches, "device_id": device_id})
            self._save_state(st)
            raise StudioError(
                f"Device ACK rejected (mismatched {', '.join(mismatches)}). State remains awaiting ACK.",
                409,
                "ack_mismatch",
            )
        ticket["status"] = "applied"
        ticket["applied"] = True
        st["state"] = "applied"
        st["applied_revision"] = ticket["revision"]
        st["applied_bundle_sha256"] = ticket["bundle_sha256"]
        self._append_history(st, "ack_accepted", {"revision": ticket["revision"], "file_id": file_id, "device_id": device_id})
        self._save_state(st)
        return self.status(device_id)

    def cancel(self, *, role: str, reason: str = "user_or_voice_cancel") -> dict[str, Any]:
        self._require_role(role)
        st = self._load_state()
        st["state"] = "cancelled"
        if st.get("active_ticket"):
            st["active_ticket"]["status"] = "cancelled"
            st["active_ticket"]["applied"] = False
        self._append_history(st, "cancelled", {"reason": reason, "revision": st.get("revision", 0)})
        self._save_state(st)
        return self.status(st.get("active_device_id"))

    def rollback(self, *, role: str, expected_revision: int | None = None, reason: str = "manual_rollback") -> dict[str, Any]:
        self._require_admin(self._require_role(role))
        st = self._load_state()
        self._check_revision(st, expected_revision)
        st["revision"] = int(st.get("revision", 0)) + 1
        st["state"] = "rolled_back"
        st["active_ticket"] = None
        st["applied_revision"] = None
        st["applied_bundle_sha256"] = None
        st["default_runtime_v2"] = "OFF"
        self._append_history(st, "rolled_back", {"revision": st["revision"], "reason": reason, "fallback": st.get("rollback_target", {})})
        self._save_state(st)
        return self.status(st.get("active_device_id"))
