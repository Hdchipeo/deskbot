import test from 'node:test';
import assert from 'node:assert/strict';
import {DatabaseSync} from 'node:sqlite';
import fs from 'node:fs';
import {handleNemoApiRequest} from '../src/nemo_api.mjs';
import {privacyPage} from '../src/privacy.mjs';

test('Nemo deletion checks password, scope, hub and invalidates credentials',async()=>{
 const db=new DatabaseSync(':memory:');
 for(const f of fs.readdirSync('migrations').sort()) if(f.endsWith('.sql')) db.exec(fs.readFileSync('migrations/'+f,'utf8'));
 const env={NEMO_JWT_SECRET:'temporary-secret-for-sqlite-unit-tests-only',MCP_HUB_API_KEY:'test',NEMO_DB:{
   prepare(sql){
     const q=db.prepare(sql);
     return {bind(...args){return {run(){return {meta:q.run(...args)}},first(){return q.get(...args)},all(){return {results:q.all(...args)}}}}};
   },
   batch(list){db.exec('BEGIN');try{list.forEach(q=>q.run());db.exec('COMMIT')}catch(e){db.exec('ROLLBACK');throw e}}
 }};
 let hub=false;
 const call=(path,body,token='')=>handleNemoApiRequest(new Request('https://example.org/api/v1/'+path,{
    method:body?'POST':'GET',headers:{Authorization:'Bearer '+token,'Content-Type':'application/json'},body:JSON.stringify(body)
 }),env,{fetchImpl:async()=>({ok:hub})});
 const password='Test!'+crypto.randomUUID();
 const a=await (await call('auth/register',{email:'a@example.org',password})).json();
 const b=await (await call('auth/register',{email:'b@example.org',password})).json();
 for(const [id,user] of [['A',a],['B',b]]){
   db.prepare("INSERT INTO devices(device_id,owner_user_id,device_secret_hash,name,mcp_device_id,created_at) VALUES(?,?,'','Nemo',?,1)").run(id,user.user.id,id);
   db.prepare("INSERT INTO user_memories(id,user_id,device_id,category,content,updated_at) VALUES(?,?,?,'note','test',1)").run(id,user.user.id,id);
   db.prepare("INSERT INTO schedules(id,user_id,device_id,kind,title,payload_json,updated_at) VALUES(?,?,?,'timer','test','{}',1)").run(id,user.user.id,id);
 }
 const remove=(pw,confirm='DELETE')=>call('account/delete',{password:pw,confirm},a.access_token);
 assert.equal((await remove('bad')).status,403);
 assert.equal((await remove(password,'no')).status,403);
 assert.equal((await remove(password)).status,503);
 assert.equal((await call('auth/me',undefined,a.access_token)).status,200);
 hub=true;
 assert.equal((await remove(password)).status,200);
 for(const table of ['schedules','user_memories','refresh_tokens']){
   assert.deepEqual(db.prepare('SELECT user_id FROM '+table).all().map(r=>r.user_id),[b.user.id]);
 }
 assert.equal(db.prepare("SELECT prior_owner FROM released_devices WHERE device_id='A'").get().prior_owner,'reset-required');
 assert.equal((await call('auth/me',undefined,a.access_token)).status,404);
 assert.equal((await call('auth/me',undefined,b.access_token)).status,200);
 assert.equal((await call('auth/refresh',{refresh_token:a.refresh_token})).status,401);
 db.close();
});
test('privacy and deletion forms work without an app session',async()=>{
 for(const path of ['/privacy','/delete-account']){
   const res=await privacyPage(new Request('https://example.org'+path),{});
   assert.match(await res.text(),/Nemo Lab/);
   assert.match(res.headers.get('content-security-policy'),/frame-ancestors 'none'/);
 }
});

test('calendar import is idempotent and isolated by owner and device', async()=>{
 const db=new DatabaseSync(':memory:');
 for(const file of fs.readdirSync('migrations').sort()) if(file.endsWith('.sql')) db.exec(fs.readFileSync('migrations/'+file,'utf8'));
 const env={NEMO_JWT_SECRET:'calendar-sqlite-test-secret',NEMO_DB:{prepare(sql){
   const query=db.prepare(sql);
   return {bind(...args){return {run(){return {meta:query.run(...args)}},first(){return query.get(...args)},all(){return {results:query.all(...args)}}}}};
 }}};
 const call=(path,body,token='')=>handleNemoApiRequest(new Request('https://example.org/api/v1/'+path,{
   method:body?'POST':'GET',headers:{Authorization:'Bearer '+token,'Content-Type':'application/json'},
   body:body?JSON.stringify(body):undefined
 }),env);
 const user=await (await call('auth/register',{email:'calendar@example.org',password:'Test!'+crypto.randomUUID()})).json();
 for(const id of ['deskbot-01','deskbot-02'])
   db.prepare("INSERT INTO devices(device_id,owner_user_id,device_secret_hash,name,created_at) VALUES(?,?,'','Nemo',1)").run(id,user.user.id);
 const item={kind:'event',title:'Calendar event',payload:{calendar_key:'calendar:one',source_kind:'calendar',start_ms:Date.now()+3600000}};
 const a=await (await call('devices/deskbot-01/schedules',item,user.access_token)).json();
 const b=await (await call('devices/deskbot-01/schedules',{...item,title:'Updated'},user.access_token)).json();
 const c=await (await call('devices/deskbot-02/schedules',item,user.access_token)).json();
 assert.equal(a.item.id,b.item.id);
 assert.equal(b.item.version,2);
 assert.notEqual(a.item.id,c.item.id);
 assert.equal(db.prepare('SELECT COUNT(*) AS count FROM schedules').get().count,2);
 db.close();
});
