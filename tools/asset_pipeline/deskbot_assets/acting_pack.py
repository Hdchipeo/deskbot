"""Bundle selectors for the portable EMO-reference acting rig (no video assets copied)."""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import shutil
ROOT=Path(__file__).resolve().parents[3]
ASSETS=ROOT/'assets/graphics'

SCENES=[
 ('act_breakfast','Ăn sáng và nhấp trà','food',[(0,'curious'),(5000,'steam_sip'),(18000,'yummy_munch'),(24000,'yummy_munch'),(32000,'steam_sip'),(43000,'sigh_relief')]),
 ('act_bartender','Bartender pha đồ uống','food',[(0,'curious'),(4000,'bubble_blip'),(13000,'bubble_blip'),(22000,'steam_sip'),(32000,'bubble_blip'),(43000,'ta_da')]),
 ('act_fishing','Quăng cần và kéo cá','idle_play',[(0,'curious'),(4500,'bubble_blip'),(12000,'data_scan'),(22000,'gasp_wow'),(26000,'ta_da'),(38000,'bubble_blip'),(44000,'sigh_relief')]),
 ('act_camping','Nhóm lửa và nướng đồ ăn','relax',[(0,'wake_ack'),(7000,'power_up'),(11000,'zen_chime'),(28000,'yummy_munch'),(35000,'yummy_munch'),(44000,'sleep_sigh')]),
 ('act_gaming','Mải chơi game rồi bị phát hiện','idle_play',[(0,'arcade_beep'),(7000,'arcade_beep'),(14000,'arcade_beep'),(28000,'gasp_wow'),(36000,'ta_da'),(43000,'sigh_relief')]),
 ('act_read_work','Đọc sách rồi gõ bàn phím','work_search',[(0,'notify_chime'),(14000,'curious'),(23000,'data_scan'),(34000,'data_scan'),(40000,'sigh_relief')]),
 ('act_painting','Vẽ tranh trên giá vẽ','idle_play',[(0,'curious'),(12000,'data_scan'),(34000,'idea_ding'),(40000,'ta_da')]),
 ('act_sleep_poke','Ngủ và phản ứng khi bị đánh thức','relax',[(0,'sleep_sigh'),(10000,'wake_ack'),(14000,'emo_angry'),(28000,'yawn_stretch'),(39000,'sleep_sigh')]),
 ('act_birthday','Nâng bánh và thổi nến','holiday',[(0,'birthday_tune'),(6000,'idea_ding'),(22000,'sigh_relief'),(25000,'firework_pop'),(34000,'birthday_tune'),(44000,'ta_da')]),
 ('act_magic','Đũa phép và bóng bay','idle_play',[(0,'curious'),(14000,'power_up'),(30000,'firework_pop'),(33000,'gasp_wow'),(37000,'ta_da')]),
]

def write_sources() -> Path:
    out=ROOT/'scenarios/acting';out.mkdir(exist_ok=True)
    catalog=ROOT/'scenarios/catalog.library50.json'
    if catalog.exists() and json.loads(catalog.read_text()).get('status')=='active':
        return out # Production is authored in library50; never regenerate prototype selectors.

    for name,title,category,cues in SCENES:
        sc=dict(schema_version=3,name=name,family='emo_acting',category=category,context_mode='full',
                duration_ms=48000,loop=False,priority=30,idle_weight=0,tags='acting,emo_reference',
                description=title,renderer='portable_acting_v1',show_weather_badge=False,badge_text='',
                media_asset='',bg_media_asset='',eye_keys=[],motion_keys=[],props=[],emitters=[],
                audio_keys=[dict(t_ms=t,cue=cue,volume_pct=40,pitch_semitones=0) for t,cue in cues])
        (out/f'{name}.deskbot.json').write_text(json.dumps(sc,ensure_ascii=False,indent=2)+'\n')
    return out


def build(base: Path,out: Path) -> dict:
    from .manifest_builder import compile_scenarios_tree, load_scenario_codec, build_gif_index, build_music_index, verify_sd_bundle
    base,out=base.resolve(),out.resolve()
    if out.exists() or out==base or out.is_relative_to(base) or base.is_relative_to(out):
        raise ValueError('Choose a separate, new output directory')
    if not (base/'deskbot.json').is_file():raise ValueError('Base SD bundle is missing')
    shutil.copytree(base,out)
    compile_scenarios_tree(write_sources(),out)
    codec=load_scenario_codec();metadata=[]
    for p in sorted((out/'scenarios').rglob('*.dbs')):
        sc=codec.decode_dbs(p.read_bytes())
        metadata.append({**sc,'family':sc.get('family',sc['name'].split('__v')[0]),'context_mode':sc.get('context_mode','full'),
                         'tags':sc.get('tags',''),'path':p.relative_to(out).as_posix(),'bytes':p.stat().st_size,
                         'audio_assets':[k['asset'] for k in sc.get('audio_keys',[]) if k.get('asset')]})
    shutil.copy2(ASSETS/'emo-reference-sources.json',out/'credits/emo-reference-sources.json')
    build_gif_index(out);build_music_index(out);manifest=codec.write_bundle_manifest(out,metadata)
    ok,errors=verify_sd_bundle(out)
    if not ok:raise ValueError(errors)
    review=out.parent/(out.name+'_review');review.mkdir(exist_ok=True)
    result=dict(bundle=str(out),scenario_count=manifest['scenario_count'],performances=[s[0] for s in SCENES],
                authored_duration_ms=48000,renderer='shared LVGL vector rig',references=11,verified=ok,hardware_tested=False)
    (review/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
    return result


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base',type=Path,default=ROOT/'scenarios/dist/neon_stories_v2')
    p.add_argument('--out-dir',type=Path,default=ROOT/'scenarios/dist/emo_acting')
    a=p.parse_args();print(json.dumps(build(a.base,a.out_dir),indent=2))

if __name__=='__main__':main()
