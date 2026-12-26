#!/usr/bin/env python3
"""Export the shared native LVGL actor framebuffer as video, then make a review reel."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/asset_pipeline'))
from deskbot_assets.acting_pack import SCENES
CATALOG=json.loads((ROOT/'scenarios/catalog.library50.json').read_text())
LIBRARY=[(e['canonical_id'],e['title']) for e in CATALOG['entries']]


def render(name: str,out: Path,game_result: int=0,servo_review: bool=False):
    tag=f'{name}-result-{game_result}' if game_result else name
    logfile=out/f'{tag}-render.log'
    with logfile.open('w') as log:
        cmd=[str(ROOT/'sim/macos_deskbot_sim/build/deskbot_sim'),'--render-servo' if servo_review else '--render-acting',name]
        if game_result:cmd.extend(['--game-result',str(game_result)])
        proc=subprocess.Popen(cmd,stdout=subprocess.PIPE,stderr=log)
        encoder=subprocess.Popen(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','rawvideo','-pixel_format','rgb24',
            '-video_size','726x680' if servo_review else '466x466','-framerate','10','-i','pipe:0','-c:v','libx264','-preset','fast','-crf','18',
            '-pix_fmt','yuv420p','-movflags','+faststart',str(out/f'{tag}.mp4')],stdin=proc.stdout,stderr=log)
        proc.stdout.close();enc=encoder.wait();ret=proc.wait()
    if ret or enc:raise RuntimeError(f'Native render failed: {name}; see {logfile}')
    print('Rendered',name,flush=True)


def reel(out: Path):
    starts=[4,3,22,11,5,7,8,10,21,17]
    with tempfile.TemporaryDirectory(prefix='deskbot-acting-reel-') as temp:
        temp=Path(temp)
        for i,((name,title,_,_),start) in enumerate(zip(SCENES,starts)):
            subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-ss',str(start),'-i',str(out/f'{name}.mp4'),'-t','6',
                            '-an','-c:v','libx264','-crf','18','-pix_fmt','yuv420p',str(temp/f'{i}.mp4')],check=True)
        listing=temp/'concat.txt';listing.write_text(''.join(f"file '{temp/i}.mp4'\n" for i in map(str,range(10))))
        subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','concat','-safe','0','-i',str(listing),
                        '-c','copy','-movflags','+faststart',str(out/'acting-showreel.mp4')],check=True)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('scene',nargs='?',default='act_breakfast',choices=[s[0] for s in LIBRARY])
    p.add_argument('--game-result',type=int,choices=[1,2,3],default=0)
    p.add_argument('--servo-review',action='store_true');p.add_argument('--all',action='store_true');p.add_argument('--out-dir',type=Path,default=ROOT/'scenarios/dist/library50_review')
    a=p.parse_args();a.out_dir.mkdir(parents=True,exist_ok=True)
    for scene in LIBRARY if a.all else [s for s in LIBRARY if s[0]==a.scene]:render(scene[0],a.out_dir,a.game_result,a.servo_review)
    if a.all:reel(a.out_dir)

if __name__=='__main__':main()
