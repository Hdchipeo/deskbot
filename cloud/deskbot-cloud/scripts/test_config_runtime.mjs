// Isolated Cloudflare runtime test. No production config, account, routes or secrets.
import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import net from 'node:net';
import http from 'node:http';
import {fileURLToPath} from 'node:url';
import {createHash} from 'node:crypto';
import {spawn,execFileSync} from 'node:child_process';
const root=fileURLToPath(new URL('../',import.meta.url));
const temporary=await fs.mkdtemp(path.join(os.tmpdir(),'deskbot-config-test-'));
const pause=ms=>new Promise(resolve=>setTimeout(resolve,ms));
async function freePort(){const server=net.createServer();await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve)});const port=server.address().port;await new Promise(resolve=>server.close(resolve));return port;}
const port=await freePort(),inspector=await freePort(),origin=`http://127.0.0.1:${port}`;
const config={name:'deskbot-config-local',main:path.join(root,'src/worker.mjs'),compatibility_date:'2026-12-07',assets:{directory:path.join(root,'public'),binding:'ASSETS',run_worker_first:true},durable_objects:{bindings:[{name:'DESKBOT_DO',class_name:'DeskbotSessionDO'}]},migrations:[{tag:'v1',new_sqlite_classes:['DeskbotSessionDO']}],vars:{DASHBOARD_ADMIN_KEY:'local-config-test-admin',FLEET_ENV:'test',NEMO_JWT_SECRET:'test-only-nemo-jwt-abcdefghijklmnopqrstuvwxyz'}};
config.d1_databases=[{binding:'NEMO_DB',database_name:'test-db',database_id:'00000000-0000-0000-0000-000000000001'}];
config.r2_buckets=[{binding:'SD_STAGING',bucket_name:'test-staging'}];
const hub=http.createServer((req,res)=>{
  if(req.url!=='/api/devices'||req.headers['x-api-key']!=='local-hub-fixture'){res.writeHead(403).end();return;}
  res.writeHead(200,{'content-type':'application/json'}).end(JSON.stringify([{id:'fake-a',endpoint_url:'fixture-endpoint'}]));
});
await new Promise(resolve=>hub.listen(0,'127.0.0.1',resolve));
config.vars.QUICK_START_BETA_ENABLE='true';
config.vars.QUICK_START_BETA_ALLOWLIST='local-quick-owner:deskbot-01:1';
config.vars.VOICE_STUDIO_BETA_ENABLE='true';
config.vars.VOICE_STUDIO_BETA_ALLOWLIST='local-quick-owner:deskbot-01:1';
config.vars.GRAPHICS_V2_ENABLED='false';
config.vars.MCP_HUB_API_KEY='local-hub-fixture';
config.vars.MCP_HUB_BASE_URL='http://127.0.0.1:'+hub.address().port;
const configFile=path.join(temporary,'wrangler.json');await fs.writeFile(configFile,JSON.stringify(config));
let worker,log='';
try{
  const seed=path.join(temporary,'seed.sql');
  const migrationDir=path.join(root,'migrations');
  const migrationNames=(await fs.readdir(migrationDir)).filter(name=>name.endsWith('.sql')).sort();
  const schema=await Promise.all(migrationNames.map(name=>fs.readFile(path.join(migrationDir,name),'utf8')));
  const inserts=['local-config-flow','local-b','deskbot-01'].map((id,i)=>{
    const hash=createHash('sha256').update(String(i).repeat(43)).digest('hex');
    return `INSERT INTO device_credentials(device_id,hardware_id,key_hash,key_version,state) VALUES('${id}','00000000000${i}','${hash}',1,'active');`;
  });
  inserts.push(`
    INSERT INTO users(id,email,password_hash,created_at,updated_at)
      VALUES('local-quick-owner','quick@fixture.test','unused',0,0);
    INSERT INTO devices(device_id,owner_user_id,device_secret_hash,claimed_at,created_at)
      VALUES('deskbot-01','local-quick-owner','unused',0,0);
  `);
  await fs.writeFile(seed,[...schema,...inserts].join('\n'));
  execFileSync('npx',['--yes','wrangler@4.173.1','d1','execute','test-db','--config',configFile,'--local','--persist-to',path.join(temporary,'state'),'--file',seed],{cwd:temporary});
  worker=spawn('npx',['--yes','wrangler@4.173.1','dev','--config',configFile,'--local','--persist-to',path.join(temporary,'state'),'--ip','127.0.0.1','--port',String(port),'--inspector-port',String(inspector),'--log-level','error'],{cwd:temporary,detached:true,stdio:['ignore','pipe','pipe']});
  worker.stdout.on('data',b=>{log+=b});worker.stderr.on('data',b=>{log+=b});
  const start=Date.now();
  for(;;){
    if(worker.exitCode!==null)throw Error('Local Worker exited: '+log.slice(-3000));
    try{const r=await fetch(origin+'/health',{signal:AbortSignal.timeout(500)});if(r.ok)break}catch{}
    if(Date.now()-start>30000)throw Error('Local Worker did not start: '+log.slice(-3000));
    await pause(100);
  }
  const child=spawn(process.execPath,[path.join(root,'tests/runtime/config-flow.mjs')],{cwd:root,env:{...process.env,LOCAL_CONFIG_ORIGIN:origin,LOCAL_CONFIG_JWT_SECRET:config.vars.NEMO_JWT_SECRET},stdio:'inherit'});
  const code=await new Promise((resolve,reject)=>{child.once('error',reject);child.once('exit',resolve)});
  if(code!==0)throw Error('Local config flow failed with exit '+code);
}finally{
  hub.close();
  if(worker?.pid){
    try{process.kill(-worker.pid,'SIGTERM')}catch(e){if(e.code!=='ESRCH')throw e}
    await pause(500);
    try{process.kill(-worker.pid,'SIGKILL')}catch(e){if(e.code!=='ESRCH')throw e}
  }
  await fs.rm(temporary,{recursive:true,force:true});
}
