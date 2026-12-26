"""Unified Blender 5.3.1 builder for Nemo Graphics V2 — P5-D Playful Nemo.

Reuses Rev.4/P5-C exact camera (ORTHO dist=6.5, pitch=12 deg, yaw=14 deg), 3-point
matte lighting, Standard/None color management, and matte palette. Zero baked text.

Targets:
  - props               : 28 standalone P5-D props (256x256 RGBA, samples=16)
  - s04_debug_bug       : 52-frame sweeping magnifier catching dodging coral bug
  - s05_read_book       : 56-frame open book angled toward Nemo with turning page
  - s10_game_dice       : 46-frame tumbling bouncing 3D rounded die (5-pip face)
  - s11_puzzle          : 52-frame two-tone puzzle piece rotate wrong -> snap fit
  - s12_birthday        : 56-frame gift box lid popping open revealing cake slice
  - s13_plant_care      : 52-frame droopy sprout watered -> perks up & sways
  - s14_butterfly_visit : 52-frame original butterfly hinged flapping wings arc
  - s15_cat_friend      : 52-frame original Nemo cat wagging tail & ear twitch
"""

from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path

import bpy
from mathutils import Euler, Vector

_HERE = Path(__file__).resolve()
_P5C_DIR = _HERE.parents[2] / "p5c" / "blender"
if str(_P5C_DIR) not in sys.path:
    sys.path.insert(0, str(_P5C_DIR))

from nemo_p5c_builder import (  # noqa: E402
    _add_box,
    _add_cone,
    _add_cyl,
    _add_sphere,
    _add_torus,
    _fresh_scene,
    _make_mat,
)


def _empty(name: str, col: bpy.types.Collection, loc=(0.0, 0.0, 0.0), parent=None) -> bpy.types.Object:
    e = bpy.data.objects.new(name, None)
    e.location = Vector(loc)
    col.objects.link(e)
    if parent is not None:
        e.parent = parent
        e.matrix_parent_inverse.identity()
    return e


def _bind(child: bpy.types.Object, parent: bpy.types.Object) -> bpy.types.Object:
    """Safe parent binding with identity inverse (prevents rotated-root drift)."""
    child.parent = parent
    child.matrix_parent_inverse.identity()
    return child


def _smooth01(t: float) -> float:
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def _extra_mats(mats: dict) -> dict:
    m = dict(mats)
    m["terracotta"] = _make_mat("Terracotta", "#C97553", roughness=0.78, specular=0.18)
    m["soil"] = _make_mat("SoilDark", "#4E3A2F", roughness=0.92, specular=0.08)
    m["cat_cream"] = _make_mat("CatCream", "#F0E6D6", roughness=0.74, specular=0.22)
    m["cat_slate"] = _make_mat("CatSlate", "#4C6A7B", roughness=0.72, specular=0.22)
    m["dog_warm"] = _make_mat("DogWarm", "#D29B65", roughness=0.74, specular=0.20)
    m["blush_pink"] = _make_mat("BlushPink", "#F28BA0", roughness=0.72, specular=0.16, emission_strength=0.10)
    m["bulb_warm"] = _make_mat("BulbWarm", "#FFD76A", roughness=0.35, specular=0.35, emission_strength=0.28)
    m["lens_cyan"] = _make_mat("LensCyan", "#D8F6FF", roughness=0.04, specular=0.45, alpha=0.14)
    return m


# ---------------------------------------------------------------------------
# Reusable rig builders for animated P5-D hero props
# ---------------------------------------------------------------------------
def _build_bug(mats: dict, col, scale: float = 0.55) -> bpy.types.Object:
    bug = _empty("BugRoot", col)
    _bind(_add_sphere("BugBody", (0.0, 0.0, 0.0), 0.28, mats["coral"], col, scale=(1.0, 1.32, 0.80)), bug)
    _bind(_add_sphere("BugHead", (0.0, 0.34, 0.02), 0.16, mats["dark_slate"], col), bug)
    for sx in (-1, 1):
        _bind(_add_sphere(f"BugEye_{sx}", (sx * 0.07, 0.44, 0.07), 0.045, mats["cream"], col), bug)
        _bind(_add_cyl(f"BugAnt_{sx}", (sx * 0.09, 0.46, 0.16), 0.02, 0.20, mats["dark_slate"], col, rot=(math.radians(-28), sx * math.radians(18), 0.0)), bug)
        for ly in (-0.16, 0.0, 0.16):
            _bind(_add_cyl(f"BugLeg_{sx}_{ly:.2f}", (sx * 0.30, ly, -0.06), 0.026, 0.22, mats["deep_dark"], col, rot=(0.0, sx * math.radians(64), 0.0)), bug)
    bug.scale = (scale, scale, scale)
    return bug


def _build_magnifier(mats: dict, col) -> bpy.types.Object:
    root = _empty("MagRoot", col)
    _bind(_add_torus("MagRim", (0.0, 0.0, 0.20), 0.54, 0.085, mats["slate_teal_main"], col, rot=(math.radians(90), 0.0, 0.0)), root)
    _bind(_add_cyl("MagLens", (0.0, 0.0, 0.20), 0.49, 0.04, mats["lens_cyan"], col, rot=(math.radians(90), 0.0, 0.0), bevel=0.005), root)
    _bind(_add_cyl("MagHandle", (0.48, 0.0, -0.34), 0.085, 0.72, mats["amber"], col, rot=(0.0, math.radians(-42), 0.0)), root)
    _bind(_add_cyl("MagCap", (0.72, 0.0, -0.60), 0.092, 0.12, mats["slate_teal_deep"], col, rot=(0.0, math.radians(-42), 0.0)), root)
    _bind(_add_box("MagGlint", (-0.18, -0.03, 0.44), (0.24, 0.03, 0.06), mats["cream"], col, bevel=0.015, rot=(0.0, math.radians(-30), 0.0)), root)
    return root


def _build_open_book(mats: dict, col) -> tuple[bpy.types.Object, bpy.types.Object]:
    root = _empty("BookRoot", col)
    _bind(_add_box("BookCovL", (-0.48, 0.0, -0.08), (0.94, 1.12, 0.07), mats["slate_teal_main"], col, bevel=0.025, rot=(0.0, math.radians(-10), 0.0)), root)
    _bind(_add_box("BookCovR", (0.48, 0.0, -0.08), (0.94, 1.12, 0.07), mats["slate_teal_main"], col, bevel=0.025, rot=(0.0, math.radians(10), 0.0)), root)
    _bind(_add_cyl("BookSpine", (0.0, 0.0, -0.05), 0.08, 1.14, mats["slate_teal_deep"], col, rot=(math.radians(90), 0.0, 0.0)), root)
    _bind(_add_box("BookPgL", (-0.44, 0.0, 0.01), (0.82, 1.00, 0.10), mats["cream"], col, bevel=0.028, rot=(0.0, math.radians(-10), 0.0)), root)
    _bind(_add_box("BookPgR", (0.44, 0.0, 0.01), (0.82, 1.00, 0.10), mats["cream"], col, bevel=0.028, rot=(0.0, math.radians(10), 0.0)), root)
    # Minimal stylized horizontal line bands (zero text)
    for idx, yy in enumerate((0.26, 0.06, -0.14)):
        _bind(_add_box(f"LineL_{idx}", (-0.44, yy, 0.07), (0.52, 0.06, 0.02), mats["slate_teal_mid"], col, bevel=0.008, rot=(0.0, math.radians(-10), 0.0)), root)
        _bind(_add_box(f"LineR_{idx}", (0.44, yy, 0.07), (0.52, 0.06, 0.02), mats["wave_teal"], col, bevel=0.008, rot=(0.0, math.radians(10), 0.0)), root)
    page_piv = _empty("BookPagePivot", col, loc=(0.0, 0.0, 0.06), parent=root)
    _bind(_add_box("TurnPage", (0.39, 0.0, 0.02), (0.76, 0.96, 0.03), mats["cream"], col, bevel=0.01), page_piv)
    _bind(_add_box("TurnAccent", (0.39, 0.12, 0.04), (0.42, 0.16, 0.015), mats["coral"], col, bevel=0.006), page_piv)
    return root, page_piv


def _build_die(mats: dict, col) -> bpy.types.Object:
    root = _empty("DieRoot", col)
    _bind(_add_box("DieBody", (0.0, 0.0, 0.0), (1.08, 1.08, 1.08), mats["cream"], col, bevel=0.14), root)
    p = 0.25
    # Front (-Y): 5 pips (slate + coral center)
    for idx, (dx, dz) in enumerate(((-p, -p), (p, -p), (0.0, 0.0), (-p, p), (p, p))):
        _bind(_add_cyl(f"PipF_{idx}", (dx, -0.54, dz), 0.095, 0.03, mats["coral"] if idx == 2 else mats["dark_slate"], col, rot=(math.radians(90), 0.0, 0.0), bevel=0.006), root)
    # Top (+Z): 1 bold coral pip
    _bind(_add_cyl("PipT_0", (0.0, 0.0, 0.54), 0.13, 0.03, mats["coral"], col, bevel=0.008), root)
    # Right (+X): 3 pips
    for idx, dy in enumerate((-p, 0.0, p)):
        _bind(_add_cyl(f"PipR_{idx}", (0.54, dy, dy * 0.95), 0.088, 0.03, mats["slate_teal_main"], col, rot=(0.0, math.radians(90), 0.0), bevel=0.006), root)
    # Left (-X): 2 pips
    for idx, (dy, dz) in enumerate(((-p, -p), (p, p))):
        _bind(_add_cyl(f"PipL_{idx}", (-0.54, dy, dz), 0.088, 0.03, mats["dark_slate"], col, rot=(0.0, math.radians(90), 0.0), bevel=0.006), root)
    return root


def _build_puzzle_pair(mats: dict, col) -> tuple[bpy.types.Object, bpy.types.Object, bpy.types.Object]:
    root = _empty("PuzzleRoot", col)
    # base center x=-0.38, body width 0.82 -> right edge sits cleanly at world x=+0.03
    base = _empty("PuzzleBase", col, loc=(-0.38, 0.0, 0.0), parent=root)
    _bind(_add_box("PBaseBody", (0.0, 0.0, 0.0), (0.82, 0.24, 0.82), mats["slate_teal_main"], col, bevel=0.05), base)
    _bind(_add_cyl("PBaseTabTop", (0.0, 0.0, 0.48), 0.19, 0.24, mats["slate_teal_main"], col, rot=(math.radians(90), 0.0, 0.0)), base)
    # Recessed socket centered at world x=0.00 (local +0.38), slightly recessed in +Y
    _bind(_add_cyl("PBaseSlot", (0.38, 0.02, 0.0), 0.19, 0.20, mats["deep_dark"], col, rot=(math.radians(90), 0.0, 0.0)), base)
    # mover snaps to world x=+0.44 -> left edge sits flush at +0.03, PMovTabL concentric at x=0.00
    mover = _empty("PuzzleMover", col, loc=(0.44, 0.0, 0.0), parent=root)
    _bind(_add_box("PMovBody", (0.0, 0.0, 0.0), (0.82, 0.24, 0.82), mats["amber"], col, bevel=0.05), mover)
    _bind(_add_cyl("PMovTabL", (-0.44, -0.01, 0.0), 0.175, 0.25, mats["amber"], col, rot=(math.radians(90), 0.0, 0.0)), mover)
    _bind(_add_cyl("PMovTabTop", (0.0, 0.0, 0.48), 0.19, 0.24, mats["amber"], col, rot=(math.radians(90), 0.0, 0.0)), mover)
    return root, base, mover


def _build_gift_box(mats: dict, col) -> tuple[bpy.types.Object, bpy.types.Object, bpy.types.Object]:
    root = _empty("GiftRoot", col)
    _bind(_add_box("GiftBody", (0.0, 0.0, -0.26), (1.16, 1.02, 0.80), mats["coral"], col, bevel=0.05), root)
    _bind(_add_box("GiftRibV", (0.0, 0.0, -0.26), (0.20, 1.06, 0.82), mats["sun_gold"], col, bevel=0.025), root)
    _bind(_add_box("GiftRibH", (0.0, 0.0, -0.26), (1.20, 0.20, 0.82), mats["sun_gold"], col, bevel=0.025), root)
    lid = _empty("GiftLid", col, loc=(0.0, 0.50, 0.14), parent=root)
    _bind(_add_box("LidTop", (0.0, -0.50, 0.08), (1.28, 1.12, 0.22), mats["coral"], col, bevel=0.045), lid)
    _bind(_add_box("LidRibV", (0.0, -0.50, 0.09), (0.22, 1.16, 0.24), mats["sun_gold"], col, bevel=0.02), lid)
    _bind(_add_torus("BowL", (-0.18, -0.50, 0.28), 0.15, 0.055, mats["sun_gold"], col, rot=(math.radians(65), math.radians(-22), 0.0)), lid)
    _bind(_add_torus("BowR", (0.18, -0.50, 0.28), 0.15, 0.055, mats["sun_gold"], col, rot=(math.radians(65), math.radians(22), 0.0)), lid)
    cake = _empty("GiftCake", col, loc=(0.0, 0.0, -0.18), parent=root)
    _bind(_add_box("CakeBase", (0.0, 0.0, 0.0), (0.72, 0.54, 0.26), mats["crust_gold"], col, bevel=0.03), cake)
    _bind(_add_box("CakeMid", (0.0, 0.0, 0.22), (0.72, 0.54, 0.20), mats["cream"], col, bevel=0.03), cake)
    _bind(_add_cyl("CakeCandle", (0.0, 0.0, 0.48), 0.055, 0.30, mats["cyan"], col, bevel=0.01), cake)
    _bind(_add_sphere("CakeFlame", (0.0, 0.0, 0.68), 0.075, mats["sun_gold"], col, scale=(0.8, 0.8, 1.3)), cake)
    return root, lid, cake


def _build_potted_plant(mats: dict, col) -> tuple[bpy.types.Object, list[bpy.types.Object]]:
    root = _empty("PlantRoot", col)
    _bind(_add_cone("PotBody", (0.0, 0.0, -0.34), 0.38, 0.52, 0.64, mats["terracotta"], col, verts=32, bevel=0.025), root)
    _bind(_add_torus("PotRim", (0.0, 0.0, -0.02), 0.50, 0.085, mats["terracotta"], col), root)
    _bind(_add_cyl("PotSoil", (0.0, 0.0, -0.04), 0.46, 0.08, mats["soil"], col, bevel=0.01), root)
    pivs = []
    for idx, (lx, yaw, pitch) in enumerate(((-0.08, -28, -22), (0.08, 30, -18), (0.0, 0, 8))):
        p = _empty(f"LeafPiv_{idx}", col, loc=(lx, 0.0, 0.02), parent=root)
        _bind(_add_cyl(f"Stem_{idx}", (0.0, 0.0, 0.26), 0.045, 0.52, mats["leaf_teal"], col), p)
        _bind(_add_sphere(f"Leaf_{idx}", (0.0, -0.06, 0.58), 0.24, mats["leaf_teal"], col, scale=(1.15, 0.35, 1.45), rot=(math.radians(pitch), 0.0, math.radians(yaw))), p)
        pivs.append(p)
    return root, pivs


def _build_butterfly(mats: dict, col) -> tuple[bpy.types.Object, bpy.types.Object, bpy.types.Object]:
    root = _empty("ButterRoot", col)
    _bind(_add_cyl("BBody", (0.0, 0.0, 0.0), 0.075, 0.64, mats["dark_slate"], col, rot=(math.radians(82), 0.0, 0.0)), root)
    _bind(_add_sphere("BHead", (0.0, 0.34, 0.04), 0.095, mats["dark_slate"], col), root)
    for sx in (-1, 1):
        _bind(_add_cyl(f"BAnt_{sx}", (sx * 0.07, 0.46, 0.14), 0.018, 0.22, mats["dark_slate"], col, rot=(math.radians(-30), sx * math.radians(22), 0.0)), root)
    wl = _empty("WingL", col, loc=(-0.06, 0.0, 0.02), parent=root)
    wr = _empty("WingR", col, loc=(0.06, 0.0, 0.02), parent=root)
    for piv, sx in ((wl, -1), (wr, 1)):
        _bind(_add_sphere(f"WTop_{sx}", (sx * 0.38, 0.16, 0.0), 0.34, mats["cyan"], col, scale=(1.18, 0.92, 0.16)), piv)
        _bind(_add_sphere(f"WBot_{sx}", (sx * 0.28, -0.22, -0.02), 0.24, mats["sun_gold"], col, scale=(1.05, 0.90, 0.14)), piv)
        _bind(_add_sphere(f"WDot_{sx}", (sx * 0.42, 0.18, 0.05), 0.09, mats["cream"], col, scale=(1.0, 1.0, 0.3)), piv)
    return root, wl, wr


def _build_watering_can(mats: dict, col) -> tuple[bpy.types.Object, bpy.types.Object]:
    """Compact matte slate-teal/cream watering can angled to pour left into pot soil."""
    root = _empty("WaterCanRoot", col)
    _bind(_add_cyl("CanBody", (0.0, 0.0, 0.0), 0.28, 0.44, mats["slate_teal_main"], col, bevel=0.03), root)
    _bind(_add_cyl("CanRim", (0.0, 0.0, 0.22), 0.29, 0.06, mats["cream"], col, bevel=0.015), root)
    _bind(_add_torus("CanHandle", (0.28, 0.0, 0.04), 0.16, 0.038, mats["cream"], col, rot=(math.radians(90), 0.0, 0.0)), root)
    # Tapered spout pointing left-up (when tilted -34 deg around Y, tip points directly down into soil)
    _bind(_add_cone("CanSpout", (-0.36, 0.0, 0.12), 0.085, 0.042, 0.42, mats["wave_teal"], col, rot=(0.0, math.radians(-62), 0.0)), root)
    _bind(_add_sphere("CanRose", (-0.54, 0.0, 0.22), 0.065, mats["sun_gold"], col, scale=(0.75, 1.0, 1.0)), root)
    spout_tip = _empty("CanSpoutTip", col, loc=(-0.56, 0.0, 0.22), parent=root)
    return root, spout_tip


def _build_cat(mats: dict, col) -> tuple[bpy.types.Object, bpy.types.Object, bpy.types.Object, bpy.types.Object]:
    root = _empty("CatRoot", col)
    _bind(_add_sphere("CatBody", (0.0, 0.05, -0.24), 0.48, mats["cat_cream"], col, scale=(1.08, 0.88, 0.94)), root)
    _bind(_add_torus("CatCollar", (0.0, 0.0, -0.02), 0.34, 0.06, mats["coral"], col), root)
    _bind(_add_sphere("CatBell", (0.0, -0.34, -0.05), 0.085, mats["sun_gold"], col), root)
    # Dedicated head pivot so cat nuzzles affectionately without detaching ears/face
    head = _empty("CatHeadPiv", col, loc=(0.0, -0.02, 0.08), parent=root)
    _bind(_add_sphere("CatHead", (0.0, 0.0, 0.22), 0.46, mats["cat_cream"], col, scale=(1.12, 0.96, 0.94)), head)
    ear_l = _empty("CatEarL", col, loc=(-0.28, 0.04, 0.54), parent=head)
    _bind(_add_cone("EarLC", (0.0, 0.0, 0.12), 0.18, 0.03, 0.34, mats["cat_slate"], col, rot=(0.0, math.radians(-18), 0.0)), ear_l)
    _bind(_add_cone("EarLP", (0.02, -0.06, 0.10), 0.10, 0.02, 0.22, mats["blush_pink"], col, rot=(0.0, math.radians(-18), 0.0)), ear_l)
    _bind(_add_cone("EarRC", (0.28, 0.04, 0.66), 0.18, 0.03, 0.34, mats["cat_slate"], col, rot=(0.0, math.radians(18), 0.0)), head)
    _bind(_add_cone("EarRP", (0.26, -0.02, 0.64), 0.10, 0.02, 0.22, mats["blush_pink"], col, rot=(0.0, math.radians(18), 0.0)), head)
    for sx in (-1, 1):
        _bind(_add_sphere(f"CatEye_{sx}", (sx * 0.17, -0.41, 0.26), 0.075, mats["dark_slate"], col, scale=(0.9, 0.5, 1.1)), head)
        _bind(_add_sphere(f"CatBlush_{sx}", (sx * 0.28, -0.37, 0.14), 0.068, mats["blush_pink"], col, scale=(1.1, 0.35, 0.65)), head)
    _bind(_add_sphere("CatNose", (0.0, -0.44, 0.18), 0.052, mats["coral"], col, scale=(1.15, 0.6, 0.85)), head)
    tail = _empty("CatTail", col, loc=(0.40, 0.16, -0.44), parent=root)
    _bind(_add_cyl("TailSeg", (0.22, 0.0, 0.24), 0.085, 0.62, mats["cat_slate"], col, rot=(0.0, math.radians(38), 0.0)), tail)
    _bind(_add_sphere("TailTip", (0.40, 0.0, 0.48), 0.09, mats["cream"], col), tail)
    return root, tail, ear_l, head


# ---------------------------------------------------------------------------
# Target 1: 28 standalone P5-D props (256x256 RGBA)
# ---------------------------------------------------------------------------
def render_props(out_dir: Path, samples: int) -> None:
    pdir = out_dir / "props"
    pdir.mkdir(parents=True, exist_ok=True)

    def save(pid: str, sc):
        sc.render.filepath = str(pdir / f"{pid}.png")
        bpy.ops.render.render(write_still=True)
        print(f"[PROP_OK] {pid}", flush=True)

    # p039 flag
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    _add_cyl("Pole", (-0.42, 0.0, 0.0), 0.055, 1.56, m["metal"], sc.collection)
    _add_sphere("Finial", (-0.42, 0.0, 0.80), 0.09, m["sun_gold"], sc.collection)
    _add_box("FlagCloth", (0.14, 0.0, 0.34), (1.06, 0.08, 0.68), m["coral"], sc.collection, bevel=0.04, rot=(0.0, math.radians(-4), math.radians(-8)))
    _add_box("FlagStripe", (0.14, -0.04, 0.34), (1.02, 0.03, 0.18), m["cream"], sc.collection, bevel=0.015, rot=(0.0, math.radians(-4), math.radians(-8)))
    save("p039", sc)

    # p040 gift_box
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    g, lid, cake = _build_gift_box(m, sc.collection)
    cake.hide_render = True
    g.rotation_euler = Euler((math.radians(8), 0.0, math.radians(-16)))
    save("p040", sc)

    # p041 open_book
    sc, m = _fresh_scene(256, samples, ortho_scale=2.75); m = _extra_mats(m)
    bk, pp = _build_open_book(m, sc.collection)
    pp.rotation_euler = Euler((0.0, math.radians(-38), 0.0))
    bk.rotation_euler = Euler((math.radians(32), math.radians(-8), math.radians(-12)))
    save("p041", sc)

    # p043 notebook
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("NB", sc.collection)
    _bind(_add_box("NBCov", (0.0, 0.0, 0.0), (1.04, 0.24, 1.32), m["slate_teal_main"], sc.collection, bevel=0.05), r)
    _bind(_add_box("NBPage", (0.04, 0.0, 0.0), (0.96, 0.18, 1.24), m["cream"], sc.collection, bevel=0.02), r)
    _bind(_add_box("NBBand", (0.30, -0.02, 0.0), (0.10, 0.26, 1.33), m["coral"], sc.collection, bevel=0.02), r)
    for zz in (-0.42, -0.14, 0.14, 0.42):
        _bind(_add_torus(f"NBRing_{zz}", (-0.52, -0.02, zz), 0.09, 0.026, m["metal"], sc.collection, rot=(0.0, 0.0, math.radians(15))), r)
    r.rotation_euler = Euler((math.radians(10), math.radians(-12), math.radians(-14)))
    save("p043", sc)

    # p046 magnifier
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    mg = _build_magnifier(m, sc.collection)
    mg.rotation_euler = Euler((math.radians(10), math.radians(-8), math.radians(-8)))
    save("p046", sc)

    # p047 lightbulb
    sc, m = _fresh_scene(256, samples, ortho_scale=2.45); m = _extra_mats(m)
    _add_sphere("BulbTop", (0.0, 0.0, 0.24), 0.48, m["bulb_warm"], sc.collection, scale=(1.0, 1.0, 1.06))
    _add_cyl("BulbNeck", (0.0, 0.0, -0.22), 0.25, 0.30, m["bulb_warm"], sc.collection)
    _add_cyl("BulbBase", (0.0, 0.0, -0.44), 0.22, 0.26, m["metal"], sc.collection)
    _add_torus("BulbRing1", (0.0, 0.0, -0.40), 0.22, 0.035, m["dark_slate"], sc.collection)
    _add_torus("BulbRing2", (0.0, 0.0, -0.50), 0.21, 0.035, m["dark_slate"], sc.collection)
    _add_sphere("BulbTip", (0.0, 0.0, -0.60), 0.11, m["dark_slate"], sc.collection)
    save("p047", sc)

    # p048 globe
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    r = _empty("Globe", sc.collection)
    _bind(_add_sphere("GlobeBall", (0.0, 0.0, 0.14), 0.56, m["wave_teal"], sc.collection), r)
    _bind(_add_sphere("Cont1", (-0.18, -0.48, 0.26), 0.22, m["leaf_teal"], sc.collection, scale=(1.1, 0.3, 0.9)), r)
    _bind(_add_sphere("Cont2", (0.20, -0.46, 0.02), 0.19, m["leaf_teal"], sc.collection, scale=(0.95, 0.3, 1.2)), r)
    _bind(_add_torus("GlobeArc", (0.0, 0.0, 0.14), 0.68, 0.045, m["metal"], sc.collection, rot=(math.radians(90), math.radians(-22), 0.0)), r)
    _bind(_add_cyl("GlobeStem", (0.0, 0.0, -0.58), 0.06, 0.26, m["metal"], sc.collection), r)
    _bind(_add_cyl("GlobeFoot", (0.0, 0.0, -0.72), 0.36, 0.10, m["slate_teal_deep"], sc.collection), r)
    save("p048", sc)

    # p050 graduation_cap
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    r = _empty("GradCap", sc.collection)
    _bind(_add_cyl("CapBase", (0.0, 0.0, -0.14), 0.48, 0.36, m["slate_teal_deep"], sc.collection), r)
    _bind(_add_box("CapBoard", (0.0, 0.0, 0.10), (1.16, 1.16, 0.09), m["dark_slate"], sc.collection, bevel=0.025, rot=(0.0, 0.0, math.radians(45))), r)
    _bind(_add_sphere("CapBtn", (0.0, 0.0, 0.17), 0.075, m["sun_gold"], sc.collection), r)
    _bind(_add_cyl("TasselTop", (0.30, -0.24, 0.15), 0.028, 0.72, m["sun_gold"], sc.collection, rot=(0.0, math.radians(90), math.radians(-38))), r)
    _bind(_add_cone("TasselEnd", (0.58, -0.46, -0.14), 0.09, 0.03, 0.34, m["sun_gold"], sc.collection), r)
    r.rotation_euler = Euler((math.radians(12), math.radians(-6), math.radians(-8)))
    save("p050", sc)

    # p051 gamepad
    sc, m = _fresh_scene(256, samples, ortho_scale=2.75); m = _extra_mats(m)
    r = _empty("Pad", sc.collection)
    _bind(_add_box("PadBody", (0.0, 0.0, 0.08), (1.36, 0.34, 0.72), m["cream"], sc.collection, bevel=0.14), r)
    _bind(_add_cyl("GripL", (-0.54, 0.02, -0.26), 0.24, 0.56, m["slate_teal_main"], sc.collection, rot=(0.0, math.radians(-18), 0.0)), r)
    _bind(_add_cyl("GripR", (0.54, 0.02, -0.26), 0.24, 0.56, m["slate_teal_main"], sc.collection, rot=(0.0, math.radians(18), 0.0)), r)
    _bind(_add_box("DPadH", (-0.36, -0.19, 0.08), (0.32, 0.08, 0.11), m["dark_slate"], sc.collection, bevel=0.02), r)
    _bind(_add_box("DPadV", (-0.36, -0.19, 0.08), (0.11, 0.08, 0.32), m["dark_slate"], sc.collection, bevel=0.02), r)
    _bind(_add_cyl("BtnA", (0.42, -0.19, 0.02), 0.08, 0.08, m["coral"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    _bind(_add_cyl("BtnB", (0.28, -0.19, 0.16), 0.08, 0.08, m["cyan"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    r.rotation_euler = Euler((math.radians(12), math.radians(-6), math.radians(-10)))
    save("p051", sc)

    # p052 dice
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    die = _build_die(m, sc.collection)
    die.rotation_euler = Euler((math.radians(24), math.radians(-18), math.radians(28)))
    save("p052", sc)

    # p053 playing_card
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Card", sc.collection)
    _bind(_add_box("CardBack", (0.12, 0.12, -0.04), (0.98, 0.06, 1.38), m["slate_teal_main"], sc.collection, bevel=0.04, rot=(0.0, 0.0, math.radians(-12))), r)
    _bind(_add_box("CardFront", (-0.08, 0.0, 0.04), (0.98, 0.06, 1.38), m["cream"], sc.collection, bevel=0.04, rot=(0.0, 0.0, math.radians(8))), r)
    _bind(_add_box("CardDiam", (-0.08, -0.04, 0.04), (0.36, 0.04, 0.36), m["coral"], sc.collection, bevel=0.03, rot=(0.0, math.radians(45), math.radians(8))), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-6), math.radians(-6)))
    save("p053", sc)

    # p054 puzzle_piece
    sc, m = _fresh_scene(256, samples, ortho_scale=2.85); m = _extra_mats(m)
    pz, _, mv = _build_puzzle_pair(m, sc.collection)
    mv.location = Vector((0.36, 0.0, 0.0))
    pz.rotation_euler = Euler((math.radians(10), math.radians(-6), math.radians(-10)))
    save("p054", sc)

    # p055 chess_knight
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    _add_cyl("KBase", (0.0, 0.0, -0.58), 0.44, 0.22, m["slate_teal_deep"], sc.collection)
    _add_cyl("KNeck", (0.0, 0.0, -0.14), 0.28, 0.68, m["cream"], sc.collection, rot=(0.0, math.radians(14), 0.0))
    _add_box("KHead", (0.14, 0.0, 0.32), (0.64, 0.32, 0.34), m["cream"], sc.collection, bevel=0.08, rot=(0.0, math.radians(22), 0.0))
    _add_cone("KEar", (-0.12, 0.0, 0.56), 0.14, 0.03, 0.28, m["cream"], sc.collection, rot=(0.0, math.radians(-16), 0.0))
    _add_box("KMane", (-0.22, 0.0, 0.18), (0.14, 0.28, 0.62), m["slate_teal_main"], sc.collection, bevel=0.04, rot=(0.0, math.radians(10), 0.0))
    save("p055", sc)

    # p056 headphones
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    _add_torus("HPBand", (0.0, 0.0, 0.10), 0.62, 0.095, m["slate_teal_main"], sc.collection, rot=(math.radians(90), 0.0, 0.0))
    for sx in (-1, 1):
        _add_cyl(f"HPCup_{sx}", (sx * 0.60, 0.0, -0.18), 0.28, 0.22, m["cream"], sc.collection, rot=(0.0, math.radians(90), 0.0), bevel=0.05)
        _add_cyl(f"HPPad_{sx}", (sx * 0.46, 0.0, -0.18), 0.26, 0.12, m["coral"], sc.collection, rot=(0.0, math.radians(90), 0.0), bevel=0.04)
    save("p056", sc)

    # p057 vinyl_disc
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Vinyl", sc.collection)
    _bind(_add_cyl("VDisc", (0.0, 0.0, 0.0), 0.72, 0.06, m["deep_dark"], sc.collection, rot=(math.radians(90), 0.0, 0.0), bevel=0.015), r)
    _bind(_add_torus("VGroove", (0.0, -0.025, 0.0), 0.50, 0.018, m["dark_slate"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    _bind(_add_cyl("VLabel", (0.0, -0.032, 0.0), 0.27, 0.02, m["coral"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    _bind(_add_cyl("VHole", (0.0, -0.044, 0.0), 0.06, 0.02, m["cream"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    r.rotation_euler = Euler((math.radians(10), math.radians(-16), math.radians(-10)))
    save("p057", sc)

    # p058 microphone
    sc, m = _fresh_scene(256, samples, ortho_scale=2.45); m = _extra_mats(m)
    r = _empty("Mic", sc.collection)
    _bind(_add_cyl("MHandle", (0.0, 0.0, -0.32), 0.13, 0.86, m["dark_slate"], sc.collection), r)
    _bind(_add_torus("MRing", (0.0, 0.0, 0.10), 0.16, 0.038, m["cyan"], sc.collection), r)
    _bind(_add_sphere("MHead", (0.0, 0.0, 0.36), 0.27, m["metal"], sc.collection, scale=(1.0, 1.0, 1.22)), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(18), math.radians(-10)))
    save("p058", sc)

    # p059 camera
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    r = _empty("Cam", sc.collection)
    _bind(_add_box("CamBody", (0.0, 0.0, -0.04), (1.32, 0.56, 0.84), m["slate_teal_main"], sc.collection, bevel=0.09), r)
    _bind(_add_box("CamTop", (-0.18, 0.0, 0.44), (0.48, 0.42, 0.20), m["cream"], sc.collection, bevel=0.04), r)
    _bind(_add_cyl("CamBtn", (0.40, 0.0, 0.42), 0.11, 0.12, m["coral"], sc.collection), r)
    _bind(_add_cyl("CamLensO", (0.08, -0.34, -0.04), 0.34, 0.24, m["metal"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    _bind(_add_cyl("CamLensI", (0.08, -0.45, -0.04), 0.23, 0.08, m["cyan"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-8), math.radians(-12)))
    save("p059", sc)

    # p060 trophy
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    _add_box("TBase", (0.0, 0.0, -0.60), (0.72, 0.56, 0.22), m["dark_slate"], sc.collection, bevel=0.04)
    _add_cyl("TStem", (0.0, 0.0, -0.32), 0.11, 0.38, m["sun_gold"], sc.collection)
    _add_cone("TCup", (0.0, 0.0, 0.18), 0.24, 0.50, 0.72, m["sun_gold"], sc.collection, bevel=0.04)
    for sx in (-1, 1):
        _add_torus(f"THandle_{sx}", (sx * 0.48, 0.0, 0.22), 0.20, 0.052, m["amber"], sc.collection, rot=(math.radians(90), 0.0, 0.0))
    save("p060", sc)

    # p064 blush
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    for sx in (-1, 1):
        _add_sphere(f"Blush_{sx}", (sx * 0.48, 0.0, 0.0), 0.32, m["blush_pink"], sc.collection, scale=(1.25, 0.30, 0.68))
    save("p064", sc)

    # p065 tear
    sc, m = _fresh_scene(256, samples, ortho_scale=2.35); m = _extra_mats(m)
    _add_sphere("TearBot", (0.0, 0.0, -0.18), 0.38, m["cyan"], sc.collection)
    _add_cone("TearTop", (0.0, 0.0, 0.28), 0.34, 0.03, 0.66, m["cyan"], sc.collection)
    _add_sphere("TearGlint", (-0.14, -0.30, -0.10), 0.10, m["cream"], sc.collection, scale=(0.8, 0.4, 1.2))
    save("p065", sc)

    # p066 sweat_drop
    sc, m = _fresh_scene(256, samples, ortho_scale=2.35); m = _extra_mats(m)
    _add_sphere("SwBot", (0.0, 0.0, -0.16), 0.34, m["sky"], sc.collection)
    _add_cone("SwTop", (0.0, 0.0, 0.26), 0.30, 0.03, 0.62, m["sky"], sc.collection)
    _add_sphere("SwRim", (-0.12, -0.26, -0.06), 0.09, m["cyan"], sc.collection, scale=(0.75, 0.35, 1.3))
    save("p066", sc)

    # p067 question_mark
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    _add_torus("QHook", (0.0, 0.0, 0.26), 0.32, 0.12, m["sun_gold"], sc.collection, rot=(math.radians(90), 0.0, 0.0))
    _add_box("QCut", (-0.28, -0.05, 0.08), (0.34, 0.34, 0.28), m["deep_dark"], sc.collection, bevel=0.0)
    # Remove blocker box? Actually rebuild clean hook using 3 spheres + stem for crisp silhouette
    bpy.data.objects.remove(bpy.data.objects["QCut"], do_unlink=True)
    bpy.data.objects.remove(bpy.data.objects["QHook"], do_unlink=True)
    import math as _m
    for k in range(10):
        ang = _m.radians(175 - k * 23)
        _add_sphere(f"QSeg_{k}", (0.30 * _m.cos(ang), 0.0, 0.30 + 0.30 * _m.sin(ang)), 0.125, m["sun_gold"], sc.collection)
    _add_cyl("QStem", (0.0, 0.0, -0.04), 0.12, 0.36, m["sun_gold"], sc.collection)
    _add_sphere("QDot", (0.0, 0.0, -0.46), 0.145, m["coral"], sc.collection)
    save("p067", sc)

    # p070 party_hat
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("PHat", sc.collection)
    _bind(_add_cone("PHCone", (0.0, 0.0, 0.02), 0.56, 0.04, 1.24, m["cyan"], sc.collection), r)
    _bind(_add_torus("PHBand", (0.0, 0.0, -0.50), 0.52, 0.075, m["coral"], sc.collection), r)
    _bind(_add_torus("PHStripe", (0.0, 0.0, -0.08), 0.34, 0.055, m["sun_gold"], sc.collection), r)
    _bind(_add_sphere("PHPom", (0.0, 0.0, 0.68), 0.14, m["sun_gold"], sc.collection), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-10), 0.0))
    save("p070", sc)

    # p091 potted_plant
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    pl, _ = _build_potted_plant(m, sc.collection)
    pl.rotation_euler = Euler((math.radians(6), math.radians(-6), math.radians(-8)))
    save("p091", sc)

    # p092 cat
    sc, m = _fresh_scene(256, samples, ortho_scale=2.75); m = _extra_mats(m)
    cat, _, _, _ = _build_cat(m, sc.collection)
    cat.rotation_euler = Euler((math.radians(6), math.radians(-4), math.radians(-10)))
    save("p092", sc)

    # p093 dog
    sc, m = _fresh_scene(256, samples, ortho_scale=2.75); m = _extra_mats(m)
    dog = _empty("DogRoot", sc.collection)
    _bind(_add_sphere("DogBody", (0.0, 0.05, -0.26), 0.48, m["dog_warm"], sc.collection, scale=(1.08, 0.88, 0.92)), dog)
    _bind(_add_sphere("DogHead", (0.0, -0.02, 0.28), 0.46, m["dog_warm"], sc.collection, scale=(1.06, 1.0, 0.94)), dog)
    _bind(_add_sphere("DogSnout", (0.0, -0.38, 0.16), 0.22, m["cream"], sc.collection, scale=(1.1, 0.8, 0.72)), dog)
    _bind(_add_sphere("DogNose", (0.0, -0.54, 0.22), 0.075, m["dark_slate"], sc.collection, scale=(1.15, 0.7, 0.85)), dog)
    for sx in (-1, 1):
        _bind(_add_sphere(f"DogEar_{sx}", (sx * 0.44, 0.02, 0.22), 0.22, m["wood_warm"], sc.collection, scale=(0.55, 0.72, 1.55), rot=(0.0, sx * math.radians(24), 0.0)), dog)
        _bind(_add_sphere(f"DogEye_{sx}", (sx * 0.17, -0.43, 0.36), 0.075, m["dark_slate"], sc.collection, scale=(0.9, 0.5, 1.1)), dog)
    _bind(_add_torus("DogCollar", (0.0, 0.0, -0.02), 0.34, 0.06, m["wave_teal"], sc.collection), dog)
    dog.rotation_euler = Euler((math.radians(6), math.radians(-4), math.radians(-10)))
    save("p093", sc)

    # p094 butterfly
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    bf, wl, wr = _build_butterfly(m, sc.collection)
    wl.rotation_euler = Euler((0.0, math.radians(-22), 0.0))
    wr.rotation_euler = Euler((0.0, math.radians(22), 0.0))
    bf.rotation_euler = Euler((math.radians(36), math.radians(-8), math.radians(-14)))
    save("p094", sc)

    # p095 fish
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    fs = _empty("FishRoot", sc.collection)
    _bind(_add_sphere("FishBody", (0.08, 0.0, 0.0), 0.48, m["amber"], sc.collection, scale=(1.28, 0.52, 0.88)), fs)
    _bind(_add_cone("FishTail", (-0.64, 0.0, 0.0), 0.36, 0.04, 0.46, m["coral"], sc.collection, rot=(0.0, math.radians(-90), 0.0)), fs)
    _bind(_add_cone("FishFinTop", (0.06, 0.0, 0.42), 0.22, 0.04, 0.28, m["coral"], sc.collection), fs)
    _bind(_add_sphere("FishEye", (0.42, -0.22, 0.08), 0.085, m["dark_slate"], sc.collection, scale=(0.9, 0.5, 1.0)), fs)
    _bind(_add_sphere("FishBubble", (0.76, -0.05, 0.26), 0.095, m["cyan"], sc.collection), fs)
    fs.rotation_euler = Euler((math.radians(8), math.radians(-4), math.radians(-10)))
    save("p095", sc)


# ---------------------------------------------------------------------------
# Targets 2–9: 8 Animated P5-D Mini-Scene Rigs (20 FPS RGBA)
# ---------------------------------------------------------------------------
def _render_seq(name: str, out_dir: Path, n_frames: int, sc, update_fn) -> None:
    d = out_dir / name / "l2_frames"
    d.mkdir(parents=True, exist_ok=True)
    for i in range(n_frames):
        u = i / max(1, n_frames - 1)
        update_fn(i, u)
        sc.render.filepath = str(d / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] {name} ({n_frames} frames)", flush=True)


def render_scenes(targets: list[str], out_dir: Path, samples: int) -> None:
    s = min(samples, 10)
    if "s04_debug_bug" in targets:
        sc, m = _fresh_scene(220, s, ortho_scale=3.0); m = _extra_mats(m)
        mg = _build_magnifier(m, sc.collection)
        bug = _build_bug(m, sc.collection, scale=0.55)

        def upd(_i, u):
            sweep = math.sin(u * math.pi * 2.2) * 0.48
            mx = sweep * 0.92
            mz = 0.06 + 0.08 * math.cos(u * math.pi * 4.0)
            mg.location = Vector((mx, -0.18, mz))
            mg.rotation_euler = Euler((math.radians(8), 0.0, math.radians(-10 + sweep * 22)))
            bx = -0.35 + 0.72 * _smooth01(min(1.0, u * 1.4)) if u < 0.7 else 0.37 - 0.16 * (u - 0.7) / 0.3
            bz = -0.02 + 0.05 * math.sin(u * math.pi * 10)
            # Optical magnification (~1.9x) whenever the clear lens passes over the bug!
            dist = math.hypot(mx - bx, (mz + 0.20) - bz)
            mag_t = _smooth01((0.52 - dist) / 0.34)
            bsc = 0.55 + 0.51 * mag_t
            bug.location = Vector((bx, 0.20, bz))
            bug.scale = (bsc, bsc, bsc)
            bug.rotation_euler = Euler((0.0, 0.0, math.radians(90 * (1 if u < 0.7 else -1))))
        _render_seq("s04_debug_bug", out_dir, 52, sc, upd)

    if "s05_read_book" in targets:
        sc, m = _fresh_scene(220, s, ortho_scale=3.20); m = _extra_mats(m)
        bk, pp = _build_open_book(m, sc.collection)
        _bind(_add_box("BookmarkTab", (0.28, -0.58, 0.04), (0.14, 0.26, 0.03), m["coral"], sc.collection, bevel=0.008), bk)

        def upd(_i, u):
            # Negative X rotation tilts +Z open pages toward Nemo (+Y); viewer sees matte teal cover back
            # + raised crisp 170-deg turning page cresting over the spine ridge
            bk.rotation_euler = Euler((math.radians(-26 + 3 * math.sin(u * math.pi * 2)), 0.0, math.radians(-8)))
            p = _smooth01((u - 0.42) / 0.24)
            pp.rotation_euler = Euler((0.0, math.radians(-170.0 * p), 0.0))
        _render_seq("s05_read_book", out_dir, 56, sc, upd)

    if "s10_game_dice" in targets:
        sc, m = _fresh_scene(220, s, ortho_scale=2.85); m = _extra_mats(m)
        die = _build_die(m, sc.collection)

        def upd(_i, u):
            if u < 0.52:
                t = u / 0.52
                hop = abs(math.sin(t * math.pi * 2.5)) * (1.0 - t * 0.7) * 0.72
                die.location = Vector((-0.30 * (1.0 - t), 0.0, hop))
                die.rotation_euler = Euler((math.radians(24 + t * 540), math.radians(-18 + t * 360), math.radians(28 + t * 270)))
            else:
                t = _smooth01((u - 0.52) / 0.20)
                die.location = Vector((0.0, 0.0, 0.05 * math.sin(t * math.pi)))
                die.rotation_euler = Euler((math.radians(24), math.radians(-14), math.radians(16)))
        _render_seq("s10_game_dice", out_dir, 46, sc, upd)

    if "s11_puzzle" in targets:
        sc, m = _fresh_scene(240, s, ortho_scale=3.05); m = _extra_mats(m)
        pz, _, mv = _build_puzzle_pair(m, sc.collection)

        def upd(_i, u):
            if u < 0.26:
                # Wrong-angle approach (90 deg, peg pointing UP instead of LEFT) -> bump!
                t = _smooth01(u / 0.26)
                mv.location = Vector((0.84 - 0.26 * t, 0.0, 0.08 * math.sin(t * math.pi)))
                mv.rotation_euler = Euler((0.0, math.radians(90.0), 0.0))
            elif u < 0.34:
                # Gentle bounce back after misaligned bump
                t = _smooth01((u - 0.26) / 0.08)
                mv.location = Vector((0.58 + 0.14 * t, 0.0, 0.05 * math.sin(t * math.pi)))
                mv.rotation_euler = Euler((0.0, math.radians(90.0), 0.0))
            elif u < 0.60:
                # Lift and smoothly rotate 90 deg -> 0 deg so peg faces the socket
                t = _smooth01((u - 0.34) / 0.26)
                mv.location = Vector((0.72, 0.0, 0.20 * math.sin(t * math.pi)))
                mv.rotation_euler = Euler((0.0, math.radians(90.0 * (1.0 - t)), 0.0))
            elif u < 0.78:
                # Crisp horizontal snap-in flush into socket (x=0.44, tab concentric at x=0.00) + micro-bounce
                t = _smooth01((u - 0.60) / 0.14) if u < 0.74 else 1.0
                pop_z = 0.05 * math.sin(max(0.0, (u - 0.72) / 0.06) * math.pi) if u >= 0.72 else 0.0
                mv.location = Vector((0.72 - 0.28 * t, 0.0, pop_z))
                mv.rotation_euler = Euler((0.0, 0.0, 0.0))
            else:
                mv.location = Vector((0.44, 0.0, 0.0))
                mv.rotation_euler = Euler((0.0, 0.0, 0.0))
            pz.rotation_euler = Euler((math.radians(10), 0.0, math.radians(-6)))
        _render_seq("s11_puzzle", out_dir, 52, sc, upd)

    if "s12_birthday" in targets:
        sc, m = _fresh_scene(240, s, ortho_scale=3.0); m = _extra_mats(m)
        g, lid, cake = _build_gift_box(m, sc.collection)

        def upd(_i, u):
            op = _smooth01((u - 0.26) / 0.22)
            lid.rotation_euler = Euler((math.radians(118.0 * op), 0.0, 0.0))
            cake_up = _smooth01((u - 0.34) / 0.22)
            cake.location = Vector((0.0, 0.0, -0.18 + 0.62 * cake_up))
            g.rotation_euler = Euler((math.radians(8), 0.0, math.radians(-12 + 6 * math.sin(u * math.pi * 2))))
        _render_seq("s12_birthday", out_dir, 56, sc, upd)

    if "s13_plant_care" in targets:
        sc, m = _fresh_scene(240, s, ortho_scale=3.10); m = _extra_mats(m)
        pl, pivs = _build_potted_plant(m, sc.collection)
        pl.location = Vector((-0.24, 0.0, -0.22))
        can, spout_tip = _build_watering_can(m, sc.collection)
        drops = [_add_sphere(f"Drop_{k}", (0.0, -0.08, 0.50), 0.055, m["cyan"], sc.collection) for k in range(5)]

        def upd(_i, u):
            # Watering can enters upper-right, tilts to pour, then exits smoothly
            if u < 0.24:
                t = _smooth01(u / 0.24)
                can.hide_render = False
                can.location = Vector((0.88 - 0.24 * t, -0.06, 0.72 - 0.14 * t))
                can.rotation_euler = Euler((0.0, math.radians(4.0), 0.0))
            elif u < 0.58:
                pour = _smooth01(min(1.0, (u - 0.24) / 0.08)) * _smooth01(min(1.0, (0.58 - u) / 0.08))
                can.hide_render = False
                can.location = Vector((0.64, -0.06, 0.58))
                can.rotation_euler = Euler((0.0, math.radians(-34.0 * pour), 0.0))
            elif u < 0.76:
                t = _smooth01((u - 0.58) / 0.18)
                can.hide_render = False
                can.location = Vector((0.64 + 0.36 * t, -0.06, 0.58 + 0.28 * t))
                can.rotation_euler = Euler((0.0, math.radians(8.0 * t), 0.0))
            else:
                can.hide_render = True

            # Compute exact world-space nozzle tip so stream starts flush at the watering can rose!
            bpy.context.view_layer.update()
            tip_w = spout_tip.matrix_world.translation
            soil_w = Vector((-0.24, -0.08, -0.18))
            for k, dr in enumerate(drops):
                if 0.26 <= u <= 0.58:
                    p = ((u - 0.26) * 4.2 + k * 0.20) % 1.0
                    sx = tip_w.x + (soil_w.x - tip_w.x) * p
                    sy = tip_w.y + (soil_w.y - tip_w.y) * p
                    sz = tip_w.z + (soil_w.z - tip_w.z) * (p ** 1.45)
                    dr.hide_render = False
                    dr.location = Vector((sx, sy, sz))
                    sc_d = 0.72 + 0.34 * math.sin(math.pi * p)
                    dr.scale = (sc_d, sc_d, sc_d * 1.25)
                else:
                    dr.hide_render = True

            # Droopy wilted leaves -> spring upright with overshoot & happy sway
            perk = _smooth01((u - 0.44) / 0.24)
            overshoot = 1.0 + (0.08 * math.sin(max(0.0, (u - 0.62) / 0.18) * math.pi) if 0.62 <= u <= 0.80 else 0.0)
            leaf_sc = (0.86 + 0.16 * perk) * overshoot
            for idx, pv in enumerate(pivs):
                droop = math.radians(42.0 * (1.0 - perk) * (-1 if idx == 0 else 1))
                sway = math.radians(8.0 * perk * math.sin(u * math.pi * 6.5 + idx))
                pv.rotation_euler = Euler((math.radians(16 * (1.0 - perk)), droop + sway, 0.0))
                pv.scale = (leaf_sc, leaf_sc, leaf_sc)
        _render_seq("s13_plant_care", out_dir, 52, sc, upd)

    if "s14_butterfly_visit" in targets:
        sc, m = _fresh_scene(200, s, ortho_scale=2.90); m = _extra_mats(m)
        bf, wl, wr = _build_butterfly(m, sc.collection)

        def upd(_i, u):
            flap = math.radians(42.0 * math.sin(u * math.pi * 12.0))
            wl.rotation_euler = Euler((0.0, -flap, 0.0))
            wr.rotation_euler = Euler((0.0, flap, 0.0))
            bf.location = Vector((math.sin(u * math.pi * 2.0) * 0.42, 0.0, math.sin(u * math.pi * 4.0) * 0.14))
            bf.rotation_euler = Euler((math.radians(34), math.radians(-10 * math.cos(u * math.pi * 2.0)), math.radians(-12)))
        _render_seq("s14_butterfly_visit", out_dir, 52, sc, upd)

    if "s15_cat_friend" in targets:
        sc, m = _fresh_scene(220, s, ortho_scale=2.95); m = _extra_mats(m)
        cat, tail, ear_l, head = _build_cat(m, sc.collection)

        def upd(_i, u):
            tail.rotation_euler = Euler((0.0, math.radians(28.0 * math.sin(u * math.pi * 7.0)), 0.0))
            tw = math.radians(16.0 * math.sin(max(0.0, (u - 0.30) / 0.18) * math.pi)) if 0.30 <= u <= 0.48 else 0.0
            ear_l.rotation_euler = Euler((0.0, -tw, 0.0))
            # Affectionate head-nuzzle (roll +/- 18 deg + gentle forward nod) during u=0.30..0.75
            if 0.30 <= u <= 0.75:
                nu = (u - 0.30) / 0.45
                env = math.sin(math.pi * nu)
                nuz_roll = math.radians(18.0 * math.sin(nu * math.pi * 2.0) * env)
                nuz_nod = math.radians(12.0 * env)
                head.rotation_euler = Euler((nuz_nod, nuz_roll, math.radians(8.0 * math.sin(nu * math.pi * 2.0) * env)))
            else:
                head.rotation_euler = Euler((0.0, 0.0, 0.0))
            cat.location = Vector((0.0, 0.0, 0.06 * math.sin(u * math.pi * 2.0)))
            cat.rotation_euler = Euler((math.radians(6), math.radians(4 * math.sin(u * math.pi * 2.0)), math.radians(-6)))
        _render_seq("s15_cat_friend", out_dir, 52, sc, upd)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", required=True)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--samples", type=int, default=16)
    args = ap.parse_args(argv)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    tlist = [x.strip() for x in args.target.split(",")]
    if "props" in tlist:
        render_props(args.out_dir, max(args.samples, 16))
        tlist = [x for x in tlist if x != "props"]
    if tlist:
        render_scenes(tlist, args.out_dir, args.samples)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
