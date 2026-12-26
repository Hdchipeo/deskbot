#!/usr/bin/env python3
"""Build a local review gallery/reel from native LVGL exports; no robot art is faked here."""
import argparse
import html
import json
from pathlib import Path
import subprocess
import tempfile
from PIL import Image, ImageDraw, ImageFont
ROOT=Path(__file__).resolve().parents[2]
FEEDBACK=['agree_yes__v1','disagree_no__v1','eureka_idea__v1','celebrate_win__v1','weather_rainy__v1','weather_sunny__v1','game_coin_flip__v1','game_dice_roll__v1','game_rps_play__v1','game_pet_play__v1','emo_love_mode__v1','emo_silly_goof__v1','mus_acoustic__v1','mus_edm_rave__v1','mus_synthwave__v1','hol_mid_autumn__v1','hol_halloween__v1','pixel_pet_parade','act_read_work','act_painting']

def ffmpeg(*args):subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y',*map(str,args)],check=True)

def build(review:Path):
    catalog=json.loads((ROOT/'scenarios/catalog.library50.json').read_text());entries=catalog['entries'];by_name={e['canonical_id']:e for e in entries}
    font=ImageFont.truetype('/System/Library/Fonts/Supplemental/Arial.ttf',17);cards=[];durations={}
    for entry in entries:
        name=entry['canonical_id'];source=json.loads((ROOT/entry['source']).read_text());duration=source['duration_ms']/1000;durations[name]=duration
        ffmpeg('-ss',duration*.55,'-i',review/f'{name}.mp4','-frames:v',1,'-q:v',3,review/f'{name}.jpg')
        beats=''.join(f'<li>{b["t_ms"]/1000:g}s — {html.escape(b["action"])}</li>' for b in source.get('beats',[]))
        cards.append(f'<article data-feedback="{int(name in FEEDBACK)}" data-origin="{entry["origin"]}"><h2>{entry["order"]:02}. {html.escape(entry["title"])}</h2><p>{name} · {duration:g}s</p><video controls muted playsinline preload="none" poster="{name}.jpg" src="{name}.mp4"></video><details><summary>Mốc hành động</summary><ol>{beats}</ol></details></article>')
    with tempfile.TemporaryDirectory(prefix='deskbot-hand-review-') as directory:
        temp=Path(directory)
        for i,name in enumerate(FEEDBACK):
            start=25 if name=='act_read_work' else 4 if name=='act_painting' else .25
            length=6 if name.startswith('act_') else min(5.8,durations[name]-.4)
            label=Image.new('RGBA',(466,46),'#10151c');draw=ImageDraw.Draw(label);draw.text((12,2),by_name[name]['title'],font=font,fill='#ddf8ff');draw.text((12,24),name,font=font,fill='#8dd5ef');label.save(temp/'label.png')
            ffmpeg('-ss',start,'-i',review/f'{name}.mp4','-loop',1,'-i',temp/'label.png','-filter_complex','[0:v]pad=466:512:0:0:black[b];[b][1:v]overlay=0:466:shortest=1,format=yuv420p[v]','-map','[v]','-t',length,'-r',10,'-an','-c:v','libx264','-crf',18,temp/f'{i}.mp4')
        (temp/'concat.txt').write_text(''.join(f"file '{temp/f'{i}.mp4'}'\n" for i in range(len(FEEDBACK))))
        ffmpeg('-f','concat','-safe',0,'-i',temp/'concat.txt','-c','copy','-movflags','+faststart',review/'hand-feedback-showreel.mp4')
    samples=[('agree_yes__v1',2.2),('disagree_no__v1',2.5),('eureka_idea__v1',2.4),('celebrate_win__v1',2.45),('weather_rainy__v1',2.8),('weather_sunny__v1',1.3),('game_coin_flip__v1',3),('game_dice_roll__v1',3.2),('game_rps_play__v1',2.1),('game_rps_play__v1',3.3),('game_rps_play__v1',5.1),('game_pet_play__v1',3.2),('emo_love_mode__v1',3.6),('emo_silly_goof__v1',3.2),('mus_acoustic__v1',3.2),('mus_edm_rave__v1',3.2),('mus_synthwave__v1',3.2),('hol_mid_autumn__v1',3.2),('hol_halloween__v1',3.2),('pixel_pet_parade',3.6),('pixel_pet_parade',6.8),('act_read_work',28),('act_painting',9),('celebrate_win__v1',2.8)]
    sheet=Image.new('RGB',(1280,2160),'#10151c');draw=ImageDraw.Draw(sheet)
    for i,(name,t) in enumerate(samples):
        file=review/f'qc-{i:02}.png';ffmpeg('-ss',t,'-i',review/f'{name}.mp4','-frames:v',1,file)
        x=i%4*320;y=i//4*360;sheet.paste(Image.open(file).resize((310,310)),(x+5,y));draw.text((x+8,y+315),name,font=font,fill='#a9edff');draw.text((x+8,y+337),f't={t:g}s',font=font,fill='#acc3d0')
    sheet.save(review/'hand-feedback-qc.jpg',quality=94)
    shots=''.join(f'<img src="{p.name}" alt="macOS native {p.stem}">' for p in sorted(review.glob('*-macos-v3.png')))
    rps=''.join(f'<div><h3>{name}</h3><video controls muted playsinline preload="none" src="game_rps_play__v1-result-{i}.mp4"></video></div>' for i,name in enumerate(['Búa · controller result=1','Bao · controller result=2','Kéo · controller result=3'],1))
    page='''<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Deskbot library50 · contextual hand rig v3</title><style>body{font:15px system-ui;background:#10151c;color:#e0f6ff;margin:30px}a{color:#82e7ff}header{max-width:1000px}button{font:inherit;color:#ddf8ff;background:#1c2e42;border:1px solid #41627b;padding:10px;margin:5px;border-radius:7px}main,.rps{display:grid;grid-template-columns:repeat(auto-fill,minmax(280px,1fr));gap:20px}article,.rps>div{background:#172331;padding:16px;border-radius:14px}h2{font-size:18px}p{color:#a6bdce}video{width:100%;aspect-ratio:1;background:black;border-radius:50%}li{margin:8px 0}details{margin-top:14px}#shots img{max-width:100%;margin-bottom:18px}</style><header><h1>Deskbot · tư thế tay theo ngữ cảnh · rig v3</h1><p>20 cảnh chỉnh theo feedback; 12 thế tay SVG, đạo cụ mới và điểm tiếp xúc tay–dụng cụ. Vẫn 50 kịch bản, giữ nguyên cấu hình/preset/theme mắt gốc. Video từ renderer LVGL thực, 10fps, không audio. Trò chơi mặc định là DEMO; ba clip controller riêng ở dưới.</p><p><a href="hand-feedback-showreel.mp4">Video tổng hợp 20 cảnh đã chỉnh</a> · <a href="hand-feedback-qc.jpg">Ảnh đối chiếu nhiều mốc</a> · <a href="gates.json">Kết quả kiểm tra</a></p><button onclick="filter('feedback')">20 cảnh vừa chỉnh</button><button onclick="filter('all')">Tất cả 50</button><button onclick="filter('new_rig')">10 cảnh dài</button></header><main>'''+''.join(cards)+'''</main><h1>Kéo–búa–bao: kiểm tra input controller</h1><div class="rps">'''+rps+'''</div><section id="shots"><h1>Ảnh ứng dụng macOS thật</h1>'''+shots+'''</section><script>function filter(group){document.querySelectorAll('article').forEach(a=>a.hidden=group==='feedback'?a.dataset.feedback!=='1':group!=='all'&&a.dataset.origin!==group)}filter('feedback')</script></html>'''
    (review/'index.html').write_text(page)
    print('Gallery ready:',review/'index.html')
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--out-dir',type=Path,default=ROOT/'scenarios/dist/library50_review');args=parser.parse_args();build(args.out_dir)
