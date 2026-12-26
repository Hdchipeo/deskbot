#!/usr/bin/env python3
"""Build the offline servo review from real native planner traces/rendered frames."""
from pathlib import Path
import csv,html,json,subprocess,tempfile
from PIL import Image,ImageDraw,ImageFont
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'scenarios/dist/servo_review_v4'
catalog=json.loads((ROOT/'scenarios/catalog.library50.json').read_text());entries=catalog['entries']
pilots=[('agree_yes__v1',1.9,.6,4),('disagree_no__v1',1.6,.3,4.2),('eureka_idea__v1',1.44,.3,4.2),('celebrate_win__v1',1.7,.7,4),('game_coin_flip__v1',2.99,1.1,4.8),('game_rps_play__v1',4.5,.4,5.6),('mus_edm_rave__v1',4.8,.2,6),('act_birthday',22,19,8)]
font=ImageFont.truetype('/System/Library/Fonts/Supplemental/Arial.ttf',18)
sheet=Image.new('RGB',(726,4*376),'#0d131c');draw=ImageDraw.Draw(sheet)
with tempfile.TemporaryDirectory(prefix='deskbot-servo-review-') as temp:
    temp=Path(temp)
    for i,(name,at,start,length) in enumerate(pilots):
        frame=temp/f'{i}.png'
        subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-ss',str(at),'-i',str(OUT/f'{name}.mp4'),'-frames:v','1',str(frame)],check=True)
        sheet.paste(Image.open(frame).resize((363,340)),((i%2)*363,(i//2)*376))
        draw.text(((i%2)*363+8,(i//2)*376+344),name,fill='#d7f9ff',font=font)
        subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-ss',str(start),'-i',str(OUT/f'{name}.mp4'),'-t',str(length),'-an','-c:v','libx264','-crf','18','-pix_fmt','yuv420p',str(temp/f'{i}.mp4')],check=True)
    listing=temp/'list.txt';listing.write_text(''.join(f"file '{temp/f'{i}.mp4'}'\n" for i in range(len(pilots))))
    subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','concat','-safe','0','-i',str(listing),'-c','copy','-movflags','+faststart',str(OUT/'pilot-servo-showreel.mp4')],check=True)
sheet.save(OUT/'pilot-contact-sheet.jpg',quality=93)
# Standard plotting library; run via uv --with matplotlib (no global install).
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
traces={}
for row in csv.DictReader((OUT/'servo-traces.csv').open()):traces.setdefault(row['scene'],[]).append(row)
fig,axes=plt.subplots(8,3,figsize=(15,22),layout='constrained');fig.suptitle('Deskbot servo pilot: shared C++ planner output (not hardware feedback)',fontsize=14)
for i,(name,*_) in enumerate(pilots):
    data=traces[name];times=[int(r['ms'])/1000 for r in data]
    for j,(keys,label) in enumerate([(('pan','tilt'),'Angle (deg)'),(('pan_velocity','tilt_velocity'),'Velocity (deg/s)'),(('pan_accel','tilt_accel'),'Acceleration (deg/s2)')]):
        ax=axes[i,j]
        for key,color in zip(keys,['#008ca6','#008b55']):ax.plot(times,[float(r[key]) for r in data],color=color,label=key,linewidth=.9)
        ax.set_title(name if j==0 else label,fontsize=9);ax.grid(alpha=.2);ax.set_xlabel('Scene time (s)',fontsize=8);ax.set_ylabel(label,fontsize=8)
        if j==0:
            for key,color in [('ref_pan','#008ca6'),('ref_tilt','#008b55')]:ax.plot(times,[float(r[key]) for r in data],color=color,linestyle=':',linewidth=.7)
        ax.tick_params(labelsize=7)
fig.savefig(OUT/'pilot-traces.png',dpi=150);plt.close(fig)
physics=json.loads((OUT/'mujoco-tracks.json').read_text())
rows=[]
for e in entries:
    name=e['canonical_id'];sc=json.loads((ROOT/e['source']).read_text());plan=sc['servo_plan']
    assert (OUT/f'{name}.mp4').is_file()
    probe=json.loads(subprocess.check_output(['ffprobe','-v','error','-show_entries','format=duration','-of','json',str(OUT/f'{name}.mp4')]))
    assert abs(float(probe['format']['duration'])-sc['duration_ms']/1000)<.11,(name,probe)
    rows.append(f'<article data-search="{html.escape(name+" "+e["title"],quote=True)}"><h2>{e["order"]}. {html.escape(e["title"])}</h2><p>{html.escape(name)} · {sc["duration_ms"]/1000:g}s · {plan["policy"]} / {plan["profile"]}</p><video controls preload="none" src="{name}.mp4"></video></article>')
page='''<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Deskbot — Servo Library50 v4</title><style>body{background:#0c121b;color:#e1edf6;font:16px system-ui;margin:30px auto;max-width:1400px;padding:0 20px}a{color:#78efff}h1{font-size:30px}h2{font-size:18px}p{color:#acc2d7}input{padding:12px;width:300px;max-width:90%;margin:20px 0}main{display:grid;grid-template-columns:repeat(auto-fit,minmax(340px,1fr));gap:20px}article{background:#151e2b;border-radius:14px;padding:15px}video{width:100%;background:#080d13}.hero{max-width:900px}code{color:#75edba}</style><h1>Deskbot — 50 kịch bản servo · registry v4</h1><p>Frame LVGL gốc + đầu 2,5D và waveform từ MotionEngine C++ dùng chung. Tay là đồ họa; Pan/Tilt là chuyển động cổ. Video 10fps, không audio.</p><p>Pan: cyan · Tilt: xanh lá · dòng màu vàng là ước lượng mô hình, không phải đo dòng thật. Các clip bắt đầu ở neutral; runtime có pre-roll khi vào cảnh từ góc/vận tốc khác.</p><p><a href="pilot-contact-sheet.jpg">Ảnh 8 cảnh mẫu</a> · <a href="pilot-traces.png">Đồ thị</a> · <a href="servo-traces.csv">CSV trace 50 cảnh</a> · <a href="mujoco-tracks.json">MuJoCo 50 cảnh</a></p><video class="hero" controls preload="metadata" src="pilot-servo-showreel.mp4"></video><p>Chính sách Quiet/None không phát track servo từ cảnh; lắng nghe nhường trạng thái hệ thống, parade giữ pose hiện có.</p><input id="search" placeholder="Tìm cảnh…"><main>'''+''.join(rows)+'''</main><script>document.getElementById('search').oninput=e=>{const q=e.target.value.toLowerCase();document.querySelectorAll('article').forEach(a=>a.hidden=!a.dataset.search.toLowerCase().includes(q));};</script></html>'''
(OUT/'index.html').write_text(page)
(OUT/'review-validation.json').write_text(json.dumps({'videos':len(rows),'native_framebuffer_plus_kinematic':True,'all_authored_durations_verified':True,'fps':10,'audio':False,'physical_robot_tested':False,'mujoco_all_pass':physics['pass']},indent=2)+'\n')
print('PASS review: 50 exact-duration videos, pilot reel, contact sheet, traces and offline gallery')
