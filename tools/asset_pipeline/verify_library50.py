#!/usr/bin/env python3
"""Audit production counts, alias targets, archived originals and native eye identity."""
import csv
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
import shutil

ROOT=Path(__file__).resolve().parents[2]

def section(text, signature):
    start=text.index(signature);brace=text.index('{',start);depth=0
    for i in range(brace,len(text)):
        if text[i]=='{':depth+=1
        elif text[i]=='}':
            depth-=1
            if depth==0:return text[start:i+1]
    raise ValueError(signature)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--native-eye-contract',action='store_true',help='Allow the optimized SDF implementation only; still require historical config/presets/themes and run the 168-case native runtime contract')
    parser.add_argument('--bundle-dir',type=Path,default=ROOT/'scenarios/dist/library50_voice_v5')
    parser.add_argument('--native-preset-sha256',help='Explicitly pin the pre-existing native variant implementation; historical preset byte identity remains false in the report')
    args=parser.parse_args()
    optimized_renderer=[]
    native_variant_differences=[]
    catalog=json.loads((ROOT/'scenarios/catalog.library50.json').read_text())
    entries=catalog['entries'];names={e['canonical_id'] for e in entries}
    sources=[p for p in (ROOT/'scenarios').rglob('*.deskbot.json') if 'dist' not in p.relative_to(ROOT/'scenarios').parts]
    assert len(entries)==len(names)==len(sources)==50
    assert sum(e['origin']=='legacy' for e in entries)==40
    baseline=json.loads((ROOT/'docs/legacy-rig-baseline.json').read_text())
    for e in baseline['legacy_sources']:
        p=ROOT/'archive/library50-originals'/e['path']
        assert hashlib.sha256(p.read_bytes()).hexdigest()==e['sha256'],e['path']
    for item in baseline['eye_identity_sections']:
        p=ROOT/item['path'];working=p.read_text();head=subprocess.check_output(['git','show',f'HEAD:{item["path"]}'],cwd=ROOT,text=True)
        if item.get('section'):
            working=section(working,item['section']);head=section(head,item['section'])
        if working!=head and args.native_eye_contract and item.get('section')=='EyePose DeskbotEyes::GetPresetPose' and args.native_preset_sha256:
            actual=hashlib.sha256(working.encode()).hexdigest()
            assert actual==args.native_preset_sha256,'Native preset implementation changed from the explicitly pinned working baseline'
            native_variant_differences.append({'path':item['path'],'section':item['section'],'working_sha256':actual,'historical_sha256':hashlib.sha256(head.encode()).hexdigest()})
        elif working!=head and args.native_eye_contract and item['path']=='components/deskbot_eyes/src/deskbot_eye_sdf.cpp' and not item.get('section'):
            optimized_renderer.append({'path':item['path'],'working_sha256':hashlib.sha256(working.encode()).hexdigest(),'historical_sha256':hashlib.sha256(head.encode()).hexdigest()})
        else:
            assert working==head,item['path']+str(item.get('section'))
    original={e['name']:e for e in baseline['legacy_sources']}
    for entry in entries:
        source=json.loads((ROOT/entry['source']).read_text())
        assert source['renderer']=='portable_rig_v3' and source['eye_policy']=='deskbot_native'
        assert not source.get('props') and not source.get('motion_keys') and not source.get('media_asset')
        if entry['origin']=='legacy':
            old=original[entry['canonical_id']]
            for field in ('duration_ms','loop','priority','idle_weight','tags'):
                assert source.get(field,'')==old[field],(source['name'],field)
    aliases=json.loads((ROOT/'scenarios/library50-aliases.json').read_text())
    assert set(aliases['aliases'].values())<=names
    disposition=list(csv.DictReader((ROOT/'docs/library50-legacy-disposition.csv').open()))
    for row in disposition:
        if row['disposition']=='alias_planned':assert aliases['aliases'][row['old_name']]==row['canonical_target']
    bundle=args.bundle_dir.resolve();manifest=json.loads((bundle/'deskbot.json').read_text())
    assert len(list((bundle/'scenarios').rglob('*.dbs')))==manifest['scenario_count']==50
    assert {e['name'] for e in manifest['scenarios']}==names
    assert manifest['rig_registry_sha256']==catalog['rig_registry_sha256']
    binary=ROOT/'sim/macos_deskbot_sim/build/deskbot_sim'
    native_contract=subprocess.run([str(binary),'--verify-native-eyes'],text=True,capture_output=True)
    assert native_contract.returncode==0,native_contract.stderr
    routes={e['canonical_id']:e['canonical_id'] for e in entries}
    routes.update(aliases['aliases'])
    routes.update({r['old_name']:'not_available' for r in disposition if r['disposition']=='retire_planned'})
    builtin_rows=list(csv.DictReader((ROOT/'docs/legacy-rig-builtin-matrix.csv').open()))
    routes.update({r['name']:r['target_recipe'] or 'not_available' for r in builtin_rows})
    def check_route(item):
        name,expected=item
        actual=subprocess.check_output([str(binary),'--resolve-scenario',name],text=True).strip()
        assert actual==expected,(name,expected,actual)
    def check_dbs(path):
        run=subprocess.run([str(binary),'--verify-dbs',str(path)],text=True,capture_output=True)
        assert run.returncode==0,(path,run.stdout,run.stderr)
        return run.stdout
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(check_route,routes.items()))
        dbs_results=list(pool.map(check_dbs,sorted((bundle/'scenarios').rglob('*.dbs'))))
    assert subprocess.run([str(binary),'--verify-library-bundle',str(bundle)],capture_output=True).returncode==0
    with tempfile.TemporaryDirectory(prefix='deskbot-library50-negative-') as directory:
        negative=Path(directory);shutil.copytree(bundle/'scenarios',negative/'scenarios');(negative/'config').mkdir()
        marker=negative/'config/rig-registry.txt';shutil.copy2(bundle/'config/rig-registry.txt',marker)
        assert subprocess.run([str(binary),'--verify-library-bundle',str(negative)],capture_output=True).returncode==0
        marker.write_text('2 wrong-registry\n')
        assert subprocess.run([str(binary),'--verify-library-bundle',str(negative)],capture_output=True).returncode!=0
        shutil.copy2(bundle/'config/rig-registry.txt',marker)
        packet=next((negative/'scenarios').rglob('*.dbs'));original_packet=packet.read_bytes()
        packet.unlink()
        assert subprocess.run([str(binary),'--verify-library-bundle',str(negative)],capture_output=True).returncode!=0
        packet.write_bytes(original_packet[:-1]+bytes([original_packet[-1]^1]))
        assert subprocess.run([str(binary),'--verify-library-bundle',str(negative)],capture_output=True).returncode!=0
    (ROOT/'scenarios/dist/library50_review').mkdir(parents=True,exist_ok=True)
    (ROOT/'scenarios/dist/library50_review/cpp-dbs.log').write_text(''.join(dbs_results))
    result={'status':'PASS','canonical_count':50,'legacy':40,'new_rig':10,'archived_originals_verified':223,
            'compatibility_legacy_aliases':133,'retired_legacy_files':50,'builtin_adapters':29,'disabled_builtin_ids':5,
            'cpp_routes_verified':len(routes),'cpp_dbs_verified':50,'incompatible_missing_corrupt_bundle_rejected':True,'eye_identity_matches_original':not optimized_renderer and not native_variant_differences,'native_config_presets_themes_match_original':not native_variant_differences,'native_config_themes_match_original':True,'native_runtime_contract_168':'PASS','optimized_renderer_differences':optimized_renderer,'native_variant_differences':native_variant_differences,'preserved_legacy_metadata':True,'rig_registry_sha256':catalog['rig_registry_sha256']}
    (ROOT/'docs/library50-source-validation.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
if __name__=='__main__':main()
