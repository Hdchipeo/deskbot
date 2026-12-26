import pathlib,json,subprocess,concurrent.futures
root=pathlib.Path(__file__).resolve().parents[2]; out=root/'scenarios/dist/singing_review'; b=root/'sim/macos_deskbot_sim/build/deskbot_sim'
scenes=json.loads((out/'manifest.json').read_text())
def render(s):
 n=s['name']; pcm=out/(n+'.pcm'); silent=out/(n+'-silent.mp4')
 with (out/(n+'.log')).open('w') as log:
  p=subprocess.Popen([str(b),'--render-voice',n,str(out/'bundle'),str(pcm)],stdout=subprocess.PIPE,stderr=log)
  q=subprocess.Popen(['ffmpeg','-v','error','-y','-f','rawvideo','-pix_fmt','rgb24','-s','726x680','-r','25','-i','pipe:0','-c:v','libx264','-preset','ultrafast','-pix_fmt','yuv420p',str(silent)],stdin=p.stdout,stderr=log)
  p.stdout.close(); rc=q.wait(); rr=p.wait()
 assert rc==rr==0,(n,rc,rr)
 assert pcm.stat().st_size==s['scene_ms']*48
 assert f'VOICE,1,400,0,voice/{n}.ogg,cue' in (out/(n+'.log')).read_text()
 subprocess.run(['ffmpeg','-v','error','-y','-i',str(silent),'-f','s16le','-ar','24000','-ac','1','-i',str(pcm),'-c:v','copy','-c:a','aac','-shortest',str(out/(n+'.mp4'))],check=True)
 silent.unlink(); pcm.unlink()
 print('PASS',n,flush=True)
with concurrent.futures.ThreadPoolExecutor(max_workers=3) as ex: list(ex.map(render,scenes))
(out/'index.html').write_text('<!doctype html><meta charset=utf-8><title>Deskbot Singing</title><style>body{background:#10151e;color:#e5f4ff;font:16px system-ui;margin:32px}main{display:grid;grid-template-columns:repeat(auto-fit,minmax(340px,1fr));gap:20px}article{background:#1a2433;padding:16px;border-radius:14px}video{width:100%}</style><h1>Deskbot · 9 màn trình diễn ca hát V2</h1><p>Native macOS LVGL + voice Opus + servo. Video 25 FPS, âm thanh 24 kHz.</p><main>'+''.join(f'<article><h2>{s["title"]}</h2><p>{s["voice_ms"]/1000:.1f}s · {s["accents"]} điểm nhấn</p><video controls preload=metadata src="{s["name"]}.mp4"></video></article>' for s in scenes)+'</main>')
