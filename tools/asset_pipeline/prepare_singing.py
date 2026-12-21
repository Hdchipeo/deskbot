"""Build nine simulator performances from local Minion takes."""
import sys, pathlib, subprocess, json, math, hashlib, zlib, shutil, array
ROOT=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/scenario_studio'))
from codec import encode_dbs
out=ROOT/'scenarios/dist/singing_review'; bundle=out/'bundle'
if not bundle.exists(): shutil.copytree(ROOT/'scenarios/dist/library50_voice_v5_runtime',bundle)
src=ROOT/'assets/voice/minion'; source=ROOT/'assets/voice/singing_scenarios'; source.mkdir(exist_ok=True)
styles=[('pop','11-05','Pop Singer',0),('acoustic','11-12','Acoustic Guitar',1),('acappella','11-15','A Cappella',4),('rap','11-16','Rap Battle',5),('cover','11-17','Ballad Cover',6),('edm','11-19','EDM Festival',2),('reggae','11-20','Reggae Sunshine',7),('jazz','11-21','Jazz Swing',8),('rock','11-22','Rock Star',9)]
lines=[]; recipes=[]; audit=[]
for i,(key,stamp,title,variant) in enumerate(styles):
    files=sorted(src.glob(f'*2026-12-21-{stamp}*mp3')); assert files,key
    f=files[0]; name='sing_'+key; asset=f'voice/{name}.ogg'; dest=bundle/'sounds'/asset
    subprocess.run(['ffmpeg','-v','error','-y','-i',str(f),'-ac','1','-ar','24000','-c:a','libopus','-b:a','48k',str(dest)],check=True)
    pcm=array.array('h',subprocess.check_output(['ffmpeg','-v','error','-i',str(dest),'-f','s16le','-ac','1','-ar','24000','-']))
    ms=round(len(pcm)/24); start=400; end=math.ceil((start+ms+700)/20)*20
    rms=[math.sqrt(sum(x*x for x in pcm[j:j+480])/max(1,len(pcm[j:j+480])))/32768 for j in range(0,len(pcm),480)]
    # Vocal takes have variable phrasing; detect attacks and strong sustained
    # syllables from each actual recording, without inventing a constant BPM.
    spacing, pan_range, nod_range = {
        'pop':(.58,6,3.0),'acoustic':(.76,4,2.2),'acappella':(.62,3,2.5),
        'rap':(.48,5,2.7),'cover':(.80,3,2.3),'edm':(.50,6,3.0),
        'reggae':(.72,5,2.4),'jazz':(.62,5,2.8),'rock':(.50,7,3.1)
    }[key]
    smooth=[sum(rms[max(0,j-2):j+3])/len(rms[max(0,j-2):j+3]) for j in range(len(rms))]
    floor=max(.008, sorted(smooth)[int(.25*len(smooth))]*.7)
    novelty=[max(0,v-smooth[max(0,j-5)])+.25*v for j,v in enumerate(smooth)]
    candidates=[j for j in range(3,len(smooth)-4)
                if smooth[j]>=floor and novelty[j]==max(novelty[j-3:j+4])]
    selected=[]
    for j in sorted(candidates,key=lambda j:novelty[j],reverse=True):
        if all(abs(j-k)*.02>=spacing for k in selected):
            selected.append(j)
    selected.sort()
    # The strongest local average describes the climax, not the loudest sample.
    phrase_energy=[sum(smooth[max(0,j-20):j+21])/len(smooth[max(0,j-20):j+21]) for j in range(len(smooth))]
    climax=max(range(len(smooth)//10, max(len(smooth)//10+1,len(smooth)*19//20)),
               key=lambda j: phrase_energy[j]*(.9+.2*j/len(smooth)))
    scale=max(.025,sorted(smooth)[int(.9*len(smooth))])
    accents=[(start+j*20, min(1.0,max(.20,smooth[j]/scale))) for j in selected]
    # Minimum-jerk tracking uses a short advance to compensate reference filtering.
    # Positive tilt is the recovery; every vocal accent has a negative tilt.
    lead=40
    knots=[(0,0.,0.,'prepare')]
    for n,(at,strength) in enumerate(accents):
        peak=at-lead
        prev=accents[n-1][0]-lead if n else 0
        following=accents[n+1][0]-lead if n+1<len(accents) else end
        half=min(peak-prev,following-peak,800)*.0005
        # Leave headroom for acceleration when going from a dip to a lift.
        depth=min(nod_range, .42*240*half*half/5.774)*(.5+.5*strength)
        side=math.sin(n*math.pi/4)
        pan=pan_range*side*(.65+.35*strength)
        if peak-prev>1000:
            knots.append((peak- min(300,(peak-prev)//2),0.,0.,'prepare'))
        knots.append((peak,pan,-depth,'voice.accent'))
        if n+1<len(accents):
            next_at=following
            mid=(peak+next_at)//2
            if next_at-peak>1000:
                mid=peak+min(400,(next_at-peak)//2)
            knots.append((mid,pan,depth*.65,'recover'))
    knots.append((end,0.,0.,'seam'))
    # Bound every minimum-jerk segment, including irregular gaps. Scale each
    # axis uniformly to preserve the shape and prevent clipped arrival times.
    def axis_scale(axis):
        factors=[1.]
        for left,right in zip(knots,knots[1:]):
            dt=(right[0]-left[0])/1000
            delta=abs(right[axis]-left[axis])
            if delta>0:
                factors.extend((65*dt/(1.875*delta), 225*dt*dt/(5.774*delta)))
        return min(factors)
    pan_scale,tilt_scale=axis_scale(1),axis_scale(2)
    cues=[(t,p*pan_scale,q*tilt_scale,event) for t,p,q,event in knots]
    base=json.loads((ROOT/'scenarios/music/mus_acoustic__v1.deskbot.json').read_text())
    arcs={
        'pop':('happy','winking','confident','laughing','loving','happy'),
        'acoustic':('relaxed','happy','loving','laughing','relaxed','happy'),
        'acappella':('happy','confident','winking','surprised','laughing','happy'),
        'rap':('confident','cool','silly','confident','cool','winking'),
        'cover':('relaxed','loving','sad','loving','relaxed','happy'),
        'edm':('happy','cool','confident','laughing','winking','happy'),
        'reggae':('relaxed','happy','cool','laughing','relaxed','happy'),
        'jazz':('cool','winking','relaxed','confident','cool','happy'),
        'rock':('confident','cool','angry','laughing','confident','happy'),
    }
    e0,e1,e2,e_climax,e4,e_end=arcs[key]
    climax_at=start+climax*20
    t1=start+int(ms*0.20)
    t2=start+int(ms*0.40)
    t_climax=max(t2+250, min(start+ms-1600, climax_at-120))
    t4=min(start+ms-400, t_climax+2200)
    raw_timeline=[
        (0,'neutral','smile_arc'),
        (start,e0,'surprised_o'),
        (t1,e1,'cat_w'),
        (t2,e2,'surprised_o'),
        (t_climax,e_climax,'open_laugh'),
        (t4,e4,'surprised_o'),
        (start+ms,e_end,'smile_arc'),
    ]
    # Enforce strictly increasing timestamps inside [0, start + ms].
    timeline=[]
    last_t=-1
    for t_val,e_val,m_val in raw_timeline:
        if t_val>start+ms:
            continue
        if t_val<=last_t:
            t_val=last_t+20
        if t_val<=start+ms:
            timeline.append((t_val,e_val,m_val))
            last_t=t_val
    eyes=[dict(t_ms=t,emotion=e,override_gaze=False,gaze_x=0,gaze_y=0,follow_prop_idx=-1,use_mouth_override=True,mouth_override=m)
          for t,e,m in timeline]
    base.update(name=name,family=name,duration_ms=end,loop=False,priority=30,idle_weight=0,eye_keys=eyes,audio_keys=[],tags='singing,preview',description=title,rig_recipe='music.singing',beats=[],servo_plan=dict(version=1,policy='track',profile='music',max_vel_dps=65,max_acc_dps2=240,duration_ms=end,music=False,hold_loop=False,amplitude_scale=1,cues=[dict(at_ms=t,pan_deg=p,tilt_deg=q,event=event) for t,p,q,event in cues]))
    (source/f'{name}.deskbot.json').write_text(json.dumps(base,indent=2)+'\n')
    packet=encode_dbs(base,version=3); path=bundle/'scenarios/singing'/f'{name}.dbs';path.parent.mkdir(exist_ok=True);path.write_bytes(packet)
    payload=dest.read_bytes(); sha=hashlib.sha256(payload).hexdigest()
    lines += [f'const uint8_t sing_packet_{i}[]={{'+','.join(map(str,packet))+'};',f'const ServoCue sing_cues_{i}[]={{'+','.join(f'{{{t},{p:.4f}f,{q:.4f}f,"{event}"}}' for t,p,q,event in cues)+'};',f'const ServoPlan sing_servo_{i}={{sing_cues_{i},{len(cues)},{end},SceneServoMode::kTrack,65.0f,240.0f,false,false}};',f'const VoiceCue sing_voice_cue_{i}={{ {start},{ms},"{asset}","song","{sha}",{zlib.crc32(payload)}U,{len(payload)},90 }};',f'const VoicePlan sing_voice_{i}={{&sing_voice_cue_{i},1}};']
    recipes.append(f'{{"{name}","{title}",RigAction::Music,{variant+10},0,ScenarioCategory::kMusic,ScenarioContextMode::kFull,"singing",sing_packet_{i},sizeof(sing_packet_{i}),&sing_servo_{i},&sing_voice_{i}}}')
    audit.append(dict(name=name,title=title,source=f.name,alternates=[x.name for x in files[1:]],voice_ms=ms,scene_ms=end,accents=len(accents),climax_ms=climax_at,accent_ms=[t for t,_ in accents],servo_lead_ms=lead,pan_scale=pan_scale,tilt_scale=tilt_scale))
(ROOT/'components/deskbot_scenarios/src/deskbot_singing_generated.inc').write_text('\n'.join(lines)+'\nconst RigRecipe singing_recipes[]={'+',\n'.join(recipes)+'};\n')
(out/'manifest.json').write_text(json.dumps(audit,indent=2)+'\n')
print(json.dumps(audit,indent=2))
