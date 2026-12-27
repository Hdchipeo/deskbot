import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import {liveDeviceSockets,DEVICE_HEARTBEAT_TTL_MS} from '../src/session_health.mjs';
const now=Date.now();
test('liveness requires fresh heartbeat and OPEN socket, including boundary and corrupt metadata',()=>{
  const open={readyState:1},closing={readyState:2},closed={readyState:3};
  assert.deepEqual(liveDeviceSockets([open,closing,closed],new Date(now).toISOString(),now),[open]);
  for(const seen of ['', 'invalid',new Date(now-DEVICE_HEARTBEAT_TTL_MS).toISOString()])assert.deepEqual(liveDeviceSockets([open],seen,now),[]);
});
// Load the actual DO implementation with only the platform base class stubbed.
let source=fs.readFileSync(new URL('../src/worker.mjs',import.meta.url),'utf8')
  .replace('import { DurableObject } from "cloudflare:workers";','class DurableObject {}')
  .replaceAll(/from "(\.\/[^\"]+)"/g,(_,path)=>`from "${new URL('../src/'+path,import.meta.url).href}"`);
const {DeskbotSessionDO}=await import('data:text/javascript;base64,'+Buffer.from(source).toString('base64'));
function session(seen,sockets){
  const sent=[],alarms=[];const d=Object.create(DeskbotSessionDO.prototype);
  d.env={};
  d.ctx={waitUntil:()=>{},getWebSockets:tag=>tag==='device'?sockets:[],getTags:()=>['client'],storage:{getAlarm:async()=>null,setAlarm:async v=>alarms.push(v),sql:{exec:()=>({toArray:()=>[]})}}};
  d._getMeta=(key,fallback)=>key==='last_seen'?seen:fallback;d._broadcastClients=m=>sent.push(m);
  return {d,sent,alarms};
}
test('expired socket is closed, reported offline and never receives a config RPC',async()=>{
  let forwarded=0,closed=0;const socket={readyState:1,close(){closed++;this.readyState=2},send(){forwarded++}};
  const {d,sent}=session(new Date(now-120000).toISOString(),[socket]);
  const replies=[];await d.webSocketMessage({readyState:1,deserializeAttachment:()=>({user:null}),send:m=>replies.push(JSON.parse(m))},JSON.stringify({type:'rpc',req_id:'save',cmd:'set_eye_theme'}));
  assert.equal(forwarded,0);assert.equal(closed,1);assert.equal(sent[0].online,false);
  assert.equal(replies[0].ok,false);assert.equal(replies[0].req_id,'save');
  assert.equal((await d.getStatus()).online,false);
});
test('heartbeat alarm expires silent devices and rearms live ones; closing old session cannot mark replacement offline',async()=>{
  const old={readyState:2},fresh={readyState:1};
  const {d,sent,alarms}=session(new Date().toISOString(),[old,fresh]);
  await d.alarm();assert.equal(alarms.length,1);
  d.ctx.getTags=()=>['device'];await d.webSocketClose(old);assert.equal(sent.length,0);
  const stale=session(new Date(now-120000).toISOString(),[{readyState:1,close(){}}]);
  await stale.d.alarm();assert.equal(stale.alarms.length,0);assert.equal(stale.sent[0].online,false);
});

test('staging and heartbeat share the alarm without postponing earlier expiry',async()=>{
  const {d,alarms}=session(new Date().toISOString(),[]);
  d.ctx.storage.getAlarm=async()=>now+100;
  await d._scheduleAlarm(now+50000);assert.equal(alarms.length,0);
  await d._scheduleAlarm(now+50);assert.deepEqual(alarms,[now+50]);
  d.ctx.storage.sql.exec=query=>({toArray:()=>query.includes('MIN(created_at)')?[{oldest:now-1000}]:[]});
  await d.alarm();assert.equal(alarms.length,2);assert.ok(alarms[1]>now);
});

test('music lookup returns to its originating authenticated board only and drops replaced sessions',async t=>{
  const waits=[],sent=[],responses=[];
  t.mock.method(globalThis,'fetch',url=>new Promise(resolve=>{
    const name=url.searchParams.get('track_name');
    responses.push(()=>resolve(Response.json([{trackName:name,artistName:'Nemo',
      albumName:'Test',duration:30,syncedLyrics:'[00:01]'+name}])));
  }));
  async function play(id,title) {
    const {d}=session(new Date().toISOString(),[]);
    const meta={session:id,device_id:id};
    const ws={readyState:1,deserializeAttachment:()=>({version:1}),send:msg=>sent.push([id,JSON.parse(msg)])};
    d._setMeta=(k,v)=>{meta[k]=v};
    d._getMeta=k=>meta[k];
    d._authorizedSocket=async sock=>sock===ws;
    d.ctx.getTags=()=>['device'];
    d.ctx.waitUntil=p=>waits.push(p);
    await d.webSocketMessage(ws,JSON.stringify({type:'music_lookup',generation:1,
      title,artist:'Nemo',album:'Test',duration_ms:30000,lyrics:true,cover:false}));
    return meta;
  }
  await play('a','Song A');
  await play('b','Song B');
  const old=await play('old','Song C');
  old.session='replacement';
  responses.reverse().forEach(done=>done());
  await Promise.all(waits);
  assert.equal(sent.length,2);
  for(const [id,msg] of sent) {
    assert.equal(msg.device_id,id);
    assert.equal(msg.cmd,'lyrics_config');
    assert.equal(msg.params.action,'auto_load');
    assert.equal(msg.params.lrc,'[00:01]Song '+id.toUpperCase());
  }
});

test('Nemo presence reflects authorized owner sockets only and firmware capability', async () => {
  const {d}=session(new Date().toISOString(),[]);
  const metadata={session:'s',device_id:'deskbot-01'};
  d._getMeta=k=>metadata[k];
  d._setMeta=(k,v)=>{metadata[k]=v};
  d.ctx.getTags=()=>['device'];
  const messages=[];
  const board={readyState:1,deserializeAttachment:()=>({version:1}),send:m=>messages.push(JSON.parse(m))};
  const dashboard={readyState:1,deserializeAttachment:()=>({user:null}),send(){}};
  const nemo={readyState:1,deserializeAttachment:()=>({user:'owner'}),send(){}};
  d._authorizedSocket=async ws=>ws===board;
  d._authorizedClient=async ws=>ws.readyState===1;
  d._clientSockets=()=>[dashboard,nemo];
  await d.webSocketMessage(board,JSON.stringify({type:'telemetry'}));
  assert.equal(messages.length,0);
  await d.webSocketMessage(board,JSON.stringify({type:'telemetry',app_presence:false}));
  assert.equal(messages.at(-1).cmd,'app_presence');
  assert.equal(messages.at(-1).params.online,true);
  nemo.readyState=3;
  await d.webSocketMessage(board,JSON.stringify({type:'telemetry',app_presence:true}));
  assert.equal(messages.at(-1).params.online,false);
  assert.equal(messages.length,2);
});
