"""Build 10 authored neon stories and full-round GIPHY assets in an isolated SD pack."""
from __future__ import annotations

import argparse
import functools
import hashlib
import json
import math
from pathlib import Path
import shutil
import tempfile

from PIL import Image, ImageDraw, ImageFilter, ImageFont

from .graphics_preview import ROOT, ASSETS, COLORS, neon_svg, raster, reaction_frames
from .gif_pipeline import normalize_gif, probe_gif
from .manifest_builder import build_gif_index, build_music_index, compile_scenarios_tree, load_scenario_codec, verify_sd_bundle

SIZE = 466
BEAT_MS = 8000
FRAME_MS = 125


def catalog() -> list[dict]:
    return json.loads((ASSETS / 'stories.json').read_text())['stories']


def validate_story(story: dict) -> None:
    if len(story['beats']) != 8 or story['duration_ms'] != 64000:
        raise ValueError('Stories must contain eight complete eight-second acts')
    for i, beat in enumerate(story['beats']):
        if beat['t_ms'] != i * BEAT_MS or not (ASSETS / f'neon/source/{beat["icon"]}.svg').is_file():
            raise ValueError(f'Invalid act/source: {story["name"]}/{i}')
        if abs(beat['pan_deg']) > 22 or abs(beat['tilt_deg']) > 12 or not 1600 <= beat['motion_duration_ms'] <= BEAT_MS:
            raise ValueError('Story servo command exceeds authoring limits')
    if story['beats'][-1]['pan_deg'] or story['beats'][-1]['tilt_deg']:
        raise ValueError('Story must settle at the centre before completion')


def scenario(story: dict) -> dict:
    validate_story(story)
    return dict(schema_version=3, name=story['name'], family='neon_stories', category=story['category'],
                context_mode='full', duration_ms=story['duration_ms'], loop=False, priority=30, idle_weight=0,
                tags='story,neon,64s', show_weather_badge=False, badge_text='',
                media_asset='', bg_media_asset=f'gifs/stories/{story["name"][6:]}.gif', bg_media_opacity=255,
                eye_keys=[dict(t_ms=b['t_ms'], emotion=b['emotion'], override_gaze=True,
                               gaze_x=b['gaze'][0], gaze_y=b['gaze'][1], use_mouth_override=False) for b in story['beats']],
                motion_keys=[dict(t_ms=b['t_ms'], pan_deg=b['pan_deg'], tilt_deg=b['tilt_deg'],
                                  duration_ms=b['motion_duration_ms'], ease='min_jerk') for b in story['beats']],
                audio_keys=[dict(t_ms=b['t_ms'], cue=b['cue'], volume_pct=48, pitch_semitones=0) for b in story['beats']],
                props=[], emitters=[])


@functools.lru_cache(maxsize=8)
def font(size: int):
    for path in ('/System/Library/Fonts/Supplemental/Arial.ttf', '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'):
        if Path(path).is_file():
            return ImageFont.truetype(path, size)
    raise RuntimeError('Install Arial or DejaVu Sans for Vietnamese story labels')


@functools.lru_cache(maxsize=768)
def icon(name: str, color: str, phase: int = 0, size: int = 256) -> Image.Image:
    return raster(neon_svg(ASSETS / f'neon/source/{name}.svg', color, size=size, chase=phase/8), size)


def palette() -> Image.Image:
    colors=[(0,0,0)]
    for color in list(COLORS.values()) + ['#889BBE', '#FFFFFF']:
        rgb=tuple(int(color[i:i+2],16) for i in (1,3,5))
        for step in range(1,21): colors.append(tuple(round(c*step/20) for c in rgb))
    out=Image.new('P',(1,1)); values=[c for rgb in colors for c in rgb]
    out.putpalette((values+[0]*768)[:768]);return out


def style_catalog(review: Path) -> None:
    """Keep editable neon SVG derivatives and a board of all pinned motifs."""
    sources=json.loads((ASSETS/'icon-sources.json').read_text())['icons']
    dest=ASSETS/'neon/styled/catalog';dest.mkdir(exist_ok=True)
    board=Image.new('RGB',(1092,1092),'#080E16');draw=ImageDraw.Draw(board)
    for i,item in enumerate(sources):
        color=list(COLORS.values())[i%4]
        svg=neon_svg(ASSETS/item['file'],color)
        (dest/f'{item["name"]}.svg').write_text(svg)
        image=raster(svg);x=(i%7)*156;y=(i//7)*156
        board.paste(image,(x+18,y+2),image)
        draw.text((x+78,y+135),item['name'],font=font(12),fill='#B9D8E9',anchor='mm')
    board.save(review/'neon-46-icons.png')


def render_story_frame(story: dict, t_ms: int) -> Image.Image:
    """Render scenery only. The real shared eye renderer supplies the face above it."""
    act=min(7,t_ms//BEAT_MS);b=story['beats'][act];t=(t_ms%BEAT_MS)/1000;p=t/8
    color=COLORS[story['color']];rgb=tuple(int(color[i:i+2],16) for i in (1,3,5))
    # Draw at 2x for clean arcs and type; the SVG itself is rendered at 3x.
    im=Image.new('RGBA',(932,932),'black');d=ImageDraw.Draw(im)
    def line(points, fill, width=1):d.line([(round(x*2),round(y*2)) for x,y in points],fill=fill,width=width*2)
    def ellipse(box, fill=None, outline=None, width=1):d.ellipse(tuple(round(v*2) for v in box),fill=fill,outline=outline,width=width*2)
    dim=tuple(round(v*.32) for v in rgb);faint=tuple(round(v*.12) for v in rgb)
    # Quiet architectural details stay outside the eye / mouth window.
    d.arc((26,26,906,906),200,340,fill=dim,width=2)
    d.arc((26,26,906,906),20,160,fill=dim,width=2)
    theme=story['theme']
    if theme in ('cafe','kitchen','study','code'):
        for x in range(68,399,55):line([(x,340),(x+18,347),(x+18,358)],faint)
        line([(68,358),(398,358)],dim)
        for x in range(84,400,74):line([(x,178),(x+20,178)],dim)
    if theme in ('space','lake','garden'):
        for n in range(30):
            x=30+(n*83)%406;y=25+(n*47)%410
            if 60<x<406 and 185<y<340:continue
            a=.12+.2*(.5+.5*math.sin(t*1.2+n))
            ellipse((x-1,y-1,x+1,y+1),fill=tuple(round(v*a) for v in rgb))
    if theme=='city':
        for n,x in enumerate(range(34,435,35)):
            h=14+(n*23)%46;line([(x,373),(x,373-h),(x+23,373-h),(x+23,373)],dim)
    if theme in ('stage','party'):
        for n in range(10):
            x=78+n*34;h=5+17*(.5+.5*math.sin(t*3+n))
            line([(x,367),(x,367-h)],dim,3)
    if theme=='lake':
        for j in range(3):
            line([(x,351+j*7+2*math.sin(x/24+t+j)) for x in range(75,393,4)],dim)
    effect=b['effect']
    # Neon sign motion uses different trajectories and real travelling highlights.
    phase=int(t*4)%8
    primary=icon(b['icon'],color,phase).copy()
    dx=dy=angle=0.;scale=1.
    if effect in ('sway','wind','drift'):dx=13*math.sin(t*1.4);angle=6*math.sin(t*1.4)
    if effect in ('orbit','spin'):angle= t*35 if effect=='spin' else 8*math.sin(t*1.5)
    if effect in ('launch','sunrise'):dy=-13*math.sin(p*math.pi)
    if effect in ('bounce','swim'):dx=18*math.sin(t*1.3);dy=7*math.sin(t*2.6);angle=6*math.sin(t*1.3)
    if effect in ('heartbeat','breathe','equalizer'):scale=1+.07*math.sin(t*(5 if effect=='heartbeat' else 1.4 if effect=='breathe' else 3))
    if effect=='sip':angle=-13*math.sin(p*math.pi);dy=7*math.sin(p*math.pi)
    if effect=='ignition':primary.putalpha(primary.getchannel('A').point(lambda a:round(a*min(1,.25+t/1.6))))
    if effect=='glitch':dx=3*math.sin(t*10)*math.sin(t*7)
    if angle:primary=primary.rotate(angle,Image.Resampling.BICUBIC,expand=False)
    if scale!=1:primary=primary.resize((round(256*scale),round(256*scale)),Image.Resampling.LANCZOS)
    im.alpha_composite(primary,(round(466-primary.width/2+dx*2),round(194-primary.height/2+dy*2)))
    # Readable satellite motifs provide context, rather than repeated random props.
    side={'cafe':'coffee','code':'bug','space':'star','city':'umbrella','stage':'headphones',
          'kitchen':'utensils','party':'gift','garden':'paw-print','study':'book-open','lake':'tent'}[theme]
    for sign,xx in ((-1,92),(1,374)):
        small=icon(side,COLORS['pink'] if story['color']!='pink' else COLORS['cyan'],phase,96).copy()
        small.putalpha(small.getchannel('A').point(lambda a:round(a*.5)))
        im.alpha_composite(small,(xx*2-48,round((140+sign*5*math.sin(t))*2)-48))
    # Act-specific action animation, kept clear of the face.
    for n in range(14):
        q=(t*.35+n*.173)%1;x=165+(n*31)%138;y=60+(n*29)%75
        if effect in ('steam','sip'):x=220+19*math.sin(q*7+n);y=67-40*q;alpha=(1-q)*.6;line([(x,y),(x+4,y-8)],tuple(round(v*alpha) for v in rgb),1)
        elif effect in ('rain','pour'):x=80+(n*29)%307;y=30+q*135;line([(x,y),(x-3,y+9)],dim,1)
        elif effect in ('embers','launch'):x=198+(n*13)%70;y=150+q*22;ellipse((x,y,x+2,y+4),fill=dim)
        elif effect in ('burst','confetti'):a=n*math.tau/14+t*.3;r=72+q*26;x=233+math.cos(a)*r;y=97+math.sin(a)*r*.7;line([(x,y),(x+3,y+4)],rgb,2)
        elif effect in ('orbit','tracks'):a=n*math.tau/14+t;r=88;x=233+math.cos(a)*r;y=97+math.sin(a)*r*.65;ellipse((x-1,y-1,x+1,y+1),fill=dim)
    if effect=='scan':line([(164,51+(t*.6%1)*91),(302,51+(t*.6%1)*91)],dim,1)
    if effect=='equalizer':
        for n in range(16):
            x=132+n*13;h=5+20*(.5+.5*math.sin(t*5+n*.9));line([(x,352),(x,352-h)],rgb,2)
    if effect=='lightning':
        power=.28+.35*max(0,math.sin(t*2))**12
        line([(95,65),(83,91),(99,88),(86,117)],tuple(round(v*power) for v in rgb),2)
        line([(371,65),(359,91),(375,88),(362,117)],tuple(round(v*power) for v in rgb),2)
    if effect=='countdown':
        remaining=max(1,8-int(t));d.text((700,194),str(remaining),font=font(30),fill=color,anchor='mm')
    # Both labels remain inside the circular safe area and away from the mouth.
    title=story['title'];action=b['action']
    if theme=='city':
        # The skyline passes behind this label; keep the letters legible.
        d.rectangle((212,710,720,754),fill='black')
    d.text((466,734),title,font=font(24),fill='#889BBE',anchor='mm')
    d.text((466,782),action,font=font(33),fill='#EFFFFF',anchor='mm')
    d.text((466,818),f'HỒI {act+1} / 8',font=font(19),fill=color,anchor='mm')
    for n in range(8):
        x=169+n*18;line([(x,429),(x+10,429)],rgb if n<=act else faint,2)
    # Gentle entrance/exit lets sign changes read as deliberate scene cuts.
    envelope=min(1,.4+t*2,.4+(8-t)*2)
    if envelope<1:
        black=Image.new('RGBA',im.size,(0,0,0,255));im=Image.blend(black,im,envelope)
    return im.convert('RGB').resize((SIZE,SIZE),Image.Resampling.LANCZOS)


def build(base: Path, out: Path) -> dict:
    base,out=base.resolve(),out.resolve()
    if out.exists() or out==base or out.is_relative_to(base) or base.is_relative_to(out):
        raise ValueError('Choose a new, separate output directory')
    sources=json.loads((ASSETS/'icon-sources.json').read_text())
    for item in sources['icons']:
        if hashlib.sha256((ASSETS/item['file']).read_bytes()).hexdigest()!=item['sha256']:
            raise ValueError(f'Unpinned SVG: {item["name"]}')
    stories=catalog()
    for s in stories:validate_story(s)
    shutil.copytree(base,out)
    review=out.parent/(out.name+'_review');review.mkdir(exist_ok=True)
    style_catalog(review)
    story_dir=ROOT/'tools/asset_pipeline/story_scenarios';story_dir.mkdir(exist_ok=True)
    palette_image=palette();summary=[]
    for story in stories:
        print(f'Rendering {story["name"]} / 64s',flush=True)
        frames=[];samples=[]
        for ms in range(0,story['duration_ms'],FRAME_MS):
            frame=render_story_frame(story,ms)
            if ms%BEAT_MS==2000:samples.append(frame.copy())
            frames.append(frame.quantize(palette=palette_image,dither=Image.Dither.NONE))
        dest=out/f'media/gifs/stories/{story["name"][6:]}.gif';dest.parent.mkdir(exist_ok=True)
        boundaries=[round(i*FRAME_MS/10) for i in range(len(frames)+1)]
        delays=[(b-a)*10 for a,b in zip(boundaries,boundaries[1:])]
        frames[0].save(dest,save_all=True,append_images=frames[1:],duration=delays,loop=1,disposal=2,optimize=False)
        info=probe_gif(dest)
        if info['bytes']>20*1024*1024:raise ValueError(f'Story exceeds 20MiB prototype cap: {dest.name}')
        sheet=Image.new('RGB',(4*233,2*233),'black')
        for i,img in enumerate(samples):sheet.paste(img.resize((233,233),Image.Resampling.LANCZOS),((i%4)*233,(i//4)*233))
        sheet.save(review/f'{story["name"]}-storyboard.png')
        sc=scenario(story)
        (story_dir/f'{sc["name"]}.deskbot.json').write_text(json.dumps(sc,ensure_ascii=False,indent=2)+'\n')
        summary.append(dict(name=story['name'],title=story['title'],**info))
        del frames
    with tempfile.TemporaryDirectory(prefix='deskbot-fullscreen-') as temp:
        for item in json.loads((ASSETS/'giphy-sources.json').read_text())['items']:
            src=ROOT/item['cache_file']
            if hashlib.sha256(src.read_bytes()).hexdigest()!=item['sha256']:raise ValueError('GIPHY hash mismatch')
            frames,delays=reaction_frames(src,SIZE,item.get('clip_start_ms',0),item.get('clip_duration_ms'),
                                         fullscreen=True,safe_caption=item.get('round_layout')=='safe_caption')
            raw=Path(temp)/f'{item["name"]}.gif'
            frames[0].save(raw,save_all=True,append_images=frames[1:],duration=delays,disposal=2,loop=0)
            normalize_gif(raw,out/f'media/gifs/giphy/{item["name"]}.gif',preset='fullscreen',max_frames=48)
    compile_scenarios_tree(story_dir,out)
    codec=load_scenario_codec();metadata=[]
    for path in sorted((out/'scenarios').rglob('*.dbs')):
        sc=codec.decode_dbs(path.read_bytes())
        metadata.append({**sc,'family':sc.get('family',sc['name'].split('__v')[0]),
                         'context_mode':sc.get('context_mode','full'),'tags':sc.get('tags',''),
                         'path':path.relative_to(out).as_posix(),'bytes':path.stat().st_size,
                         'audio_assets':[k['asset'] for k in sc.get('audio_keys',[]) if k.get('asset')]})
    for name in ('icon-sources.json','giphy-sources.json','stories.json'):shutil.copy2(ASSETS/name,out/'credits'/name)
    shutil.copytree(ASSETS/'licenses',out/'credits',dirs_exist_ok=True)
    build_gif_index(out);build_music_index(out);manifest=codec.write_bundle_manifest(out,metadata)
    ok,errors=verify_sd_bundle(out)
    if not ok:raise ValueError(errors)
    result=dict(bundle=str(out),scenario_count=manifest['scenario_count'],stories=summary,total_story_duration_ms=640000,
                fullscreen_giphy=5,source_svg_count=len(sources['icons']),verified=True,hardware_verified=False)
    (review/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
    return result


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base',type=Path,default=ROOT/'scenarios/dist/neon_candidate')
    p.add_argument('--out-dir',type=Path,default=ROOT/'scenarios/dist/neon_stories_v2')
    args=p.parse_args();print(json.dumps(build(args.base,args.out_dir),ensure_ascii=False,indent=2))


if __name__=='__main__':main()
