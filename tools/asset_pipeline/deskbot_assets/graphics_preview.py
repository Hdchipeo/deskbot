"""Build the review bundle for the Neon Outline + GIPHY graphics plan.

Uses pinned, licensed SVG sources; GIPHY originals remain in the ignored local
cache. This builder never changes the baseline SD bundle or source scenarios.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import io
import json
import math
from pathlib import Path
import shutil
import tempfile
import xml.etree.ElementTree as ET

import resvg_py
from PIL import Image, ImageDraw, ImageFilter, ImageOps, ImageSequence

from .gif_pipeline import normalize_gif
from .manifest_builder import build_gif_index, build_music_index, compile_scenarios_tree, load_scenario_codec, verify_sd_bundle
from .sprite_pipeline import encode_lvgl9_bin

ROOT = Path(__file__).resolve().parents[3]
ASSETS = ROOT / 'assets/graphics'
COLORS = {'cyan': '#35DCFF', 'pink': '#FF5CAE', 'amber': '#FFD166', 'mint': '#00E6A0'}
MOTIFS = [
    ('coffee_cup', 'coffee', 'amber'), ('boba_tea', 'cup-soda', 'pink'), ('ramen_bowl', 'soup', 'amber'),
    ('pizza_slice', 'pizza', 'amber'), ('cake_slice', 'cake-slice', 'pink'), ('heart', 'heart', 'pink'),
    ('star', 'star', 'amber'), ('lightning', 'zap', 'cyan'), ('fire', 'flame', 'amber'),
    ('crown', 'crown', 'amber'), ('trophy', 'trophy', 'amber'), ('music_note', 'eighth-notes', 'pink'),
    ('headphones', 'headphones', 'cyan'), ('gamepad', 'gamepad-2', 'mint'), ('laptop', 'laptop', 'cyan'),
    ('code_bug', 'bug', 'mint'), ('rocket', 'rocket', 'pink'), ('planet', 'orbit', 'cyan'),
    ('sun', 'sun', 'amber'), ('moon', 'moon', 'cyan'), ('rain_cloud', 'cloud-rain', 'cyan'),
    ('umbrella', 'umbrella', 'pink'), ('alarm_clock', 'alarm-clock', 'mint'), ('gift_box', 'gift', 'pink'),
    ('book', 'book-open', 'cyan'),
]
SVG = 'http://www.w3.org/2000/svg'
ET.register_namespace('', SVG)


def neon_svg(source: Path, color: str, size: int = 120, intensity: float = 1.0, chase: float | None = None) -> str:
    tree = ET.fromstring(source.read_text())
    allowed = {'svg', 'g', 'path', 'line', 'polyline', 'polygon', 'circle', 'ellipse', 'rect'}
    for node in tree.iter():
        if node.tag.rsplit('}', 1)[-1] not in allowed or any('href' in key or key.startswith('on') for key in node.attrib):
            raise ValueError(f'Unsupported SVG content: {source.name}')
    root = ET.Element(f'{{{SVG}}}svg', {'width': str(size), 'height': str(size), 'viewBox': '-4 -4 32 32'})
    defs = ET.SubElement(root, f'{{{SVG}}}defs')
    for name, blur in [('halo', '1.35'), ('glow', '0.5')]:
        filt = ET.SubElement(defs, f'{{{SVG}}}filter', {'id': name, 'x': '-70%', 'y': '-70%', 'width': '240%', 'height': '240%', 'color-interpolation-filters': 'sRGB'})
        ET.SubElement(filt, f'{{{SVG}}}feGaussianBlur', {'stdDeviation': blur})
    for stroke, width, opacity, filt in [(color, '2.2', 0.38, 'halo'), (color, '1.8', 0.8, 'glow'), (color, '1.4', 1, None), ('#EFFFFF', '0.35', 0.7, None)]:
        attrs = {'fill': 'none', 'stroke': stroke, 'stroke-width': width, 'stroke-linecap': 'round', 'stroke-linejoin': 'round', 'opacity': f'{opacity * intensity:.3f}'}
        if filt: attrs['filter'] = f'url(#{filt})'
        group = ET.SubElement(root, f'{{{SVG}}}g', attrs)
        for child in tree: group.append(copy.deepcopy(child))
    if chase is not None:
        group = ET.SubElement(root, f'{{{SVG}}}g', {'fill': 'none', 'stroke': '#FFFFFF',
            'stroke-width': '1.6', 'stroke-linecap': 'round', 'stroke-linejoin': 'round',
            'stroke-dasharray': '3 14', 'stroke-dashoffset': f'{-chase * 17:.2f}', 'opacity': '0.85'})
        for child in tree: group.append(copy.deepcopy(child))
    return ET.tostring(root, encoding='unicode')


def raster(svg: str, size: int = 120) -> Image.Image:
    data = resvg_py.svg_to_bytes(svg_string=svg, width=size * 3, height=size * 3, skip_system_fonts=True)
    return Image.open(io.BytesIO(data)).convert('RGBA').resize((size, size), Image.Resampling.LANCZOS)


def reaction_frames(source: Path, size: int = 300, start_ms: int = 0, duration_ms: int | None = None, content_size: int | None = None, fullscreen: bool = False, safe_caption: bool = False) -> tuple[list[Image.Image], list[int]]:
    frames, delays = [], []
    mask = Image.new('L', (size, size)); dr = ImageDraw.Draw(mask)
    dr.rounded_rectangle((6, 6, size-7, size-7), radius=24, outline=190, width=2)
    halo = Image.new('RGBA', (size, size), COLORS['cyan']); halo.putalpha(mask.filter(ImageFilter.GaussianBlur(4)))
    with Image.open(source) as gif:
        elapsed = 0
        end_ms = start_ms + duration_ms if duration_ms is not None else math.inf
        for frame in ImageSequence.Iterator(gif):
            delay = max(20, int(frame.info.get('duration', 100) or 100))
            frame_start, elapsed = elapsed, elapsed + delay
            overlap = min(elapsed, end_ms) - max(frame_start, start_ms)
            if overlap <= 0:
                if frame_start >= end_ms: break
                continue
            if fullscreen:
                # Cover the whole display without a card or a black letterbox.
                # The existing round-display mask performs the final clipping.
                filled = ImageOps.fit(frame.convert('RGB'), (size, size), Image.Resampling.LANCZOS)
                if safe_caption:
                    # Captioned square/wide GIFs lose their words against a
                    # circular edge. Keep the complete source in the safe area,
                    # while a moving, blurred copy still fills the viewport.
                    filled = filled.filter(ImageFilter.GaussianBlur(size * .035))
                    sharp = ImageOps.contain(frame.convert('RGB'), (round(size * .837), round(size * .837)), Image.Resampling.LANCZOS)
                    mask = Image.new('L', sharp.size, 0)
                    ImageDraw.Draw(mask).rectangle((7, 7, sharp.width-8, sharp.height-8), fill=255)
                    mask = mask.filter(ImageFilter.GaussianBlur(5))
                    filled.paste(sharp, ((size-sharp.width)//2, (size-sharp.height)//2-14), mask)
                frames.append(filled)
                delays.append(int(overlap))
                continue
            card = Image.new('RGBA', (size, size), (0, 0, 0, 255))
            # Keep a fixed opaque canvas over the face; reduce only photo detail
            # when fitting a large source to the byte budget.
            fit_size = content_size or size
            fitted = ImageOps.contain(frame.convert('RGBA'), (fit_size-32, fit_size-44), Image.Resampling.LANCZOS)
            card.alpha_composite(fitted, ((size-fitted.width)//2, (size-fitted.height)//2))
            card.alpha_composite(halo)
            ImageDraw.Draw(card).rounded_rectangle((6, 6, size-7, size-7), radius=24, outline=COLORS['cyan'], width=2)
            frames.append(card.convert('RGB'))
            delays.append(int(overlap))
    if not frames: raise ValueError(f'Empty GIF clip: {source.name}')
    return frames, delays


def write_scenario(name: str, media: str, badge: str, *, emotion: str = 'happy', center: bool = False, duration: int = 7000) -> dict:
    return {'schema_version': 3, 'name': name, 'family': 'graphics_preview', 'category': 'utility',
            'context_mode': 'full', 'duration_ms': duration, 'loop': True, 'priority': 30, 'idle_weight': 0,
            'tags': 'graphics,neon,preview', 'show_weather_badge': False, 'badge_text': badge,
            'media_asset': media, 'media_placement': 'center' if center else 'top',
            'bg_media_asset': 'wallpapers/neon_grid.bin', 'bg_media_opacity': 130,
            'eye_keys': [{'t_ms': 0, 'emotion': emotion}],
            'motion_keys': [{'t_ms': 0, 'pan_deg': 0, 'tilt_deg': 2, 'duration_ms': 600, 'ease': 'min_jerk'}],
            'props': [], 'emitters': [], 'audio_keys': []}


def build_preview(base: Path, out: Path) -> dict:
    base, out = base.resolve(), out.resolve()
    if out == base or out.is_relative_to(base) or base.is_relative_to(out):
        raise ValueError('Preview and baseline bundle must be separate directories')
    if not (base / 'deskbot.json').is_file(): raise ValueError('Build the baseline SD bundle first')
    if out.exists(): raise ValueError(f'Preview already exists; choose a new --out-dir: {out}')
    shutil.copytree(base, out)
    review = out.parent / (out.name + '_review'); review.mkdir(exist_ok=True)
    (review / 'icons').mkdir(exist_ok=True)
    styled = ASSETS / 'neon/styled'; styled.mkdir(exist_ok=True)
    sources = json.loads((ASSETS / 'icon-sources.json').read_text())
    byname = {x['name']: x for x in sources['icons']}
    rendered = {}
    for logical, name, color in MOTIFS:
        info = byname[name]; path = ASSETS / info['file']
        if hashlib.sha256(path.read_bytes()).hexdigest() != info['sha256']: raise ValueError(f'SVG hash mismatch: {name}')
        svg = neon_svg(path, COLORS[color]); (styled / f'{logical}.svg').write_text(svg)
        image = raster(svg); rendered[logical] = image
        (out / f'media/sprites/neon/{logical}.bin').write_bytes(encode_lvgl9_bin(image))
        image.save(review / f'icons/{logical}.png')
    wall = Image.new('RGB', (466, 466), 'black'); dr = ImageDraw.Draw(wall)
    for radius in (146, 190, 221): dr.ellipse((233-radius,233-radius,233+radius,233+radius), outline=(3, 19, 27), width=1)
    (out / 'media/wallpapers/neon_grid.bin').write_bytes(encode_lvgl9_bin(wall, with_alpha=False))
    new_gifs = []
    with tempfile.TemporaryDirectory(prefix='deskbot-neon-preview-') as tmp:
        tmp = Path(tmp)
        for logical in ('sun', 'music_note', 'alarm_clock'):
            name, color = next((name, color) for key, name, color in MOTIFS if key == logical)
            frames=[]
            for f in range(12):
                icon = raster(neon_svg(ASSETS / byname[name]['file'], COLORS[color], intensity=0.8+0.2*math.sin(2*math.pi*f/12)))
                bg=Image.new('RGBA',icon.size,'black'); bg.alpha_composite(icon); frames.append(bg.convert('RGB'))
            raw=tmp/f'{logical}.gif'; frames[0].save(raw,save_all=True,append_images=frames[1:],duration=100,loop=0)
            dest=out/f'media/gifs/neon/{logical}.gif'
            normalize_gif(raw,dest,preset='eye_overlay',max_frames=16);new_gifs.append(dest.relative_to(out).as_posix())
        giphy=json.loads((ASSETS/'giphy-sources.json').read_text())
        for item in giphy['items']:
            source=ROOT/item['cache_file']
            if not source.is_file(): raise ValueError('Fetch original sources with tools/asset_pipeline/fetch_graphics_sources.py')
            if hashlib.sha256(source.read_bytes()).hexdigest()!=item['sha256']: raise ValueError(f'GIF hash mismatch: {item["name"]}')
            dest=out/f'media/gifs/giphy/{item["name"]}.gif'
            for content_size in (300,280,260):
                frames,delays=reaction_frames(source,300,item.get('clip_start_ms',0),item.get('clip_duration_ms'),content_size);raw=tmp/f'{item["name"]}.gif'
                frames[0].save(raw,save_all=True,append_images=frames[1:],duration=delays,loop=0,disposal=2)
                normalize_gif(raw,dest,preset='reaction',max_frames=48)
                if dest.stat().st_size<=768*1024: break
            if dest.stat().st_size>1024*1024: raise ValueError(f'Reaction exceeds 1MiB: {item["name"]}')
            new_gifs.append(dest.relative_to(out).as_posix())
    scenes=[write_scenario('neon_cafe_preview','sprites/neon/coffee_cup.bin','NEON CAFE',emotion='relaxed'),
            write_scenario('neon_focus_preview','sprites/neon/laptop.bin','FOCUS',emotion='thinking'),
            write_scenario('neon_weather_preview','gifs/neon/sun.gif','SUNNY / NEON',emotion='happy')]
    for item in giphy['items']:
        scenes.append(write_scenario(f'meme_{item["name"]}_preview',f'gifs/giphy/{item["name"]}.gif',item['name'].replace('_',' ').upper(),center=True))
    scene_dir=ROOT/'tools/asset_pipeline/graphics_scenarios'
    for sc in scenes: (scene_dir/f'{sc["name"]}.deskbot.json').write_text(json.dumps(sc,indent=2)+'\n')
    compile_scenarios_tree(scene_dir,out)
    codec=load_scenario_codec();metadata=[]
    for path in sorted((out/'scenarios').rglob('*.dbs')):
        sc=codec.decode_dbs(path.read_bytes())
        metadata.append({**sc,'family':sc.get('family',sc['name'].split('__v')[0]),'path':path.relative_to(out).as_posix(),
                         'bytes':path.stat().st_size,'context_mode':sc.get('context_mode','full'),'tags':sc.get('tags',''),
                         'audio_assets':[k['asset'] for k in sc.get('audio_keys',[]) if k.get('asset')]})
    credits=out/'credits';credits.mkdir(exist_ok=True)
    shutil.copytree(ASSETS/'licenses',credits,dirs_exist_ok=True)
    for name in ('icon-sources.json','giphy-sources.json'): shutil.copy2(ASSETS/name,credits/name)
    build_gif_index(out);build_music_index(out);manifest=codec.write_bundle_manifest(out,metadata)
    ok,errors=verify_sd_bundle(out)
    if not ok: raise ValueError(errors)
    # Export a review board from the exact icon PNGs used to encode runtime BINs.
    board=Image.new('RGB',(900,900),'#080E16');dr=ImageDraw.Draw(board)
    for index,(logical,_,_) in enumerate(MOTIFS):
        x=(index%5)*180;y=(index//5)*180;im=rendered[logical];board.paste(im,(x+30,y+12),im)
        dr.text((x+14,y+144),logical,fill='#B9D8E9')
    board.save(review/'neon-icon-board.png')
    result={'bundle':str(out),'review':str(review),'neon_svg_count':len(MOTIFS),'giphy_count':len(giphy['items']),
            'preview_scenarios':[s['name'] for s in scenes],'new_gifs':new_gifs,
            'scenario_count':manifest['scenario_count'],'gif_count':manifest['gif_count'],'verified':ok,
            'scope':'review candidate; baseline preserved; GIPHY distribution rights not cleared'}
    (review/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base',type=Path,default=ROOT/'scenarios/dist/sdcard_bundle')
    parser.add_argument('--out-dir',type=Path,default=ROOT/'scenarios/dist/neon_candidate')
    args=parser.parse_args();print(json.dumps(build_preview(args.base,args.out_dir),indent=2))

if __name__=='__main__': main()
