#!/usr/bin/env python3
"""Export native LVGL + PCM from the shared scene clock and the actual host Opus mixer."""
from __future__ import annotations
import argparse
import html
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import wave

ROOT=Path(__file__).resolve().parents[2]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundle',type=Path,default=ROOT/'scenarios/dist/library50_voice_v5')
    parser.add_argument('--out',type=Path,default=ROOT/'scenarios/dist/voice_review_v5')
    parser.add_argument('--scene',default=None)
    args=parser.parse_args();out=args.out.resolve();out.mkdir(parents=True,exist_ok=True)
    pack=json.loads((ROOT/'assets/voice/prepared_v1/voice-pack.json').read_text())
    rows=[]
    for scene in pack['scenes']:
        name=scene['canonical_id']
        if args.scene and name!=args.scene:continue
        with tempfile.TemporaryDirectory(prefix='deskbot-voice-render-') as temporary:
            temp=Path(temporary);pcm=temp/'mixed.s16le';silent=temp/'native.mp4'
            with (out/f'{name}.log').open('w') as log:
                native=subprocess.Popen([str(ROOT/'sim/macos_deskbot_sim/build/deskbot_sim'),'--render-voice',name,str(args.bundle.resolve()),str(pcm)],stdout=subprocess.PIPE,stderr=log)
                encoder=subprocess.Popen(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','rawvideo','-pixel_format','rgb24','-video_size','726x680','-framerate','10','-i','pipe:0','-an','-c:v','libx264','-preset','fast','-crf','19','-pix_fmt','yuv420p',str(silent)],stdin=native.stdout,stderr=log)
                native.stdout.close();encoded=encoder.wait();rendered=native.wait()
            assert encoded==rendered==0,(name,rendered,encoded)
            payload=pcm.read_bytes();assert len(payload)==scene['duration_ms']*48,(name,len(payload))
            with wave.open(str(out/f'{name}.wav'),'wb') as wav:
                wav.setnchannels(1);wav.setsampwidth(2);wav.setframerate(24000);wav.writeframes(payload)
            subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-i',str(silent),'-f','s16le','-ar','24000','-ac','1','-i',str(pcm),'-map','0:v','-map','1:a','-c:v','copy','-c:a','aac','-b:a','96k','-t',str(scene['duration_ms']/1000),'-movflags','+faststart',str(out/f'{name}.mp4')],check=True)
            events=[]
            for line in (out/f'{name}.log').read_text().splitlines():
                if line.startswith('VOICE,'):
                    _,generation,at,kind,asset,reason=line.split(',',5)
                    if int(generation)==1:events.append({'scene_ms':int(at),'kind':int(kind),'asset':asset,'reason':reason})
            starts=[e for e in events if e['kind']==0]
            assert len(starts)==len(scene['clips']),(name,starts)
            for event,clip in zip(starts,scene['clips']):assert 0<=event['scene_ms']-clip['planned_start_ms']<=20
            (out/f'{name}-cues.json').write_text(json.dumps(events,indent=2)+'\n')
            rows.append({'scene':name,'duration_ms':scene['duration_ms'],'voices':len(starts),'pcm_bytes':len(payload),'audio':True,'onset_quantization_ms':20})
            print(f'PASS native A/V {name}: {len(starts)} voice cues, {scene["duration_ms"]/1000:g}s',flush=True)
    if args.scene:return
    # A/B sources stay untouched; review carries local copies with short canonical names.
    previews=out/'takes';previews.mkdir(exist_ok=True)
    cards=[]
    for scene in pack['scenes']:
        name=scene['canonical_id'];details=''
        for clip in scene['clips']:
            master=ROOT/'assets/voice/prepared_v1'/clip['master'];shutil.copy2(master,previews/f'{clip["clip_id"]}.wav')
            details+=f'<details><summary>{html.escape(clip["text_plain"])} · {clip["duration_ms"]/1000:g}s</summary><p>Take chọn kỹ thuật, chưa nghe xác nhận. {html.escape(clip["clip_id"])}</p><audio controls preload="none" src="takes/{clip["clip_id"]}.wav"></audio>'
            for i,filename in enumerate([clip['source_filename']]+clip['alternates'],1):
                target=f'{clip["clip_id"]}_take{i}.mp3';shutil.copy2(ROOT/'assets/voice/minion'/filename,previews/target)
                details+=f'<p>Nguồn {i}: {html.escape(filename)}</p><audio controls preload="none" src="takes/{target}"></audio>'
            details+='</details>'
        cards.append(f'<article data-search="{html.escape(name+" "+scene["title"],quote=True)}"><h2>{html.escape(scene["title"])}</h2><p>{name} · {len(scene["clips"])} câu</p><video controls preload="none" src="{name}.mp4"></video>{details}</article>')
    pilots=[('agree_yes__v1',0,4.8),('disagree_no__v1',0,4.8),('eureka_idea__v1',0,4.8),('celebrate_win__v1',0,4.8),('game_coin_flip__v1',0,6.5),('game_rps_play__v1',0,6.5),('mus_edm_rave__v1',0,6.5),('act_birthday',20,12)]
    with tempfile.TemporaryDirectory(prefix='deskbot-voice-pilots-') as directory:
        temp=Path(directory)
        for i,(name,start,length) in enumerate(pilots):
            subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-ss',str(start),'-i',str(out/f'{name}.mp4'),'-t',str(length),'-c:v','libx264','-preset','fast','-crf','19','-c:a','aac','-b:a','96k',str(temp/f'{i}.mp4')],check=True)
        listing=temp/'list.txt';listing.write_text(''.join(f"file '{temp/f'{i}.mp4'}'\n" for i in range(len(pilots))))
        subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','concat','-safe','0','-i',str(listing),'-c:v','copy','-c:a','aac','-movflags','+faststart',str(out/'pilot-voice-showreel.mp4')],check=True)
    page='''<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Deskbot — Voice Library50 v5</title><style>body{font:16px system-ui;background:#0c1520;color:#e1f2ff;max-width:1200px;margin:28px auto;padding:0 20px}a{color:#80e8ff}h2{font-size:20px}video{width:100%;max-width:726px}article{padding:18px;margin:20px 0;background:#172332;border-radius:14px}p{color:#bdcddd}details{padding:10px;border-top:1px solid #345}input{padding:12px;width:80%;max-width:500px}</style><h1>Deskbot — 50 cảnh có voice · registry v5</h1><p>Video + PCM do native shared ScenarioEngine và host Opus mixer xuất cùng scene clock. Video 10fps; audio mono 24kHz. Tay là đồ họa; cổ Pan/Tilt giữ track v4. Chưa thử robot thật.</p><p>88 take được chọn theo tiêu chí kỹ thuật. Có A/B nguồn để nghe kiểm tra phát âm, cảm xúc và âm cuối; chưa xác nhận bằng nghe/ASR trong phiên. Quiet-Listen không có voice; loop chỉ nói lượt đầu.</p><video controls preload="metadata" src="pilot-voice-showreel.mp4"></video><p><a href="review-validation.json">Kiểm chứng native PCM/cue</a></p><input id="q" placeholder="Tìm cảnh…">'''+''.join(cards)+'''<script>document.getElementById('q').oninput=e=>{let q=e.target.value.toLowerCase();document.querySelectorAll('article').forEach(a=>a.hidden=!a.dataset.search.toLowerCase().includes(q))}</script></html>'''
    (out/'index.html').write_text(page)
    (out/'review-validation.json').write_text(json.dumps({'scenes':rows,'native_clock_and_pcm':True,'video_fps':10,'audio_rate_hz':24000,'physical_robot_tested':False,'direct_listening_quality_reviewed':False},indent=2)+'\n')
    print('PASS 50 native voiced reviews + A/B gallery + 8-scene pilot reel')


if __name__=='__main__':main()
