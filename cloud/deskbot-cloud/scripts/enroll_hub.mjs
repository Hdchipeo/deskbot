import {readFileSync,writeFileSync,statSync} from 'node:fs';
import {join} from 'node:path';
import {homedir} from 'node:os';
import {createHash,randomUUID} from 'node:crypto';
import {isValidDeviceId} from '../src/device_auth.mjs';
import {endpointIdentity} from '../src/hub_enrollment.mjs';

const [action,id,version,name]=process.argv.slice(2);
if(!isValidDeviceId(id)||!/^v[1-9][0-9]*$/.test(version)||!name)throw Error('Use prepare or apply, device ID, vN and label');
const home=join(homedir(),'DeskbotVault',id);
function secret(file){
  const path=join(home,file);
  if(statSync(path).mode & 0o077)throw Error('Private permissions required');
  return readFileSync(path,'utf8').trim();
}
const endpoint=secret('xiaozhi-mcp.url');
if(!endpointIdentity(endpoint))throw Error('Invalid endpoint');
const device=JSON.parse(secret(id+'-'+version+'.json'));
if(device.device_id!==id||'v'+device.version!==version)throw Error('Wrong credential file');
const file='hub-approval.json';
if(action==='prepare'){
  writeFileSync(join(home,file),JSON.stringify({nonce:randomUUID(),deadline:Date.now()+15*60000}),{mode:0o600,flag:'wx'});
}
const approval=JSON.parse(secret(file));
if(approval.deadline<Date.now())throw Error('Approval expired');
const body=JSON.stringify({id,name,endpoint,...approval});
if(action==='prepare'){
  console.log(createHash('sha256').update(body).digest('hex'));
}else if(action==='apply'){
  const base='https://deskbot-api.chotdiy.store';
  const login=await fetch(base+'/api/auth/login',{method:'POST',redirect:'error',body:JSON.stringify({key:process.env.DASHBOARD_ADMIN_KEY})});
  if(!login.ok)throw Error('Login failed');
  const resp=await fetch(base+'/api/fleet/enroll',{method:'POST',redirect:'error',headers:{
    Cookie:login.headers.get('set-cookie').split(';')[0],'Content-Type':'application/json',
    'X-Device-Id':id,'X-Device-Secret':device.secret
  },body});
  const result=await resp.json().catch(()=>({}));
  console.log(resp.status,result.ok,result.reason||result.device_id);
  if(!result.ok)process.exitCode=1;
}else throw Error('Unknown action');
