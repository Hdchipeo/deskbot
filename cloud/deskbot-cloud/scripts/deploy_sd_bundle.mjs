#!/usr/bin/env node
// Host -> authenticated Deskbot Cloud -> existing firmware sd_pull -> inserted microSD.
// No removable-disk access, no Worker deploy, no credentials in journals or logs.
import fs from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {createHash,randomUUID} from 'node:crypto';
import {execFileSync} from 'node:child_process';
import WebSocket from 'ws';

const ROOT=fileURLToPath(new URL('../../../',import.meta.url));
const digest=bytes=>createHash('sha256').update(bytes).digest('hex');
export function safePath(value) {
  if(typeof value!=='string'||!value||Buffer.byteLength(value)>96||value.startsWith('/')||value.includes('..')||/[\\\x00-\x1f"']/.test(value))throw Error('Unsafe SD path');
  return value;
}
export function validatePullAck(ack,meta) {
  if(ack.type!=='sd_pull_ack'||ack.file_id!==meta.file_id||ack.dst_path!==meta.dst_path||ack.ok!==true)throw Error('SD ACK missing, mismatched, or failed');
}
export async function runtimePlan(bundle,full=false) {
  bundle=path.resolve(bundle);const manifest=JSON.parse(await fs.readFile(path.join(bundle,'deskbot.json'),'utf8'));
  const marker=(await fs.readFile(path.join(bundle,'config/rig-registry.txt'),'utf8')).trim();
  const [version,hash]=marker.split(' ');if(!/^\d+$/.test(version)||! /^[a-f0-9]{64}$/.test(hash))throw Error('Invalid registry marker');
  if(manifest.rig_registry_sha256!==hash)throw Error('Manifest/marker mismatch');
  const selected=new Set(['deskbot.json','config/rig-registry.txt','config/servo-plans.json','config/voice-pack.json']);
  const walk=async dir=>{for(const item of await fs.readdir(path.join(bundle,dir),{withFileTypes:true})){const rel=path.posix.join(dir,item.name);if(item.isSymbolicLink())throw Error('Symlinks not allowed in bundle');if(item.isDirectory())await walk(rel);else if(item.isFile())selected.add(rel);}};
  if(full)await walk('');else {
    await walk('scenarios');const voice=JSON.parse(await fs.readFile(path.join(bundle,'config/voice-pack.json'),'utf8'));
    for(const scene of voice.scenes)for(const clip of scene.clips)selected.add(clip.expected_sd_relative_path);
    // Decode the actual DBS with the existing codec rather than relying on the
    // compact deskbot.json index (which does not list audio dependencies).
    const decoder=`import importlib.util,json,sys\ns=importlib.util.spec_from_file_location('codec',sys.argv[1]);m=importlib.util.module_from_spec(s);s.loader.exec_module(m)\nassets=set()\nfor f in json.load(sys.stdin):\n d=m.decode_dbs(open(f,'rb').read());assets.update(k['asset'] for k in d.get('audio_keys',[]) if k.get('asset'))\nprint(json.dumps(sorted(assets)))`;
    const dbs=manifest.scenarios.map(s=>path.join(bundle,s.path));
    const assets=JSON.parse(execFileSync('python3',['-c',decoder,path.join(ROOT,'tools/scenario_studio/codec.py')],{input:JSON.stringify(dbs),encoding:'utf8'}));
    for(const asset of assets)selected.add('sounds/'+asset);
  }
  const files=[];
  for(const rel of [...selected].sort()) {
    safePath(rel);const resolved=await fs.realpath(path.join(bundle,rel));
    if(!resolved.startsWith(bundle+path.sep))throw Error('Bundle path escape');
    const bytes=await fs.readFile(resolved);if(!bytes.length||bytes.length>8*1024*1024)throw Error('Empty or oversized runtime file: '+rel);
    files.push({path:rel,size:bytes.length,sha256:digest(bytes)});
  }
  if(files.filter(f=>f.path.endsWith('.dbs')).length!==50)throw Error('Expected exactly 50 scenarios');
  return {registry_version:Number(version),registry_sha256:hash,marker,files,total_bytes:files.reduce((n,f)=>n+f.size,0),full};
}

export class DeviceClient {
  constructor(origin,device,{timeoutMs=120000,onRetry=()=>{}}={}) {
    this.origin=new URL(origin);if(this.origin.protocol!=='https:'&&!(this.origin.protocol==='http:'&&this.origin.hostname==='127.0.0.1'))throw Error('HTTPS required');
    if(!/^[a-z0-9][a-z0-9-]{2,22}$/.test(device))throw Error('Invalid device ID');
    this.device=device;this.timeoutMs=timeoutMs;this.onRetry=onRetry;this.waiters=new Map();this.cookie='';
  }
  async request(route,options={}) {
    const response=await fetch(new URL(route,this.origin),{...options,headers:{cookie:this.cookie,...options.headers},redirect:'error',signal:AbortSignal.timeout(this.timeoutMs)});
    if(!response.ok)throw Error(`Cloud HTTP ${response.status} (${new URL(route,this.origin).pathname})`);
    return response;
  }
  async connect(key) {
    const login=await this.request('/api/auth/login',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({key})});
    this.cookie=(login.headers.get('set-cookie')||'').split(';')[0];if(!this.cookie)throw Error('No authenticated session');
    const status=await(await this.request(`/api/device/${this.device}/status`)).json();if(!status.online)throw Error('Robot offline; no SD writes attempted');
    if(status.device_id!==this.device)throw Error('Cloud device ID mismatch');
    const url=new URL('/ws/client?device='+this.device,this.origin);url.protocol=url.protocol==='https:'?'wss:':'ws:';
    this.ws=new WebSocket(url,{headers:{Cookie:this.cookie}});
    this.ws.on('message',data=>{let message;try{message=JSON.parse(data.toString());}catch{return;}
      const key=message.type==='sd_pull_ack'?'ack:'+message.file_id:'rpc:'+message.req_id;
      const pending=this.waiters.get(key);if(pending){this.waiters.delete(key);clearTimeout(pending.timer);pending.resolve(message);}
    });
    this.ws.on('close',()=>{for(const pending of this.waiters.values()){clearTimeout(pending.timer);pending.reject(Error('Device transport closed'));}this.waiters.clear();});
    await new Promise((resolve,reject)=>{this.ws.once('open',resolve);this.ws.once('error',()=>reject(Error('Authenticated WebSocket unavailable')));});
    let live;
    for(let attempt=0;attempt<8;attempt++){
      try{live=await this.rpc('get_status',{},Math.max(1,Math.ceil(this.timeoutMs/8)));break;}
      catch(error){if(attempt===7||!/Robot ACK timeout: rpc/.test(error.message))throw error;this.onRetry(`RETRY robot status ${attempt+2}/8`);}
    }
    this.sdTransferProtocol=Number(live.sd_transfer_protocol)||0;return live;
  }
  wait(key,timeoutMs=this.timeoutMs) {
    return new Promise((resolve,reject)=>{const timer=setTimeout(()=>{this.waiters.delete(key);reject(Error('Robot ACK timeout: '+key.split(':')[0]));},timeoutMs);this.waiters.set(key,{resolve,reject,timer});});
  }
  async rpc(cmd,params={},timeoutMs=this.timeoutMs) {
    if(this.ws.readyState!==WebSocket.OPEN)throw Error('Device socket is closed');
    const req_id=randomUUID().replaceAll('-','');const response=this.wait('rpc:'+req_id,timeoutMs);
    this.ws.send(JSON.stringify({type:'rpc',req_id,cmd,params}));
    const reply=await response;if(!reply.ok)throw Error(`${cmd}: ${reply.error||'robot rejected command'}`);
    return reply.data||{};
  }
  async upload(remote,bytes) {
    return this.retryTransfer('write',remote,()=>this.uploadOnce(remote,bytes));
  }
  async retryTransfer(kind,remote,operation) {
    for(let attempt=0;attempt<3;attempt++) {
      try{return await operation();}
      catch(error){
        const transient=error.name==='TimeoutError'||/HTTP (?:open|read|write|status) failed|HTTP error status from staging|HTTP upload status (?:408|429|5\d\d)|SD mutex timeout|Robot ACK timeout|Cloud HTTP (?:408|429|5\d\d)/.test(error.message);
        if(!transient||attempt===2)throw error;
        this.onRetry(`RETRY SD ${kind} ${attempt+2}/3 ${remote}`);
        await new Promise(resolve=>setTimeout(resolve,500*(attempt+1)));
      }
    }
  }
  async uploadOnce(remote,bytes) {
    safePath(remote);const sha=digest(bytes);
    const meta=await(await this.request(`/api/device/${this.device}/stage?dst=${encodeURIComponent(remote)}`,{method:'POST',headers:{'Content-Type':'application/octet-stream'},body:bytes})).json();
    if(meta.sha256!==sha||meta.size!==bytes.length||meta.dst_path!==remote)throw Error('Cloud stage metadata mismatch');
    const ack=this.wait('ack:'+meta.file_id); // Register before sd_pull can send its ACK.
    const pull=this.rpc('sd_pull',{file_id:meta.file_id,dst_path:remote,sha256:sha,size:bytes.length});
    const [written]=await Promise.all([ack,pull]);validatePullAck(written,meta);
    return {sha256:sha,size:bytes.length};
  }
  async download(remote) {
    return this.retryTransfer('readback',remote,()=>this.downloadOnce(remote));
  }
  async downloadOnce(remote) {
    safePath(remote);const file_id=randomUUID().replaceAll('-','');const meta=await this.rpc('sd_push',{src_path:remote,file_id});
    if(meta.file_id!==file_id||meta.src_path!==remote)throw Error('SD readback metadata mismatch');
    const response=await this.request(`/api/device/${this.device}/download/${file_id}`);
    const bytes=Buffer.from(await response.arrayBuffer());if(bytes.length!==meta.size)throw Error('Truncated SD readback');
    return bytes;
  }
  async hash(remote) {
    safePath(remote);
    return this.retryTransfer('hash',remote,async()=>{
      const meta=await this.rpc('sd_hash',{path:remote});
      if(meta.path!==remote||!Number.isSafeInteger(meta.size)||meta.size<0||! /^[a-f0-9]{64}$/.test(meta.sha256))throw Error('Invalid SD hash metadata');
      return meta;
    });
  }
  async list(remote) {
    if(remote)safePath(remote);
    try{const data=await this.rpc('sd_list',{path:remote,max_items:160});if(!Array.isArray(data.items)||data.items.length>=160)throw Error('SD listing incomplete; refusing destructive sync');return data.items;}
    catch(error){if(/Directory not found/.test(error.message))return [];throw error;}
  }
  async scenarioFiles(folder='scenarios') {
    const result=[];
    for(const item of await this.list(folder)) {
      const child=safePath(folder+'/'+item.name);
      if(item.dir)result.push(...await this.scenarioFiles(child));else result.push(child);
      if(result.length>4096)throw Error('Scenario tree exceeds sync bound');
    }
    return result;
  }
  close(){this.ws?.terminate();}
}

export async function deploy(client,bundle,plan,{mode='stage',journalPath,progress=console.log}={}) {
  const prefix='deploy/'+plan.registry_sha256.slice(0,12)+'/tree/';
  let state;try{state=JSON.parse(await fs.readFile(journalPath,'utf8'));}catch(error){if(error.code!=='ENOENT')throw error;}
  state ||= {schema:1,device:client.device,registry_sha256:plan.registry_sha256,staged:{},active:{},backups:{},phase:'staging'};
  if(state.device!==client.device||state.registry_sha256!==plan.registry_sha256)throw Error('Journal belongs to another device/bundle');
  const save=async()=>{await fs.mkdir(path.dirname(journalPath),{recursive:true});const temp=journalPath+'.tmp';await fs.writeFile(temp,JSON.stringify(state,null,2)+'\n',{mode:0o600});await fs.rename(temp,journalPath);};
  const exact=async(remote,file,raw=false)=>{
    if(!raw&&client.sdTransferProtocol>=2&&typeof client.hash==='function'){
      const meta=await client.hash(remote);if(meta.size!==file.size||meta.sha256!==file.sha256)throw Error('SD readback mismatch: '+file.path);return;
    }
    const bytes=await client.download(remote);if(bytes.length!==file.size||digest(bytes)!==file.sha256)throw Error('SD readback mismatch: '+file.path);return bytes;
  };
  const representatives=[plan.files[0],plan.files.find(f=>f.path.startsWith('sounds/voice/')),plan.files.find(f=>f.path.endsWith('.dbs'))].filter(Boolean);
  const representativePaths=new Set(representatives.map(f=>f.path));
  for(const [index,file] of plan.files.entries()) {
    const remote=safePath(prefix+file.path);
    if(state.staged[file.path]===file.sha256){
      // Apply never copies staging into active paths: it uploads local bytes
      // again and reads every active file back. Rechecking unused staging
      // copies on every interrupted apply adds hundreds of TLS requests.
      // Stage-only still checks every resumed file; apply samples staging.
      if(mode==='apply'&&!representativePaths.has(file.path))continue;
      try{await exact(remote,file);continue;}
      catch(error){if(!/readback mismatch|Source file not found on SD/.test(error.message))throw error;delete state.staged[file.path];await save();}
    }
    const bytes=await fs.readFile(path.join(bundle,file.path));if(digest(bytes)!==file.sha256)throw Error('Local bundle changed during upload');
    await client.upload(remote,bytes);state.staged[file.path]=file.sha256;await save();
    progress(`STAGED ${index+1}/${plan.files.length} ${file.path}`);
  }
  // Stage-only also exports raw samples. Apply uses freshly computed SD hashes;
  // protocol 2 is independently checked against raw bytes on real hardware.
  for(const file of representatives)await exact(prefix+file.path,file,mode==='stage');
  state.phase='staged';await save();
  if(mode==='stage')return state;
  const status=await client.rpc('get_status');
  if(status.rig_registry_version!==plan.registry_version||status.rig_registry_sha256!==plan.registry_sha256||status.sd_transfer_protocol!==2)throw Error('Staged safely. Install matching firmware with SD transfer protocol 2 before activation.');
  if(!state.originalPaths) {
    const oldScenarios=await client.scenarioFiles();const existing=new Set(oldScenarios);
    for(const folder of new Set(plan.files.filter(f=>!f.path.startsWith('scenarios/')).map(f=>path.posix.dirname(f.path)))) {
      for(const item of await client.list(folder==='.'?'':folder))if(!item.dir)existing.add(safePath((folder==='.'?'':folder+'/')+item.name));
    }
    state.oldScenarios=oldScenarios;state.originalPaths=[...new Set([...oldScenarios,...plan.files.map(f=>f.path).filter(f=>existing.has(f))])].sort();await save();
  }
  for(const remote of state.originalPaths) {
    const backup=path.join(path.dirname(journalPath),'backup',remote);
    if(state.backups[remote]){if(digest(await fs.readFile(backup))!==state.backups[remote])throw Error('Local backup missing/corrupt');continue;}
    const bytes=await client.download(remote);await fs.mkdir(path.dirname(backup),{recursive:true});await fs.writeFile(backup,bytes,{mode:0o600});state.backups[remote]=digest(bytes);await save();
  }
  await client.rpc('stop_scenario');state.phase='installing';await save();
  await client.upload('config/rig-registry.txt',Buffer.from('installing '+plan.registry_sha256+'\n'));await client.rpc('sd_rescan');
  const activeFiles=plan.files.filter(f=>f.path!=='config/rig-registry.txt');
  const lastSavedIndex=activeFiles.reduce((last,file,i)=>state.active[file.path]?i:last,-1);
  for(const [index,file] of activeFiles.entries()) {
    // A failed export may have removed a journal entry for a file already
    // installed before later entries. Recover it only after a fresh SD hash.
    if(state.active[file.path]!==file.sha256&&index<=lastSavedIndex&&client.sdTransferProtocol>=2){
      try{await exact(file.path,file);state.active[file.path]=file.sha256;await save();progress(`VERIFIED ${index+1}/${plan.files.length-1} ${file.path}`);continue;}
      catch(error){if(!/readback mismatch|Source file not found on SD/.test(error.message))throw error;}
    }
    if(state.active[file.path]!==file.sha256){await client.upload(file.path,await fs.readFile(path.join(bundle,file.path)));state.active[file.path]=file.sha256;await save();}
    try{await exact(file.path,file);}catch(error){delete state.active[file.path];await save();throw error;}
    progress(`VERIFIED ${index+1}/${plan.files.length-1} ${file.path}`);
  }
  const targets=new Set(plan.files.map(f=>f.path));
  const oldDirectories=new Map();
  for(const old of state.oldScenarios)if(!targets.has(old)){
    if(!state.backups[old])throw Error('Refusing removal without backup');const parent=path.posix.dirname(old);
    if(!oldDirectories.has(parent))oldDirectories.set(parent,new Set((await client.list(parent)).filter(i=>!i.dir).map(i=>parent+'/'+i.name)));
    const entries=oldDirectories.get(parent);if(entries.has(old)){await client.rpc('sd_delete',{path:old});entries.delete(old);}
  }
  const marker=plan.files.find(f=>f.path==='config/rig-registry.txt');await client.upload(marker.path,await fs.readFile(path.join(bundle,marker.path)));await exact(marker.path,marker);
  const final=await client.rpc('sd_rescan');if(final.scenarios!==50||final.rig_registry_sha256!==plan.registry_sha256)throw Error('Final robot registry/rescan mismatch');
  state.phase='active';state.completed_at=new Date().toISOString();await save();return state;
}

async function main() {
  const args=process.argv.slice(2),get=(key,fallback)=>{const at=args.indexOf(key);return at<0?fallback:args[at+1];};
  const bundle=path.resolve(get('--bundle',path.join(ROOT,'scenarios/dist/library50_voice_v5'))),mode=args.includes('--apply')?'apply':args.includes('--stage')?'stage':'plan';
  const device=get('--device','') || '',plan=await runtimePlan(bundle,args.includes('--full'));
  console.log(JSON.stringify({mode,device,registry:plan.registry_sha256,files:plan.files.length,bytes:plan.total_bytes}));
  if(mode==='plan'&&!args.includes('--inspect'))return;
  if(!/^[a-z0-9][a-z0-9-]{2,22}$/.test(device) || args.filter(x=>x==='--device').length!==1) throw Error('Specify one --device ID');
  const env={};for(const line of (await fs.readFile(get('--env',path.join(ROOT,'cloud/deskbot-cloud/.env.local')),'utf8')).split(/\r?\n/)){const at=line.indexOf('=');if(at>0&&!line.trim().startsWith('#'))env[line.slice(0,at).trim()]=line.slice(at+1).trim().replace(/^(['"])(.*)\1$/,'$2');}
  const origin=new URL(get('--origin',env.DEVICE_WS_URL));origin.protocol=origin.protocol==='ws:'?'http:':origin.protocol==='wss:'?'https:':origin.protocol;origin.pathname='/';origin.search='';
  const client=new DeviceClient(origin,device,{onRetry:console.warn});
  try {
    const status=await client.connect(env.DASHBOARD_ADMIN_KEY);console.log(JSON.stringify({online:true,sd_mounted:status.sd_mounted,sd_free_mb:status.sd_free_mb,registry_version:status.rig_registry_version,registry_sha256:status.rig_registry_sha256}));
    if(!status.sd_mounted)throw Error('Robot SD is not mounted');
    if(args.includes('--inspect'))return;
    const journalPath=path.resolve(get('--journal',path.join(ROOT,'scenarios/dist/deployment_v5',device,'progress.json')));
    const result=await deploy(client,bundle,plan,{mode,journalPath});console.log(JSON.stringify({phase:result.phase,journal:journalPath}));
  }finally{client.close();}
}
if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url))main().catch(error=>{console.error(error.message);process.exitCode=1;});
