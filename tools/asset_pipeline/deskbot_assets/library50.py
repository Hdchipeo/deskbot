"""Author, generate and package the approved 50-scene portable rig library.

The catalog and source JSON are the authoring inputs. Generated C++ embeds DBSv3
packets so SD, builtins and simulator share the same metadata and native eye cues.
"""
from __future__ import annotations
import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[3]
CATALOG = ROOT / 'scenarios/catalog.library50.json'
# Reusable actions, with parameters rather than one renderer per scene name.
ACTIONS = {
 'gesture.greet': ('Wave', 0, 'Nhìn bạn; giơ tay; vẫy hai nhịp; hạ tay'),
 'gesture.goodbye': ('Wave', 1, 'Dừng lại; vẫy chậm; ngoái nhìn; hạ tay'),
 'gesture.agree': ('Nod', 0, 'Chú ý; gật hai nhịp; mở lòng bàn tay; trở về'),
 'gesture.disagree': ('Shake', 0, 'Chú ý; lắc đầu nhẹ; đưa tay từ chối; trở về'),
 'quiet.listen': ('Attend', 0, 'Hướng về người nói; tay khum nghe; giữ yên; hạ tay'),
 'work.think': ('Think', 0, 'Đưa tay lên cằm; nhìn sang bên; cân nhắc; hạ tay'),
 'gesture.curiosity': ('Think', 1, 'Nghiêng đầu; giơ tay hỏi; nhìn người đối diện; chờ'),
 'work.search': ('Search', 0, 'Cầm kính lúp; quét trang; tìm dấu sao; chỉ kết quả'),
 'work.explain': ('Explain', 0, 'Mở sơ đồ; lần theo đường nối; chỉ nút sáng; thu sơ đồ'),
 'work.eureka': ('Idea', 0, 'Suy nghĩ; bật ý tưởng; chỉ lên tia sáng; vui mừng'),
 'gesture.comfort': ('Support', 0, 'Cúi nhẹ; đưa hai tay; ôm trái tim; thả nhẹ'),
 'gesture.encourage': ('Support', 1, 'Nhìn bạn; nắm tay; giơ tay cổ vũ; hạ tay'),
 'gesture.joke': ('Joke', 0, 'Chuẩn bị; nháy mắt; làm trò tay; bật cười'),
 'gesture.celebrate': ('Win', 0, 'Mong đợi; giơ hai tay; tung sao; cúi chào'),
 'gesture.apologize': ('Apology', 0, 'Khựng lại; chắp tay; cúi đầu; nhìn lại bạn'),
 'rest.wakeup': ('Wake', 0, 'Ngái ngủ; dụi mắt; vươn tay; tỉnh táo'),
 'food.water': ('Drink', 0, 'Đưa cốc lên; nhấp nước; hạ cốc; thư giãn'),
 'rest.stretch': ('Stretch', 0, 'Thu tay; vươn hai tay; nghiêng hai bên; hạ tay'),
 'work.focus': ('Focus', 0, 'Mở sách; lật trang; ghi chú; đánh dấu trang'),
 'utility.charge': ('Charge', 0, 'Cắm nguồn; nhìn mức pin; ánh sáng chạy; mỉm cười'),
 'weather.rain': ('Weather', 0, 'Nhìn mây; bung ô; theo dõi giọt mưa; thu ô'),
 'weather.sun': ('Weather', 1, 'Nhìn trời; che nắng; quạt mát; hạ tay'),
 'game.coin': ('Coin', 0, 'Đặt đồng xu; tung lên; hứng; cho xem kết quả demo'),
 'game.dice': ('Dice', 0, 'Cầm xúc xắc; lắc; tung nảy; chỉ kết quả demo'),
 'game.rps': ('Rps', 0, 'Nắm tay; đếm ba nhịp; mở thế tay demo; chào'),
 'game.peekaboo': ('Peek', 0, 'Giơ hai tay; che mắt; hé nhìn; ú òa'),
 'pet.play': ('Pet', 0, 'Gọi thú cưng; vuốt ve; chuyền bóng; chào thú cưng'),
 'emotion.love': ('Heart', 0, 'Đưa tay trước ngực; tạo tim; trao tim; hạ tay'),
 'emotion.cool': ('Cool', 0, 'Chỉnh kính; tạo dáng; chỉ về bạn; hạ tay'),
 'emotion.fear': ('Fear', 0, 'Phát hiện bóng; giật mình; che chắn; bình tĩnh'),
 'emotion.silly': ('Silly', 0, 'Chuẩn bị; chọc hai má; đổi tay; cười'),
 'music.lofi': ('Music', 0, 'Đeo tai nghe; gõ nhịp nhỏ; lắc nhẹ; thư giãn'),
 'music.acoustic': ('Music', 1, 'Ôm đàn; đặt tay; gảy dây theo nhịp; ngân vang'),
 'music.edm': ('Music', 2, 'Đặt tay lên bàn DJ; xoay đĩa; đổi fader; giơ tay'),
 'music.synthwave': ('Music', 3, 'Mở synth; bấm phím; đổi hợp âm; kết nhịp'),
 'holiday.tet': ('Gift', 0, 'Nâng bao lì xì; chúc Tết; trao bao; chắp tay'),
 'holiday.mid_autumn': ('Lantern', 0, 'Cầm đèn; nâng đèn; đung đưa; ngắm trăng'),
 'holiday.christmas': ('Gift', 1, 'Nâng hộp quà; kéo nơ; mở quà; đón sao'),
 'holiday.halloween': ('Pumpkin', 0, 'Bưng bí ngô; bật đèn; bóng ma ló ra; bật cười'),
 'pet.parade': ('Pet', 1, 'Nghe bước chân; nhìn thú cưng; vuốt ve; vẫy chào'),
}

def dump(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n')

def codec_module():
    from .manifest_builder import load_scenario_codec
    return load_scenario_codec()

def author():
    catalog = json.loads(CATALOG.read_text())
    if catalog.get('status')=='active':
        raise ValueError('Library50 is already authored; edit its sources and use --generate')
    # Archive originals byte-for-byte, including selected sources, before migration.
    disposition = list(csv.DictReader((ROOT/'docs/library50-legacy-disposition.csv').open()))
    for row in disposition:
        src = ROOT/row['source']
        dst = ROOT/'archive/library50-originals'/row['source']
        if src.exists() and not dst.exists():
            dst.parent.mkdir(parents=True, exist_ok=True); shutil.copy2(src,dst)
        if row['disposition'] != 'keep' and src.exists(): src.unlink()
    for entry in catalog['entries']:
        p = ROOT/entry['source']; sc = json.loads(p.read_text())
        sc.update(renderer='portable_rig_v2', rig_recipe=entry['rig_recipe'], eye_policy='deskbot_native',
                  description=entry['title'], media_asset='', bg_media_asset='', props=[], emitters=[],
                  motion_keys=[], show_weather_badge=False, badge_text='')
        if entry['origin']=='legacy':
            action,variant,story = ACTIONS[entry['rig_recipe']]
            entry.update(action=action, variant=variant)
            sc['beats']=[{'t_ms':int(sc['duration_ms']*i/4), 'action':line} for i,line in enumerate(story.split('; '))]
            if action in ('Coin','Dice','Rps'): sc['game_mode']='demo';sc['demo_result']= {'Coin':1,'Dice':4,'Rps':2}[action]
        else:
            entry.update(action='Actor', variant=[e['canonical_id'] for e in catalog['entries'] if e['origin']=='new_rig'].index(entry['canonical_id']))
        if entry['context_mode']=='listen_quiet': sc['eye_keys']=[];sc['audio_keys']=[]
        # Native eye keyframes remain; props own gaze, so no obsolete follow indices.
        for key in sc.get('eye_keys',[]): key.update(follow_prop_idx=-1, override_gaze=False)
        entry['status']='migrated';dump(p,sc)
    catalog.update(status='active', rig_registry_version=3, eye_gate='native presets, theme and config preserved')
    dump(CATALOG,catalog)

def generate():
    from .rig_graphics import compile_graphics
    graphics_hash,graphics_count,_=compile_graphics()
    codec=codec_module();catalog=json.loads(CATALOG.read_text());entries=catalog['entries']
    catalog.update(rig_registry_version=5,graphics_revision='contextual_hands_v3',graphics_sha256=graphics_hash,graphics_symbol_count=graphics_count)
    assert len(entries)==50 and len({e['canonical_id'] for e in entries})==50
    actions=sorted(set(e['action'] for e in entries));packets=[];servo_plans=[]
    from .servo_authoring import validate as validate_servo
    for entry in entries:
        sc=json.loads((ROOT/entry['source']).read_text());packet=codec.encode_dbs(sc,version=3)
        assert len(packet)<=2048;packets.append(packet)
        assert not sc.get('motion_keys'), 'servo_plan and legacy motion_keys are mutually exclusive'
        validate_servo(sc['servo_plan'],sc['duration_ms']);servo_plans.append(sc['servo_plan'])
    voice_pack=json.loads((ROOT/'assets/voice/prepared_v1/voice-pack.json').read_text())
    voice_scenes={v['canonical_id']:v['clips'] for v in voice_pack['scenes']}
    voice_plans=[[{k:c[k] for k in ('planned_start_ms','duration_ms','dbs_asset','cue_event','asset_sha256','asset_crc32','asset_bytes')} for c in voice_scenes[e['canonical_id']]] for e in entries]
    assert sum(map(len,voice_plans))==88
    digest=hashlib.sha256(json.dumps([(e['canonical_id'],e['action'],e['variant']) for e in entries],separators=(',',':')).encode()+b''.join(packets)+graphics_hash.encode()+json.dumps(servo_plans,sort_keys=True,separators=(',',':')).encode()+json.dumps(voice_plans,sort_keys=True,separators=(',',':')).encode()+b'rig-voice-v5').hexdigest()
    catalog['rig_registry_sha256']=digest;dump(CATALOG,catalog)
    header='''// Generated by python -m deskbot_assets.library50 --generate. Do not hand edit.
#pragma once
#include "deskbot_scenario_types.h"
#include "deskbot_servo_plan.h"
#include "deskbot_voice_plan.h"
namespace deskbot {
enum class RigAction : uint8_t { '''+', '.join(actions)+''' };
struct RigRecipe { const char* name; const char* title; RigAction action; uint8_t variant; uint8_t idle_weight; ScenarioCategory category; ScenarioContextMode context; const char* tags; const uint8_t* packet; size_t bytes; const ServoPlan* servo; const VoicePlan* voice; };
inline constexpr unsigned kRigRegistryVersion = 5;
inline constexpr const char* kRigRegistrySha256 = "'''+digest+'''";
inline constexpr size_t kLibrarySceneCount = 50;
inline constexpr size_t kPreviewSceneCount = kLibrarySceneCount + 9;
const RigRecipe* FindRigRecipe(const char* name);
const RigRecipe& RigRecipeAt(size_t index);
const char* ResolveLibraryName(const char* name);
bool IsRetiredLibraryName(const char* name);
bool LoadLibraryScenario(const char* name, ScenarioDef& out);
const char* LibraryBuiltinName(ScenarioId id);
} // namespace deskbot
'''
    out=ROOT/'components/deskbot_scenarios';(out/'include/deskbot_rig_registry.h').write_text(header)
    lines=['// Generated from catalog.library50.json and source DBSv3.',' #include "deskbot_rig_registry.h"','#include "deskbot_scenario_codec.h"','#include <cstring>','namespace deskbot { namespace {']
    for i,pkt in enumerate(packets):lines.append(f'const uint8_t packet_{i}[]={{'+','.join(map(str,pkt))+'};')
    for i,plan in enumerate(servo_plans):
        if plan['cues']:
            lines.append(f'const ServoCue servo_cues_{i}[]={{')
            for k in plan['cues']:
                lines.append('{'+str(k['at_ms'])+f",{float(k['pan_deg']):.6f}f,{float(k['tilt_deg']):.6f}f,"+json.dumps(k['event'])+'},')
            lines.append('};')
        mode={'track':'kTrack','hold':'kHold','quiet':'kQuiet'}[plan['policy']]
        cues=f'servo_cues_{i}' if plan['cues'] else 'nullptr'
        lines.append(f'const ServoPlan servo_plan_{i}={{'+f"{cues},{len(plan['cues'])},{plan['duration_ms']},SceneServoMode::{mode},{float(plan['max_vel_dps']):.3f}f,{float(plan['max_acc_dps2']):.3f}f,"+str(plan['music']).lower()+','+str(plan['hold_loop']).lower()+'};')
    for i,cues in enumerate(voice_plans):
        if cues:
            lines.append(f'const VoiceCue voice_cues_{i}[]={{')
            for c in cues:
                lines.append('{'+f"{c['planned_start_ms']},{c['duration_ms']},"+json.dumps(c['dbs_asset'])+','+json.dumps(c['cue_event'])+','+json.dumps(c['asset_sha256'])+f",{c['asset_crc32']}U,{c['asset_bytes']},90"+'},')
            lines.append('};')
        lines.append(f'const VoicePlan voice_plan_{i}={{'+(f'voice_cues_{i}' if cues else 'nullptr')+f',{len(cues)}'+'};')
    lines.append('const RigRecipe recipes[]={')
    for i,e in enumerate(entries):
        sc=json.loads((ROOT/e['source']).read_text())
        lines.append('{'+json.dumps(e['canonical_id'])+','+json.dumps(e['title'],ensure_ascii=False)+f',RigAction::{e["action"]},{e["variant"]},{sc.get("idle_weight",0)},static_cast<ScenarioCategory>({codec.CATEGORIES.index(sc["category"])}),static_cast<ScenarioContextMode>({codec.CONTEXT_MODES.index(sc.get("context_mode","full"))}),'+json.dumps(sc.get('tags',''))+f',packet_{i},sizeof(packet_{i}),&servo_plan_{i},&voice_plan_{i}'+'},')
    lines.append('};\nstruct Alias { const char* from; const char* to; };\nconst Alias aliases[]={')
    alias={e['family']:e['canonical_id'] for e in entries if e['origin']=='legacy'}
    rows=list(csv.DictReader((ROOT/'docs/library50-legacy-disposition.csv').open()))
    for row in rows:
        if row['disposition']=='alias_planned':alias[row['old_name']]=row['canonical_target'];alias[row['family']]=row['canonical_target']
    builtins=list(csv.DictReader((ROOT/'docs/legacy-rig-builtin-matrix.csv').open()))
    for row in builtins:
        if row['target_recipe']:alias[row['name']]=row['target_recipe']
    for name,target in sorted(alias.items()):lines.append('{'+json.dumps(name)+','+json.dumps(target)+'},')
    lines.append('};\nconst char* retired[]={'+','.join(json.dumps(r['old_name']) for r in rows if r['disposition']=='retire_planned')+'};')
    lines.append('const char* builtin_names[]={nullptr,'+','.join(json.dumps(r['target_recipe']) if r['target_recipe'] else 'nullptr' for r in builtins)+'};\n#include "deskbot_singing_generated.inc"\nstatic_assert(sizeof(singing_recipes) / sizeof(*singing_recipes) == kPreviewSceneCount - kLibrarySceneCount);\n} // namespace')
    lines.append('''const RigRecipe& RigRecipeAt(size_t i) {
    if(i>=kLibrarySceneCount && i<kPreviewSceneCount) return singing_recipes[i-kLibrarySceneCount];
    return recipes[i < kLibrarySceneCount ? i : 0];
}
const char* ResolveLibraryName(const char* name) {
    if (!name) return nullptr;
    for (const auto& r: recipes) if (!std::strcmp(name,r.name)) return r.name;
    for (const auto& r: singing_recipes) if (!std::strcmp(name,r.name)) return r.name;
    for (const auto& a: aliases) if (!std::strcmp(name,a.from)) return a.to;
    return nullptr;
}
bool IsRetiredLibraryName(const char* name) {
    if (!name) return false;
    for (const auto* r:retired) if (!std::strcmp(name,r)) return true;
    // Retired families are rejected too, without guessing a substitute.
    char family[32]; ExtractScenarioFamily(name,family,sizeof(family));
    for (const auto* r:retired) { char f[32]; ExtractScenarioFamily(r,f,sizeof(f)); if (!std::strcmp(f,family)) return true; }
    return false;
}
const RigRecipe* FindRigRecipe(const char* name) {
    const auto* canonical=ResolveLibraryName(name); if (!canonical) return nullptr;
    for (const auto& r:recipes) if (!std::strcmp(r.name,canonical)) return &r;
    for (const auto& r: singing_recipes) if (!std::strcmp(r.name,canonical)) return &r;
    return nullptr;
}
bool LoadLibraryScenario(const char* name, ScenarioDef& out) {
    const auto* r=FindRigRecipe(name); return r && DecodeBinaryScenario(r->packet,r->bytes,out);
}
const char* LibraryBuiltinName(ScenarioId id) {
    const auto i=static_cast<size_t>(id); return i<sizeof(builtin_names)/sizeof(*builtin_names)?builtin_names[i]:nullptr;
}
} // namespace deskbot
''')
    (out/'src/deskbot_rig_registry.cpp').write_text('\n'.join(lines)+'\n')
    dump(ROOT/'scenarios/library50-aliases.json',{'version':5,'aliases':alias,'retired':[r['old_name'] for r in rows if r['disposition']=='retire_planned']})
    return catalog

def build(base:Path,out:Path):
    from .manifest_builder import ensure_sd_tree,compile_scenarios_tree,build_gif_index,build_music_index,verify_sd_bundle
    catalog=generate();base=base.resolve();out=out.resolve()
    if out.exists(): raise ValueError('Output already exists; use a fresh directory')
    if out==base or out.is_relative_to(base) or base.is_relative_to(out): raise ValueError('Separate source and output required')
    ensure_sd_tree(out)
    # Start a clean scenario tree. Carry shared sound/media libraries and credits only.
    if (base/'deskbot.json').is_file():
        for folder in ('sounds','music','media','config','credits'):
            if (base/folder).exists():shutil.copytree(base/folder,out/folder,dirs_exist_ok=True)
    else:
        # Reproducible clean checkout: synthesize shared media/audio locally.
        from .sound_designer import generate_audio_library
        from .media_designer import generate_media_library
        from .manifest_builder import write_eye_themes_config
        generate_audio_library(out);generate_media_library(out);write_eye_themes_config(out)
    (out/'credits').mkdir(exist_ok=True)
    for credits in (ROOT/'assets/graphics').glob('*sources.json'):
        shutil.copy2(credits,out/'credits'/credits.name)
    shutil.copytree(ROOT/'assets/graphics/rig-v3',out/'credits/svg-source/rig-v3',dirs_exist_ok=True)
    for name in ('cat','dog','rabbit','guitar','ghost','fish'):
        dest=out/'credits/svg-source/lucide';dest.mkdir(parents=True,exist_ok=True)
        shutil.copy2(ROOT/'assets/graphics/neon/source'/f'{name}.svg',dest/f'{name}.svg')
    for license_path in (ROOT/'assets/graphics/licenses').glob('*'):
        if license_path.is_file():shutil.copy2(license_path,out/'credits'/license_path.name)
    dump(out/'config/servo-plans.json', {'version':1,'registry_sha256':catalog['rig_registry_sha256'],'scenes':{e['canonical_id']:json.loads((ROOT/e['source']).read_text())['servo_plan'] for e in catalog['entries']}})
    voice_pack=json.loads((ROOT/'assets/voice/prepared_v1/voice-pack.json').read_text())
    shutil.copytree(ROOT/'assets/voice/prepared_v1/sounds/voice',out/'sounds/voice',dirs_exist_ok=True)
    dump(out/'config/voice-pack.json',voice_pack)
    meta=compile_scenarios_tree(ROOT/'scenarios',out)
    assert len(meta)==50 and len(list((out/'scenarios').rglob('*.dbs')))==50
    build_gif_index(out);build_music_index(out)
    manifest=codec_module().write_bundle_manifest(out,meta)
    # write_bundle_manifest also carries the exact same registry metadata on Studio export.
    assert manifest['scenario_count']==50
    ok,errors=verify_sd_bundle(out)
    if not ok:raise ValueError(errors)
    return {'bundle':str(out),'scenario_count':50,'registry':catalog['rig_registry_sha256'],'verified':True}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--author',action='store_true');p.add_argument('--generate',action='store_true');p.add_argument('--base',type=Path,default=ROOT/'scenarios/dist/emo_acting');p.add_argument('--out-dir',type=Path,default=ROOT/'scenarios/dist/library50')
    a=p.parse_args()
    if a.author:author()
    if a.generate:print(generate()['rig_registry_sha256'])
    else:print(json.dumps(build(a.base,a.out_dir),indent=2))
if __name__=='__main__':main()
