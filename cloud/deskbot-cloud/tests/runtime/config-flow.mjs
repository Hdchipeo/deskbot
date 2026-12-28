// End-to-end contract check against `wrangler dev --local`, never production.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import {randomUUID} from 'node:crypto';
import {JSDOM} from 'jsdom';
import {signAccessJwt} from '../../src/nemo_auth.mjs';
const origin=new URL(process.env.LOCAL_CONFIG_ORIGIN||'http://127.0.0.1:19882');
if(origin.protocol!=='http:'||origin.hostname!=='127.0.0.1')throw Error('Local loopback runtime only');
const base=origin.origin,device='local-config-flow';
const checks=[],sockets=[];let dom,heartbeat,dev,cookie;
const delay=ms=>new Promise(r=>setTimeout(r,ms));
async function until(predicate,label){const start=Date.now();while(!predicate()){if(Date.now()-start>8000)throw Error('Timeout: '+label);await delay(20)}}
const pass=name=>{checks.push(name);console.log('PASS',name)};
async function open(path,headers){const socket=new WebSocket(base.replace('http:','ws:')+path,{headers});sockets.push(socket);await new Promise((resolve,reject)=>{socket.addEventListener('open',resolve,{once:true});socket.addEventListener('error',e=>reject(Error(e.message||'WS error')),{once:true})});return socket;}
const disk={theme:'emo_classic',mic:{mic_mode:'dual_sum',mic1_gain_db:24,mic2_gain_db:24,ref_gain_db:24,digital_gain_db:3,speaker_volume:75,hpf_enabled:true,noise_gate_enabled:true,noise_gate_db:-48,limiter_enabled:false,aec_enabled:true},sub:{enabled:true,translate_to_vi:false,font_family:'flash',font_size:20,display_mode:'wrap',scroll_speed:40,text_color:'#FFFFFF',bg_opacity:170}};
let runtime=structuredClone(disk),mode='verified';const commands=[];
function status(){return {type:'telemetry',theme:runtime.theme,batt:70,heap:500000,psram:2000000,sd_mounted:true,sd_free_mb:1000,scenarios:0,pack:'deskbot_core'}}
async function robot(){
  dev=await open('/ws/device?device='+device,{Authorization:'Bearer '+'0'.repeat(43)});
  dev.addEventListener('message',e=>{
    const m=JSON.parse(e.data);if(m.type!=='rpc')return;commands.push(m);let data={},ok=true,error;
    if(m.cmd==='get_status')data=status();
    else if(m.cmd==='set_eye_theme'){
      if(mode==='nvs-fail'){ok=false;error='NVS commit failed (local fault injection)'}
      else if(mode==='mismatch')data={theme:'emo_classic',persisted:true};
      else {disk.theme=runtime.theme=m.params.theme;data=mode==='empty'?{}:{theme:runtime.theme,...(mode==='verified'?{persisted:true}:{})};}
    }else if(m.cmd==='mic_debug'){
      if(m.params.action==='set_config'){const {action,...p}=m.params;disk.mic={...disk.mic,...p};runtime.mic=structuredClone(disk.mic);}
      data={...runtime.mic,...(m.params.action==='set_config'?{persisted:true,persisted_scope:'mic_dsp'}:{})};
    }else if(m.cmd==='subtitle_config'){
      if(m.params.action==='set'){const {action,...p}=m.params;disk.sub={...disk.sub,...p,text_color:p.text_color.toUpperCase()};runtime.sub=structuredClone(disk.sub);}
      data={...runtime.sub,...(m.params.action==='set'?{persisted:true}:{})};
    }else if(m.cmd==='list_scenarios')data={sd_families:[]};
    else if(m.cmd==='sd_list')data={items:[]};
    dev.send(JSON.stringify({type:'rpc_reply',req_id:m.req_id,ok,...(ok?{data}:{error})}));
  });
  dev.send(JSON.stringify(status()));
}
try{
  let response=await fetch(base+'/api/auth/login',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({key:'local-config-test-admin'})});assert.equal(response.status,200);cookie=response.headers.get('set-cookie').split(';')[0];pass('local session auth');
  assert.equal((await fetch(base+"/api/fleet/mcp-check")).status,403);
  const report=await (await fetch(base+'/api/fleet/mcp-check',{headers:{cookie}})).json();
  assert.equal(report.ok,true,JSON.stringify(report));
  assert.equal(report.hub_count,1);assert(!JSON.stringify(report).includes('fixture-endpoint'));
  pass('admin-only inventory checks a local Hub without exposing endpoints');
  const health = await (await fetch(base + '/health')).json();
  assert.equal(health.ok, true);
  assert.equal(health.env, 'test');
  pass('real Worker /health reports FLEET_ENV');
  await robot();
  const other=await open('/ws/device?device=local-b',{Authorization:'Bearer '+'1'.repeat(43)});
  const call=(path,id,key,method='GET',body)=>fetch(base+path,{method,headers:{'X-Device-Id':id,Authorization:'Bearer '+key.repeat(43)},body});
  for(const [path,method,body] of [['/ws/device?device=local-b','GET'],['/device/pull/local-b/abc12345','GET'],['/device/push/local-b/abc12345','POST','bytes'],['/device/pairing-code','POST',JSON.stringify({device_id:'local-b'})]]){
    assert.equal((await call(path,'local-b','0',method,body)).status,401);
    assert.equal((await call(path,device,'0',method,body)).status,401);
  }
  assert.equal((await fetch(base+'/ws/client')).status,400);
  for(const [id,key] of [[device,'0'],['local-b','1']]){
    assert.equal((await call('/device/push/'+id+'/abc12345',id,key,'POST',id)).status,200);
    assert.equal((await call('/device/pairing-code',id,key,'POST',JSON.stringify({device_id:id}))).status,200);
  }
  for(const [id,key] of [[device,'0'],['local-b','1']]){
    assert.equal(await (await call('/device/pull/'+id+'/abc12345',id,key)).text(),id);
  }
  assert.equal(other.readyState,1);assert.equal(dev.readyState,1);
  const pair=async()=> (await (await call('/device/pairing-code','local-b','1','POST',JSON.stringify({device_id:'local-b'}))).json()).code;
  const register=async n=>{
    const r=await fetch(base+'/api/v1/auth/register',{method:'POST',body:JSON.stringify({email:n+'@example.com',password:'Test-local-123!'})});
    assert.equal(r.status,201);return (await r.json()).access_token;
  };
  const claim=(token,code)=>fetch(base+'/api/v1/devices/claim',{method:'POST',headers:{Authorization:'Bearer '+token},body:JSON.stringify({code})});
  const a=await register('one'), b=await register('two'), stale=await pair(), current=await pair();
  assert.equal((await claim(a,stale)).status,404);
  const race=await Promise.all([claim(a,current),claim(b,current)]);
  assert.equal(race.filter(r=>r.status===200).length,1);
  assert.equal((await claim(race[0].ok?b:a,await pair())).status,409);
  pass('D1 pairing replacement, atomic concurrent claim, owner protected');
  pass('two authenticated devices, cross-key rejection, no default ID, same file ID isolated in R2');

  const owner=race[0].ok?a:b, stranger=race[0].ok?b:a;
  const issueA=async()=> (await (await call('/device/pairing-code',device,'0','POST',JSON.stringify({device_id:device}))).json()).code;
  assert.equal((await claim(stranger,await issueA())).status,200);
  const studioApi=(path='',headers={})=>fetch(base+'/api/studio/devices'+path,{headers});
  const bearer=token=>({ Authorization:'Bearer '+token });
  const idOf=robot=>robot.device_id;
  assert.equal((await studioApi()).status,401);
  assert.equal((await studioApi('',{cookie,Authorization:'Bearer invalid'})).status,401);
  const adminRows=(await (await studioApi('',{cookie})).json()).devices;
  assert.deepEqual(adminRows.map(idOf).sort(),[device,'deskbot-01','local-b'].sort());
  assert.equal(adminRows.find(row=>row.device_id==='local-b').presence,'unknown');
  assert.doesNotMatch(JSON.stringify(adminRows),/key_hash|hardware_id|owner_user_id|mcp_endpoint_url/);
  assert.deepEqual((await (await studioApi('',bearer(owner))).json()).devices.map(idOf),['local-b']);
  assert.deepEqual((await (await studioApi('',bearer(stranger))).json()).devices.map(idOf),[device]);
  assert.equal((await studioApi('/'+device+'/status',bearer(owner))).status,403);
  assert.equal((await studioApi('/unlisted-robot/status',{cookie})).status,404);
  assert.equal((await fetch(base+'/ws/client?scope=studio&device='+device,{headers:bearer(owner)})).status,403);
  assert.equal((await fetch(base+'/ws/client?scope=studio&device=unlisted-robot',{headers:{cookie}})).status,404);
  pass('Studio discovery: two owners, two robots, fleet admin, no cross-owner metadata or scope upgrade');
  const previous=await open('/ws/client?scope=studio&device='+device,bearer(stranger));
  const seen=[];
  previous.addEventListener('message',event=>seen.push(JSON.parse(event.data)));
  previous.send(JSON.stringify({type:'rpc',cmd:'get_status',req_id:'authorized',device_id:device}));
  await until(()=>seen.some(message=>message.type==='rpc_reply' && message.req_id==='authorized'),'authorized Studio ACK');
  assert.equal((await fetch(base+'/api/v1/devices/'+device,{method:'DELETE',headers:bearer(stranger)})).status,200);
  await until(()=>previous.readyState===3,'former Studio owner disconnected');
  assert.equal((await studioApi('/'+device+'/status',bearer(stranger))).status,403);
  assert.equal((await fetch(base+'/ws/client?scope=studio&device='+device,{headers:bearer(stranger)})).status,403);
  assert.equal((await fetch(base+'/api/device/'+device+'/release-transfer',{method:'POST',headers:{cookie}})).status,200);
  pass('Studio scoped RPC and ACK matched; revoked owner cannot read status or reconnect');
  const codeA=(await (await call('/device/pairing-code',device,'0','POST',JSON.stringify({device_id:device}))).json()).code;
  assert.equal((await claim(owner,codeA)).status,200);
  const api=(id,route,body,token=owner,method=body?'POST':'GET')=>fetch(base+'/api/v1/devices/'+id+route,{
    method,headers:{Authorization:'Bearer '+token},body:JSON.stringify(body)});
  for(const id of [device,'local-b']){
    assert.equal((await api(id,'/schedules',{title:id,kind:'alarm',payload:{hour:9}})).status,201);
    const saved=await api(id,'/memories',{category:'note',content:id});
    assert.equal(saved.status,201);
    assert.equal((await saved.json()).memory.sync_status,'pending_link');
  }
  for(const id of [device,'local-b']){
    const schedules=await (await api(id,'/schedules/bundle')).json();
    assert.equal(schedules.device_id,id);
    assert.deepEqual(schedules.items.map(x=>x.title),[id]);
    assert.deepEqual((await (await api(id,'/memories')).json()).items.map(x=>x.content),[id]);
    assert.equal((await api(id,'/memories',undefined,stranger)).status,403);
    assert.equal((await api(id,'',{mcp_device_id:'foreign'},owner,'PATCH')).status,403);
  }
  pass('one owner, two separate schedule bundles and memories, unlinked MCP');
  const betaId='deskbot-01';
  const betaOwner=await signAccessJwt(process.env.LOCAL_CONFIG_JWT_SECRET,{sub:'local-quick-owner'},900,
    Math.floor(Date.now()/1000));
  const betaDevice=await open('/ws/device?device='+betaId,bearer('2'.repeat(43)));
  const quickApp=await open('/ws/client?device='+betaId,bearer(betaOwner));
  const quickWeb=await open('/ws/client?device='+betaId,bearer(betaOwner));
  const quickMessages=[[],[]];
  for(const [i,client] of [quickApp,quickWeb].entries()){
    client.addEventListener('message',event=>quickMessages[i].push(JSON.parse(event.data)));
  }
  betaDevice.send(JSON.stringify({...status(),rig_registry_version:1,sd_transfer_protocol:2,calendar_protocol:1,app_presence:true}));
  await until(()=>quickMessages.every(msgs=>msgs.some(msg=>msg.type==='telemetry'&&msg.rig_registry_version===1)),
    'Quick Start telemetry on both screens');
  const progress=async()=> (await api(betaId,'/quick-start',undefined,betaOwner)).json();
  const initial=await progress();
  assert.equal(initial.steps.wifi,true);
  assert.equal(initial.steps.voice,false);
  assert.equal((await api(betaId,'/quick-start',undefined,stranger)).status,404);
  assert.equal((await api(betaId,'/voice-config/studio',undefined,betaOwner)).status,200);
  assert.equal((await api(betaId,'/graphics-v2/catalog',undefined,betaOwner)).status,404);
  const betaDevices=await (await fetch(base+'/api/v1/devices',{headers:bearer(betaOwner)})).json();
  const otherDevices=await (await fetch(base+'/api/v1/devices',{headers:bearer(owner)})).json();
  assert.equal(betaDevices.devices[0].quick_start_enabled,true);
  assert.ok(otherDevices.devices.every(row=>!Object.hasOwn(row,'quick_start_enabled')));
  const preference=hidden=>api(betaId,'/quick-start',{hidden,ownership_version:initial.ownership_version},betaOwner,'PATCH');
  assert.equal((await (await preference(true)).json()).hidden,true);
  await until(()=>quickMessages[1].some(msg=>msg.type==='quick_start_changed'),'cross-client hide notification');
  assert.equal((await (await preference(false)).json()).hidden,false);
  assert.equal((await api('local-b','/quick-start')).status,404);
  quickApp.send(JSON.stringify({type:'rpc',cmd:'quick_start_trial',req_id:'quick-start',device_id:betaId,
    params:{trial_id:'runtime1',action:'start',ownership_version:initial.ownership_version}}));
  await until(()=>quickMessages[0].some(msg=>msg.req_id==='quick-start'&&msg.ok),'trial armed on Worker');
  // The fixture timestamps this utterance after claim and after the trial started.
  await delay(1100);
  for(const role of ['user','assistant']){
    betaDevice.send(JSON.stringify({type:'device_event',event:'voice_transcript',
      params:{id:'runtime_'+role,role,text:'Local fixture only',final:true,created_at:Date.now()}}));
  }
  await until(()=>quickMessages[0].some(msg=>msg.type==='quick_start_confirmed'&&msg.trial_id==='runtime1'),
    'authenticated robot STT confirmation');
  assert.ok(!quickMessages[1].some(msg=>msg.type==='quick_start_confirmed'));
  const quickDeadline=Date.now()+8000;
  let completed=await progress();
  while(!completed.steps.conversation&&Date.now()<quickDeadline){await delay(20);completed=await progress();}
  assert.deepEqual(completed.steps,{paired:true,wifi:true,conversation:true,voice:true,explored:true});
  quickApp.close();
  quickWeb.close();
  betaDevice.close();
  pass('Quick Start D1 and WebSocket: two clients sync, real-source trial, checklist, ownership');
  const client1=await open('/ws/client?device='+device,{Authorization:'Bearer '+owner});
  const client2=await open('/ws/client?device='+device,{Cookie:cookie});
  const received=[[],[]];
  for(const [i,client] of [client1,client2].entries()){
    client.addEventListener('message',e=>{const msg=JSON.parse(e.data);if(msg.type==='rpc_reply')received[i].push(msg)});
    client.send(JSON.stringify({type:'rpc',cmd:'get_status',req_id:'same',device_id:device}));
  }
  await until(()=>received.every(r=>r.length>0),'both clients receive reply');
  await delay(80);
  for(const messages of received){
    assert.equal(messages.length,1);
    assert.equal(messages[0].req_id,'same');
    assert.equal(messages[0].device_id,device);
  }
  const beforeWrong=commands.length;
  client1.send(JSON.stringify({type:'rpc',cmd:'get_status',req_id:'wrong',device_id:'local-b'}));
  await delay(80);assert.equal(commands.length,beforeWrong);
  assert.equal((await api(device,'',undefined,owner,'DELETE')).status,200);
  await until(()=>client1.readyState===3,'former owner disconnected');
  pass('same request ID isolated by socket, wrong target rejected, unbind closes client');
  commands.length=0;

  const html=await(await fetch(base+'/')).text();const studio=await(await fetch(base+'/assets/studio.js')).text();
  assert.ok(!html.includes('__preview/fixture.js'));pass('real Worker HTML/JS, no preview fixture');
  dom=new JSDOM(html,{url:base+'/',runScripts:'outside-only'});const w=dom.window;
  const errors=[];w.addEventListener('error',e=>errors.push(String(e.error)));
  w.scrollTo=()=>{};w.HTMLElement.prototype.scrollIntoView=()=>{};w.crypto.randomUUID=randomUUID;
  w.AbortSignal=AbortSignal;w.AbortController=AbortController;
  w.localStorage.setItem('nemo-studio-device:session:admin@deskbot.chotdiy.store',device);
  w.fetch=(path,options={})=>{const url=new URL(path,base);assert.equal(url.origin,base);return fetch(url,{...options,headers:{cookie,...options.headers}})};
  w.WebSocket=class extends WebSocket{constructor(url){super(url,{headers:{cookie}});sockets.push(this)}};
  w.eval(studio+'\n'+[...html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)].map(m=>m[1]).join('\n'));
  heartbeat=setInterval(()=>{if(dev.readyState===1)dev.send(JSON.stringify(status()))},1000);
  const text=()=>w.document.getElementById('toast').textContent;
  await until(()=>w.document.getElementById('devState').textContent==='Đã kết nối robot','live dashboard');pass('HTTP status + actual client/device WebSocket');
  w.chooseTheme('night_red');await w.applyEyeTheme();assert.equal(disk.theme,'night_red');assert.match(w.document.getElementById('homeTheme').textContent,/night red/);assert.match(text(),/lưu.*NVS/);pass('ACK-only confirmed eye save without extra telemetry');
  mode='nvs-fail';w.chooseTheme('warm_amber');await w.applyEyeTheme();assert.equal(disk.theme,'night_red');assert.equal(runtime.theme,'night_red');assert.match(text(),/NVS commit failed/);pass('NVS failure leaves runtime and stored theme unchanged');
  mode='mismatch';await w.applyEyeTheme();assert.match(text(),/không khớp/);assert.equal(w.document.getElementById('eyeThemeSel').value,'warm_amber');pass('mismatched firmware ACK preserves draft');
  mode='legacy';await w.applyEyeTheme();assert.equal(disk.theme,'warm_amber');assert.match(text(),/chưa xác nhận lưu NVS/);pass('legacy ACK is not reported as verified flash save');
  mode='empty';w.chooseTheme('ice_crystal');const before=commands.length;await w.applyEyeTheme();assert.deepEqual(commands.slice(before).map(c=>c.cmd),['set_eye_theme','get_status']);assert.match(text(),/chưa xác nhận lưu NVS/);pass('empty ACK is read back, with no write retry');
  mode='verified';w.document.getElementById('micCfgGain1').value='21';await w.saveMicConfig();assert.equal(disk.mic.mic1_gain_db,21);assert.match(text(),/Đã lưu thông số thu âm/);pass('microphone save with explicit persisted scope');
  w.document.getElementById('subCfgColor').value='#12ab34';await w.saveSubtitleConfig();assert.equal(disk.sub.text_color,'#12AB34');assert.match(text(),/lưu.*NVS/);pass('subtitle save and normalized color readback');
  // Simulate reboot of the test robot: rebuild RAM from the separate fake disk.
  dev.close();await until(()=>w.document.getElementById('devState').textContent==='Robot ngoại tuyến','offline');runtime=structuredClone(disk);await robot();await until(()=>w.document.getElementById('eyeThemeSel').value==='ice_crystal'&&w.document.getElementById('devState').textContent==='Đã kết nối robot','reconnect');pass('simulated device restart restores stored theme');
  dev.close();await until(()=>w.document.getElementById('devState').textContent==='Robot ngoại tuyến','offline final');const count=commands.filter(c=>c.cmd==='set_eye_theme').length;await w.applyEyeTheme();assert.equal(commands.filter(c=>c.cmd==='set_eye_theme').length,count);pass('offline configuration sends no write');
  assert.deepEqual(errors,[]);pass('no dashboard script errors');
  fs.mkdirSync(new URL('../../design/',import.meta.url),{recursive:true});
  fs.writeFileSync(new URL('../../design/config-sync-local-runtime-2026-12-13.json',import.meta.url),JSON.stringify({at:new Date().toISOString(),origin:base,production_accessed:false,hardware_flash_tested:false,nvs:'separate fake disk; native NVS helper fault-injection is a separate test',checks,ok:true},null,2)+'\n');
}finally{
  clearInterval(heartbeat);dom?.window.close();for(const socket of sockets)socket.close();if(cookie)await fetch(base+'/api/auth/logout',{method:'POST',headers:{cookie}});
}
