#!/usr/bin/env node
// Copy generated CBIN fonts to the inserted SD through the existing authenticated API.
// Does not change the active font, NVS, firmware, or unrelated SD files.
import fs from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {createHash} from 'node:crypto';
import {DeviceClient,safePath} from './deploy_sd_bundle.mjs';

const ROOT=fileURLToPath(new URL('../../../',import.meta.url));
const hash=bytes=>createHash('sha256').update(bytes).digest('hex');
const args=process.argv.slice(2),get=(key,fallback)=>{const i=args.indexOf(key);return i<0?fallback:args[i+1];};
const source=path.resolve(get('--source',path.join(ROOT,'assets/sd_fonts')));
const device=get('--device','') || '';
const journalPath=path.resolve(get('--journal',path.join(ROOT,'scenarios/dist/deployment_fonts',device,'progress.json')));
const apply=args.includes('--apply');

async function main(){
 const files=[];
 for(const item of await fs.readdir(source,{withFileTypes:true})){
  if(item.isSymbolicLink())throw Error('Font symlinks are not allowed');
  if(!item.isFile()||!item.name.endsWith('.bin'))continue;
  const remote=safePath('fonts/'+item.name),bytes=await fs.readFile(path.join(source,item.name));
  if(bytes.length<64||bytes.length>8*1024*1024)throw Error('Invalid font size: '+item.name);
  files.push({name:item.name,path:remote,size:bytes.length,sha256:hash(bytes)});
 }
 files.sort((a,b)=>a.path.localeCompare(b.path));if(!files.length)throw Error('No .bin fonts found');
 console.log(JSON.stringify({mode:apply?'apply':'plan',device,destination:'/sdcard/fonts/',files:files.length,bytes:files.reduce((n,f)=>n+f.size,0)}));
 if(!apply)return;
  if(!/^[a-z0-9][a-z0-9-]{2,22}$/.test(device) || args.filter(x=>x==='--device').length!==1) throw Error('Specify one --device ID');
 const env={};for(const line of(await fs.readFile(path.join(ROOT,'cloud/deskbot-cloud/.env.local'),'utf8')).split(/\r?\n/)){const at=line.indexOf('=');if(at>0&&!line.trim().startsWith('#'))env[line.slice(0,at).trim()]=line.slice(at+1).trim().replace(/^(['"])(.*)\1$/,'$2');}
 const origin=new URL(env.DEVICE_WS_URL);origin.protocol='https:';origin.pathname='/';origin.search='';
 const client=new DeviceClient(origin,device,{onRetry:console.warn});
 let state;try{state=JSON.parse(await fs.readFile(journalPath,'utf8'));}catch(error){if(error.code!=='ENOENT')throw error;}
 state ||= {schema:1,device,source,files,verified:{},backups:{},phase:'copying'};
 if(state.device!==device||JSON.stringify(state.files)!==JSON.stringify(files))throw Error('Journal belongs to another font selection');
 const save=async()=>{await fs.mkdir(path.dirname(journalPath),{recursive:true});await fs.writeFile(journalPath+'.tmp',JSON.stringify(state,null,2)+'\n',{mode:0o600});await fs.rename(journalPath+'.tmp',journalPath);};
 const exact=async file=>{const bytes=await client.download(file.path);if(bytes.length!==file.size||hash(bytes)!==file.sha256)throw Error('SD font readback mismatch: '+file.path);};
 try{
  const status=await client.connect(env.DASHBOARD_ADMIN_KEY);if(!status.sd_mounted)throw Error('Robot SD is not mounted');console.log('Robot connected; SD mounted');
  const config=await client.rpc('subtitle_config',{action:'get'});
  console.log('Read subtitle configuration');
  if(!state.subtitle_before)state.subtitle_before=config;
  if(!state.original_files){state.original_files=(await client.list('fonts')).filter(f=>!f.dir).map(f=>'fonts/'+f.name);await save();}
  for(const [index,file]of files.entries()){
   const local=await fs.readFile(path.join(source,file.name));if(hash(local)!==file.sha256)throw Error('Local font changed during copy');
   if(state.verified[file.path]===file.sha256){try{await exact(file);console.log(`VERIFIED ${index+1}/${files.length} ${file.path}`);continue;}catch(error){if(!/readback mismatch|Source file not found on SD/.test(error.message))throw error;delete state.verified[file.path];await save();}}
   if(state.original_files.includes(file.path)&&!state.backups[file.path]){
    const bytes=await client.download(file.path),backup=path.join(path.dirname(journalPath),'backup',file.path);
    await fs.mkdir(path.dirname(backup),{recursive:true});await fs.writeFile(backup,bytes,{mode:0o600});state.backups[file.path]=hash(bytes);await save();
   }
   await client.upload(file.path,local);await exact(file);state.verified[file.path]=file.sha256;await save();
   console.log(`VERIFIED ${index+1}/${files.length} ${file.path}`);
  }
  state.subtitle_after=await client.rpc('subtitle_config',{action:'get'});
  const available=new Set((state.subtitle_after.sd_fonts||[]).map(f=>f.name));
  if(files.some(f=>!available.has(f.name)))throw Error('Firmware font list is missing an uploaded font');
  const selection=c=>Object.fromEntries(Object.entries(c).filter(([k])=>!['sd_fonts','sd_font_active'].includes(k)));
  state.subtitle_configuration_unchanged=JSON.stringify(selection(state.subtitle_before))===JSON.stringify(selection(state.subtitle_after));
  if(!state.subtitle_configuration_unchanged)throw Error('Subtitle configuration changed during transfer; no automatic configuration writes attempted');
  state.phase='verified';state.completed_at=new Date().toISOString();await save();
  console.log(JSON.stringify({phase:state.phase,files:files.length,bytes:files.reduce((n,f)=>n+f.size,0),subtitle_configuration_unchanged:true,journal:journalPath}));
 }finally{client.close();}
}
main().catch(error=>{console.error(error.message);process.exitCode=1;});
