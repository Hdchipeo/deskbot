import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import http from 'node:http';
import {createHash} from 'node:crypto';
import {WebSocketServer} from 'ws';
import {DeviceClient,deploy,safePath,validatePullAck,runtimePlan} from '../scripts/deploy_sd_bundle.mjs';
const sha=x=>createHash('sha256').update(x).digest('hex');

test('SD uploader rejects unsafe paths and does not accept unrelated or failed ACKs',()=>{
  for(const p of ['../secret','/sdcard/file','sounds/../../nvs','a\\b','a\nb',"bad'name",'x'.repeat(97)])assert.throws(()=>safePath(p));
  assert.equal(safePath('deploy/aabb/tree/sounds/voice/v01_01.ogg'),'deploy/aabb/tree/sounds/voice/v01_01.ogg');
  const meta={file_id:'abcd1234',dst_path:'sounds/voice/a.ogg'};
  assert.throws(()=>validatePullAck({type:'sd_pull_ack',file_id:'other',dst_path:meta.dst_path,ok:true},meta));
  assert.throws(()=>validatePullAck({type:'sd_pull_ack',file_id:meta.file_id,dst_path:'wrong',ok:true},meta));
  assert.throws(()=>validatePullAck({type:'sd_pull_ack',...meta,ok:false},meta));
  validatePullAck({type:'sd_pull_ack',...meta,ok:true},meta);
});

test('real HTTP/WebSocket client requires device ACK and hashes SD readback',async()=>{
  const staged=new Map(),remote=new Map(),downloads=new Map();let badAck=false,badHash=false,id=0,pullFailures=0,pushFailures=0,pushCalls=0,fatalPush=false,statusCalls=0;
  const wss=new WebSocketServer({noServer:true});
  const server=http.createServer(async(req,res)=>{
    const url=new URL(req.url,'http://localhost');
    if(url.pathname==='/api/auth/login'){res.setHeader('set-cookie','deskbot_session=local-test; HttpOnly');res.end('{}');return;}
    if(req.headers.cookie!=='deskbot_session=local-test'){res.writeHead(401);res.end();return;}
    if(url.pathname.endsWith('/status')){res.end(JSON.stringify({online:true,device_id:'test-robot'}));return;}
    if(url.pathname.endsWith('/stage')){const chunks=[];for await(const c of req)chunks.push(c);const bytes=Buffer.concat(chunks),file_id='file'+String(++id).padStart(8,'0');const m={file_id,dst_path:url.searchParams.get('dst'),sha256:sha(bytes),size:bytes.length};staged.set(file_id,{...m,bytes});res.end(JSON.stringify(m));return;}
    const key=url.pathname.split('/').at(-1);if(downloads.has(key)){res.end(downloads.get(key));return;}res.writeHead(404);res.end();
  });
  server.on('upgrade',(req,socket,head)=>{if(req.headers.cookie!=='deskbot_session=local-test'){socket.destroy();return;}wss.handleUpgrade(req,socket,head,ws=>wss.emit('connection',ws));});
  wss.on('connection',ws=>ws.on('message',raw=>{
    const m=JSON.parse(raw);let data={sd_mounted:true};
    if(m.cmd==='get_status'&&++statusCalls===1)return;
    if(m.cmd==='sd_pull'){
      const f=staged.get(m.params.file_id);
      if(pullFailures>0){pullFailures--;ws.send(JSON.stringify({type:'sd_pull_ack',file_id:f.file_id,dst_path:m.params.dst_path,ok:false,error:'HTTP open failed'}));ws.send(JSON.stringify({type:'rpc_reply',req_id:m.req_id,ok:false,error:'HTTP open failed'}));return;}
      remote.set(m.params.dst_path,f.bytes);ws.send(JSON.stringify({type:'sd_pull_ack',file_id:f.file_id,dst_path:badAck?'wrong':m.params.dst_path,ok:true}));data={ok:true};
    }
    if(m.cmd==='sd_push'){
      pushCalls++;
      if(pushFailures>0||fatalPush){if(pushFailures>0)pushFailures--;ws.send(JSON.stringify({type:'rpc_reply',req_id:m.req_id,ok:false,error:fatalPush?'Source file not found on SD':'HTTP open failed'}));return;}
      const bytes=remote.get(m.params.src_path);downloads.set(m.params.file_id,bytes);data={file_id:m.params.file_id,src_path:m.params.src_path,size:bytes.length};
    }
    if(m.cmd==='sd_hash'){const bytes=remote.get(m.params.path);data={path:m.params.path,size:bytes.length,sha256:badHash?'invalid':sha(bytes)};}
    ws.send(JSON.stringify({type:'rpc_reply',req_id:m.req_id,ok:true,data}));
  }));
  await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
  const client=new DeviceClient(`http://127.0.0.1:${server.address().port}`,'test-robot',{timeoutMs:1000});
  try{
    await client.connect('local-test');assert.equal(statusCalls,2,'read-only status is resent after a dropped startup reply');pullFailures=1;await client.upload('deploy/test/a.ogg',Buffer.from('voice'));
    assert.equal(id,2,'transient write retries with a fresh staged file ID');
    pushFailures=1;
    assert.deepEqual(await client.download('deploy/test/a.ogg'),Buffer.from('voice'));
    assert.equal(pushCalls,2,'transient TLS read failure is retried');
    const meta=await client.hash('deploy/test/a.ogg');assert.equal(meta.sha256,sha(Buffer.from('voice')));assert.equal(meta.size,5);
    badHash=true;await assert.rejects(client.hash('deploy/test/a.ogg'),/Invalid SD hash metadata/);badHash=false;
    pushFailures=3;const retryStart=pushCalls;
    await assert.rejects(client.download('deploy/test/a.ogg'),/HTTP open failed/);
    assert.equal(pushCalls,retryStart+3,'transient retries are bounded at three attempts');
    fatalPush=true;const before=pushCalls;
    await assert.rejects(client.download('deploy/test/missing.ogg'),/Source file not found/);
    assert.equal(pushCalls,before+1,'missing files must not be retried');fatalPush=false;
    badAck=true;const stagedBeforeBadAck=id;await assert.rejects(client.upload('deploy/test/b.ogg',Buffer.from('voice2')),/ACK/);
    assert.equal(id,stagedBeforeBadAck+1,'mismatched ACK must not be retried');
  }finally{client.close();for(const ws of wss.clients)ws.terminate();await new Promise(resolve=>server.close(resolve));wss.close();}
});

async function fixture() {
  const dir=await fs.mkdtemp(path.join(os.tmpdir(),'deskbot-sd-deploy-test-'));const bundle=path.join(dir,'bundle');await fs.mkdir(path.join(bundle,'config'),{recursive:true});await fs.mkdir(path.join(bundle,'scenarios'));
  const marker='5 '+'a'.repeat(64)+'\n';const values={'config/rig-registry.txt':Buffer.from(marker),'scenarios/new.dbs':Buffer.from('new-scenario'),'deskbot.json':Buffer.from('new-index')};
  for(const [p,b]of Object.entries(values))await fs.writeFile(path.join(bundle,p),b);
  const plan={registry_version:5,registry_sha256:'a'.repeat(64),files:Object.entries(values).map(([p,b])=>({path:p,size:b.length,sha256:sha(b)}))};
  const store=new Map([['config/rig-registry.txt',Buffer.from('4 old\n')],['scenarios/old.dbs',Buffer.from('old-scenario')],['deskbot.json',Buffer.from('old-index')],['config/pair.json',Buffer.from('unchanged-private-config')]]),calls=[];
  const status={rig_registry_version:5,rig_registry_sha256:plan.registry_sha256,sd_transfer_protocol:2,scenarios:50};
  const client={device:'test-robot',sdTransferProtocol:2,store,calls,status,failRead:null,
    async upload(p,b){calls.push(['upload',p]);store.set(p,Buffer.from(b));return {sha256:sha(b),size:b.length};},
    async download(p){if(this.failRead===p)return Buffer.from('bad readback');if(!store.has(p))throw Error('Source file not found on SD');return store.get(p);},
    async hash(p){if(!store.has(p))throw Error('Source file not found on SD');const bytes=this.failRead===p?Buffer.from('bad readback'):store.get(p);return {path:p,size:bytes.length,sha256:sha(bytes)};},
    async rpc(cmd,params){calls.push([cmd,params?.path]);if(cmd==='sd_delete')store.delete(params.path);return status;},
    async scenarioFiles(){return [...store.keys()].filter(p=>p.startsWith('scenarios/'));},
    async list(folder){calls.push(['sd_list',folder]);const prefix=folder?folder+'/':'';return [...store.keys()].filter(p=>p.startsWith(prefix)&&!p.slice(prefix.length).includes('/')).map(p=>({name:p.slice(prefix.length),dir:false}));}
  };
  return {dir,bundle,plan,client,journalPath:path.join(dir,'state/progress.json')};
}

test('stage-only never mutates active files; resume rechecks real SD bytes',async()=>{
  const f=await fixture();try{
    await deploy(f.client,f.bundle,f.plan,{mode:'stage',journalPath:f.journalPath,progress:()=>{}});
    assert.equal(f.client.store.get('config/rig-registry.txt').toString(),'4 old\n');
    const staged='deploy/'+f.plan.registry_sha256.slice(0,12)+'/tree/scenarios/new.dbs';f.client.store.set(staged,Buffer.from('corrupt'));
    await deploy(f.client,f.bundle,f.plan,{mode:'stage',journalPath:f.journalPath,progress:()=>{}});
    assert.equal(f.client.store.get(staged).toString(),'new-scenario');
  }finally{await fs.rm(f.dir,{recursive:true,force:true});}
});

test('activation is refused on legacy or mismatched firmware after safe staging',async()=>{
  const f=await fixture();try{
    delete f.client.status.rig_registry_sha256;
    await assert.rejects(deploy(f.client,f.bundle,f.plan,{mode:'apply',journalPath:f.journalPath,progress:()=>{}}),/matching firmware/);
    assert.equal(f.client.store.get('config/rig-registry.txt').toString(),'4 old\n');assert.ok(!f.client.calls.some(c=>c[0]==='stop_scenario'));
  }finally{await fs.rm(f.dir,{recursive:true,force:true});}
});

test('protocol 2 apply verifies actual SD hashes without depending on raw staging exports',async()=>{
  const f=await fixture();try{
    await deploy(f.client,f.bundle,f.plan,{mode:'stage',journalPath:f.journalPath,progress:()=>{}});
    const download=f.client.download.bind(f.client);f.client.download=async p=>{assert.ok(!p.startsWith('deploy/'),'apply must not require raw staging exports');return download(p);};
    const result=await deploy(f.client,f.bundle,f.plan,{mode:'apply',journalPath:f.journalPath,progress:()=>{}});
    assert.equal(result.phase,'active');
  }finally{await fs.rm(f.dir,{recursive:true,force:true});}
});

test('resumed apply uses local bytes and verifies active data even if unused staging is corrupt',async()=>{
  const f=await fixture();try{
    const rel='sounds/sfx/test.ogg',bytes=Buffer.from('correct-local-audio');
    await fs.mkdir(path.join(f.bundle,'sounds/sfx'),{recursive:true});await fs.writeFile(path.join(f.bundle,rel),bytes);
    f.plan.files.push({path:rel,size:bytes.length,sha256:sha(bytes)});
    await deploy(f.client,f.bundle,f.plan,{mode:'stage',journalPath:f.journalPath,progress:()=>{}});
    const staged='deploy/'+f.plan.registry_sha256.slice(0,12)+'/tree/'+rel;
    f.client.store.set(staged,Buffer.from('corrupt-unused-staging'));
    const result=await deploy(f.client,f.bundle,f.plan,{mode:'apply',journalPath:f.journalPath,progress:()=>{}});
    assert.equal(result.phase,'active');assert.deepEqual(f.client.store.get(rel),bytes);
    assert.equal(f.client.calls.filter(c=>c[0]==='upload'&&c[1]===staged).length,1);
  }finally{await fs.rm(f.dir,{recursive:true,force:true});}
});

test('apply backs up original data, preserves unrelated config, commits marker last',async()=>{
  const f=await fixture();try{
    const r=await deploy(f.client,f.bundle,f.plan,{mode:'apply',journalPath:f.journalPath,progress:()=>{}});assert.equal(r.phase,'active');
    assert.equal((await fs.readFile(path.join(f.dir,'state/backup/scenarios/old.dbs'))).toString(),'old-scenario');
    assert.equal(f.client.store.get('config/pair.json').toString(),'unchanged-private-config');assert.ok(!f.client.store.has('scenarios/old.dbs'));
    assert.equal(f.client.calls.filter(c=>c[0]==='upload').at(-1)[1],'config/rig-registry.txt');
  }finally{await fs.rm(f.dir,{recursive:true,force:true});}
});

test('readback failure leaves installing marker and original backups intact',async()=>{
  const f=await fixture();try{
    f.client.failRead='scenarios/new.dbs';
    await assert.rejects(deploy(f.client,f.bundle,f.plan,{mode:'apply',journalPath:f.journalPath,progress:()=>{}}),/readback mismatch/);
    assert.match(f.client.store.get('config/rig-registry.txt').toString(),/^installing /);
    assert.equal((await fs.readFile(path.join(f.dir,'state/backup/config/rig-registry.txt'))).toString(),'4 old\n');
  }finally{await fs.rm(f.dir,{recursive:true,force:true});}
});

test('resume recovers a missing earlier journal entry from a fresh hash and repairs corruption',async()=>{
  const f=await fixture();try{
    const options={mode:'apply',journalPath:f.journalPath,progress:()=>{}};
    await deploy(f.client,f.bundle,f.plan,options);
    const removeEntry=async()=>{const s=JSON.parse(await fs.readFile(f.journalPath,'utf8'));delete s.active['scenarios/new.dbs'];s.phase='installing';await fs.writeFile(f.journalPath,JSON.stringify(s));};
    await removeEntry();await deploy(f.client,f.bundle,f.plan,options);
    assert.equal(f.client.calls.filter(c=>c[0]==='upload'&&c[1]==='scenarios/new.dbs').length,1,'matching SD data must not be retransmitted');
    f.client.store.set('scenarios/new.dbs',Buffer.from('corrupt'));await removeEntry();await deploy(f.client,f.bundle,f.plan,options);
    assert.equal(f.client.calls.filter(c=>c[0]==='upload'&&c[1]==='scenarios/new.dbs').length,2);
    assert.equal(f.client.store.get('scenarios/new.dbs').toString(),'new-scenario');
  }finally{await fs.rm(f.dir,{recursive:true,force:true});}
});

test('old scenario cleanup lists a directory once and removes only backed-up non-target paths',async()=>{
  const f=await fixture();try{
    f.client.store.set('scenarios/old2.dbs',Buffer.from('old2'));f.client.store.set('scenarios/old3.dbs',Buffer.from('old3'));
    await deploy(f.client,f.bundle,f.plan,{mode:'apply',journalPath:f.journalPath,progress:()=>{}});
    assert.equal(f.client.calls.filter(c=>c[0]==='sd_list'&&c[1]==='scenarios').length,1);
    for(const name of ['old.dbs','old2.dbs','old3.dbs'])assert.ok(await fs.readFile(path.join(f.dir,'state/backup/scenarios',name)));
    assert.ok(f.client.store.has('scenarios/new.dbs'));assert.ok(!f.client.store.has('scenarios/old3.dbs'));
  }finally{await fs.rm(f.dir,{recursive:true,force:true});}
});
