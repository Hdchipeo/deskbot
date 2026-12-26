#!/usr/bin/env python3
"""Prepare reproducible, non-destructive voice masters + Opus staging for library50."""
from __future__ import annotations

import argparse
from array import array
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).parent))
from deskbot_assets.audio_pipeline import transcode_to_opus

OVERRIDES = {"explain_search__v1__01": 3300, "act_breakfast__05": 3000, "act_read_work__01": 4000,
             "eureka_idea__v1__01": 3260}
OFFSETS = {"eureka_idea__v1__01": -100}  # Lead the bulb by 100ms; keep quiet tail, scene/servo unchanged.


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=ROOT/'assets/voice/prepared_v1')
    parser.add_argument('--audit', type=Path, default=ROOT/'scenarios/dist/voice_review_v1/download-audit.json')
    args = parser.parse_args()
    source = json.loads((ROOT/'assets/voice/deskbabble_v1/voice-scripts.json').read_text())
    audit = json.loads(args.audit.read_text())
    out = args.out.resolve(); out.mkdir(parents=True, exist_ok=True)
    result = {'schema': 'deskbot.voice-pack.v1', 'selection_policy': 'Technical provisional: least edge trimming, then stable filename. Not a listening/ASR quality selection.',
              'source_files_modified': False, 'scenes': []}
    total = 0
    for scene in source['scenes']:
        prepared = {'canonical_id': scene['canonical_id'], 'title': scene['title'], 'duration_ms': scene['duration_ms'], 'clips': []}
        for clip in scene['clips']:
            budget = OVERRIDES.get(clip['clip_id'], clip['max_duration_ms'])
            candidates = []
            for take in audit['files']:
                if take.get('matched_clip_id') != clip['clip_id'] or take['decode_status'] != 'PASS': continue
                path = ROOT/'assets/voice/minion'/take['filename']
                assert hashlib.sha256(path.read_bytes()).hexdigest() == take['sha256'], path
                raw = subprocess.check_output(['ffmpeg','-v','error','-i',str(path),'-f','f32le','-ac','1','-ar','24000','pipe:1'])
                pcm = array('f'); pcm.frombytes(raw)
                # Conservative -50dBFS edge detector, plus 50ms head and 100ms tail.
                active = [i for i in range(0,len(pcm),240) if math.sqrt(sum(x*x for x in pcm[i:i+240])/len(pcm[i:i+240])) > 10**(-50/20)]
                assert active, path
                start, end = 0, len(pcm)
                if len(pcm) > budget*24:
                    start = max(0, active[0]-1200); end = min(len(pcm),active[-1]+240+2400)
                if end-start <= budget*24:
                    candidates.append((len(pcm)-(end-start),path.name,start,end,path,len(pcm)))
            if not candidates: raise ValueError(f'No conservative take fits {clip["clip_id"]} ({budget}ms); manual review required')
            _,name,start,end,path,samples = min(candidates)
            master = out/'masters'/f'{clip["clip_id"]}.wav'; master.parent.mkdir(exist_ok=True)
            duration = (end-start)/24000
            filters = f'atrim=start_sample={start}:end_sample={end},asetpts=PTS-STARTPTS,afade=t=in:d=0.003,afade=t=out:st={max(0,duration-.005):.6f}:d=0.005'
            subprocess.run(['ffmpeg','-v','error','-y','-i',str(path),'-ac','1','-ar','24000','-af',
                            'aresample=24000,'+filters,'-c:a','pcm_s16le',str(master)],check=True)
            target = out/clip['expected_sd_relative_path']
            gain_db=0.0
            for attempt in range(4):
                info = transcode_to_opus(master,target,'voice',force=True,deterministic=True,post_gain_db=gain_db)
                meter=subprocess.run(['ffmpeg','-hide_banner','-i',str(target),'-af',
                    'loudnorm=I=-16:TP=-1.5:LRA=11:print_format=json','-f','null','-'],capture_output=True,text=True,check=True)
                measured,_=json.JSONDecoder().raw_decode(meter.stderr[meter.stderr.rfind('{'):])
                if float(measured['input_tp'])<=-1.5:break
                gain_db += -1.8-float(measured['input_tp'])
            else:raise ValueError(f'Encoded true peak still exceeds ceiling: {clip["clip_id"]}')
            decoded = subprocess.check_output(['ffmpeg','-v','error','-xerror','-i',str(target),'-f','s16le','-ac','1','-ar','24000','pipe:1'])
            measured_ms = math.ceil(len(decoded)/2/24)
            assert measured_ms <= budget, (clip['clip_id'],measured_ms,budget)
            encoded = target.read_bytes()
            prepared['clips'].append({**clip,'max_duration_ms':budget,'duration_ms':measured_ms,
                'planned_start_ms':clip['planned_start_ms']+OFFSETS.get(clip['clip_id'],0),
                'cue_offset_ms':OFFSETS.get(clip['clip_id'],0),
                'status':'prepared_provisional','measured_duration_ms':measured_ms,
                'encoded_true_peak_dbtp':float(measured['input_tp']),'encoded_lufs':float(measured['input_i']),
                'post_normalization_gain_db':round(gain_db,4),
                'source_filename':name,'source_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),
                'trim_start_samples_24k':start,'trim_end_samples_24k':end,'source_samples_24k':samples,
                'edge_threshold_dbfs':-50,'master':str(master.relative_to(out)),
                'asset_sha256':hashlib.sha256(encoded).hexdigest(),'asset_crc32':zlib.crc32(encoded),
                'asset_bytes':len(encoded),'audio_info':{**info, 'path':target.relative_to(out).as_posix()},'quality_review':'provisional_not_directly_listened',
                'alternates':[t['filename'] for t in audit['files'] if t.get('matched_clip_id')==clip['clip_id'] and t['filename']!=name]})
            total += 1
            print(f'PASS {clip["clip_id"]}: {measured_ms}/{budget}ms, edge trim {(samples-(end-start))/24:.0f}ms',flush=True)
        result['scenes'].append(prepared)
    result['clip_count']=total; assert total==88
    # Exclude machine-local probe path from registry identity; all audible inputs are hashed.
    (out/'voice-pack.json').write_text(json.dumps(result,indent=2,ensure_ascii=False)+'\n')
    print(f'PASS prepared {total} clips; original MP3s unchanged')


if __name__ == '__main__': main()
