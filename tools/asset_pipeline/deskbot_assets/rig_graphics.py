"""Compile pinned SVG paths into bounded flash polylines; never parse SVG in Tick."""
from __future__ import annotations
import hashlib
import math
from pathlib import Path
import xml.etree.ElementTree as ET
from svg.path import parse_path, Move
ROOT=Path(__file__).resolve().parents[3]
ASSETS=ROOT/'assets/graphics'

# Authored pose coordinates share a palm origin at (0,0), width 80 model units.
FILES=[(p.stem,p) for p in sorted((ASSETS/'rig-v3').glob('*.svg'))]
FILES += [(name,ASSETS/'neon/source'/f'{name}.svg') for name in ['cat','dog','rabbit','guitar','ghost','fish']]

def cpp_name(name):return 'k'+''.join(part.title() for part in name.split('-'))

def flatten(segment,epsilon):
    def split(a,b,pa,pb,depth):
        ts=[a+(b-a)*q for q in (.25,.5,.75)]
        error=max(abs(segment.point(t)-(pa+(pb-pa)*(t-a)/(b-a))) for t in ts)
        if error<=epsilon or depth>=11:return [pa,pb]
        mid=(a+b)/2;pm=segment.point(mid)
        return split(a,mid,pa,pm,depth+1)[:-1]+split(mid,b,pm,pb,depth+1)
    return split(0,1,segment.point(0),segment.point(1),0)

def contours(path,epsilon):
    result=[];points=[]
    for segment in parse_path(path):
        if isinstance(segment,Move):
            if len(points)>1:result.append(points)
            points=[];continue
        sampled=flatten(segment,epsilon)
        if points and abs(points[-1]-sampled[0])<1e-6:points.extend(sampled[1:])
        else:
            if len(points)>1:result.append(points)
            points=sampled
    if len(points)>1:result.append(points)
    return result

def compile_graphics():
    lines=['// Generated from pinned free/original SVGs by deskbot_assets.rig_graphics.',
           '// Lucide source attribution/license: assets/graphics/icon-sources.json and licenses/LUCIDE-LICENSE.txt.',
           '#pragma once','#include <cstddef>','#include <cstdint>','namespace deskbot {',
           'struct RigSvgPoint { int16_t x,y; };',
           'struct RigSvgPath { const RigSvgPoint* points; uint8_t count; uint32_t color; uint8_t width; };',
           'struct RigSvgSymbol { const RigSvgPath* paths; size_t count; };',
           'enum class RigSvgId : uint8_t { '+','.join(cpp_name(n) for n,_ in FILES)+', kCount };']
    digest=hashlib.sha256();symbols=[];max_contours=0
    for index,(name,file) in enumerate(FILES):
        raw=file.read_bytes();digest.update(name.encode()+b'\0'+raw);svg=ET.fromstring(raw)
        vx,vy,w,h=map(float,svg.attrib['viewBox'].split());ox,oy=(0,0) if name.startswith('hand-') else (vx+w/2,vy+h/2)
        records=[]
        for node in svg:
            tag=node.tag.split('}')[-1]
            if tag=='path':paths=contours(node.attrib['d'],w*.0025)
            elif tag in ('circle','ellipse'):
                x=float(node.get('cx',0));y=float(node.get('cy',0));rx=float(node.get('r',node.get('rx',0)));ry=float(node.get('r',node.get('ry',0)))
                paths=[[complex(x+rx*math.cos(i*math.pi/20),y+ry*math.sin(i*math.pi/20)) for i in range(41)]]
            elif tag=='line':paths=[[complex(float(node.get('x1',0)),float(node.get('y1',0))),complex(float(node.get('x2',0)),float(node.get('y2',0)))]]
            else:raise ValueError(f'Unsupported SVG element {tag}: {file}')
            stroke=node.get('stroke',svg.get('stroke','currentColor'))
            color=int(stroke[1:],16) if stroke.startswith('#') else 0
            width=max(1,round(float(node.get('stroke-width',svg.get('stroke-width',2)))))
            for points in paths:
                # Exactly the same 36-point capacity as the runtime stroke pool.
                for start in range(0,len(points)-1,35):
                    chunk=points[start:start+36];points_name=f'svg_{index}_{len(records)}'
                    converted=[(round((p.real-ox)/(w/2)*1024),round((p.imag-oy)/(w/2)*1024)) for p in chunk]
                    assert all(-32768<x<32768 and -32768<y<32768 for x,y in converted)
                    lines.append(f'inline constexpr RigSvgPoint {points_name}[]={{'+','.join('{'+str(x)+','+str(y)+'}' for x,y in converted)+'};')
                    records.append(f'{{{points_name},{len(chunk)},0x{color:06X},{width}}}')
        assert len(records)<96
        max_contours=max(max_contours,len(records));symbols.append(f'{{paths_{index},sizeof(paths_{index})/sizeof(*paths_{index})}}')
        lines.append(f'inline constexpr RigSvgPath paths_{index}[]={{'+','.join(records)+'};')
    sha=digest.hexdigest();lines.append('inline constexpr RigSvgSymbol kRigSvgSymbols[]={'+','.join(symbols)+'};')
    lines.append(f'inline constexpr const char* kRigGraphicsSha256="{sha}";')
    lines.append('} // namespace deskbot')
    (ROOT/'components/deskbot_scenarios/include/deskbot_rig_svg.h').write_text('\n'.join(lines)+'\n')
    return sha,len(FILES),max_contours
if __name__=='__main__':print(compile_graphics())
