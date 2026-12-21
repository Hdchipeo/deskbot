"""Build nine simulator performances from local Minion takes."""
import sys, pathlib, subprocess, json, math, hashlib, zlib, shutil, array
ROOT=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/scenario_studio'))
from codec import encode_dbs

# Per-genre 2-DOF MG90S choreography profiles (well inside [-65, +65] / [-20, +30],
# hardware caps 160 dps / 520 dps^2).
GENRE_PROFILES = {
    'cover':     dict(spacing=0.80, pan_max=15.0, tilt_down=5.5,  tilt_up=11.5, max_vel=85.0,  max_acc=270.0),
    'acoustic':  dict(spacing=0.76, pan_max=13.0, tilt_down=6.5,  tilt_up=7.0,  max_vel=88.0,  max_acc=280.0),
    'reggae':    dict(spacing=0.72, pan_max=17.0, tilt_down=5.5,  tilt_up=5.0,  max_vel=90.0,  max_acc=290.0),
    'pop':       dict(spacing=0.58, pan_max=16.5, tilt_down=8.0,  tilt_up=8.5,  max_vel=108.0, max_acc=360.0),
    'jazz':      dict(spacing=0.62, pan_max=15.5, tilt_down=7.5,  tilt_up=8.0,  max_vel=102.0, max_acc=340.0),
    'acappella': dict(spacing=0.62, pan_max=18.0, tilt_down=7.0,  tilt_up=9.5,  max_vel=105.0, max_acc=350.0),
    'rap':       dict(spacing=0.48, pan_max=18.0, tilt_down=9.5,  tilt_up=5.5,  max_vel=125.0, max_acc=420.0),
    'edm':       dict(spacing=0.50, pan_max=17.0, tilt_down=11.5, tilt_up=11.5, max_vel=128.0, max_acc=435.0),
    'rock':      dict(spacing=0.50, pan_max=20.0, tilt_down=12.0, tilt_up=13.0, max_vel=130.0, max_acc=440.0),
}

def clamp(val, lo, hi):
    return lo if val < lo else hi if val > hi else val

def min_segment_dt_ms(dpan, dtilt, vel_lim, acc_lim):
    delta = max(abs(dpan), abs(dtilt))
    if delta <= 0.0:
        return 100
    t_vel = 1.875 * delta / vel_lim
    t_acc = math.sqrt(5.774 * delta / acc_lim)
    return int(math.ceil(max(t_vel, t_acc) * 1000.0 / 20.0) * 20)

def sample_servo_cues(cues, ms):
    """Python mirror of C++ SampleServoPlan (minimum-jerk interpolation)."""
    before = cues[0]
    after = before
    for cue in cues[1:]:
        after = cue
        if ms <= after[0]:
            break
        before = after
    if after[0] > before[0]:
        u = clamp((ms - min(ms, before[0])) / (after[0] - before[0]), 0.0, 1.0)
    else:
        u = 1.0
    u = u * u * u * (10.0 + u * (-15.0 + 6.0 * u))
    return (
        before[1] + (after[1] - before[1]) * u,
        before[2] + (after[2] - before[2]) * u,
    )

out=ROOT/'scenarios/dist/singing_review'; bundle=out/'bundle'
if not bundle.exists(): shutil.copytree(ROOT/'scenarios/dist/library50_voice_v5_runtime',bundle)
src=ROOT/'assets/voice/minion'; source=ROOT/'assets/voice/singing_scenarios'; source.mkdir(exist_ok=True)
styles=[('pop','11-05','Pop Singer',0),('acoustic','11-12','Acoustic Guitar',1),('acappella','11-15','A Cappella',4),('rap','11-16','Rap Battle',5),('cover','11-17','Ballad Cover',6),('edm','11-19','EDM Festival',2),('reggae','11-20','Reggae Sunshine',7),('jazz','11-21','Jazz Swing',8),('rock','11-22','Rock Star',9)]
lines=[]; recipes=[]; audit=[]
for i,(key,stamp,title,variant) in enumerate(styles):
    files=sorted(src.glob(f'*2026-12-21-{stamp}*mp3')); assert files,key
    f=files[0]; name='sing_'+key; asset=f'voice/{name}.ogg'; dest=bundle/'sounds'/asset
    if not dest.exists() or f.stat().st_mtime > dest.stat().st_mtime:
        subprocess.run(['ffmpeg','-v','error','-y','-i',str(f),'-fflags','+bitexact','-flags:a','+bitexact','-ac','1','-ar','24000','-c:a','libopus','-b:a','48k',str(dest)],check=True)
    pcm=array.array('h',subprocess.check_output(['ffmpeg','-v','error','-i',str(dest),'-f','s16le','-ac','1','-ar','24000','-']))
    ms=round(len(pcm)/24); start=400; end=math.ceil((start+ms+900)/20)*20
    rms=[math.sqrt(sum(x*x for x in pcm[j:j+480])/max(1,len(pcm[j:j+480])))/32768 for j in range(0,len(pcm),480)]
    prof = GENRE_PROFILES[key]
    spacing = prof['spacing']
    pan_max = prof['pan_max']
    tilt_down = prof['tilt_down']
    tilt_up = prof['tilt_up']
    max_vel = prof['max_vel']
    max_acc = prof['max_acc']
    vel_lim = 0.95 * max_vel
    acc_lim = 0.92 * max_acc

    # Vocal takes have variable phrasing; detect attacks and strong sustained
    # syllables from each actual recording, without inventing a constant BPM.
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
    climax_at=start+climax*20
    scale=max(.025,sorted(smooth)[int(.9*len(smooth))])
    accents=[(start+j*20, min(1.0,max(.20,smooth[j]/scale))) for j in selected]

    # Minimum-jerk tracking uses a short advance to compensate reference filtering.
    lead=90
    def compute_pan(genre, idx, strength_v, energy, in_climax, in_buildup):
        amp = 0.65 + 0.35 * strength_v
        if genre == 'pop':
            p = pan_max * math.sin(idx * math.pi / 3.0) * amp * energy
        elif genre == 'rock':
            if in_climax:
                p = 0.85 * pan_max + (4.0 if idx % 2 == 0 else -4.0)
            else:
                p = pan_max * math.sin(idx * math.pi / 2.0) * amp * energy
        elif genre == 'rap':
            sign = 1.0 if (idx // 2) % 2 == 0 else -1.0
            p = sign * pan_max * (0.70 + 0.30 * strength_v) * energy
        elif genre == 'cover':
            if in_climax:
                p = 6.0 * math.sin(idx * math.pi / 2.5)
            else:
                p = pan_max * math.sin(idx * math.pi / 5.0) * amp * energy
        elif genre == 'jazz':
            p = pan_max * math.sin(idx * math.pi / 3.5) * amp * energy
        elif genre == 'edm':
            if in_buildup:
                p = 0.25 * pan_max * math.sin(idx * math.pi / 2.0)
            elif in_climax:
                p = (1.0 if idx % 2 == 0 else -1.0) * pan_max * energy
            else:
                p = pan_max * math.sin(idx * math.pi / 3.0) * amp * energy
        elif genre == 'reggae':
            p = pan_max * math.sin(idx * math.pi / 2.5) * amp * energy
        elif genre == 'acappella':
            section = ((idx // 2) % 3) - 1  # -1, 0, +1 choir sweep
            p = section * 0.90 * pan_max * (0.85 + 0.15 * strength_v) * energy
        elif genre == 'acoustic':
            if idx % 3 == 2:
                p = -0.45 * pan_max * energy
            else:
                p = pan_max * math.sin(idx * math.pi / 4.0) * amp * energy
        else:
            p = pan_max * math.sin(idx * math.pi / 4.0) * amp * energy
        return clamp(p, -21.5, 21.5)

    # Each attack gets its own dip. Budget both sides of the dip against
    # the shorter adjacent interval so a fast syllable cannot flatten the next one.
    weights = {
        'rap': (1., .68, .90, .74),   # alternate punches and short replies
        'edm': (1., .82, .93, .82),   # four-on-the-floor
        'rock': (.85, 1., .83, 1.),   # backbeat
    }
    strong = key in weights
    def travel(dt_ms):
        dt = dt_ms / 1000
        return min(vel_lim * dt / 1.875, acc_lim * dt * dt / 5.774)

    knots = [(0,0.,0.,'prepare')]
    targets = []
    for n,(at,strength) in enumerate(accents):
        peak = at - lead
        prev = accents[n-1][0] if n else at-800
        following = accents[n+1][0] if n+1<len(accents) else at+800
        climax_hit = climax_at-400 <= at <= climax_at+2200
        buildup = key == 'edm' and climax_at-1300 <= at < climax_at-400
        emphasis = weights[key][n%4] if strong else 1.0
        if climax_hit:
            emphasis = min(1., emphasis*1.20)
        elif buildup:
            emphasis *= .78
        energy = 1.15 if climax_hit else .80
        pan = compute_pan(key,n,strength,energy,climax_hit,buildup)
        half = min(at-prev,following-at,800)/2
        fraction = {'rap':.72,'rock':.63,'edm':.60,'cover':.32,
                    'reggae':.36,'acoustic':.40}.get(key,.44)
        depth = min(tilt_down,travel(half)*fraction)*emphasis*(.76+.24*strength)
        targets.append((peak,pan,-depth,emphasis))

    for n,(peak,pan,dip,emphasis) in enumerate(targets):
        knots.append((peak,pan,dip,'voice.accent'))
        if n+1 < len(targets):
            next_peak,next_pan,next_dip,_ = targets[n+1]
        else:
            # Complete the last nod before starting the bow.
            next_peak,next_pan,next_dip = peak+720,0.,0.
        span = next_peak-peak
        ratio = .56 if key=='jazz' else .50
        rise = min(400,round(span*ratio))
        remaining = span-rise
        # Both adjoining arcs must be reachable by the minimum-jerk sampler.
        room = min(travel(rise)+dip,travel(remaining)+next_dip)
        lift = min(tilt_up,room,abs(dip)*(.55 if key=='rap' else 1.0))
        if key in ('cover','acappella','rock') and climax_at-400 <= peak+lead <= climax_at+2200:
            lift = min(tilt_up,room,11.5)
        if key=='edm' and climax_at-1300 <= peak+lead < climax_at:
            lift = min(tilt_up,room)
        mid_pan = pan+(next_pan-pan)*rise/span
        knots.append((peak+rise,mid_pan,lift,'recover'))
        if span>1100:
            knots.append((next_peak-400,next_pan*.75,0.,'phrase.drift'))

    # Forward per-segment slew/accel limiting before inserting Act 4 outro bow.
    # This softens only isolated ultra-tight syllables instead of globally
    # squashing the entire song's amplitude via axis_scale().
    shaped=[knots[0]]
    for t_val, p_val, q_val, ev in knots[1:]:
        prev_t, prev_p, prev_q, _ = shaped[-1]
        dt = (t_val - prev_t) / 1000.0
        max_dp = min(vel_lim * dt / 1.875, acc_lim * dt * dt / 5.774)
        max_dq = max_dp
        p_val = prev_p + clamp(p_val - prev_p, -max_dp, max_dp)
        q_val = prev_q + clamp(q_val - prev_q, -max_dq, max_dq)
        shaped.append((t_val, clamp(p_val, -21.5, 21.5), clamp(q_val, -11.5, 11.5), ev))
    knots = shaped

    # Act 4: Outro polite audience bow (-11.0 deg) -> smooth return to (0, 0).
    last_k = knots[-1]
    bow_dt = max(260, min_segment_dt_ms(last_k[1], -11.0 - last_k[2], vel_lim, acc_lim))
    bow_t = max(last_k[0] + bow_dt, start + ms + 100)
    bow_t = int(math.ceil(bow_t / 20.0) * 20)
    ret_dt = max(260, min_segment_dt_ms(0.0, 11.0, vel_lim, acc_lim))
    end = max(end, int(math.ceil((bow_t + ret_dt) / 20.0) * 20))
    knots.append((bow_t, 0.0, -11.0, 'outro.bow'))
    knots.append((end, 0.0, 0.0, 'seam'))

    # Bound every minimum-jerk segment against per-genre limits. Scale each axis
    # uniformly so kinematics stay guaranteed safe without clipped arrival times.
    def axis_scale(axis):
        factors=[1.0]
        for left,right in zip(knots,knots[1:]):
            dt=(right[0]-left[0])/1000.0
            delta=abs(right[axis]-left[axis])
            if delta>0 and dt>0:
                factors.extend((vel_lim*dt/(1.875*delta), acc_lim*dt*dt/(5.774*delta)))
        return min(factors)
    pan_scale,tilt_scale=axis_scale(1),axis_scale(2)
    cues=[(t, clamp(p*pan_scale, -21.5, 21.5), clamp(q*tilt_scale, -11.5, 11.5), event) for t,p,q,event in knots]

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
    t_climax = max(start+300,climax_at-120)
    t1 = start+round((t_climax-start)*.34)
    t2 = start+round((t_climax-start)*.70)
    t4 = min(start+ms-160,t_climax+1800)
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
    base_timeline=[]
    last_t=-1
    for t_val,e_val,m_val in raw_timeline:
        if t_val>start+ms:
            continue
        if t_val<=last_t:
            t_val=last_t+20
        if t_val<=start+ms:
            base_timeline.append((t_val,e_val,m_val))
            last_t=t_val

    # DBSv3 has eight slots. Preserve the full emotion arc and bow.
    eyes = []
    for t_v,e_v,m_v in base_timeline+[(bow_t,'happy','smile_arc')]:
        # Eye-lead anticipation: look 55 ms ahead of current servo target.
        t_look = min(end, t_v + 55)
        look_pan, look_tilt = sample_servo_cues(cues, t_look)
        gx = round(clamp(look_pan / 22.0, -0.75, 0.75), 3)
        gy = round(clamp(look_tilt / 16.0, -0.50, 0.60), 3)
        eyes.append(dict(
            t_ms=int(t_v),
            emotion=e_v,
            override_gaze=True,
            gaze_x=gx,
            gaze_y=gy,
            follow_prop_idx=-1,
            use_mouth_override=True,
            mouth_override=m_v,
        ))

    base.update(
        name=name,
        family=name,
        duration_ms=end,
        loop=False,
        priority=30,
        idle_weight=0,
        eye_keys=eyes,
        audio_keys=[],
        tags='singing,preview',
        description=title,
        rig_recipe='music.singing',
        beats=[],
        servo_plan=dict(
            version=1,
            policy='track',
            profile='music',
            vocal_lead_ms=lead,
            vocal_climax_ms=climax_at,
            max_vel_dps=max_vel,
            max_acc_dps2=max_acc,
            duration_ms=end,
            music=False,
            hold_loop=False,
            amplitude_scale=1,
            cues=[dict(at_ms=t,pan_deg=round(p,4),tilt_deg=round(q,4),event=event) for t,p,q,event in cues],
        ),
    )
    (source/f'{name}.deskbot.json').write_text(json.dumps(base,indent=2)+'\n')
    packet=encode_dbs(base,version=3); path=bundle/'scenarios/singing'/f'{name}.dbs';path.parent.mkdir(exist_ok=True);path.write_bytes(packet)
    payload=dest.read_bytes(); sha=hashlib.sha256(payload).hexdigest()
    lines += [
        f'const uint8_t sing_packet_{i}[]={{'+','.join(map(str,packet))+'};',
        f'const ServoCue sing_cues_{i}[]={{'+','.join(f'{{{t},{p:.4f}f,{q:.4f}f,"{event}"}}' for t,p,q,event in cues)+'};',
        f'const ServoPlan sing_servo_{i}={{sing_cues_{i},{len(cues)},{end},SceneServoMode::kTrack,{max_vel:.1f}f,{max_acc:.1f}f,false,false,{lead},{climax_at}}};',
        f'const VoiceCue sing_voice_cue_{i}={{ {start},{ms},"{asset}","song","{sha}",{zlib.crc32(payload)}U,{len(payload)},90 }};',
        f'const VoicePlan sing_voice_{i}={{&sing_voice_cue_{i},1}};',
    ]
    recipes.append(f'{{"{name}","{title}",RigAction::Music,{variant+10},0,ScenarioCategory::kMusic,ScenarioContextMode::kFull,"singing",sing_packet_{i},sizeof(sing_packet_{i}),&sing_servo_{i},&sing_voice_{i}}}')
    pans = [p for _, p, _, _ in cues]
    tilts = [q for _, _, q, _ in cues]
    audit.append(dict(
        name=name,
        title=title,
        source=f.name,
        alternates=[x.name for x in files[1:]],
        voice_ms=ms,
        scene_ms=end,
        accents=len(accents),
        climax_ms=climax_at,
        accent_ms=[t for t,_ in accents],
        servo_lead_ms=lead,
        max_vel_dps=max_vel,
        max_acc_dps2=max_acc,
        pan_min=round(min(pans),2),
        pan_max=round(max(pans),2),
        tilt_min=round(min(tilts),2),
        tilt_max=round(max(tilts),2),
        pan_scale=round(pan_scale,4),
        tilt_scale=round(tilt_scale,4),
        cue_count=len(cues),
        eye_key_count=len(eyes),
    ))
(ROOT/'components/deskbot_scenarios/src/deskbot_singing_generated.inc').write_text('\n'.join(lines)+'\nconst RigRecipe singing_recipes[]={'+',\n'.join(recipes)+'};\n')
(out/'manifest.json').write_text(json.dumps(audit,indent=2)+'\n')
print(json.dumps(audit,indent=2))
